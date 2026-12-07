using System.Globalization;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal sealed record PersonalSource(string Slug, string Name, string Host, string Terms)
{
    internal const string PersonalUse = "Personal noncommercial offline use";
    internal const string KrazyDad = "krazydad";

    internal static readonly PersonalSource[] All =
    [
        new("puzzle-square-jp", "Puzzle Square JP", "puzsq.logicpuzzle.app", "https://puzsq.logicpuzzle.app/guideline"),
        new("ivan-koswara", "Ivan Koswara", "chaoticiak.github.io", "https://chaoticiak.github.io/logic#copyright"),
        new("nonograms-ru", "Nonograms.ru", "www.nonograms.ru", "https://www.nonograms.ru/questions"),
        new("graycell", "GrayCell", "www.graycell.ru", "https://www.graycell.ru/FAQ.html"),
        new(KrazyDad, "KrazyDad", "krazydad.com", "https://krazydad.com/about/"),
        new("logic-masters-de", "Logic Masters Deutschland", "logic-masters.de", "https://logic-masters.de/nutzungsbedingungen.php"),
        new("hanjie-star", "Hanjie Star", "www.hanjie-star.com", "https://www.hanjie-star.com/en-us/terms"),
        new(PzlArchive.Source, "PZL", "pzl.org.uk", PzlArchive.Downloads),
        new(MindgamesFillomino.Source, "Mindgames", "ulhaque.co.uk", MindgamesFillomino.Url),
    ];

    internal bool Owns(string? url) => Uri.TryCreate(url, UriKind.Absolute, out var uri) &&
        uri.Scheme == Uri.UriSchemeHttps && uri.IdnHost == Host && uri.IsDefaultPort && uri.UserInfo.Length == 0;
}

internal sealed record PersonalPuzzle(
    string Game, string SourceId, string SourceUrl, string Title, string Author, int Width = 0, int Height = 0,
    string? PuzzleUrl = null, string? Solution = null, string? Rating = null, string? License = null,
    int?[]? Clues = null, int[][]? Rows = null, int[][]? Columns = null, int[]? RowTotals = null,
    int[]? ColumnTotals = null, string? Givens = null, int[]? Fleet = null, GalaxyCenter[]? Centers = null,
    LinkClue[]? LinkClues = null, int[][]? Paths = null, HashiIsland[]? Islands = null);

