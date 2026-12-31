using System.Text.Json;
using System.Text.Json.Serialization;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

public sealed record GameProgressUpload([property: JsonRequired] int SchemaVersion, GameProgressUpdate[]? Boards);

public sealed record GameProgressUpdate([property: JsonRequired] string PuzzleId, [property: JsonRequired] JsonElement Marks,
    [property: JsonRequired] bool Completed, string? BaseRevision = null);

public sealed record GameSavedProgress(string PuzzleId, int SchemaVersion, JsonElement Marks, bool Completed,
    DateTimeOffset BackedUpAt,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Revision = null);

public sealed record GameSavedBoard(GamePuzzleDefinition Puzzle, GameSavedProgress Progress);

public sealed record ProgressWriteResult(string PuzzleId, string ProgressKey, string? Revision, string Status);
public sealed record ProgressIndexEntry(string PuzzleId, string ProgressKey, string Revision);
public sealed record ProgressSyncRead(ProgressReadRequest[]? Boards);
public sealed record ProgressReadRequest(string PuzzleId, bool IncludePuzzle = false);
public sealed record ProgressSyncEntry(string PuzzleId, string ProgressKey,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] GameSavedProgress? Progress,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] GamePuzzleDefinition? Puzzle = null);
internal sealed record ValidatedProgress(PuzzleId Id, string Marks, bool Completed, string? BaseRevision);

public sealed class GameProgressBackup(PuzzleStore store, PuzzleLibrary library, PuzzleProviders providers, TimeProvider time)
{
    public async Task<ProgressReceipt> SaveAsync(GameProgressUpload upload, CancellationToken cancellationToken)
    {
        if (upload.SchemaVersion != 1 || upload.Boards is not { Length: <= 100 } boards)
            throw new ArgumentException("Use schemaVersion 1 and supply a boards array with at most 100 changed boards.");
        if (boards.Length == 0)
            return new ProgressReceipt(0, null);

        var webPbn = new List<ProgressUpdate>();
        var validated = new List<ValidatedProgress>(boards.Length);
        var seen = new HashSet<PuzzleId>();
        foreach (var board in boards)
        {
            if (board is null || !PuzzleId.TryParse(board.PuzzleId, out var id) || !seen.Add(id))
                throw new ArgumentException("Each board must have a valid, unique namespaced puzzle ID.");
            if (board.BaseRevision is { } revision && !Guid.TryParseExact(revision, "N", out _))
                throw new ArgumentException("Each base revision must be a server revision or null.");

            string marks;
            if (id.Game == PuzzleGame.Hashi)
            {
                marks = ValidateHashi(id, board);
            }
            else
            {
                if (board.Marks.ValueKind != JsonValueKind.String)
                    throw new ArgumentException($"Puzzle {id} requires a marks string.");
                marks = board.Marks.GetString()!;
                if (id.WebPbnId is int number)
                    webPbn.Add(new(number, marks, board.Completed));
                else
                    await ValidateMarks(id, marks, board.Completed, cancellationToken);
            }
            validated.Add(new(id, marks, board.Completed, board.BaseRevision));
        }

        await NonogramProgressValidator.ValidateAsync(library, webPbn, cancellationToken);
        return store.CommitProgressSync(validated, time.GetUtcNow(), cancellationToken);
    }

    public async Task<ProgressSyncEntry[]> ReadAsync(ProgressSyncRead request, CancellationToken cancellationToken)
    {
        if (request.Boards is not { Length: <= 100 } boards)
            throw new ArgumentException("Supply at most 100 puzzle IDs to read progress.");
        var ids = new List<PuzzleId>(boards.Length);
        var seen = new HashSet<PuzzleId>();
        foreach (var board in boards)
        {
            if (board is null || !PuzzleId.TryParse(board.PuzzleId, out var id) || !seen.Add(id))
                throw new ArgumentException("Each board must have a valid, unique namespaced puzzle ID.");
            ids.Add(id);
        }

        // Resolve newly opened publisher IDs before looking up shared progress.
        var definitions = new GamePuzzleDefinition?[ids.Count];
        for (var index = 0; index < ids.Count; index++)
            if (boards[index].IncludePuzzle)
                definitions[index] = await providers.For(ids[index].Game).GetOfflineDefinitionAsync(ids[index], cancellationToken);

        var translations = store.ReadTitleTranslations(definitions.OfType<GamePuzzleDefinition>().Select(puzzle => puzzle.Id));
        var entries = store.ReadSyncProgress(ids);
        for (var index = 0; index < entries.Length; index++)
            if (definitions[index] is { } definition)
                entries[index] = entries[index] with { Puzzle = definition with { TitleTranslations = translations.GetValueOrDefault(definition.Id) } };
        return entries;
    }

