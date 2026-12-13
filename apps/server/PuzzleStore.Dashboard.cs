using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal sealed record DashboardCatalogCount(string Game, string Source, string SourceName, int Total, int Unstarted, int Solved, string SourceKind);
internal sealed record DashboardPuzzleCount(int Total, int Solved);

public sealed partial class PuzzleStore
{
    internal IReadOnlyDictionary<string, DashboardPuzzleCount> CountImportedGrids()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT p.game, count(*), count(*) FILTER (WHERE s.completed = 1)
            FROM imported_grid_puzzles p LEFT JOIN imported_grid_progress s ON s.puzzle_id = p.id GROUP BY p.game
            """;
        using var reader = command.ExecuteReader();
        var result = new Dictionary<string, DashboardPuzzleCount>(StringComparer.Ordinal);
        while (reader.Read())
            result.Add(reader.GetString(0), new(reader.GetInt32(1), reader.GetInt32(2)));
        return result;
    }

    // Publisher breakdowns can overlap; match the catalog's content-key deduplication
    // for the totals shown across all publishers.
    internal IReadOnlyDictionary<string, DashboardPuzzleCount> CountDashboardContentKeys()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT 'fill-a-pix', count(DISTINCT coalesce(p.content_key, p.id)),
                count(DISTINCT coalesce(p.content_key, p.id)) FILTER (WHERE s.completed = 1)
            FROM fill_a_pix_puzzles p LEFT JOIN progress_revisions s
                ON s.progress_key = 'fill-a-pix:' || coalesce(p.content_key, p.id)
            WHERE p.active = 1 OR p.definition IS NOT NULL
            UNION ALL
            SELECT 'slitherlink', count(DISTINCT coalesce(p.content_key, p.id)),
                count(DISTINCT coalesce(p.content_key, p.id)) FILTER (WHERE s.completed = 1)
            FROM slitherlink_puzzles p LEFT JOIN progress_revisions s
                ON s.progress_key = 'slitherlink:' || coalesce(p.content_key, p.id)
            """;
        using var reader = command.ExecuteReader();
        var result = new Dictionary<string, DashboardPuzzleCount>(StringComparer.Ordinal);
        while (reader.Read())
            result.Add(reader.GetString(0), new(reader.GetInt32(1), reader.GetInt32(2)));
        return result;
    }

    internal IReadOnlyList<DashboardCatalogCount> ReadDashboardCatalog()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT 'nonogram', 'webpbn', 'WebPBN', count(*), count(*) - count(s.puzzle_id),
                count(*) FILTER (WHERE s.completed = 1), 'collection'
                FROM catalog p LEFT JOIN puzzles d ON d.id = p.id
                LEFT JOIN progress_revisions s ON s.progress_key = d.progress_key
                WHERE p.active = 1 OR d.id IS NOT NULL
            UNION ALL
            SELECT 'nonogram', p.source, min(json_extract(p.definition, '$.metadata.sourceName')),
                count(*), count(*) - count(s.puzzle_id), count(*) FILTER (WHERE s.completed = 1), 'collection'
                FROM nonogram_collection_puzzles p LEFT JOIN progress_revisions s ON s.progress_key = p.id
                GROUP BY p.source
            UNION ALL
            SELECT 'hashi', coalesce(json_extract(p.metadata, '$.attribution.source'), 'bridges'),
                coalesce(min(json_extract(p.metadata, '$.attribution.sourceName')), 'Bridges'),
                count(*), count(*) - count(s.content_hash), count(*) FILTER (WHERE s.completed = 1),
                coalesce(json_extract(p.metadata, '$.attribution.sourceKind'),
                    CASE WHEN json_extract(p.metadata, '$.attribution') IS NULL THEN 'generated' ELSE 'collection' END)
                FROM hashi_puzzles p LEFT JOIN hashi_progress s USING (content_hash)
                GROUP BY json_extract(p.metadata, '$.attribution.source')
            UNION ALL
            SELECT 'fill-a-pix', p.source,
                CASE p.source WHEN 'janko' THEN 'Janko' WHEN 'grandgames' THEN 'GrandGames'
                    WHEN 'fillapixnet' THEN 'Fill-a-Pix.net' WHEN 'graycell' THEN 'GrayCell'
                    WHEN 'puzzle-team' THEN 'Puzzle Team' ELSE p.source END,
                count(DISTINCT coalesce(p.content_key, p.id)),
                count(DISTINCT coalesce(p.content_key, p.id)) FILTER (WHERE s.puzzle_id IS NULL),
                count(DISTINCT coalesce(p.content_key, p.id)) FILTER (WHERE s.completed = 1), 'collection'
                FROM fill_a_pix_puzzles p LEFT JOIN progress_revisions s ON s.progress_key = 'fill-a-pix:' || coalesce(p.content_key, p.id)
                WHERE p.active = 1 OR p.definition IS NOT NULL GROUP BY p.source
            UNION ALL
            SELECT 'slitherlink', p.source, min(p.source_name), count(DISTINCT p.content_key),
                count(DISTINCT p.content_key) FILTER (WHERE s.puzzle_id IS NULL),
                count(DISTINCT p.content_key) FILTER (WHERE s.completed = 1),
                CASE WHEN p.source = $loopy THEN 'generated' ELSE 'collection' END
                FROM slitherlink_puzzles p LEFT JOIN progress_revisions s ON s.progress_key = 'slitherlink:' || coalesce(p.content_key, p.id)
                GROUP BY p.source
            UNION ALL
            SELECT 'nurikabe', p.source, min(p.source_name), count(*), count(*) - count(s.puzzle_id),
                count(*) FILTER (WHERE s.completed = 1), p.source_kind
                FROM nurikabe_puzzles p LEFT JOIN nurikabe_progress s ON s.puzzle_id = p.id
                GROUP BY p.source, p.source_kind
            UNION ALL
            SELECT 'galaxies', p.source, min(p.source_name), count(*), count(*) - count(s.puzzle_id),
                count(*) FILTER (WHERE s.completed = 1), p.source_kind
                FROM galaxies_puzzles p LEFT JOIN galaxies_progress s ON s.puzzle_id = p.id
                GROUP BY p.source, p.source_kind
            UNION ALL
            SELECT p.game, p.source, min(p.source_name), count(*), count(*) - count(s.puzzle_id),
                count(*) FILTER (WHERE s.completed = 1), p.source_kind
                FROM placement_puzzles p LEFT JOIN placement_progress s ON s.puzzle_id = p.id
                GROUP BY p.game, p.source, p.source_kind
            UNION ALL
            SELECT 'link-a-pix', json_extract(a.value, '$.source'), min(json_extract(a.value, '$.sourceName')),
                count(DISTINCT p.id), count(DISTINCT p.id) FILTER (WHERE s.puzzle_id IS NULL),
                count(DISTINCT p.id) FILTER (WHERE s.completed = 1), 'collection'
                FROM link_a_pix_puzzles p LEFT JOIN link_a_pix_progress s ON s.puzzle_id = p.id,
                    json_each(p.metadata, '$.attributions') AS a
                GROUP BY json_extract(a.value, '$.source')
            UNION ALL
            SELECT p.game, json_extract(a.value, '$.source'), min(json_extract(a.value, '$.sourceName')),
                count(DISTINCT p.id), count(DISTINCT p.id) FILTER (WHERE s.puzzle_id IS NULL),
                count(DISTINCT p.id) FILTER (WHERE s.completed = 1),
                CASE WHEN json_extract(a.value, '$.cadence') = 'generated' THEN 'generated' ELSE 'collection' END
                FROM imported_grid_puzzles p LEFT JOIN imported_grid_progress s ON s.puzzle_id = p.id,
                    json_each(p.definition, '$.metadata.attributions') a
                GROUP BY p.game, json_extract(a.value, '$.source')
            ORDER BY 1, 3
            """;
        command.Parameters.AddWithValue("$loopy", LoopyGenerator.Source);
        using var reader = command.ExecuteReader();
        var catalog = new List<DashboardCatalogCount>();
        while (reader.Read())
            catalog.Add(new(reader.GetString(0), reader.GetString(1), reader.GetString(2),
                reader.GetInt32(3), reader.GetInt32(4), reader.GetInt32(5), reader.GetString(6)));
        return catalog;
    }
}
