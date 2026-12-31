using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Solvability;

namespace KoboLogicPuzzles.Server;

internal sealed record DashboardSolvabilityCount(string Game, string? Source, long Total,
    long ExistingRatings, long BackfilledRatings, long MissingRatings,
    long Pending, long Unique, long Ambiguous, long Unsatisfiable, long Timeout,
    long Unsupported, long Unavailable, long Retrying, long CheckedLastHour, DateTimeOffset? LastCheckedAt);

public sealed partial class PuzzleStore
{
    internal IReadOnlyList<DashboardSolvabilityCount> ReadDashboardSolvability(DateTimeOffset now)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        // Keep the scope identical to the worker: active entries and cached
        // definitions, even when archived. Count jobs by puzzle ID, not content
        // identity, since that is how the analyzer actually schedules them.
        // Multi-source boards appear once globally and once per attribution.
        command.CommandText = """
            WITH boards(id, game, fallback_source, rated) AS MATERIALIZED (
                SELECT 'nonogram-webpbn-' || p.id, 'nonogram', 'webpbn',
                    coalesce(json_extract(m.metadata, '$.solvability'),
                        json_extract(p.definition, '$.metadata.solvability')) IS NOT NULL
                FROM puzzles p LEFT JOIN puzzle_metadata m ON m.id = p.id
                UNION ALL
                SELECT 'nonogram-webpbn-' || c.id, 'nonogram', 'webpbn',
                    json_extract(m.metadata, '$.solvability') IS NOT NULL
                FROM catalog c LEFT JOIN puzzle_metadata m ON m.id = c.id
                WHERE c.active = 1 AND NOT EXISTS (SELECT 1 FROM puzzles p WHERE p.id = c.id)
                UNION ALL
                SELECT p.id, 'nonogram', p.source, json_extract(p.definition, '$.metadata.solvability') IS NOT NULL
                FROM nonogram_collection_puzzles p
                UNION ALL
                SELECT 'hashi-local-' || p.content_hash, 'hashi', coalesce(json_extract(p.metadata, '$.attribution.source'), 'bridges'),
                    coalesce(json_extract(p.metadata, '$.rating.solvability'), $hashiUnknown) <> $hashiUnknown
                FROM hashi_puzzles p
                UNION ALL
                SELECT p.id, 'fill-a-pix', p.source, coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM fill_a_pix_puzzles p WHERE p.definition IS NOT NULL OR (p.active = 1 AND p.source = 'grandgames')
                UNION ALL
                SELECT p.id, 'slitherlink', p.source, coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM slitherlink_puzzles p
                UNION ALL
                SELECT p.id, 'nurikabe', p.source, coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM nurikabe_puzzles p
                UNION ALL
                SELECT p.id, 'galaxies', p.source, coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM galaxies_puzzles p
                UNION ALL
                SELECT p.id, p.game, p.source, coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM placement_puzzles p
                UNION ALL
                SELECT p.id, 'link-a-pix', coalesce(json_extract(p.metadata, '$.attributions[0].source'), 'unknown'),
                    coalesce(json_extract(p.metadata, '$.solvability'), 'unknown') <> 'unknown'
                FROM link_a_pix_puzzles p
                UNION ALL
                SELECT p.id, p.game, coalesce(json_extract(p.definition, '$.metadata.attributions[0].source'), 'unknown'),
                    coalesce(json_extract(p.definition, '$.metadata.solvability'), 'unknown') <> 'unknown'
                FROM imported_grid_puzzles p WHERE p.game <> 'logicgrid'
            ), facts AS MATERIALIZED (
                SELECT b.id, b.game, b.fallback_source,
                    CASE WHEN b.rated = 0 THEN 'missing'
                        WHEN a.applied = 1 THEN 'backfill' ELSE 'existing' END AS origin,
                    CASE WHEN a.version = $version THEN a.status ELSE 'pending' END AS outcome,
                    CASE WHEN a.version = $version THEN a.checked_at END AS checked_at,
                    CASE WHEN a.version = $version THEN a.retry_at END AS retry_at
                FROM boards b LEFT JOIN solvability_analysis a ON a.puzzle_id = b.id
            ), source_facts AS (
                SELECT DISTINCT f.id, f.game, coalesce(s.source, f.fallback_source) AS source,
                    f.origin, f.outcome, f.checked_at, f.retry_at
                FROM facts f LEFT JOIN catalog_source_state s ON s.puzzle_id = f.id AND s.game = f.game
                    AND (s.active = 1 OR s.playable = 1)
            ), dimensions AS (
                SELECT game, NULL AS source, origin, outcome, checked_at, retry_at FROM facts
                UNION ALL
                SELECT game, source, origin, outcome, checked_at, retry_at FROM source_facts
            )
            SELECT game, source, count(*),
                count(*) FILTER (WHERE origin = 'existing'), count(*) FILTER (WHERE origin = 'backfill'),
                count(*) FILTER (WHERE origin = 'missing'), count(*) FILTER (WHERE outcome = 'pending'),
                count(*) FILTER (WHERE outcome = 'unique'), count(*) FILTER (WHERE outcome = 'ambiguous'),
                count(*) FILTER (WHERE outcome = 'unsatisfiable'), count(*) FILTER (WHERE outcome = 'timeout'),
                count(*) FILTER (WHERE outcome = 'unsupported'), count(*) FILTER (WHERE outcome = 'unavailable'),
                count(*) FILTER (WHERE retry_at IS NOT NULL),
                count(*) FILTER (WHERE checked_at >= $hour AND checked_at <= $now), max(checked_at)
            FROM dimensions GROUP BY game, source ORDER BY game, source
            """;
        command.Parameters.AddWithValue("$hashiUnknown", (int)HashiSolvability.Unknown);
        command.Parameters.AddWithValue("$version", PuzzleSolvability.Version);
        command.Parameters.AddWithValue("$hour", now.AddHours(-1).ToUnixTimeSeconds());
        command.Parameters.AddWithValue("$now", now.ToUnixTimeSeconds());
        using var reader = command.ExecuteReader();
        var rows = new List<DashboardSolvabilityCount>();
        while (reader.Read())
            rows.Add(new(reader.GetString(0), reader.IsDBNull(1) ? null : reader.GetString(1),
                reader.GetInt64(2), reader.GetInt64(3), reader.GetInt64(4), reader.GetInt64(5),
                reader.GetInt64(6), reader.GetInt64(7), reader.GetInt64(8), reader.GetInt64(9),
                reader.GetInt64(10), reader.GetInt64(11), reader.GetInt64(12), reader.GetInt64(13), reader.GetInt64(14),
                reader.IsDBNull(15) ? null : DateTimeOffset.FromUnixTimeSeconds(reader.GetInt64(15))));
        return rows;
    }
}