    private string ValidateHashi(PuzzleId id, GameProgressUpdate board)
    {
        if (board.Marks.ValueKind != JsonValueKind.Array || board.Marks.GetArrayLength() > 5000)
            throw new ArgumentException("Hashi marks must be an array of at most 5000 edge marks.");
        try
        {
            var marks = board.Marks.Deserialize<HashiEdgeMark[]>(JsonSerializerOptions.Web)!;
            var puzzle = store.FindHashiPuzzle(id.ContentHash!)?.Puzzle
                ?? throw new ArgumentException($"Hashi puzzle {id} is unavailable.");
            return JsonSerializer.Serialize(PuzzleStore.ValidateHashiProgress(puzzle, new(id.ContentHash!, marks, board.Completed)),
                JsonSerializerOptions.Web);
        }
        catch (JsonException exception)
        {
            throw new ArgumentException("Each Hashi mark needs an edge index, count, and noBridge flag.", exception);
        }
    }

    private async Task ValidateMarks(PuzzleId id, string marks, bool completed, CancellationToken cancellationToken)
    {
        var definition = await providers.GetDefinitionAsync(id, id.Game == PuzzleGame.Logicgrid, cancellationToken)
            ?? throw new ArgumentException($"Puzzle {id} is unavailable and its progress could not be backed up.");
        var valid = definition switch
        {
            NonogramPuzzleDefinition puzzle => marks.Length == puzzle.Width * puzzle.Height &&
                marks.All(mark => mark is '.' or '#' or 'x') && (!completed ||
                    new PuzzleDefinition(0, puzzle.Title, puzzle.Author, puzzle.Width, puzzle.Height,
                        puzzle.RowClues, puzzle.ColumnClues).MatchesClues(marks)),
            FillAPixPuzzleDefinition puzzle => marks.Length == puzzle.Clues.Length &&
                marks.All(mark => mark is '.' or '#' or 'x') && (!completed || puzzle.MatchesClues(marks)),
            SlitherlinkDefinition puzzle => puzzle.ValidMarks(marks) && (!completed || puzzle.IsComplete(marks)),
            GalaxiesDefinition puzzle => ValidateGalaxies(new(puzzle.Width, puzzle.Height, puzzle.Centers), marks, completed),
            LinkAPixDefinition puzzle => new LinkAPixBoard(puzzle.Width, puzzle.Height, puzzle.Clues).TryReadMarks(marks, completed, out _),
            ImportedGridDefinition puzzle => puzzle.ValidMarks(marks, completed),
            PlacementDefinition puzzle => ValidatePlacement(puzzle.ToBoard(), marks, completed),
            NurikabeDefinition puzzle => ValidateNurikabe(new(puzzle.Width, puzzle.Height, puzzle.Clues), marks, completed),
            _ => false,
        };
        if (!valid)
            throw new ArgumentException($"Puzzle {id} has invalid marks or does not satisfy its clues.");
    }

    private static bool ValidateGalaxies(GalaxiesBoard board, string marks, bool complete) =>
        board.ValidMarks(marks) && (!complete || board.IsSolved(marks));

    private static bool ValidatePlacement(PlacementBoard board, string marks, bool complete) =>
        board.ValidMarks(marks) && (!complete || board.IsSolved(marks));

    private static bool ValidateNurikabe(NurikabeBoard board, string marks, bool complete) =>
        board.ValidMarks(marks) && (!complete || board.IsSolved(marks));
}