internal sealed class PersonalCollectionImporter(PuzzleStore store, TimeProvider time, NurikabeImporter nurikabe,
    SlitherlinkImporter slitherlink, GalaxiesCollections galaxies, PlacementCollections placement, LinkAPixCollections link)
{
    private static readonly TimeSpan ProofBudget = TimeSpan.FromSeconds(10);

    internal async Task<bool> ImportAsync(PersonalSource source, PersonalPuzzle entry, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        if (!source.Owns(entry.SourceUrl) || string.IsNullOrWhiteSpace(entry.SourceId) || string.IsNullOrWhiteSpace(entry.Title) ||
            string.IsNullOrWhiteSpace(entry.Author) || !PuzzleFilter.TryParseGame(entry.Game, out var game))
            throw new InvalidDataException("An entry requires a supported game, source page, ID, title and author.");
        if ((source.Slug is "hanjie-star" or "nonograms-ru") && game != PuzzleGame.Nonogram)
            throw new InvalidDataException("This publisher source supplies monochrome Nonograms.");
        if (source.Slug == PzlArchive.Source && !PzlArchive.Games.Contains(game))
            throw new InvalidDataException("This PZL import supports Shikaku, Shakashaka, Akari, Masyu and Fillomino.");
        if (entry.PuzzleUrl is not null)
            entry = PuzzLinkCollection.Decode(entry, game);
        var (width, height) = (entry.Width, entry.Height);
        if (width is < 1 or > 250 || height is < 1 or > 250)
            throw new InvalidDataException("Invalid puzzle dimensions.");

        var license = entry.License ?? PersonalSource.PersonalUse;
        var attribution = new PublishedPuzzle(source.Slug, source.Name, entry.SourceId, entry.SourceUrl, license, entry.Title, entry.Author);
        switch (game)
        {
            case PuzzleGame.Masyu:
            case PuzzleGame.Tapa:
            case PuzzleGame.Yajilin:
            case PuzzleGame.Heyawake:
            case PuzzleGame.Fillomino:
                var logicClues = Grid(entry).Select(clue => clue ?? (game is PuzzleGame.Masyu or PuzzleGame.Fillomino ? 0 : -1)).ToArray();
                return ImportedGrid.Store(store, game, width, height, logicClues, entry.Title,
                    new(source.Slug, source.Name, entry.SourceId, entry.SourceUrl, entry.Author, "archive", license), token, entry.Solution);
            case PuzzleGame.Shikaku:
            case PuzzleGame.Shakashaka:
            case PuzzleGame.Akari:
                var clues = Grid(entry).Select(clue => clue ?? (game == PuzzleGame.Shikaku ? 0 : Shakashaka.Playable)).ToArray();
                return ImportedGrid.Store(store, game, width, height, clues, entry.Title,
                    new(source.Slug, source.Name, entry.SourceId, entry.SourceUrl, entry.Author, "archive", license), token, entry.Solution);
            case PuzzleGame.Nonogram:
                if ((entry.Rows is null) != (entry.Columns is null))
                    throw new InvalidDataException("Supply both row and column clues.");
                var definition = entry.Rows is { } rows && entry.Columns is { } columns
                    ? CollectionNonogram.Create(width, height, rows, columns, entry.Solution, attribution, token)
                    : CollectionNonogram.Create(width, height, Require(entry.Solution), attribution, token);
                return store.SaveCollectionNonogram(definition);
            case PuzzleGame.Hashi:
                var board = HashiPuzzle.Create(width, height, Require(entry.Islands));
                if (store.FindHashiPuzzle(board.ContentHash) is not null)
                    return false;
                var (validation, verified) = VerifiedHashiPuzzle.VerifyCollection(board, attribution, ProofBudget, time.GetUtcNow(), token);
                if (validation.Status == HashiValidationStatus.Timeout)
                    throw new TimeoutException("Hashi uniqueness proof timed out.");
                return store.SaveHashiPuzzle(verified ?? throw new InvalidDataException($"Hashi proof returned {validation.Status}."));
            case PuzzleGame.Slitherlink:
                return await slitherlink.StoreSquareAsync(Grid(entry).Chunk(width).ToArray(),
                    new("square", source.Slug, source.Name, 0, SourceUrl: entry.SourceUrl, License: license, SourceId: entry.SourceId),
                    entry.Title, entry.Author, token);
            case PuzzleGame.Nurikabe:
                return nurikabe.Store(new(source.Slug, source.Name, entry.SourceId, entry.SourceUrl, license, entry.Author, entry.Title,
                    width, height, Grid(entry).Select(value => value ?? 0).ToArray(), entry.Solution, OriginalRating: entry.Rating),
                    token, ProofBudget);
            case PuzzleGame.Galaxies:
                var galaxy = new GalaxiesBoard(width, height, Require(entry.Centers));
                var picture = galaxy.Centers.Any(center => center.Black) && galaxy.Centers.Any(center => !center.Black);
                return galaxies.VerifyAndStore(galaxy, new(source.Slug, source.Name, entry.Author, entry.SourceUrl, license, source.Terms, picture),
                    entry.SourceId, entry.Title, "personal-collections-v1", null, entry.Solution, token);
            case PuzzleGame.Tents:
            case PuzzleGame.Battleships:
                var placementBoard = new PlacementBoard(game, width, height, Require(entry.RowTotals), Require(entry.ColumnTotals),
                    Require(entry.Givens), entry.Fleet ?? []);
                return placement.VerifyAndStore(new(placementBoard, entry.Author, entry.Title, entry.SourceId, entry.SourceUrl, entry.Rating,
                    entry.Solution, source.Slug, source.Name, license, source.Terms), token);
            case PuzzleGame.LinkAPix:
                return link.Import(new(width, height, Require(entry.LinkClues),
                    new(source.Slug, entry.SourceId, entry.SourceUrl, entry.Author, entry.Title, license, source.Terms, entry.Rating),
                    entry.Paths, entry.Solution), token) switch
                {
                    LinkImportResult.Added => true,
                    LinkImportResult.Duplicate => false,
                    LinkImportResult.Inconclusive => throw new TimeoutException("Link-a-Pix uniqueness proof reached its limit."),
                    _ => throw new InvalidDataException("Link-a-Pix verification rejected the entry."),
                };
            case PuzzleGame.FillAPix when source.Slug == "graycell":
                if (!int.TryParse(entry.SourceId, NumberStyles.None, CultureInfo.InvariantCulture, out var number) || number <= 0)
                    throw new InvalidDataException("Expected a numbered GrayCell mosaic.");
                var id = PuzzleId.FromFillAPix(FillAPixSource.GrayCell, number);
                return store.SaveCollectionFillAPix(new FillAPixCatalogEntry(id, width, height, entry.Title, entry.Author,
                    new(source.Slug, entry.SourceUrl, license)).Define(Grid(entry), Require(entry.Solution)));
            default:
                throw new InvalidDataException("This source does not publish a supported Fill-a-Pix format.");
        }
    }

    internal async Task<PersonalCollectionResult> ImportFileAsync(PersonalSource source, string path, PuzzleGame? game,
        ILogger logger, CancellationToken token)
    {
        await using var stream = File.OpenRead(path);
        if (stream.Length > 16 * 1024 * 1024)
            throw new InvalidDataException("A personal puzzle pack must be at most 16 MiB.");
        if (source.Slug == PzlArchive.Source)
            return await ImportPzlArchiveAsync(source, stream, game, logger, token);
        if (source.Slug == MindgamesFillomino.Source && Path.GetExtension(path).Equals(".zip", StringComparison.OrdinalIgnoreCase))
        {
            if (game is not (null or PuzzleGame.Fillomino))
                throw new InvalidDataException("This archive contains Fillomino puzzles.");
            using var archive = new ZipArchive(stream, ZipArchiveMode.Read, leaveOpen: true);
            var outcome = new PersonalCollectionResult();
            foreach (var board in MindgamesFillomino.Read(archive))
                await ImportEntryAsync(source, board, outcome, logger, token);
            return outcome;
        }
        var result = new PersonalCollectionResult();
        await foreach (var entry in JsonSerializer.DeserializeAsyncEnumerable<PersonalPuzzle>(stream, JsonSerializerOptions.Web, token))
        {
            if (entry is null)
                throw new InvalidDataException("Missing puzzle pack entry.");
            if (game is null || PuzzleFilter.TryParseGame(entry.Game, out var parsed) && parsed == game)
                await ImportEntryAsync(source, entry, result, logger, token);
        }
        return result;
    }

    private async Task<PersonalCollectionResult> ImportPzlArchiveAsync(PersonalSource source, Stream stream,
        PuzzleGame? game, ILogger logger, CancellationToken token)
    {
        if (game is { } kind && !PzlArchive.Games.Contains(kind))
            throw new InvalidDataException("Choose Shikaku, Shakashaka, Akari, Masyu or Fillomino for the PZL archive.");
        var archiveId = Convert.ToHexStringLower(await SHA256.HashDataAsync(stream, token))[..12];
        stream.Position = 0;
        using var archive = new ZipArchive(stream, ZipArchiveMode.Read, leaveOpen: true);
        var result = new PersonalCollectionResult();
        foreach (var board in PzlArchive.Read(archive, game, archiveId))
            await ImportEntryAsync(source, board, result, logger, token);
        return result;
    }

    internal async Task ImportEntryAsync(PersonalSource source, PersonalPuzzle entry, PersonalCollectionResult result,
        ILogger logger, CancellationToken token)
    {
        try
        {
            if (await ImportAsync(source, entry, token))
                result.Added++;
            else
                result.Present++;
        }
        catch (TimeoutException exception)
        {
            result.Inconclusive++;
            logger.LogDebug("{Source} {Id} reached a proof limit. {Reason}", source.Name, entry.SourceId, exception.Message);
        }
        catch (Exception exception) when (exception is InvalidDataException or ArgumentException or FormatException or OverflowException)
        {
            result.Skipped++;
            logger.LogDebug("{Source} {Id} skipped. {Reason}", source.Name, entry.SourceId, exception.Message);
        }
    }

    private static T Require<T>(T? value) where T : class =>
        value ?? throw new InvalidDataException("Required puzzle data is missing.");

    private static int?[] Grid(PersonalPuzzle entry) => entry.Clues is { } clues && clues.Length == entry.Width * entry.Height
        ? clues : throw new InvalidDataException("The clue grid does not match the board dimensions.");
}

internal sealed class PersonalCollectionResult
{
    public int Added { get; set; }
    public int Present { get; set; }
    public int Skipped { get; set; }
    public int Inconclusive { get; set; }
    public bool More { get; set; }
}
