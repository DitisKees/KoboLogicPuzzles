using System.Globalization;
using System.Text.Json;
using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    internal AkariStock[] CountAkariStock()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT p.width, json_extract(p.definition, '$.metadata.difficulty'), count(*)
              FROM imported_grid_puzzles p
             WHERE p.game = 'akari' AND p.width = p.height
               AND NOT EXISTS (SELECT 1 FROM imported_grid_progress s WHERE s.puzzle_id = p.id)
               AND EXISTS (SELECT 1 FROM json_each(p.definition, '$.metadata.attributions') a
                            WHERE json_extract(a.value, '$.source') = 'tatham'
                              AND json_extract(a.value, '$.cadence') = 'generated')
             GROUP BY p.width, json_extract(p.definition, '$.metadata.difficulty')
            """;
        using var reader = command.ExecuteReader();
        var stock = new List<AkariStock>();
        while (reader.Read()) stock.Add(new(reader.GetInt32(0), reader.GetString(1), reader.GetInt32(2)));
        return stock.ToArray();
    }

    private static ImportedGridDefinition ReadImportedGrid(string value) => (ImportedGridDefinition)
        JsonSerializer.Deserialize<GamePuzzleDefinition>(value, Json)!;

    internal ImportedGridDefinition? FindImportedGrid(string id, bool unstartedOnly = false)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT definition FROM imported_grid_puzzles WHERE id = $id AND
                ($unstarted = 0 OR NOT EXISTS (SELECT 1 FROM imported_grid_progress WHERE puzzle_id = $id))
            """;
        command.Parameters.AddWithValue("$id", id);
        command.Parameters.AddWithValue("$unstarted", unstartedOnly);
        return command.ExecuteScalar() is string value ? ReadImportedGrid(value) : null;
    }

    internal IReadOnlyDictionary<string, object> ListImportedGridMetadata(IReadOnlyList<PuzzleId> ids)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT p.id, json_extract(p.definition, '$.metadata')
            FROM json_each($ids) AS requested JOIN imported_grid_puzzles p ON p.id = requested.value
            """;
        command.Parameters.AddWithValue("$ids", JsonSerializer.Serialize(ids.Select(id => id.Value), Json));
        using var reader = command.ExecuteReader();
        var result = new Dictionary<string, object>(StringComparer.Ordinal);
        while (reader.Read())
            result.Add(reader.GetString(0), JsonSerializer.Deserialize<GridMetadata>(reader.GetString(1), Json)!);
        return result;
    }

    internal bool SaveImportedGrid(ImportedGridDefinition puzzle)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction(deferred: false);
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = "SELECT definition FROM imported_grid_puzzles WHERE id = $id";
        command.Parameters.AddWithValue("$id", puzzle.Id);
        var existingJson = command.ExecuteScalar() as string;
        if (existingJson is not null)
        {
            var existing = ReadImportedGrid(existingJson);
            puzzle = existing with { Metadata = existing.Metadata with
            {
                Attributions = existing.Metadata.Attributions.Concat(puzzle.Metadata.Attributions)
                    .DistinctBy(source => (source.Source, source.SourceId)).ToArray(),
            } };
        }
        command.CommandText = """
            INSERT INTO imported_grid_puzzles (id, game, width, height, definition) VALUES ($id, $game, $width, $height, $definition)
            ON CONFLICT(id) DO UPDATE SET definition = excluded.definition
            """;
        command.Parameters.AddWithValue("$game", ImportedGrid.Slug(puzzle.Kind));
        command.Parameters.AddWithValue("$width", puzzle.Width);
        command.Parameters.AddWithValue("$height", puzzle.Height);
        command.Parameters.AddWithValue("$definition", JsonSerializer.Serialize<GamePuzzleDefinition>(puzzle, Json));
        command.ExecuteNonQuery();
        transaction.Commit();
        return existingJson is null;
    }

    internal IReadOnlyList<GamePuzzleSummary> ListImportedGrids(PuzzleFilter filter, PuzzleId? before, int limit, bool unstartedOnly)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT p.id, p.width, p.height, json_extract(p.definition, '$.title'), json_extract(p.definition, '$.metadata'), s.completed,
                p.id AS sort_id, coalesce((SELECT json_extract(a.value, '$.source') FROM json_each(p.definition, '$.metadata.attributions') a WHERE $source IS NULL OR json_extract(a.value, '$.source') IN (SELECT value FROM json_each($source)) LIMIT 1), 'unknown') AS sort_source
            FROM imported_grid_puzzles p LEFT JOIN imported_grid_progress s ON s.puzzle_id = p.id
            WHERE p.game = $game AND ($before IS NULL OR (p.catalog_rank, p.id) < (coalesce(
                (SELECT catalog_rank FROM imported_grid_puzzles WHERE id = $before), 51), $before))
                AND ($unstarted = 0 OR s.puzzle_id IS NULL)
                AND ($completed IS NULL OR coalesce(s.completed, 0) = $completed)
                AND ($square = 0 OR p.width = p.height)
                AND ($width IS NULL OR p.width IN (SELECT value FROM json_each($width)))
                AND ($height IS NULL OR p.height IN (SELECT value FROM json_each($height)))
                AND ($difficulty IS NULL OR json_extract(p.definition, '$.metadata.difficulty') IN (SELECT value FROM json_each($difficulty)))
                AND ($logic IS NULL OR json_extract(p.definition, '$.metadata.solvability') IN (SELECT value FROM json_each($logic)))
                AND ($language IS NULL OR json_extract(p.definition, '$.metadata.language') IN (SELECT value FROM json_each($language)))
                AND ($source IS NULL OR EXISTS (SELECT 1 FROM json_each(p.definition, '$.metadata.attributions') a
                    WHERE json_extract(a.value, '$.source') IN (SELECT value FROM json_each($source))))
            """;
        var game = ImportedGrid.Slug(filter.Game);
        command.Parameters.AddWithValue("$game", game);
        command.Parameters.AddWithValue("$before", (object?)before?.Value ?? DBNull.Value);
        command.Parameters.AddWithValue("$unstarted", unstartedOnly);
        command.Parameters.AddWithValue("$completed", (object?)filter.CatalogCompleted ?? DBNull.Value);
        command.Parameters.AddWithValue("$square", filter.SquareOnly);
        command.Parameters.AddWithValue("$width", FilterValues(filter.Widths));
        command.Parameters.AddWithValue("$height", FilterValues(filter.Heights));
        command.Parameters.AddWithValue("$difficulty", FilterValues(filter.ImportedGridDifficulties));
        command.Parameters.AddWithValue("$logic", FilterValues(filter.ImportedGridSolvabilities));
        command.Parameters.AddWithValue("$language", FilterValues(filter.LogigramLanguages));
        command.Parameters.AddWithValue("$source", FilterValues(filter.Sources));
        command.Parameters.AddWithValue("$limit", limit);
        ApplyCatalogOrdering(command, filter, "p.catalog_rank DESC, p.id DESC");
        using var reader = command.ExecuteReader();
        var result = new List<GamePuzzleSummary>();
        while (reader.Read())
        {
            var metadata = JsonSerializer.Deserialize<GridMetadata>(reader.GetString(4), Json)!;
            result.Add(WithCatalogOrder(new GamePuzzleSummary(reader.GetString(0), game, reader.GetInt32(1), reader.GetInt32(2),
                GamePuzzleSummary.PlayStatus(reader.IsDBNull(5) ? null : reader.GetBoolean(5)),
                metadata, reader.GetString(3), metadata.Attributions[0].Author), reader, filter));
        }
        return result;
    }

    private static void RestoreImportedGridProgress(SqliteConnection connection, SqliteTransaction transaction,
        PuzzleGame? game, List<GameSavedBoard> boards)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            SELECT p.definition, s.marks, s.completed, s.backed_up_at
            FROM imported_grid_progress s JOIN imported_grid_puzzles p ON p.id = s.puzzle_id
            WHERE ($game IS NULL OR p.game = $game) ORDER BY p.id
            """;
        command.Parameters.AddWithValue("$game", game is { } kind ? ImportedGrid.Slug(kind) : DBNull.Value);
        using var reader = command.ExecuteReader();
        while (reader.Read())
            boards.Add(ToSavedBoard(ReadImportedGrid(reader.GetString(0)), reader.GetString(1), reader.GetBoolean(2),
                DateTimeOffset.Parse(reader.GetString(3), CultureInfo.InvariantCulture)));
    }

    internal (long NextCheck, string Result, long CheckedAt) ReadPuzzleTeamRefresh(string slot)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT next_check, result, checked_at FROM puzzle_team_refresh WHERE slot = $slot";
        command.Parameters.AddWithValue("$slot", slot);
        using var reader = command.ExecuteReader();
        return reader.Read() ? (reader.GetInt64(0), reader.GetString(1), reader.GetInt64(2)) : (0, "", 0);
    }

    internal void SavePuzzleTeamRefresh(string slot, long nextCheck, string result, long checkedAt = 0)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            INSERT INTO puzzle_team_refresh (slot, next_check, result, checked_at) VALUES ($slot, $next, $result, $checkedAt)
            ON CONFLICT(slot) DO UPDATE SET next_check = excluded.next_check, result = excluded.result, checked_at = excluded.checked_at
            """;
        command.Parameters.AddWithValue("$slot", slot);
        command.Parameters.AddWithValue("$next", nextCheck);
        command.Parameters.AddWithValue("$result", result);
        command.Parameters.AddWithValue("$checkedAt", checkedAt);
        command.ExecuteNonQuery();
    }

    internal FileStream? TryLockPuzzleTeamRefresh()
    {
        try
        {
            return File.Open(Path.GetFullPath(databasePath) + ".puzzle-team.lock", FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        }
        catch (IOException exception) when ((exception.HResult & 0xffff) is 11 or 32 or 33)
        {
            return null;
        }
    }
}

