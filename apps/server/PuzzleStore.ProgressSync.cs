using System.Globalization;
using System.Text.Json;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    private static void AddProgressSync(SqliteConnection connection, SqliteTransaction transaction)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            ALTER TABLE puzzles ADD COLUMN progress_key TEXT;
            CREATE INDEX puzzles_progress_key ON puzzles(progress_key);
            CREATE TABLE progress_revisions (
                progress_key TEXT PRIMARY KEY NOT NULL,
                puzzle_id TEXT NOT NULL,
                revision TEXT NOT NULL,
                completed INTEGER NOT NULL
            );
            """;
        command.ExecuteNonQuery();

        using var select = connection.CreateCommand();
        select.Transaction = transaction;
        select.CommandText = "SELECT id, definition FROM puzzles WHERE id > $after ORDER BY id LIMIT 100";
        var cursor = select.Parameters.AddWithValue("$after", 0);
        command.CommandText = "UPDATE puzzles SET progress_key = $key WHERE id = $id";
        var id = command.Parameters.Add("$id", SqliteType.Integer);
        var key = command.Parameters.Add("$key", SqliteType.Text);
        while (true)
        {
            var definitions = new List<PuzzleDefinition>();
            using (var reader = select.ExecuteReader())
                while (reader.Read())
                    definitions.Add(JsonSerializer.Deserialize<PuzzleDefinition>(reader.GetString(1), Json)!);
            if (definitions.Count == 0)
                break;
            foreach (var puzzle in definitions)
            {
                cursor.Value = id.Value = puzzle.Id;
                key.Value = ProgressIdentity.Nonogram(puzzle.Width, puzzle.Height, puzzle.RowClues, puzzle.ColumnClues);
                command.ExecuteNonQuery();
            }
        }

        // Preserve the original backup rows for recovery. Start sync from the newest save for each layout.
        command.Parameters.Clear();
        command.CommandText = """
            WITH progress_entries AS (
                SELECT 'nonogram-webpbn-' || p.id AS puzzle_id, p.progress_key, s.completed, s.backed_up_at
                    FROM progress s JOIN puzzles p ON p.id = s.puzzle_id
                UNION ALL SELECT puzzle_id, puzzle_id, completed, backed_up_at FROM nonogram_collection_progress
                UNION ALL SELECT 'hashi-local-' || content_hash, 'hashi-local-' || content_hash, completed, backed_up_at FROM hashi_progress
                UNION ALL SELECT p.id, 'fill-a-pix:' || coalesce(p.content_key, p.id), s.completed, s.backed_up_at
                    FROM fill_a_pix_progress s JOIN fill_a_pix_puzzles p ON p.id = s.puzzle_id
                UNION ALL SELECT p.id, 'slitherlink:' || coalesce(p.content_key, p.id), s.completed, s.backed_up_at
                    FROM slitherlink_progress s JOIN slitherlink_puzzles p ON p.id = s.puzzle_id
                UNION ALL SELECT puzzle_id, puzzle_id, completed, backed_up_at FROM nurikabe_progress
                UNION ALL SELECT puzzle_id, puzzle_id, completed, backed_up_at FROM galaxies_progress
                UNION ALL SELECT puzzle_id, puzzle_id, completed, backed_up_at FROM placement_progress
                UNION ALL SELECT puzzle_id, puzzle_id, completed, backed_up_at FROM link_a_pix_progress
            )
            INSERT INTO progress_revisions (progress_key, puzzle_id, revision, completed)
            SELECT progress_key, puzzle_id, lower(hex(randomblob(16))), completed FROM (
                SELECT progress_key, puzzle_id, completed,
                    row_number() OVER (PARTITION BY progress_key ORDER BY julianday(backed_up_at) DESC, backed_up_at DESC, puzzle_id) AS position
                FROM progress_entries
            ) WHERE position = 1
            """;
        command.ExecuteNonQuery();
    }

    internal ProgressIndexEntry[] ReadProgressIndex()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT puzzle_id, progress_key, revision FROM progress_revisions ORDER BY progress_key";
        using var reader = command.ExecuteReader();
        var index = new List<ProgressIndexEntry>();
        while (reader.Read())
            index.Add(new(reader.GetString(0), reader.GetString(1), reader.GetString(2)));
        return index.ToArray();
    }

    internal bool HasProgress(string key)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT 1 FROM progress_revisions WHERE progress_key = $key";
        command.Parameters.AddWithValue("$key", key);
        return command.ExecuteScalar() is not null;
    }

    internal ProgressSyncEntry[] ReadSyncProgress(IReadOnlyList<PuzzleId> ids)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction(deferred: true);
        return ids.Select(id =>
        {
            var key = ReadProgressKey(connection, transaction, id);
            var current = ReadSyncBoard(connection, transaction, key);
            return new ProgressSyncEntry(id.Value, key, current is null ? null :
                new GameSavedProgress(id.Value, 1, id.Game == PuzzleGame.Hashi
                    ? JsonSerializer.Deserialize<JsonElement>(current.Marks)
                    : JsonSerializer.SerializeToElement(current.Marks), current.Completed, current.BackedUpAt, current.Revision));
        }).ToArray();
    }

    internal ProgressReceipt CommitProgressSync(IReadOnlyList<ValidatedProgress> boards, DateTimeOffset backedUpAt,
        CancellationToken cancellationToken)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction(deferred: false);
        var results = new List<ProgressWriteResult>(boards.Count);
        foreach (var board in boards)
        {
            cancellationToken.ThrowIfCancellationRequested();
            var key = ReadProgressKey(connection, transaction, board.Id);
            var current = ReadSyncBoard(connection, transaction, key);
            if (current is not null && current.Marks == board.Marks && current.Completed == board.Completed)
            {
                results.Add(new(board.Id.Value, key, current.Revision, "unchanged"));
                continue;
            }
            if (current?.Revision != board.BaseRevision)
            {
                results.Add(new(board.Id.Value, key, current?.Revision, "conflict"));
                continue;
            }

            var owner = board.Id;
            if (current is not null && !PuzzleId.TryParse(current.PuzzleId, out owner))
                throw new InvalidDataException("The saved progress owner has an invalid puzzle ID.");
            WriteSyncBoard(connection, transaction, owner, board.Marks, board.Completed, backedUpAt);
            var revision = SetProgressRevision(connection, transaction, key, owner.Value, board.Completed);
            results.Add(new(board.Id.Value, key, revision, "saved"));
        }
        cancellationToken.ThrowIfCancellationRequested();
        transaction.Commit();
        var accepted = results.Count(result => result.Status != "conflict");
        return new(accepted, accepted > 0 ? backedUpAt : null, results.ToArray());
    }

    private static string ReadProgressKey(SqliteConnection connection, SqliteTransaction transaction, PuzzleId id)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = id switch
        {
            { WebPbnId: not null } => "SELECT progress_key FROM puzzles WHERE id = $id",
            { Game: PuzzleGame.FillAPix } => "SELECT 'fill-a-pix:' || coalesce(content_key, id) FROM fill_a_pix_puzzles WHERE id = $id",
            { Game: PuzzleGame.Slitherlink } => "SELECT 'slitherlink:' || coalesce(content_key, id) FROM slitherlink_puzzles WHERE id = $id",
            _ => "",
        };
        if (command.CommandText.Length == 0)
            return id.Value;
        command.Parameters.AddWithValue("$id", (object?)id.WebPbnId ?? id.Value);
        return command.ExecuteScalar() as string ?? id.Value;
    }

    private static StoredSyncBoard? ReadSyncBoard(SqliteConnection connection, SqliteTransaction transaction, string key)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = "SELECT puzzle_id, revision FROM progress_revisions WHERE progress_key = $key";
        command.Parameters.AddWithValue("$key", key);
        string revision;
        PuzzleId owner;
        using (var reader = command.ExecuteReader())
        {
            if (!reader.Read())
                return null;
            if (!PuzzleId.TryParse(reader.GetString(0), out var parsed))
                throw new InvalidDataException("The saved progress owner has an invalid puzzle ID.");
            owner = parsed;
            revision = reader.GetString(1);
        }

        var (table, column, value) = ProgressLocation(owner);
        command.CommandText = $"SELECT marks, completed, backed_up_at FROM {table} WHERE {column} = $id";
        command.Parameters.AddWithValue("$id", value);
        using var marks = command.ExecuteReader();
        if (!marks.Read())
            throw new InvalidDataException("Missing progress for a saved revision.");
        return new(owner.Value, revision, marks.GetString(0), marks.GetBoolean(1),
            DateTimeOffset.Parse(marks.GetString(2), CultureInfo.InvariantCulture));
    }

    private static void WriteSyncBoard(SqliteConnection connection, SqliteTransaction transaction, PuzzleId id,
        string marks, bool completed, DateTimeOffset backedUpAt)
    {
        var (table, column, value) = ProgressLocation(id);
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = $"""
            INSERT INTO {table} ({column}, marks, completed, backed_up_at) VALUES ($id, $marks, $completed, $time)
            ON CONFLICT({column}) DO UPDATE SET marks = excluded.marks, completed = excluded.completed, backed_up_at = excluded.backed_up_at
            """;
        command.Parameters.AddWithValue("$id", value);
        command.Parameters.AddWithValue("$marks", marks);
        command.Parameters.AddWithValue("$completed", completed);
        command.Parameters.AddWithValue("$time", backedUpAt.ToString("O", CultureInfo.InvariantCulture));
        command.ExecuteNonQuery();
    }

    private static string SetProgressRevision(SqliteConnection connection, SqliteTransaction transaction, string key, string id, bool completed)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO progress_revisions (progress_key, puzzle_id, revision, completed) VALUES ($key, $id, $revision, $completed)
            ON CONFLICT(progress_key) DO UPDATE SET puzzle_id = excluded.puzzle_id, revision = excluded.revision, completed = excluded.completed
            """;
        var revision = Guid.NewGuid().ToString("N");
        command.Parameters.AddWithValue("$key", key);
        command.Parameters.AddWithValue("$id", id);
        command.Parameters.AddWithValue("$revision", revision);
        command.Parameters.AddWithValue("$completed", completed);
        command.ExecuteNonQuery();
        return revision;
    }

    private static (string Table, string Column, object Value) ProgressLocation(PuzzleId id) => id switch
    {
        { WebPbnId: int number } => ("progress", "puzzle_id", number),
        { Game: PuzzleGame.Nonogram } => ("nonogram_collection_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Hashi } => ("hashi_progress", "content_hash", id.ContentHash!),
        { Game: PuzzleGame.FillAPix } => ("fill_a_pix_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Slitherlink } => ("slitherlink_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Nurikabe } => ("nurikabe_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Galaxies } => ("galaxies_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Tents or PuzzleGame.Battleships } => ("placement_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.LinkAPix } => ("link_a_pix_progress", "puzzle_id", id.Value),
        { Game: PuzzleGame.Shikaku or PuzzleGame.Shakashaka or PuzzleGame.Akari or PuzzleGame.Masyu or PuzzleGame.Tapa or PuzzleGame.Yajilin or PuzzleGame.Heyawake or PuzzleGame.Fillomino or PuzzleGame.Logicgrid } => ("imported_grid_progress", "puzzle_id", id.Value),
        _ => throw new ArgumentOutOfRangeException(nameof(id)),
    };

    private sealed record StoredSyncBoard(string PuzzleId, string Revision, string Marks, bool Completed, DateTimeOffset BackedUpAt);
}
