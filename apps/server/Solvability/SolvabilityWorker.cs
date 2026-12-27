using KoboLogicPuzzles.Server.GrandGames;

namespace KoboLogicPuzzles.Server.Solvability;

internal sealed class SolvabilityWorker(PuzzleStore store, PuzzleProviders providers, IConfiguration config,
    TimeProvider time, ILogger<SolvabilityWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.GetValue("Solvability:Enabled", config.GetValue("CatalogRefresh:Enabled", true))) return;
        var timeout = TimeSpan.FromSeconds(Math.Clamp(config.GetValue("Solvability:TimeoutSeconds", 10), 1, 120));
        var delay = TimeSpan.FromMilliseconds(Math.Clamp(config.GetValue("Solvability:DelayMilliseconds", 250), 50, 60_000));
        var batch = Math.Clamp(config.GetValue("Solvability:BatchSize", 8), 1, 100);
        var fetchMissing = config.GetValue("Solvability:FetchMissingDefinitions", true);
        // Keep initial database migration and application startup responsive.
        await Task.Delay(TimeSpan.FromSeconds(5), time, stoppingToken);

        var sourcePause = new Dictionary<string, DateTimeOffset>();
        var cursors = new string?[PuzzleStore.SolvabilityFeedCount];
        while (!stoppingToken.IsCancellationRequested)
        {
            var didWork = false;
            try
            {
                for (int feed = 0; feed < PuzzleStore.SolvabilityFeedCount; feed++)
                {
                    var name = PuzzleStore.SolvabilityFeed(feed);
                    var remote = name is "webpbn" or "grandgames";
                    if (remote && (!fetchMissing || !RefreshActivity.Allowed(config, name) ||
                        sourcePause.GetValueOrDefault(name) > time.GetUtcNow()))
                        continue;

                    var pending = store.PendingSolvability(feed, time.GetUtcNow(), batch, cursors[feed]);
                    if (pending.Count == 0)
                    {
                        cursors[feed] = null;
                        continue;
                    }
                    foreach (var id in pending)
                    {
                        stoppingToken.ThrowIfCancellationRequested();
                        didWork = true;
                        SolvabilityResult result;
                        var now = time.GetUtcNow();
                        DateTimeOffset? retry = null;
                        try
                        {
                            using var fetch = CancellationTokenSource.CreateLinkedTokenSource(stoppingToken);
                            fetch.CancelAfter(TimeSpan.FromSeconds(60));
                            var puzzle = await providers.GetDefinitionAsync(id, includeSolution: false, fetch.Token);
                            if (puzzle is null)
                            {
                                result = new("unavailable");
                                retry = now.AddDays(1);
                            }
                            else
                            {
                                result = PuzzleSolvability.Analyze(puzzle, timeout, stoppingToken);
                                if (result.Status == "timeout" || result is { Status: "unique", Rating: "unknown" })
                                    retry = now.AddDays(7);
                            }
                        }
                        catch (GrandGamesRateLimited exception) when (!stoppingToken.IsCancellationRequested)
                        {
                            sourcePause[name] = now + exception.CheckAgainIn;
                            logger.LogInformation("Solvability backfill paused {Source} for {Delay}.", name, exception.CheckAgainIn);
                            break; // Let the source's shared rate limiter recover before trying other IDs.
                        }
                        catch (Exception exception) when (!stoppingToken.IsCancellationRequested)
                        {
                            result = new("unavailable");
                            retry = now.AddDays(1);
                            if (remote) sourcePause[name] = now.AddMinutes(5);
                            logger.LogWarning(exception, "Solvability analysis could not load or analyze {PuzzleId}.", id.Value);
                        }
                        stoppingToken.ThrowIfCancellationRequested();
                        store.SaveSolvability(id, result, time.GetUtcNow(), retry);
                        cursors[feed] = id.Value;
                        // Only one proof or download at a time; no write transaction spans the proof.
                        await Task.Delay(delay, time, stoppingToken);
                        if (remote && sourcePause.GetValueOrDefault(name) > time.GetUtcNow()) break;
                    }
                }
            }
            catch (Exception exception) when (!stoppingToken.IsCancellationRequested)
            {
                logger.LogWarning(exception, "Solvability backfill pass failed; retrying.");
                await Task.Delay(TimeSpan.FromMinutes(1), time, stoppingToken);
            }

            if (!didWork) await Task.Delay(TimeSpan.FromMinutes(1), time, stoppingToken);
        }
    }
}
