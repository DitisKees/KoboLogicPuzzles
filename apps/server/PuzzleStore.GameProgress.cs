using System.Text.Json;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    public IReadOnlyList<GameSavedBoard> RestoreGameProgress(PuzzleGame? game, bool includeCollections = true)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction(deferred: true);
        var boards = new List<GameSavedBoard>();
        if (game is null or PuzzleGame.Nonogram)
        {
            foreach (var (puzzle, progress) in ReadNonogramProgress(connection, transaction))
            {
                var definition = WebPbnPuzzleProvider.ToDefinition(puzzle, includeSolution: true);
                boards.Add(ToSavedBoard(definition, progress.Marks, progress.Completed, progress.BackedUpAt));
            }
            if (includeCollections)
                RestoreCollectionNonograms(connection, transaction, boards);
        }
        if (game is null or PuzzleGame.Hashi)
        {
            foreach (var (puzzle, progress) in ReadHashiProgress(connection, transaction))
            {
                if (!includeCollections && puzzle.Metadata.Attribution is not null)
                    continue;
                var definition = LocalHashiPuzzleProvider.ToDefinition(puzzle, includeSolution: true);
                boards.Add(ToSavedBoard(definition, progress.Marks, progress.Completed, progress.BackedUpAt));
            }
        }
        if (game is null or PuzzleGame.FillAPix)
            RestoreFillAPixProgress(connection, transaction, boards);
        if (game is null or PuzzleGame.Slitherlink)
            RestoreSlitherlinkProgress(connection, transaction, boards);
        if (game is null or PuzzleGame.Nurikabe)
            RestoreNurikabeProgress(connection, transaction, boards);
        if (game is null or PuzzleGame.Galaxies)
            RestoreGalaxiesProgress(connection, transaction, boards);
        if (game is null or PuzzleGame.Tents or PuzzleGame.Battleships)
            RestorePlacementProgress(connection, transaction, game, boards);
        if (game is null or PuzzleGame.LinkAPix)
            RestoreLinkAPixProgress(connection, transaction, boards);
        if (game is null or PuzzleGame.Shikaku or PuzzleGame.Shakashaka or PuzzleGame.Akari or PuzzleGame.Masyu or PuzzleGame.Tapa or PuzzleGame.Yajilin or PuzzleGame.Heyawake or PuzzleGame.Fillomino or PuzzleGame.Logicgrid)
            RestoreImportedGridProgress(connection, transaction, game, boards);
        transaction.Commit();
        var translations = ReadTitleTranslations(boards.Select(board => board.Puzzle.Id));
        return boards.Select(board => board with
        { Puzzle = board.Puzzle with { TitleTranslations = translations.GetValueOrDefault(board.Puzzle.Id) } }).ToArray();
    }

    private static GameSavedBoard ToSavedBoard<T>(GamePuzzleDefinition definition, T marks, bool completed, DateTimeOffset backedUpAt) =>
        new(definition, new GameSavedProgress(definition.Id, definition.SchemaVersion,
            JsonSerializer.SerializeToElement(marks, Json), completed, backedUpAt));
}
