using System.Globalization;
using System.Text.Json;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    private const string FillAPixColumns = "p.id, p.width, p.height, p.title, p.author, p.metadata";

    internal bool SaveCollectionFillAPix(FillAPixPuzzleDefinition puzzle)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction();
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO fill_a_pix_puzzles (id, source, width, height, title, author, metadata, definition, active, seen_revision, content_key)
            VALUES ($id, $source, $width, $height, $title, $author, $metadata, $definition, 1, 0, $key)
            ON CONFLICT(id) DO NOTHING
            """;
        command.Parameters.AddWithValue("$id", puzzle.Id);
        command.Parameters.AddWithValue("$source", puzzle.Metadata.Source);
        command.Parameters.AddWithValue("$width", puzzle.Width);
        command.Parameters.AddWithValue("$height", puzzle.Height);
        command.Parameters.AddWithValue("$title", puzzle.Title);
        command.Parameters.AddWithValue("$author", (object?)puzzle.Author ?? DBNull.Value);
        command.Parameters.AddWithValue("$metadata", JsonSerializer.Serialize(puzzle.Metadata, Json));
        command.Parameters.AddWithValue("$definition", JsonSerializer.Serialize(puzzle, Json));
        command.Parameters.AddWithValue("$key", puzzle.ContentKey());
        var inserted = command.ExecuteNonQuery() == 1;
        if (!inserted && puzzle.Metadata.Solvability is not null and not "unknown")
        {
            // Collections keep their original board and attribution. If a
            // publisher supplies a rating for that same board later, accept it.
            command.Parameters.AddWithValue("$rating", puzzle.Metadata.Solvability);
            command.CommandText = """
                UPDATE fill_a_pix_puzzles SET metadata = json_set(metadata, '$.solvability', $rating),
                    definition = json_set(definition, '$.metadata.solvability', $rating)
                WHERE id = $id AND content_key = $key;
                UPDATE solvability_analysis SET applied = 0
                WHERE puzzle_id = $id AND applied = 1 AND EXISTS (
                    SELECT 1 FROM fill_a_pix_puzzles WHERE id = $id AND content_key = $key);
                """;
            command.ExecuteNonQuery();
        }
        transaction.Commit();
        return inserted;
    }

    internal bool HasFillAPixPuzzles()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT 1 FROM fill_a_pix_puzzles WHERE active = 1 OR definition IS NOT NULL LIMIT 1";
        return command.ExecuteScalar() is not null;
    }

    internal CatalogRefreshState GetFillAPixRefreshState(FillAPixSource source)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT revision, completed_at FROM fill_a_pix_refresh WHERE source = $source";
        command.Parameters.AddWithValue("$source", source.Slug());
        using var reader = command.ExecuteReader();
        return reader.Read() ? new(reader.GetInt64(0), reader.IsDBNull(1) ? null :
            DateTimeOffset.Parse(reader.GetString(1), CultureInfo.InvariantCulture)) : new(0, null);
    }

    internal int? ReplaceFillAPixCatalog(FillAPixSource source, IReadOnlyList<FillAPixCatalogEntry> entries,
        long revision, DateTimeOffset completedAt, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        using var connection = Open();
        using var transaction = connection.BeginTransaction();
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO fill_a_pix_refresh (source, revision, completed_at)
            SELECT $source, 1, $completedAt WHERE $revision = 0 OR EXISTS (
                SELECT 1 FROM fill_a_pix_refresh WHERE source = $source AND revision = $revision)
            ON CONFLICT(source) DO UPDATE SET revision = revision + 1, completed_at = excluded.completed_at
                WHERE revision = $revision
            """;
        command.Parameters.AddWithValue("$source", source.Slug());
        command.Parameters.AddWithValue("$revision", revision);
        command.Parameters.AddWithValue("$completedAt", completedAt.ToString("O", CultureInfo.InvariantCulture));
        if (command.ExecuteNonQuery() == 0)
            return null;

        WriteFillAPixEntries(command, source, entries, revision + 1, token);
        command.Parameters.Clear();
        command.Parameters.AddWithValue("$source", source.Slug());
        command.Parameters.AddWithValue("$revision", revision + 1);
        command.CommandText = "UPDATE fill_a_pix_puzzles SET active = 0 WHERE source = $source AND active = 1 AND seen_revision <> $revision";
        command.ExecuteNonQuery();
        token.ThrowIfCancellationRequested();
        transaction.Commit();
        return entries.Count;
    }

    internal int? GetGrandGamesNextPage(long revision)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT next_page FROM fill_a_pix_refresh WHERE source = 'grandgames' AND revision = $revision";
        command.Parameters.AddWithValue("$revision", revision);
        return command.ExecuteScalar() is long page ? checked((int)page) : null;
    }

    internal int? SaveGrandGamesCatalogPage(IReadOnlyList<FillAPixCatalogEntry> entries, bool hasMore,
        int expectedPage, long revision, DateTimeOffset completedAt, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        using var connection = Open();
        using var transaction = connection.BeginTransaction();
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            UPDATE fill_a_pix_refresh SET next_page = $nextPage,
                revision = CASE WHEN $more THEN revision ELSE revision + 1 END,
                completed_at = CASE WHEN $more THEN completed_at ELSE $completedAt END
            WHERE source = 'grandgames' AND next_page = $expectedPage AND revision = $revision
            """;
        command.Parameters.AddWithValue("$expectedPage", expectedPage);
        command.Parameters.AddWithValue("$nextPage", hasMore ? checked(expectedPage + 1) : 1);
        command.Parameters.AddWithValue("$revision", revision);
        command.Parameters.AddWithValue("$more", hasMore);
        command.Parameters.AddWithValue("$completedAt", completedAt.ToString("O", CultureInfo.InvariantCulture));
        if (command.ExecuteNonQuery() == 0)
            return null;

        command.Parameters.Clear();
        command.CommandText = """
            SELECT 1 FROM json_each($ids) requested WHERE NOT EXISTS (
                SELECT 1 FROM fill_a_pix_puzzles WHERE id = requested.value AND seen_revision = $seenRevision
            ) LIMIT 1
            """;
        command.Parameters.AddWithValue("$ids", JsonSerializer.Serialize(entries.Select(entry => entry.Id.Value), Json));
        command.Parameters.AddWithValue("$seenRevision", revision + 1);
        if (command.ExecuteScalar() is null)
            throw new InvalidDataException($"GrandGames repeated Mosaic results on page {expectedPage}.");

        WriteFillAPixEntries(command, FillAPixSource.GrandGames, entries, revision + 1, token);
        int? count = null;
        if (!hasMore)
        {
            command.Parameters.Clear();
            command.Parameters.AddWithValue("$revision", revision + 1);
            command.CommandText = "UPDATE fill_a_pix_puzzles SET active = 0 WHERE source = 'grandgames' AND active = 1 AND seen_revision <> $revision";
            command.ExecuteNonQuery();
            command.Parameters.Clear();
            command.CommandText = "SELECT count(*) FROM fill_a_pix_puzzles WHERE source = 'grandgames' AND active = 1";
            count = checked((int)(long)command.ExecuteScalar()!);
        }
        token.ThrowIfCancellationRequested();
        transaction.Commit();
        return count;
    }

    private static void WriteFillAPixEntries(SqliteCommand command, FillAPixSource source, IReadOnlyList<FillAPixCatalogEntry> entries,
        long revision, CancellationToken token)
    {
        command.Parameters.Clear();
        command.Parameters.AddWithValue("$source", source.Slug());
        command.Parameters.AddWithValue("$seenRevision", revision);
        command.CommandText = """
            INSERT INTO fill_a_pix_puzzles (id, source, width, height, title, author, metadata, definition, active, seen_revision, content_key)
            VALUES ($id, $source, $width, $height, $title, $author, $metadata, $definition, 1, $seenRevision, $key)
            ON CONFLICT(id) DO UPDATE SET active = 1, title = excluded.title, author = excluded.author,
                metadata = CASE WHEN $cached = 1 THEN fill_a_pix_puzzles.metadata
                    WHEN coalesce(json_extract(excluded.metadata, '$.solvability'), 'unknown') = 'unknown'
                    AND coalesce(json_extract(fill_a_pix_puzzles.metadata, '$.solvability'), 'unknown') <> 'unknown'
                    THEN json_set(excluded.metadata, '$.solvability', json_extract(fill_a_pix_puzzles.metadata, '$.solvability'))
                    ELSE excluded.metadata END, seen_revision = excluded.seen_revision,
                width = CASE WHEN definition IS NULL THEN excluded.width ELSE width END,
                height = CASE WHEN definition IS NULL THEN excluded.height ELSE height END,
                definition = COALESCE(definition, excluded.definition),
                content_key = COALESCE(content_key, excluded.content_key);
            UPDATE solvability_analysis SET applied = 0
            WHERE puzzle_id = $id AND applied = 1 AND $cached = 0
                AND coalesce(json_extract($metadata, '$.solvability'), 'unknown') <> 'unknown';
            """;
        var id = command.Parameters.Add("$id", SqliteType.Text);
        var width = command.Parameters.Add("$width", SqliteType.Integer);
        var height = command.Parameters.Add("$height", SqliteType.Integer);
        var title = command.Parameters.Add("$title", SqliteType.Text);
        var author = command.Parameters.Add("$author", SqliteType.Text);
        var metadata = command.Parameters.Add("$metadata", SqliteType.Text);
        var definition = command.Parameters.Add("$definition", SqliteType.Text);
        var key = command.Parameters.Add("$key", SqliteType.Text);
        var cached = command.Parameters.Add("$cached", SqliteType.Integer);
        foreach (var entry in entries)
        {
            token.ThrowIfCancellationRequested();
            id.Value = entry.Id.Value;
            width.Value = entry.Width;
            height.Value = entry.Height;
            title.Value = entry.Title;
            author.Value = (object?)entry.Author ?? DBNull.Value;
            metadata.Value = JsonSerializer.Serialize(entry.Metadata, Json);
            definition.Value = entry.Definition is { } puzzle ? JsonSerializer.Serialize(puzzle, Json) : DBNull.Value;
            key.Value = (object?)entry.Definition?.ContentKey() ?? DBNull.Value;
            cached.Value = entry.FromCache ? 1 : 0;
            command.ExecuteNonQuery();
        }
    }

    internal Dictionary<PuzzleId, FillAPixCatalogEntry> ListCachedFillAPix(FillAPixSource source)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = $"SELECT {FillAPixColumns} FROM fill_a_pix_puzzles p WHERE source = $source AND definition IS NOT NULL";
        command.Parameters.AddWithValue("$source", source.Slug());
        using var reader = command.ExecuteReader();
        var entries = new Dictionary<PuzzleId, FillAPixCatalogEntry>();
        while (reader.Read())
        {
            var entry = ReadFillAPixEntry(reader);
            entries.Add(entry.Id, entry with { FromCache = true });
        }
        return entries;
    }

    internal (FillAPixCatalogEntry Entry, bool Active)? FindFillAPix(PuzzleId id)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = $"SELECT {FillAPixColumns}, p.definition, p.active FROM fill_a_pix_puzzles p WHERE p.id = $id";
        command.Parameters.AddWithValue("$id", id.Value);
        using var reader = command.ExecuteReader();
        if (!reader.Read())
            return null;
        var entry = ReadFillAPixEntry(reader);
        return (reader.IsDBNull(6) ? entry : entry with { Definition = ReadFillAPixDefinition(reader, entry) }, reader.GetBoolean(7));
    }

    internal FillAPixPuzzleDefinition? CacheFillAPix(PuzzleId id, FillAPixPuzzleDefinition definition)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            UPDATE fill_a_pix_puzzles SET definition = $definition, content_key = $key,
                metadata = CASE WHEN coalesce(json_extract(metadata, '$.solvability'), 'unknown') = 'unknown'
                    AND coalesce($rating, 'unknown') <> 'unknown'
                    THEN json_set(metadata, '$.solvability', $rating) ELSE metadata END
            WHERE id = $id AND definition IS NULL AND width = $width AND height = $height
            """;
        command.Parameters.AddWithValue("$id", id.Value);
        command.Parameters.AddWithValue("$width", definition.Width);
        command.Parameters.AddWithValue("$height", definition.Height);
        command.Parameters.AddWithValue("$definition", JsonSerializer.Serialize(definition, Json));
        command.Parameters.AddWithValue("$key", definition.ContentKey());
        command.Parameters.AddWithValue("$rating", (object?)definition.Metadata.Solvability ?? DBNull.Value);
        command.ExecuteNonQuery();
        return FindFillAPix(id)?.Entry.Definition;
    }

    internal IReadOnlyList<GamePuzzleSummary> ListFillAPixCatalog(PuzzleFilter filter, PuzzleId? before, int limit,
        bool unstartedOnly, PuzzleId? exactId = null)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = $"""
            WITH representatives AS (
                SELECT substr(max(printf('%d', p.active) || p.id), 2) AS id FROM fill_a_pix_puzzles p
                WHERE (p.active = 1 OR p.definition IS NOT NULL) AND ($id IS NULL OR p.id = $id)
                    AND ($source IS NULL OR p.source IN (SELECT value FROM json_each($source)))
                    AND ($width IS NULL OR EXISTS (SELECT 1 FROM json_each($width) WHERE p.width BETWEEN value ->> 0 AND value ->> 1))
                    AND ($height IS NULL OR EXISTS (SELECT 1 FROM json_each($height) WHERE p.height BETWEEN value ->> 0 AND value ->> 1))
                GROUP BY coalesce(p.content_key, p.id)
            )
            SELECT {FillAPixColumns}, s.completed, p.active,
                p.id AS sort_id, p.source AS sort_source
            FROM representatives r JOIN fill_a_pix_puzzles p ON p.id = r.id
            LEFT JOIN progress_revisions s ON s.progress_key = 'fill-a-pix:' || coalesce(p.content_key, p.id)
            WHERE ($before IS NULL OR p.id < $before) AND ($unstarted = 0 OR s.completed IS NULL)
                AND ($completed IS NULL OR coalesce(s.completed, 0) = $completed)
            """;
        command.Parameters.AddWithValue("$before", (object?)before?.Value ?? DBNull.Value);
        command.Parameters.AddWithValue("$id", (object?)exactId?.Value ?? DBNull.Value);
        command.Parameters.AddWithValue("$unstarted", unstartedOnly);
        command.Parameters.AddWithValue("$completed", (object?)filter.CatalogCompleted ?? DBNull.Value);
        command.Parameters.AddWithValue("$source", FilterValues(filter.Sources));
        command.Parameters.AddWithValue("$width", FilterRanges(filter.FillAPixWidths));
        command.Parameters.AddWithValue("$height", FilterRanges(filter.FillAPixHeights));
        command.Parameters.AddWithValue("$limit", limit);
        ApplyCatalogOrdering(command, filter, "p.id DESC");
        using var reader = command.ExecuteReader();
        var summaries = new List<GamePuzzleSummary>();
        while (reader.Read())
        {
            var entry = ReadFillAPixEntry(reader);
            summaries.Add(WithCatalogOrder(new GamePuzzleSummary(entry.Id.Value, FillAPixSources.Game, entry.Width, entry.Height,
                GamePuzzleSummary.PlayStatus(reader.IsDBNull(6) ? null : reader.GetBoolean(6)), entry.Metadata, entry.Title, entry.Author) { SourceAvailability = reader.GetBoolean(7) ? null : "archived" }, reader, filter));
        }
        return summaries;
    }

    private static object FilterRanges(PuzzleFilter.DimensionRange[]? ranges) => ranges is null ? DBNull.Value :
        JsonSerializer.Serialize(ranges.Select(range => new[] { range.Min, range.Max }), Json);

    internal IReadOnlyDictionary<string, object> ListFillAPixMetadata(IReadOnlyList<PuzzleId> ids)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT p.id, p.metadata FROM json_each($ids) AS requested
            JOIN fill_a_pix_puzzles p ON p.id = requested.value
            WHERE p.active = 1 OR p.definition IS NOT NULL
            """;
        command.Parameters.AddWithValue("$ids", JsonSerializer.Serialize(ids.Select(id => id.Value), Json));
        using var reader = command.ExecuteReader();
        var metadata = new Dictionary<string, object>(StringComparer.Ordinal);
        while (reader.Read())
            metadata.Add(reader.GetString(0), JsonSerializer.Deserialize<FillAPixMetadata>(reader.GetString(1), Json)!);
        return metadata;
    }

    private static FillAPixCatalogEntry ReadFillAPixEntry(SqliteDataReader reader)
    {
        if (!PuzzleId.TryParse(reader.GetString(0), out var id) || id.Game != PuzzleGame.FillAPix)
            throw new InvalidDataException("The Fill-a-Pix catalog contains an invalid puzzle ID.");
        return new(id, reader.GetInt32(1), reader.GetInt32(2), reader.GetString(3), reader.IsDBNull(4) ? null : reader.GetString(4),
            JsonSerializer.Deserialize<FillAPixMetadata>(reader.GetString(5), Json)!);
    }

    private static FillAPixPuzzleDefinition ReadFillAPixDefinition(SqliteDataReader reader, FillAPixCatalogEntry entry) =>
        JsonSerializer.Deserialize<FillAPixPuzzleDefinition>(reader.GetString(6), Json)! with
        { Title = entry.Title, Author = entry.Author, Metadata = entry.Metadata };

    private static void RestoreFillAPixProgress(SqliteConnection connection, SqliteTransaction transaction, List<GameSavedBoard> boards)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = $"""
            SELECT {FillAPixColumns}, p.definition, s.marks, s.completed, s.backed_up_at
            FROM fill_a_pix_progress s JOIN fill_a_pix_puzzles p ON p.id = s.puzzle_id ORDER BY p.id
            """;
        using var reader = command.ExecuteReader();
        while (reader.Read())
        {
            var definition = ReadFillAPixDefinition(reader, ReadFillAPixEntry(reader));
            boards.Add(ToSavedBoard(definition, reader.GetString(7), reader.GetBoolean(8),
                DateTimeOffset.Parse(reader.GetString(9), CultureInfo.InvariantCulture)));
        }
    }
}

