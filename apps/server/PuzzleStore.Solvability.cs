using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Solvability;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    // One feed per storage family, with separate feeds for lazy source downloads.
    // ID prefixes are canonical puzzle IDs, independent of source attribution.
    private static readonly (string Game, string Query)[] SolvabilityFeeds =
    [
        ("nonogram", "SELECT 'nonogram-webpbn-' || id AS id FROM puzzles"),
        ("nonogram", "SELECT id FROM nonogram_collection_puzzles"),
        ("hashi", "SELECT 'hashi-local-' || content_hash AS id FROM hashi_puzzles"),
        ("fill-a-pix", "SELECT id FROM fill_a_pix_puzzles WHERE definition IS NOT NULL"),
        ("slitherlink", "SELECT id FROM slitherlink_puzzles"),
        ("nurikabe", "SELECT id FROM nurikabe_puzzles"),
        ("galaxies", "SELECT id FROM galaxies_puzzles"),
        ("placement", "SELECT id FROM placement_puzzles"),
        ("link-a-pix", "SELECT id FROM link_a_pix_puzzles"),
        ("imported-grid", "SELECT id FROM imported_grid_puzzles WHERE game <> 'logicgrid'"),
        ("webpbn", "SELECT 'nonogram-webpbn-' || c.id AS id FROM catalog c WHERE c.active = 1 AND NOT EXISTS (SELECT 1 FROM puzzles p WHERE p.id = c.id)"),
        ("grandgames", "SELECT id FROM fill_a_pix_puzzles WHERE active = 1 AND definition IS NULL AND source = 'grandgames'"),
    ];

    internal static int SolvabilityFeedCount => SolvabilityFeeds.Length;
    internal static string SolvabilityFeed(int feed) => SolvabilityFeeds[feed].Game;

    internal static void InitializeSolvability(SqliteCommand command)
    {
        command.CommandText = """
            CREATE TABLE solvability_analysis (
                puzzle_id TEXT PRIMARY KEY NOT NULL,
                version INTEGER NOT NULL,
                status TEXT NOT NULL,
                rating TEXT,
                numeric_level INTEGER,
                checked_at INTEGER NOT NULL,
                retry_at INTEGER
            );
            CREATE INDEX solvability_cached_webpbn ON puzzles (('nonogram-webpbn-' || id));
            """;
        command.ExecuteNonQuery();
    }

    internal IReadOnlyList<PuzzleId> PendingSolvability(int feed, DateTimeOffset now, int limit, string? after = null)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = $"""
            SELECT candidate.id FROM ({SolvabilityFeeds[feed].Query}) candidate
            LEFT JOIN solvability_analysis a ON a.puzzle_id = candidate.id
            WHERE candidate.id > $after AND (a.puzzle_id IS NULL OR a.version <> $version OR a.retry_at <= $now)
            ORDER BY candidate.id
            LIMIT $limit
            """;
        command.Parameters.AddWithValue("$version", PuzzleSolvability.Version);
        command.Parameters.AddWithValue("$now", now.ToUnixTimeSeconds());
        command.Parameters.AddWithValue("$limit", limit);
        command.Parameters.AddWithValue("$after", after ?? "");
        using var reader = command.ExecuteReader();
        var result = new List<PuzzleId>();
        while (reader.Read())
            if (PuzzleId.TryParse(reader.GetString(0), out var id)) result.Add(id);
        return result;
    }

    internal void SaveSolvability(PuzzleId id, SolvabilityResult result, DateTimeOffset now, DateTimeOffset? retry)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction();
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO solvability_analysis (puzzle_id, version, status, rating, numeric_level, checked_at, retry_at)
            VALUES ($id, $version, $status, $rating, $level, $now, $retry)
            ON CONFLICT(puzzle_id) DO UPDATE SET version = excluded.version, status = excluded.status,
                rating = excluded.rating, numeric_level = excluded.numeric_level,
                checked_at = excluded.checked_at, retry_at = excluded.retry_at
            """;
        command.Parameters.AddWithValue("$id", id.Value);
        command.Parameters.AddWithValue("$version", PuzzleSolvability.Version);
        command.Parameters.AddWithValue("$status", result.Status);
        command.Parameters.AddWithValue("$rating", (object?)result.Rating ?? DBNull.Value);
        command.Parameters.AddWithValue("$level", (object?)result.NonogramLevel ?? DBNull.Value);
        command.Parameters.AddWithValue("$now", now.ToUnixTimeSeconds());
        command.Parameters.AddWithValue("$retry", (object?)retry?.ToUnixTimeSeconds() ?? DBNull.Value);
        command.ExecuteNonQuery();

        // Never overwrite a publisher's rating or a prior sound classification.
        // Store the independent proof outcome even if there is already metadata.
        if (result.Status == "unique" && result.Rating is not null and not "unknown")
        {
            command.Parameters.Clear();
            command.Parameters.AddWithValue("$id", id.Value);
            command.Parameters.AddWithValue("$rating", result.Rating);
            bool? missingWebPbnRating = null;
            if (id.Game == PuzzleGame.Nonogram && result.NonogramLevel is { } level)
            {
                command.Parameters.AddWithValue("$level", level);
                if (id.WebPbnId is { } number)
                {
                    command.Parameters.AddWithValue("$number", number);
                    // The effective rating may come from the catalog or cached
                    // publisher definition. Record provenance only if neither has it.
                    command.CommandText = """
                        SELECT coalesce(json_extract(m.metadata, '$.solvability'),
                            json_extract(p.definition, '$.metadata.solvability')) IS NULL
                        FROM puzzles p LEFT JOIN puzzle_metadata m ON m.id = p.id WHERE p.id = $number
                        """;
                    missingWebPbnRating = command.ExecuteScalar() is long missing && missing == 1;
                    command.CommandText = """
                        UPDATE puzzles SET definition = json_set(definition, '$.metadata',
                            json_set(coalesce(json_extract(definition, '$.metadata'), '{}'), '$.solvability',
                            coalesce(json_extract(definition, '$.metadata.solvability'),
                                (SELECT json_extract(metadata, '$.solvability') FROM puzzle_metadata WHERE id = $number),
                                $level)))
                        WHERE id = $number;
                        INSERT INTO puzzle_metadata (id, metadata)
                            SELECT id, coalesce(json_extract(definition, '$.metadata'), json_object('solvability',$level))
                            FROM puzzles WHERE id = $number
                        ON CONFLICT(id) DO UPDATE SET metadata = json_set(puzzle_metadata.metadata, '$.solvability',
                            coalesce(json_extract(puzzle_metadata.metadata, '$.solvability'),
                                json_extract(excluded.metadata, '$.solvability'), $level));
                        """;
                }
                else
                    command.CommandText = """
                        UPDATE nonogram_collection_puzzles
                        SET definition = json_set(definition, '$.metadata',
                            json_set(coalesce(json_extract(definition, '$.metadata'), '{}'), '$.solvability', $level))
                        WHERE id = $id AND json_extract(definition, '$.metadata.solvability') IS NULL
                        """;
            }
            else if (id.Game == PuzzleGame.Hashi)
            {
                var rating = Enum.GetValues<HashiSolvability>().Single(value =>
                    System.Text.Json.JsonNamingPolicy.SnakeCaseLower.ConvertName(value.ToString()) == result.Rating);
                command.Parameters.AddWithValue("$hash", id.ContentHash!);
                command.Parameters.AddWithValue("$hashiRating", (int)rating);
                command.Parameters.AddWithValue("$unknown", (int)HashiSolvability.Unknown);
                command.CommandText = """
                    UPDATE hashi_puzzles SET metadata = json_set(metadata, '$.rating.solvability', $hashiRating)
                    WHERE content_hash = $hash AND json_extract(metadata, '$.rating.solvability') = $unknown
                    """;
            }
            else
            {
                var (table, ratingColumn) = id.Game switch
                {
                    PuzzleGame.FillAPix => ("fill_a_pix_puzzles", false),
                    PuzzleGame.Slitherlink => ("slitherlink_puzzles", false),
                    PuzzleGame.Nurikabe => ("nurikabe_puzzles", true),
                    PuzzleGame.Galaxies => ("galaxies_puzzles", true),
                    PuzzleGame.Tents or PuzzleGame.Battleships => ("placement_puzzles", true),
                    PuzzleGame.LinkAPix => ("link_a_pix_puzzles", true),
                    _ => ("imported_grid_puzzles", false),
                };
                if (table == "imported_grid_puzzles")
                    command.CommandText = """
                        UPDATE imported_grid_puzzles SET definition = json_set(definition, '$.metadata.solvability', $rating)
                        WHERE id = $id AND coalesce(json_extract(definition, '$.metadata.solvability'), 'unknown') = 'unknown'
                        """;
                else
                {
                    var column = ratingColumn ? ", solvability = $rating" : "";
                    command.CommandText = $"""
                        UPDATE {table} SET metadata = json_set(metadata, '$.solvability', $rating),
                            definition = json_set(definition, '$.metadata.solvability', $rating) {column}
                        WHERE id = $id AND coalesce(json_extract(metadata, '$.solvability'), 'unknown') = 'unknown'
                        """;
                }
            }
            var changed = command.ExecuteNonQuery();
            // The marker survives retries and is cleared only when an actual
            // source refresh supplies a known replacement rating.
            if (missingWebPbnRating ?? (changed > 0))
            {
                command.CommandText = "UPDATE solvability_analysis SET applied = 1 WHERE puzzle_id = $id";
                command.ExecuteNonQuery();
            }
        }
        transaction.Commit();
    }

    internal object SolvabilityStatus()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        // Count only current catalog/cache entries. The separate remote feeds
        // exclude already cached boards, so the union has each ID once.
        command.CommandText = $"""
            SELECT CASE WHEN p.id LIKE 'fill-a-pix-%' THEN 'fill-a-pix'
                        WHEN p.id LIKE 'link-a-pix-%' THEN 'link-a-pix'
                        ELSE substr(p.id, 1, instr(p.id, '-') - 1) END AS game,
                coalesce(a.status, 'pending') AS outcome, count(*)
            FROM ({string.Join(" UNION ALL ", SolvabilityFeeds.Select(f => f.Query))}) p
            LEFT JOIN solvability_analysis a ON a.puzzle_id = p.id AND a.version = $version
            GROUP BY game, outcome
            """;
        command.Parameters.AddWithValue("$version", PuzzleSolvability.Version);
        using var reader = command.ExecuteReader();
        var counts = new List<object>();
        while (reader.Read()) counts.Add(new { Game = reader.GetString(0), Status = reader.GetString(1), Count = reader.GetInt64(2) });
        return new { Version = PuzzleSolvability.Version, Counts = counts };
    }
}
