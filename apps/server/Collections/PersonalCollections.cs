using System.Net;
using System.Text.Json;

namespace KoboLogicPuzzles.Server;

internal sealed partial class PersonalCollections(PuzzleStore store, IHttpClientFactory clients, PersonalCollectionImporter importer,
    KrazyDadRequests krazyDadRequests, TimeProvider time, ILogger<PersonalCollections> logger)
{
    internal const string Section = "PersonalCollections";
    private const int BatchSize = 8;
    private const int PageStride = 1000;
    private static readonly TimeSpan RefreshInterval = TimeSpan.FromDays(7);

    internal Task<PersonalCollectionResult> RefreshAsync(PersonalSource source, PuzzleGame? game, bool force, CancellationToken token, RefreshActivity? activity = null) =>
        source.Slug switch
        {
            "nonograms-ru" when game is null or PuzzleGame.Nonogram => NonogramsAsync(source, force, token, activity),
            "graycell" => GrayCellAsync(source, game, force, token, activity),
            PersonalSource.KrazyDad => KrazyDadAsync(source, game, force, token, activity),
            "ivan-koswara" => IvanAsync(source, game, force, token, activity),
            "puzzle-square-jp" => PuzzleSquareExamplesAsync(source, game, force, token, activity),
            _ => throw new InvalidDataException("Use a local puzzle pack or a supported individual puzzle URL for this source and game."),
        };

    internal async Task<PersonalCollectionResult> ReadPageAsync(PersonalSource source, string url, string? exportedUrl, PuzzleGame? game,
        CancellationToken token)
    {
        if (!source.Owns(url) || !Uri.TryCreate(url, UriKind.Absolute, out var page))
            throw new InvalidDataException("The puzzle URL must be on the selected publisher's website.");
        using var gate = store.TryLockExtraCollection(Resource(source, "network"));
        if (gate is null)
            throw new InvalidDataException("The source is currently refreshing.");
        var result = new PersonalCollectionResult();
        using var http = clients.CreateClient("personal-collections");
        var request = NewReader(http, source, token);
        PersonalPuzzle[] entries;
        if (source.Slug == "nonograms-ru" && exportedUrl is null && page.AbsolutePath.StartsWith("/nonograms/i/", StringComparison.Ordinal))
            entries = [NonogramsRu.Decode(await request.Text(page), page)];
        else if (source.Slug == "puzzle-square-jp" && page.AbsolutePath.StartsWith("/puzzle/", StringComparison.Ordinal) ||
                 source.Slug == "logic-masters-de" && page.AbsolutePath == "/Raetselportal/Raetsel/zeigen.php")
            entries = await PersonalCollectionPages.SharedPuzzlePage(await request.Text(page), page, source.Slug, exportedUrl,
                request.ResolveEditorLink);
        else
            throw new InvalidDataException("Use a public puzzle detail page, or supply a local puzzle pack.");
        if (entries.Length == 0)
            throw new InvalidDataException("No supported encoded board on this page. Import its clues from a local pack.");
        foreach (var entry in entries)
            if (Matches(entry, game))
                await importer.ImportEntryAsync(source, entry, result, logger, token);
        return result;
    }

    private Task<PersonalCollectionResult> NonogramsAsync(PersonalSource source, bool force, CancellationToken token, RefreshActivity? activity) =>
        ScanAsync<Uri>(source, "nonogram", force, async (request, pageNumber) =>
        {
            var page = new Uri(pageNumber == 1 ? "https://www.nonograms.ru/nonograms" :
                FormattableString.Invariant($"https://www.nonograms.ru/nonograms/p/{pageNumber}"));
            return NonogramsRu.ReadIndex(await request.Text(page), page);
        }, async (request, page) => NonogramsRu.Decode(await request.Text(page), page), token, activity);

    private async Task<PersonalCollectionResult> GrayCellAsync(PersonalSource source, PuzzleGame? game, bool force,
        CancellationToken token, RefreshActivity? activity)
    {
        var result = new PersonalCollectionResult();
        foreach (var feed in GrayCellCollections.Feeds.Where(feed => game is null ||
            PuzzleFilter.TryParseGame(feed.Game, out var parsed) && parsed == game))
        {
            var batch = await ScanAsync<GrayCellItem>(source, feed.Game, force, async (request, pageNumber) =>
            {
                var page = new Uri(GrayCellCollections.Site, FormattableString.Invariant($"works/{feed.Catalog}/{pageNumber}.html"));
                return GrayCellCollections.ReadIndex(feed, await request.Text(page), page, pageNumber);
            }, async (request, item) => GrayCellCollections.Decode(feed, item, await request.Bytes(item.File)), token, activity);
            result.Added += batch.Added;
            result.Present += batch.Present;
            result.Skipped += batch.Skipped;
            result.Inconclusive += batch.Inconclusive;
            result.More |= batch.More;
        }
        return result;
    }

    private async Task<PersonalCollectionResult> IvanAsync(PersonalSource source, PuzzleGame? game, bool force,
        CancellationToken token, RefreshActivity? activity)
    {
        var result = new PersonalCollectionResult();
        foreach (var (kind, path) in new[] { (PuzzleGame.Nurikabe, "logic-n.html"), (PuzzleGame.Slitherlink, "logic-s.html") })
        {
            if (game is not null && game != kind)
                continue;
            var slug = kind.ToString().ToLowerInvariant();
            var batch = await ScanAsync<PersonalPuzzle>(source, slug, force, async (request, _) =>
            {
                var page = new Uri($"https://{source.Host}/{path}");
                var entries = PersonalCollectionPages.Ivan(await request.Text(page), page).Where(entry => Matches(entry, kind)).ToArray();
                if (entries.Length == 0)
                    throw new InvalidDataException("No supported puzzles in the author archive.");
                return (entries, false);
            }, (_, entry) => Task.FromResult(entry), token, activity);
            result.Added += batch.Added;
            result.Present += batch.Present;
            result.Skipped += batch.Skipped;
            result.Inconclusive += batch.Inconclusive;
            result.More |= batch.More;
        }
        return result;
    }

    private async Task<PersonalCollectionResult> PuzzleSquareExamplesAsync(PersonalSource source, PuzzleGame? game, bool force,
        CancellationToken token, RefreshActivity? activity)
    {
        var resource = Resource(source, game?.ToString().ToLowerInvariant() ?? "examples");
        using var gate = store.TryLockExtraCollection(resource);
        var result = new PersonalCollectionResult();
        if (gate is null || !force && !Due(store.ReadExtraCollectionRefresh(resource).CompletedAt))
            return result;
        var games = new[] { "nurikabe", "slitherlink", "battleships" };
        foreach (var kind in games)
            activity?.Begin(kind, source.Slug);
        try
        {
            await using var pack = typeof(PersonalCollections).Assembly.GetManifestResourceStream("puzzle-square-jp-examples.json") ??
                throw new InvalidDataException("The Puzzle Square JP example pack is missing.");
            var examples = await JsonSerializer.DeserializeAsync<PersonalPuzzle[]>(pack, JsonSerializerOptions.Web, token) ??
                throw new InvalidDataException("The Puzzle Square JP example pack is invalid.");
            foreach (var example in examples.Where(entry => Matches(entry, game)))
            {
                var before = (result.Added, result.Present, result.Skipped, result.Inconclusive);
                await importer.ImportEntryAsync(source, example, result, logger, token);
                activity?.Progress(example.Game, source.Slug, result.Added - before.Added, result.Present - before.Present,
                    result.Skipped - before.Skipped, result.Inconclusive - before.Inconclusive);
            }
            store.SaveExtraCollectionRefresh(resource, 0, Now());
            foreach (var kind in games)
                activity?.Finish(kind, source.Slug);
            return result;
        }
        catch (Exception exception) when (!token.IsCancellationRequested)
        {
            foreach (var kind in games)
                activity?.Fail(kind, source.Slug, exception, TimeSpan.FromHours(1));
            throw;
        }
    }

    private async Task<PersonalCollectionResult> ScanAsync<T>(PersonalSource source, string kind, bool force,
        Func<Reader, int, Task<(T[] Entries, bool More)>> readPage, Func<Reader, T, Task<PersonalPuzzle>> decode,
        CancellationToken token, RefreshActivity? activity)
    {
        var resource = Resource(source, kind);
        // Serialize requests from the CLI and background worker for the publisher.
        using var gate = store.TryLockExtraCollection(Resource(source, "network"));
        var result = new PersonalCollectionResult();
        if (gate is null)
        {
            result.More = true;
            return result;
        }
        var (cursor, completedAt) = store.ReadExtraCollectionRefresh(resource);
        if (!force && cursor == 0 && !Due(completedAt))
            return result;

        var edition = kind == "link-a-pix" && source.Slug == "graycell" ? "Vector catalog" : null;
        activity?.Begin(kind, source.Slug, edition);
        try
        {
            using var http = clients.CreateClient("personal-collections");
            var request = NewReader(http, source, token);
            var page = Math.Max(1, cursor / PageStride);
            var offset = cursor % PageStride;
            var (entries, more) = await readPage(request, page);
            if (entries.Length >= PageStride)
                throw new InvalidDataException("The catalog page exceeds the supported batch size.");
            foreach (var item in entries.Skip(offset).Take(BatchSize))
            {
                var before = (result.Added, result.Present, result.Skipped, result.Inconclusive);
                try
                {
                    var entry = await decode(request, item);
                    await importer.ImportEntryAsync(source, entry, result, logger, token);
                }
                catch (Exception exception) when (exception is InvalidDataException or JsonException or FormatException or
                    ArgumentException or OverflowException or EndOfStreamException ||
                    exception is HttpRequestException { StatusCode: HttpStatusCode.NotFound or HttpStatusCode.Gone })
                {
                    result.Skipped++;
                    logger.LogDebug("{Source} {Game} board skipped. {Reason}", source.Name, kind, exception.Message);
                }
                token.ThrowIfCancellationRequested();
                store.SaveExtraCollectionRefresh(resource, checked(page * PageStride + ++offset), completedAt);
                activity?.Progress(kind, source.Slug, result.Added - before.Added, result.Present - before.Present,
                    result.Skipped - before.Skipped, result.Inconclusive - before.Inconclusive,
                    $"Page {page}, item {offset}", edition);
            }
            result.More = offset < entries.Length || more;
            if (offset >= entries.Length)
                store.SaveExtraCollectionRefresh(resource, more ? checked((page + 1) * PageStride) : 0, more ? completedAt : Now());
            activity?.Finish(kind, source.Slug, edition, next: result.More ? TimeSpan.FromMinutes(5) : null);
            return result;
        }
        catch (Exception exception) when (!token.IsCancellationRequested)
        {
            activity?.Fail(kind, source.Slug, exception, TimeSpan.FromHours(1), edition);
            throw;
        }
    }

    private Reader NewReader(HttpClient http, PersonalSource source, CancellationToken token) => new(http, source, time, token);
    private bool Due(long checkedAt) => time.GetUtcNow() - DateTimeOffset.FromUnixTimeSeconds(checkedAt) >= RefreshInterval;
    private long Now() => time.GetUtcNow().ToUnixTimeSeconds();
    private static string Resource(PersonalSource source, string kind) => $"personal-{source.Slug}-{kind}";
    private static bool Matches(PersonalPuzzle entry, PuzzleGame? game) =>
        game is null || PuzzleFilter.TryParseGame(entry.Game, out var kind) && kind == game;

    private sealed class Reader(HttpClient http, PersonalSource source, TimeProvider time, CancellationToken token)
    {
        private DateTimeOffset nextRequest;
        private async Task Pace()
        {
            var delay = nextRequest - time.GetUtcNow();
            if (delay > TimeSpan.Zero)
                await Task.Delay(delay, time, token);
            nextRequest = time.GetUtcNow() + TimeSpan.FromSeconds(2);
        }

        private async Task<HttpResponseMessage> Get(Uri uri)
        {
            if (!source.Owns(uri.AbsoluteUri))
                throw new InvalidDataException("Unexpected catalog host.");
            await Pace();
            var response = await http.GetAsync(uri, token);
            try
            {
                response.EnsureSuccessStatusCode();
                return response;
            }
            catch
            {
                response.Dispose();
                throw;
            }
        }

        internal async Task<string> Text(Uri uri)
        {
            using var response = await Get(uri);
            return await response.Content.ReadAsStringAsync(token);
        }

        internal async Task<byte[]> Bytes(Uri uri)
        {
            using var response = await Get(uri);
            return await response.Content.ReadAsByteArrayAsync(token);
        }

        internal async Task<string?> ResolveEditorLink(Uri uri)
        {
            await Pace();
            using var response = await http.GetAsync(uri, HttpCompletionOption.ResponseHeadersRead, token);
            return response.StatusCode is HttpStatusCode.Moved or HttpStatusCode.Found or HttpStatusCode.RedirectMethod or
                HttpStatusCode.TemporaryRedirect or HttpStatusCode.PermanentRedirect ? response.Headers.Location?.OriginalString : null;
        }
    }
}

