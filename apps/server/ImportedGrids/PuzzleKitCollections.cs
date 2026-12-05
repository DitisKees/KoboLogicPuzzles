using System.Globalization;
using System.Text.Json;

namespace KoboLogicPuzzles.Server.ImportedGrids;

/// <summary>Incremental archive importer; shares the Janko token decoder and exact uniqueness proof.</summary>
internal sealed class PuzzleKitCollections(PuzzleStore store, HttpClient http, TimeProvider time,
    RefreshActivity activity, ILogger<PuzzleKitCollections> logger) : BackgroundService
{
    internal const string Source = "puzzlekit";
    private const string Repository = "https://api.github.com/repos/SmilingWayne/puzzlekit-dataset";
    internal static readonly PuzzleGame[] Games = [PuzzleGame.Akari, .. LogicGrid.Games];
    internal static string Resource(PuzzleGame game) => $"puzzlekit/{game}";
    private sealed record DatasetFile(string? Name, string? Type, string? Sha);
    private static readonly TimeSpan Interval = TimeSpan.FromDays(7);
    private static readonly TimeSpan Retry = TimeSpan.FromHours(1);
    private readonly Dictionary<PuzzleGame, DatasetFile[]> indexes = new();
    private readonly Dictionary<PuzzleGame, (string Sha, JsonElement Data)> blobs = new();

    protected override async Task ExecuteAsync(CancellationToken token)
    {
        if (!activity.Allowed(Source)) return;
        // Scan one shard per game per pass, with a single proof workload across these feeds.
        while (!token.IsCancellationRequested)
        {
            var more = false;
            foreach (var game in Games)
            {
                var slug = ImportedGrid.Slug(game);
                if (!activity.Eligible(slug, Source)) continue;
                var state = store.GetSlitherlinkCollectionRefreshState(Resource(game));
                if (state is not null && time.GetUtcNow() - state.CompletedAt < Interval) continue;
                activity.Begin(slug, Source);
                try
                {
                    var finished = await RefreshAsync(game, token);
                    more |= !finished;
                    activity.Finish(slug, Source, successful: finished, next: finished ? Interval : null);
                }
                catch (Exception ex) when (!token.IsCancellationRequested)
                {
                    activity.Fail(slug, Source, ex, Retry);
                    logger.LogWarning(ex, "PuzzleKit {Game} refresh failed; retrying in an hour.", game);
                }
            }
            await Task.Delay(more ? TimeSpan.FromSeconds(5) : TimeSpan.FromMinutes(5), time, token);
        }
    }

    // At most one bounded batch per invocation. Cursor is tied to an immutable blob revision.
    internal async Task<bool> RefreshAsync(PuzzleGame game, CancellationToken token)
    {
        if (!indexes.TryGetValue(game, out var files))
        {
            using var indexResponse = await http.GetAsync($"{Repository}/contents/assets/data/{game}", token);
            indexResponse.EnsureSuccessStatusCode();
            files = (await indexResponse.Content.ReadFromJsonAsync<DatasetFile[]>(cancellationToken: token))?
                .Where(file => file.Type == "file" && file.Name is { } name &&
                    name.StartsWith($"{game}_dataset", StringComparison.Ordinal) && name.EndsWith(".json", StringComparison.Ordinal))
                .OrderBy(file => file.Name, StringComparer.Ordinal).ToArray();
            if (files is not { Length: > 0 }) throw new InvalidDataException("PuzzleKit dataset index is empty.");
            indexes[game] = files;
        }

        foreach (var file in files)
        {
            token.ThrowIfCancellationRequested();
            if (file.Sha is not { Length: 40 } sha || !sha.All(Uri.IsHexDigit))
                throw new InvalidDataException("Invalid PuzzleKit blob revision.");
            var resource = Resource(game) + "/" + file.Name;
            if (store.GetSlitherlinkCollectionRefreshState(resource)?.Version == sha) continue;
            var cursorKey = resource + "/" + sha;
            var (cursor, _) = store.ReadCollectionPosition(cursorKey);
            if (!blobs.TryGetValue(game, out var blob) || blob.Sha != sha)
            {
                using var request = new HttpRequestMessage(HttpMethod.Get, $"{Repository}/git/blobs/{sha}");
                request.Headers.Accept.ParseAdd("application/vnd.github.raw+json");
                using var response = await http.SendAsync(request, token);
                response.EnsureSuccessStatusCode();
                using var stream = await response.Content.ReadAsStreamAsync(token);
                using var document = await JsonDocument.ParseAsync(stream, cancellationToken: token);
                var data = document.RootElement.GetProperty("data");
                if (data.ValueKind != JsonValueKind.Object) throw new InvalidDataException("Invalid PuzzleKit data.");
                blob = (sha, data.Clone());
                blobs[game] = blob;
            }
            var slug = ImportedGrid.Slug(game);
            var position = 0;
            var attempted = 0;
            foreach (var entry in blob.Data.EnumerateObject())
            {
                token.ThrowIfCancellationRequested();
                if (++position <= cursor) continue;
                var label = $"{file.Name}: {position}";
                try
                {
                    var (width, height, clues, solution) = Decode(game, entry.Value);
                    var url = Field(entry.Value, "source");
                    if (!Uri.TryCreate(url, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https"))
                        url = $"https://github.com/SmilingWayne/puzzlekit-dataset/blob/main/assets/data/{game}/{file.Name}";
                    var attribution = new GridAttribution(Source, "PuzzleKit", entry.Name, url!,
                        Field(entry.Value, "author") ?? "", "archive", Field(entry.Value, "license"));
                    var added = ImportedGrid.Store(store, game, width, height, clues,
                        $"{game} {entry.Name}", attribution, token, solution);
                    activity.Progress(slug, Source, added: added ? 1 : 0, duplicates: added ? 0 : 1, position: label);
                }
                catch (TimeoutException)
                {
                    activity.Progress(slug, Source, inconclusive: 1, position: label);
                }
                catch (InvalidDataException)
                {
                    activity.Progress(slug, Source, rejected: 1, position: label);
                }
                catch (Exception ex) when (ex is OverflowException or FormatException or ArgumentException)
                {
                    activity.Progress(slug, Source, rejected: 1, position: label);
                }
                store.SaveExtraCollectionRefresh(cursorKey, position, 0);
                if (++attempted >= 32) return false;
            }
            store.SaveSlitherlinkCollectionRefreshState(resource, time.GetUtcNow(), sha);
            blobs.Remove(game);
            return false;
        }
        indexes.Remove(game);
        store.SaveSlitherlinkCollectionRefreshState(Resource(game), time.GetUtcNow(), null);
        return true;
    }

    private static string? Field(JsonElement entry, string name) =>
        entry.ValueKind == JsonValueKind.Object && entry.TryGetProperty(name, out var value) &&
        value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    internal static (int Width, int Height, int[] Clues, string? Solution) Decode(PuzzleGame game, JsonElement entry)
    {
        static string[] Lines(string value) => value.Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        static string[] Cells(string value) => value.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        var lines = Lines(Field(entry, "problem") ?? throw new InvalidDataException("Missing PuzzleKit problem."));
        var dims = lines.Length > 0 ? Cells(lines[0]) : [];
        if (dims.Length != 2 || !int.TryParse(dims[0], NumberStyles.None, CultureInfo.InvariantCulture, out var height) ||
            !int.TryParse(dims[1], NumberStyles.None, CultureInfo.InvariantCulture, out var width) ||
            width is < 2 or > LogicGrid.MaxDimension || height is < 2 or > LogicGrid.MaxDimension)
            throw new InvalidDataException("Unsupported PuzzleKit dimensions.");
        var rooms = game == PuzzleGame.Heyawake;
        if (lines.Length != 1 + height * (rooms ? 2 : 1)) throw new InvalidDataException("Invalid PuzzleKit row count.");

        string[] Grid(string[] rows)
        {
            var result = rows.Select(Cells).ToArray();
            if (result.Length != height || result.Any(row => row.Length != width))
                throw new InvalidDataException("Invalid PuzzleKit grid.");
            return result.SelectMany(row => row).ToArray();
        }

        string[]? answer = null;
        if (Field(entry, "solution") is { } supplied && !string.IsNullOrWhiteSpace(supplied))
        {
            var solutionLines = Lines(supplied);
            if (solutionLines.Length != height + 1 || !Cells(solutionLines[0]).SequenceEqual(dims))
                throw new InvalidDataException("Invalid PuzzleKit solution dimensions.");
            answer = Grid(solutionLines[1..]);
        }
        var (clues, solution) = LogicCollection.DecodeJanko(game, Grid(lines[1..(height + 1)]), answer,
            rooms ? Grid(lines[(height + 1)..]) : null);
        return (width, height, clues, solution);
    }
}
