using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed class AkariGeneration(PuzzleStore store, IConfiguration config, TimeProvider time)
{
    internal const string Source = "tatham";
    internal const string SourceName = "Simon Tatham's Light Up";
    internal const string Version = "616da16f25da428ccda805536209095bd062676e";
    internal const string SourceUrl = "https://www.chiark.greenend.org.uk/~sgtatham/puzzles/js/lightup.html";
    internal static readonly int[] Sizes = [25, 30, 35, 40, 45, 50];
    internal static readonly string[] Difficulties = ["easy", "medium", "hard"];
    private readonly GenerationActivity activity = new(time);
    private readonly SemaphoreSlim mutex = new(1);
    private IConfigurationSection Settings => config.GetSection("AkariGeneration");
    internal bool Enabled => Settings.GetValue("Enabled", false);
    internal string Executable => Path.GetFullPath(Settings["ExecutablePath"] ?? Path.Combine(AppContext.BaseDirectory, "akari", "akarigen"));
    internal bool Available => File.Exists(Executable);
    internal int TimeoutSeconds => Math.Clamp(Settings.GetValue("TimeoutSeconds", 20), 1, 1800);
    internal int ExpensiveTimeoutSeconds => Math.Max(TimeoutSeconds,
        Math.Clamp(Settings.GetValue("ExpensiveTimeoutSeconds", 120), 1, 1800));
    internal int TimeoutFor(int size, string difficulty) =>
        (difficulty == "hard" && size >= 40 || difficulty == "medium" && size >= 45)
            ? ExpensiveTimeoutSeconds : TimeoutSeconds;
    internal int Target => Math.Clamp(Settings.GetValue("TargetPerDifficulty", 3), 1, 20);
    internal int PollSeconds => Math.Clamp(Settings.GetValue("PollIntervalSeconds", 300), 10, 86400);
    internal static bool Supported(int size, string difficulty) => Sizes.Contains(size) && Difficulties.Contains(difficulty);

    internal object Status()
    {
        var stock = store.CountAkariStock();
        return new
        {
            Enabled = Enabled && Available,
            Available,
            TimeoutSeconds,
            ExpensiveTimeoutSeconds,
            StockNote = "Expert is unsupported: the native Light Up generator has only Easy, Medium and Hard tiers. " +
                "Only generated, unstarted Akari puzzles count toward these targets.",
            Stock = Sizes.SelectMany(size => Difficulties.Where(level => Supported(size, level)).Select(level => new
            {
                Size = size, Difficulty = level, Target = Enabled && Available ? Target : 0,
                TimeoutSeconds = TimeoutFor(size, level),
                Unstarted = stock.Where(row => row.Size == size && row.Difficulty == level).Sum(row => row.Unstarted),
            })).ToArray(),
            ActualStock = stock,
            Activity = activity.Snapshot(),
        };
    }

    internal async Task<(string Status, string? Id)> GenerateAsync(int size, string difficulty, int seed, bool diagnostic, CancellationToken token)
    {
        if (!Supported(size, difficulty))
            throw new ArgumentException("Unsupported Akari size or difficulty.");
        await mutex.WaitAsync(token);
        try
        {
            if (!Available) return ("generator_unavailable", null);
            using var budget = CancellationTokenSource.CreateLinkedTokenSource(token);
            var timeout = TimeSpan.FromSeconds(TimeoutFor(size, difficulty));
            var clock = Stopwatch.StartNew();
            budget.CancelAfter(timeout);
            activity.Begin(size, difficulty);
            var stage = "generation";
            try
            {
                var start = new ProcessStartInfo(Executable) { UseShellExecute = false, RedirectStandardOutput = true };
                start.ArgumentList.Add(size.ToString(CultureInfo.InvariantCulture));
                start.ArgumentList.Add(seed.ToString("x", CultureInfo.InvariantCulture));
                var level = Array.IndexOf(Difficulties, difficulty);
                start.ArgumentList.Add(level.ToString(CultureInfo.InvariantCulture));
                using var process = Process.Start(start) ?? throw new InvalidOperationException("Could not start akarigen.");
                string? description;
                try
                {
                    description = await process.StandardOutput.ReadLineAsync(budget.Token);
                    await process.WaitForExitAsync(budget.Token);
                }
                finally
                {
                    if (!process.HasExited)
                    {
                        try { process.Kill(entireProcessTree: true); }
                        catch (InvalidOperationException) when (process.HasExited) { }
                        await process.WaitForExitAsync(CancellationToken.None);
                    }
                }
                if (process.ExitCode != 0 || description is null) return Finish("generation_failed");
                stage = "verification";
                activity.Verifying();
                var clues = Decode(size, size, description);
                var seedId = seed.ToString("x", CultureInfo.InvariantCulture);
                var attribution = new GridAttribution(Source, SourceName, $"{Version}/{size}/{level}/{seedId}", SourceUrl,
                    "Simon Tatham's puzzle collection", "generated", "MIT");
                var remaining = timeout - clock.Elapsed;
                if (remaining <= TimeSpan.Zero) return Finish("verification_timeout");
                var puzzle = ImportedGrid.Verify(PuzzleGame.Akari, size, size, clues, $"Akari {size}×{size}", attribution,
                    new(remaining, budget.Token));
                // Native generator levels use progressively stronger solver rules. The independent
                // proof establishes uniqueness; the native solver tier is not a human performance benchmark.
                var solvability = level switch { 0 => "basic_logic", 1 => "advanced_logic", _ => "bounded_lookahead" };
                puzzle = puzzle with { Metadata = puzzle.Metadata with { Difficulty = difficulty, Solvability = solvability } };
                budget.Token.ThrowIfCancellationRequested();
                if (clock.Elapsed >= timeout) return Finish("verification_timeout");
                return Finish(diagnostic ? "verified" : store.SaveImportedGrid(puzzle) ? "stored" : "duplicate", puzzle.Id, solvability);
            }
            catch (Exception e) when (!token.IsCancellationRequested && e is TimeoutException or OperationCanceledException)
            {
                return Finish(stage + "_timeout");
            }
            catch (InvalidDataException) { return Finish("invalid"); }
            finally { activity.Clear(); }

            (string, string?) Finish(string result, string? id = null, string? logic = null)
            {
                activity.Finish(result, difficulty, logic);
                return (result, id);
            }
        }
        finally { mutex.Release(); }
    }

    internal static int[] Decode(int width, int height, string description)
    {
        if (width is < 1 or > 50 || height is < 1 or > 50 || description.Length > width * height)
            throw new InvalidDataException("Invalid Akari description dimensions.");
        var clues = new List<int>(width * height);
        foreach (var c in description)
        {
            if (c is >= 'a' and <= 'z') clues.AddRange(Enumerable.Repeat(Akari.Playable, c - 'a' + 1));
            else if (c == 'B') clues.Add(Akari.Wall);
            else if (c is >= '0' and <= '4') clues.Add(c - '0');
            else throw new InvalidDataException("Invalid Akari description token.");
            if (clues.Count > width * height) throw new InvalidDataException("Akari description overflows board.");
        }
        if (clues.Count != width * height) throw new InvalidDataException("Akari description does not fill board.");
        return clues.ToArray();
    }

    internal async Task RefillAsync(CancellationToken token)
    {
        if (!Enabled || !Available) return;
        var stock = store.CountAkariStock();
        foreach (var size in Sizes)
            // Prioritize logic-solvable intermediate boards.
            foreach (var difficulty in new[] { "medium", "hard", "easy" })
            {
                token.ThrowIfCancellationRequested();
                if (!Supported(size, difficulty) ||
                    stock.Where(row => row.Size == size && row.Difficulty == difficulty).Sum(row => row.Unstarted) >= Target)
                    continue;
                await GenerateAsync(size, difficulty, RandomNumberGenerator.GetInt32(int.MaxValue), false, token);
            }
    }
}

internal sealed class AkariInventoryWorker(AkariGeneration inventory, ILogger<AkariInventoryWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!inventory.Enabled || !inventory.Available) return;
        while (!stoppingToken.IsCancellationRequested)
        {
            try { await inventory.RefillAsync(stoppingToken); }
            catch (Exception e) when (!stoppingToken.IsCancellationRequested)
            { logger.LogWarning(e, "Akari inventory generation failed; retrying next cycle."); }
            await Task.Delay(TimeSpan.FromSeconds(inventory.PollSeconds), stoppingToken);
        }
    }
}

internal sealed record AkariStock(int Size, string Difficulty, int Unstarted);
