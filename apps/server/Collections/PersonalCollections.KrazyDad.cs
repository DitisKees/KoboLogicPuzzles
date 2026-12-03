using System.Text.Json;
using AngleSharp.Dom;
using AngleSharp.Html.Parser;

namespace KoboLogicPuzzles.Server;

internal sealed partial class PersonalCollections
{
    private async Task<PersonalCollectionResult> KrazyDadAsync(PersonalSource source, PuzzleGame? game, bool force,
        CancellationToken token, RefreshActivity? activity)
    {
        var result = new PersonalCollectionResult();
        foreach (var feed in KrazyDadFormats.Feeds.Where(feed => game is null || feed.Game == RefreshActivity.Game(game.Value)))
            await ScanKrazyDadAsync(source, feed, force, result, token, activity);
        return result;
    }

    private async Task ScanKrazyDadAsync(PersonalSource source, KrazyDadFeed feed, bool force, PersonalCollectionResult result,
        CancellationToken token, RefreshActivity? activity)
    {
        using var gate = store.TryLockExtraCollection(Resource(source, "network"));
        if (gate is null)
        {
            result.More = true;
            return;
        }
        var resource = Resource(source, feed.Game);
        var (editionIndex, completedAt) = store.ReadExtraCollectionRefresh(resource);
        if (!force && editionIndex == 0 && !Due(completedAt))
            return;

        activity?.Begin(feed.Game, source.Slug, feed.Edition);
        try
        {
            var player = feed.Player;
            var catalog = await ReadPage(player);
            var kinds = KrazyDadPages.ReadKinds(catalog).Where(kind => KrazyDadFormats.Supports(feed, kind.Kind, kind.Name)).ToArray();
            if (kinds.Length == 0)
                throw new InvalidDataException($"No supported KrazyDad editions at {player}.");

            var start = Math.Max(0, editionIndex - 1) % kinds.Length;
            var nextEdition = start;
            var remaining = BatchSize;
            for (var i = 0; i < kinds.Length && remaining > 0; i++)
            {
                var index = (start + i) % kinds.Length;
                nextEdition = (index + 1) % kinds.Length;
                var (kind, name) = kinds[index];
                var checkpoint = EditionResource(kind);
                var (cursor, checkedAt) = store.ReadCollectionPosition(checkpoint);
                if (checkedAt > completedAt)
                    continue;

                var current = cursor == 0 ? KrazyDadPosition.First : KrazyDadPosition.FromCursor(cursor);
                if (checkedAt > 0)
                {
                    // A completed edition keeps its last puzzle. Check that page for newly published puzzles.
                    var previousUrl = new Uri(player, current.Query(kind));
                    var previous = await ReadPage(previousUrl);
                    using var previousRecord = KrazyDadPages.ReadRecord(previous, previousUrl);
                    KrazyDadPages.ReadPuzzleData(previousRecord.RootElement, current.PuzzleId(feed.RecordType, kind), previousUrl);
                    if (NextKrazyDadPosition(previous, kind, current, previousUrl) is not { } appended)
                    {
                        Save(current, complete: true);
                        continue;
                    }
                    current = appended;
                }

                while (remaining > 0)
                {
                    var url = new Uri(player, current.Query(kind));
                    var document = await ReadPage(url);
                    var next = NextKrazyDadPosition(document, kind, current, url);
                    using var record = KrazyDadPages.ReadRecord(document, url);
                    var data = KrazyDadPages.ReadPuzzleData(record.RootElement, current.PuzzleId(feed.RecordType, kind), url);
                    var before = (result.Added, result.Present, result.Skipped, result.Inconclusive);
                    try
                    {
                        var entry = KrazyDadFormats.Decode(feed, kind, name, current, url, data);
                        await importer.ImportEntryAsync(source, entry, result, logger, token);
                    }
                    catch (Exception exception) when (exception is InvalidDataException or FormatException or OverflowException)
                    {
                        result.Skipped++;
                        logger.LogDebug("KrazyDad puzzle {Url} skipped. {Reason}", url, exception.Message);
                    }

                    token.ThrowIfCancellationRequested();
                    Save(next ?? current, complete: next is null);
                    remaining--;
                    activity?.Progress(feed.Game, source.Slug, result.Added - before.Added, result.Present - before.Present,
                        result.Skipped - before.Skipped, result.Inconclusive - before.Inconclusive, $"{name} {current}", feed.Edition);
                    if (next is not { } position)
                        break;
                    current = position;
                }

                void Save(KrazyDadPosition position, bool complete) => store.SaveExtraCollectionRefresh(checkpoint, position.Cursor,
                    complete ? Math.Max(Now(), completedAt + 1) : 0);
            }
            var more = kinds.Any(kind => store.ReadCollectionPosition(EditionResource(kind.Kind)).CompletedAt <= completedAt);
            store.SaveExtraCollectionRefresh(resource, more ? nextEdition + 1 : 0, more ? completedAt : Math.Max(Now(), completedAt + 1));
            activity?.Finish(feed.Game, source.Slug, feed.Edition, next: more ? TimeSpan.FromMinutes(5) : null);
            result.More |= more;

            async Task<IDocument> ReadPage(Uri url) => new HtmlParser().ParseDocument(await krazyDadRequests.GetTextAsync(url, token));
            string EditionResource(string kind) => $"{resource}-{kind}";
        }
        catch (KrazyDadPaused exception) when (!token.IsCancellationRequested)
        {
            activity?.Fail(feed.Game, source.Slug, exception, exception.CheckAgainIn, feed.Edition, rateLimited: true);
            throw;
        }
        catch (Exception exception) when (!token.IsCancellationRequested)
        {
            activity?.Fail(feed.Game, source.Slug, exception, TimeSpan.FromHours(1), feed.Edition);
            throw;
        }
    }

    private static KrazyDadPosition? NextKrazyDadPosition(IDocument document, string kind, KrazyDadPosition current, Uri url)
    {
        var next = KrazyDadPages.ReadNavigation(document, "nextPuz", kind);
        var maxVolume = KrazyDadPages.ReadMaxVolume(document);
        if (current.Volume <= maxVolume && next.Volume <= maxVolume)
        {
            var nextVolume = new KrazyDadPosition(current.Volume + 1, 1, 1);
            if (next.Volume == current.Volume && next.Cursor > current.Cursor || next == nextVolume)
                return next;
            // Some players wrap navigation to the first puzzle instead of opening the next volume.
            if (next.Book == 1 && next.Puzzle == 1 && (next.Volume == current.Volume || next.Volume == 1))
                return current.Volume < maxVolume ? nextVolume : null;
        }
        throw new InvalidDataException($"Unexpected KrazyDad next puzzle at {url}.");
    }
}