internal sealed class ImportedGridProvider(PuzzleStore store, PuzzleGame game) : IPuzzleProvider
{
    public PuzzleGame Game => game;

    public ValueTask<GamePuzzleDefinition?> GetDefinitionAsync(PuzzleId id, bool includeSolution, CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();
        var puzzle = store.FindImportedGrid(id.Value);
        return ValueTask.FromResult<GamePuzzleDefinition?>(includeSolution || puzzle is null ? puzzle : puzzle with { Solution = null });
    }

    public ValueTask<GamePuzzleDefinition?> GetOfflineDefinitionAsync(PuzzleId id, CancellationToken cancellationToken) =>
        GetDefinitionAsync(id, includeSolution: true, cancellationToken);

    public IReadOnlyList<GamePuzzleSummary> ListCatalog(PuzzleFilter filter, PuzzleId? before, int limit, bool unstartedOnly) =>
        store.ListImportedGrids(filter, before, limit, unstartedOnly);

    public bool IsMatchingUnstartedCache(PuzzleId id, PuzzleFilter filter) =>
        store.FindImportedGrid(id.Value, unstartedOnly: true) is { } puzzle && filter.Matches(puzzle);

    public IReadOnlyDictionary<string, object> ListMetadata(IReadOnlyList<PuzzleId> ids) => store.ListImportedGridMetadata(ids);
}

