using System.Net;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed partial class LogigramCollections(PuzzleStore store, IHttpClientFactory clients, IConfiguration config,
    TimeProvider time, RefreshActivity activity, ILogger<LogigramCollections> logger) : BackgroundService
{
    internal static readonly string[] Sources = ["logiquiz", "logicpuzzle-io", "logicdogs", "multi-zebra-logic", "mysteryzebra", LogigramPdfCollections.Labs, LogigramPdfCollections.Baron];
    private const string Game = "logicgrid";

    internal static TimeSpan RequestInterval(IConfiguration configuration) =>
        TimeSpan.FromSeconds(Math.Max(30, configuration.GetValue("LogicGridCollections:RequestIntervalSeconds", 60)));

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.GetValue("CatalogRefresh:Enabled", true)) return;
        // Never start multiple requests to the same publisher, including across processes.
        var interval = RequestInterval(config);
        await Task.Delay(TimeSpan.FromSeconds(15), time, stoppingToken);
        while (!stoppingToken.IsCancellationRequested)
        {
            foreach (var feed in Feeds())
            {
                if (!RefreshActivity.Allowed(config, feed.Source) || !activity.Eligible(Game, feed.Source, feed.Edition)) continue;
                var key = "logigram:" + feed.Source + ":" + feed.Edition;
                var (cursor, last) = store.ReadExtraCollectionRefresh(key);
                if (last > time.GetUtcNow().ToUnixTimeMilliseconds()) continue;
                if (feed.Edition.EndsWith(" archive", StringComparison.OrdinalIgnoreCase) || feed.Edition == "Archive")
                {
                    if (cursor == 0) cursor = DateOnly.FromDateTime(time.GetUtcNow().UtcDateTime).DayNumber - 1;
                }
                using var schedule = new PublisherRequestSchedule(store, time, "logigram-publisher-" + feed.Host);
                activity.Begin(Game, feed.Source, feed.Edition);
                try
                {
                    using var lease = await schedule.ReserveAsync(interval,
                        wait => new HttpRequestException($"Publisher cooldown: {wait}"), stoppingToken);
                    using var client = clients.CreateClient("logicgrid");
                    using var response = await client.GetAsync(feed.Url(cursor), stoppingToken);
                    if (response.StatusCode is HttpStatusCode.TooManyRequests or HttpStatusCode.ServiceUnavailable or HttpStatusCode.Forbidden)
                    {
                        var delay = schedule.Pause(response.Headers.RetryAfter, TimeSpan.FromHours(6), interval);
                        activity.Fail(Game, feed.Source, new HttpRequestException("Publisher requested a pause."), delay, feed.Edition, true);
                        continue;
                    }
                    if (response.StatusCode == HttpStatusCode.NotFound && feed.Step < 0)
                    {
                        store.SaveExtraCollectionRefresh(key, cursor, (time.GetUtcNow() + TimeSpan.FromDays(30)).ToUnixTimeMilliseconds());
                        activity.Finish(Game, feed.Source, feed.Edition, true, TimeSpan.FromDays(30));
                        continue;
                    }
                    response.EnsureSuccessStatusCode();
                    var content = await response.Content.ReadAsStringAsync(stoppingToken);
                    var batch = feed.Parse(content, cursor);
                    if (batch.Count == 0 && !feed.Paged)
                        throw new InvalidDataException("No complete publisher answers found; retaining previous catalog.");
                    int added = 0, duplicates = 0;
                    foreach (var puzzle in batch)
                    {
                        stoppingToken.ThrowIfCancellationRequested();
                        if (store.SaveImportedGrid(puzzle)) added++; else duplicates++;
                    }
                    var received = batch.Count;
                    var finished = false;
                    if (feed.Step > 1)
                    {
                        using var page = JsonDocument.Parse(content);
                        received = page.RootElement.GetProperty("rows").GetArrayLength();
                        finished = received < feed.Step || page.RootElement.TryGetProperty("num_rows_total", out var total) &&
                            total.TryGetInt32(out var count) && cursor + received >= count;
                    }
                    activity.Progress(Game, feed.Source, added, duplicates, Math.Max(0, received - batch.Count), 0, cursor.ToString(), feed.Edition);
                    // Static collections are revisited weekly; paginated datasets advance one page per pass.
                    var next = !feed.Paged ? TimeSpan.FromDays(feed.Source == "logiquiz" ? 7 : 0.5) : finished || received == 0 ? TimeSpan.FromDays(30) : interval;
                    store.SaveExtraCollectionRefresh(key, feed.Paged && !finished && received > 0 ? cursor + feed.Step : 0,
                        (time.GetUtcNow() + next).ToUnixTimeMilliseconds());
                    activity.Finish(Game, feed.Source, feed.Edition, true, next);
                }
                catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) { throw; }
                catch (Exception ex)
                {
                    logger.LogWarning(ex, "Logic grid import failed for {Source}/{Edition}", feed.Source, feed.Edition);
                    activity.Fail(Game, feed.Source, ex, TimeSpan.FromHours(6), feed.Edition);
                }
            }
            await Task.Delay(interval, time, stoppingToken);
        }
    }

    internal sealed record Feed(string Source, string Edition, string Host, Func<int, string> Url,
        Func<string, int, IReadOnlyList<LogigramDefinition>> Parse, bool Paged = false, int Step = 1);

    internal static IEnumerable<Feed> Feeds()
    {
        yield return new("logiquiz", "All levels", "logiquiz.nl", _ => "https://logiquiz.nl/js/quiz-data.js", (text, _) => ParseLogiquiz(text));
        foreach (var feed in AdditionalFeeds()) yield return feed;
    }

    // Decode the site's data literal, not executable Javascript. String tokens are
    // consumed before bare property identifiers/comments; trailing commas are allowed.
    internal static IReadOnlyList<LogigramDefinition> ParseLogiquiz(string data)
    {
        const string prefix = "window.LOGIQUIZ_DATA =";
        var start = data.IndexOf(prefix, StringComparison.Ordinal);
        if (start < 0) throw new InvalidDataException("Missing Logiquiz data assignment.");
        var literal = data[(start + prefix.Length)..].Trim().TrimEnd(';');
        var json = Regex.Replace(literal, """("(?:\\.|[^"\\])*")|(/\*[\s\S]*?\*/|//[^\r\n]*)|([A-Za-z_$][\w$]*|\d+)(?=\s*:)""", match =>
            match.Groups[1].Success ? match.Value : match.Groups[2].Success ? "" : JsonSerializer.Serialize(match.Value));
        using var doc = JsonDocument.Parse(json, new() { AllowTrailingCommas = true });
        var result = new List<LogigramDefinition>();
        foreach (var level in doc.RootElement.EnumerateObject())
        {
            var difficulty = level.Name switch { "1" => "easy", "2" => "medium", "3" => "hard", _ => "expert" };
            var index = 0;
            foreach (var puzzle in level.Value.GetProperty("puzzles").EnumerateArray())
            {
                index++;
                var raw = puzzle.GetProperty("categories").EnumerateArray().ToArray();
                var categories = raw.Select(c => new LogigramCategory(Str(c, "label"), Strings(c.GetProperty("values")))).ToArray();
                var answer = new string[categories.Length][];
                answer[0] = categories[0].Values;
                var solution = puzzle.GetProperty("solution");
                for (var c = 1; c < categories.Length; c++)
                    answer[c] = answer[0].Select(v => Str(solution.GetProperty(v), Str(raw[c], "key"))).ToArray();
                result.Add(LogigramDefinition.Create(Str(puzzle, "title"), Str(puzzle, "story"), Strings(puzzle.GetProperty("clues")),
                    categories, answer, "nl", difficulty, new("logiquiz", "Logiquiz", $"{level.Name}/{index}",
                        $"https://logiquiz.nl/niveau-{level.Name}.html", "Logiquiz", "collection")));
            }
        }
        return result;
    }

    private static string Str(JsonElement value, string name) => value.GetProperty(name).GetString() ?? throw new InvalidDataException("Missing publisher text.");
    private static string[] Strings(JsonElement value) => value.EnumerateArray().Select(v => v.GetString() ?? throw new InvalidDataException("Missing text.")).ToArray();
}
