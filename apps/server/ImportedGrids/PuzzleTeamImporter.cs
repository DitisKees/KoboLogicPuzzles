using System.Globalization;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed class PuzzleTeamImporter(PuzzleStore store, TimeProvider time, SlitherlinkImporter slitherlink,
    NurikabeImporter nurikabe, GalaxiesCollections galaxies, PlacementCollections placement)
{
    private const string Permission = "Personal offline play";
    private static readonly TimeSpan Budget = TimeSpan.FromSeconds(15);
    private static readonly TimeSpan BattleshipsBudget = TimeSpan.FromMinutes(1);

    internal async Task<bool> StoreAsync(PuzzleGame game, PuzzleTeamPage page, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var (width, height, _, title, source, _, _) = page;
        switch (game)
        {
            case PuzzleGame.Shikaku:
            case PuzzleGame.Shakashaka:
                var clues = PuzzleTeamFormats.Clues(game, page);
                var id = ImportedGrid.Id(game, width, height, clues);
                var existing = store.FindImportedGrid(id.Value);
                var puzzle = existing is null
                    ? ImportedGrid.Verify(game, width, height, clues, title, source, new(Budget, token))
                    : existing with { Metadata = existing.Metadata with { Attributions = [source] } };
                store.SaveImportedGrid(puzzle);
                return existing is null;
            case PuzzleGame.Nonogram:
                var (rows, columns) = PuzzleTeamFormats.Nonogram(page);
                return store.SaveCollectionNonogram(CollectionNonogram.Create(width, height, rows, columns, null, Attribution(), token));
            case PuzzleGame.Hashi:
                if (width > 50 || height > 50)
                    throw new InvalidDataException("Unsupported Hashi dimensions.");
                var islands = PuzzleTeamFormats.Clues(game, page).Select((clue, cell) => new HashiIsland(cell % width, cell / width, clue))
                    .Where(island => island.Clue > 0).ToArray();
                if (islands.Length < 2)
                    throw new InvalidDataException("A Hashi board requires at least two islands.");
                var hashi = HashiPuzzle.Create(width, height, islands);
                if (store.FindHashiPuzzle(hashi.ContentHash) is not null)
                    return false;
                var (validation, verified) = VerifiedHashiPuzzle.VerifyCollection(hashi, Attribution(), Budget, time.GetUtcNow(), token);
                if (validation.Status == HashiValidationStatus.Timeout)
                    throw new TimeoutException("Hashi uniqueness proof timed out.");
                if (verified is null)
                    throw new InvalidDataException($"Hashi verification returned {validation.Status}.");
                return store.SaveHashiPuzzle(verified);
            case PuzzleGame.FillAPix:
                return StoreMosaic(page, token);
            case PuzzleGame.Slitherlink:
                var faces = PuzzleTeamFormats.Clues(game, page).Select(clue => clue < 0 ? (int?)null : clue)
                    .Chunk(width).ToArray();
                var metadata = new SlitherlinkMetadata("square", source.Source, source.SourceName, width * height,
                    SourceUrl: source.SourceUrl, License: Permission, SourceId: source.SourceId);
                return await slitherlink.StoreSquareAsync(faces, metadata, title, source.Author, token);
            case PuzzleGame.Nurikabe:
                return nurikabe.Store(new(source.Source, source.SourceName, source.SourceId, source.SourceUrl,
                    Permission, source.Author, title, width, height, PuzzleTeamFormats.Clues(game, page)), token);
            case PuzzleGame.Galaxies:
                return galaxies.VerifyAndStore(PuzzleTeamFormats.Galaxies(page), new(source.Source, source.SourceName, source.Author,
                    source.SourceUrl, Permission, null, Picture: false), source.SourceId, title, "puzzle-team-v1", null, null, token);
            case PuzzleGame.Tents:
            case PuzzleGame.Battleships:
                return placement.VerifyAndStore(new(PuzzleTeamFormats.Placement(game, page), source.Author, title, source.SourceId,
                    source.SourceUrl, null, null, source.Source, source.SourceName, Permission), token,
                    game == PuzzleGame.Battleships ? BattleshipsBudget : null);
            default:
                throw new ArgumentOutOfRangeException(nameof(game));
        }

        PublishedPuzzle Attribution() => new(source.Source, source.SourceName, source.SourceId, source.SourceUrl,
            Permission, title, source.Author);
    }

    private bool StoreMosaic(PuzzleTeamPage page, CancellationToken token)
    {
        // Reserve disjoint numeric ranges for publisher puzzle IDs and the three edition calendars.
        const int stride = 100_000_000;
        int number;
        if (page.EditionDate is { } date)
        {
            var edition = page.Attribution.Cadence switch { "daily" => 1, "weekly" => 2, "monthly" => 3,
                _ => throw new InvalidDataException("Unknown Mosaic edition.") };
            number = edition * stride + date.DayNumber;
        }
        else if (!int.TryParse(page.Reference, NumberStyles.None, CultureInfo.InvariantCulture, out number) || number is <= 0 or >= stride)
            throw new InvalidDataException("Unsupported Mosaic puzzle number.");

        var id = PuzzleId.FromFillAPix(FillAPixSource.PuzzleTeam, number);
        var source = page.Attribution;
        var entry = new FillAPixCatalogEntry(id, page.Width, page.Height, page.Title, source.Author,
            new(source.Source, source.SourceUrl, Permission, SourceId: source.SourceId));
        var clues = PuzzleTeamFormats.Clues(PuzzleGame.FillAPix, page).Select(clue => clue < 0 ? (int?)null : clue).ToArray();
        var puzzle = entry.Define(clues, null);
        if (store.FindFillAPix(id) is { } stored)
        {
            if (stored.Entry.Definition is not { } definition || definition.ContentKey() != puzzle.ContentKey())
                throw new InvalidDataException("Mosaic reused a published puzzle ID with different clues.");
            return false;
        }
        var solution = MosaicProof.UniqueSolution(page.Width, page.Height, clues, new(Budget, token));
        token.ThrowIfCancellationRequested();
        return store.SaveCollectionFillAPix(entry.Define(clues, solution));
    }
}