internal sealed class PersonalCollectionsWorker(PersonalCollections collections, IConfiguration config, TimeProvider time,
    ILogger<PersonalCollectionsWorker> logger, RefreshActivity? activity = null) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken token)
    {
        if (!config.GetValue($"{PersonalCollections.Section}:Enabled", false))
            return;

        var sources = PersonalSource.All.Where(source => (source.Slug is "puzzle-square-jp" or "nonograms-ru" or "graycell" or "ivan-koswara" or PersonalSource.KrazyDad) &&
            config.GetValue($"{PersonalCollections.Section}:Sources:{source.Slug}", true) && activity?.Allowed(source.Slug) != false).ToArray();
        while (!token.IsCancellationRequested)
        {
            var more = false;
            foreach (var source in sources)
            {
                var games = source.Slug switch
                {
                    "graycell" => GrayCellCollections.Feeds.Select(feed => feed.Game).ToArray(),
                    PersonalSource.KrazyDad => KrazyDadFormats.Feeds.Select(feed => feed.Game).ToArray(),
                    "ivan-koswara" => new[] { "nurikabe", "slitherlink" },
                    "puzzle-square-jp" => new[] { "nurikabe", "slitherlink", "battleships" },
                    _ => new[] { "nonogram" },
                };
                // Keep the embedded pack's existing shared checkpoint. Remote catalogs are independent per game.
                foreach (var kind in source.Slug == "puzzle-square-jp" ? new[] { "nurikabe" } : games)
                {
                    var edition = source.Slug switch
                    {
                        "graycell" when kind == "link-a-pix" => "Vector catalog",
                        PersonalSource.KrazyDad => KrazyDadFormats.Feeds.Single(feed => feed.Game == kind).Edition,
                        _ => null,
                    };
                    if (activity?.Eligible(kind, source.Slug, edition) == false)
                        continue;
                    if (!PuzzleFilter.TryParseGame(kind, out var game))
                        continue;
                    try
                    {
                        var result = await collections.RefreshAsync(source, source.Slug == "puzzle-square-jp" ? null : game, false, token, activity);
                        more |= result.More;
                        if (result.Added > 0)
                            logger.LogInformation("{Source} added {Count} personal puzzles.", source.Name, result.Added);
                    }
                    catch (Exception exception) when (!token.IsCancellationRequested)
                    {
                        logger.LogWarning(exception, "{Source} {Game} collection refresh will retry.", source.Name, kind);
                    }
                }
            }
            await Task.Delay(more ? TimeSpan.FromMinutes(5) : TimeSpan.FromHours(1), time, token);
        }
    }
}
