using Microsoft.Data.Sqlite;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal sealed record DashboardArrivalDay(string Day, string Game, string Source, string SourceName, string SourceKind, int Count);
internal sealed record DashboardArrival(string Id, long FirstSeen, string? Title, int Width, int Height,
    string? Difficulty, string? Solvability, string? Tiling, string? SourceUrl,
    PuzzleTitleTranslations? TitleTranslations = null)
{
    public long Sequence { get; init; }
}

public sealed partial class PuzzleStore
{
    // One row per currently available catalog entry. For multi-attribution entries
    // use the primary attribution only, so adding an attribution cannot inflate totals.
    // Unknown historical timestamps are deliberately not assigned to a day.
    private const string ArrivalQuery = """
        WITH arrivals AS MATERIALIZED (
            SELECT puzzle_id, first_seen, sequence FROM catalog_arrivals
            WHERE first_seen >= $from AND first_seen < $to
        ), entries AS (
            SELECT a.puzzle_id id, a.first_seen, a.sequence, 'nonogram' game, 'webpbn' source, 'WebPBN' source_name,
                'collection' kind, p.title, p.width, p.height, NULL difficulty, NULL solvability, NULL tiling,
                'https://webpbn.com/play.cgi?id=' || p.id source_url
            FROM arrivals a CROSS JOIN catalog p ON p.id = CAST(substr(a.puzzle_id, 17) AS INTEGER) AND a.puzzle_id = 'nonogram-webpbn-' || p.id
            WHERE p.active = 1 OR EXISTS (SELECT 1 FROM puzzles d WHERE d.id = p.id)
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'nonogram', p.source,
                json_extract(p.definition, '$.metadata.sourceName'), 'collection', json_extract(p.definition, '$.title'),
                p.width, p.height, json_extract(p.definition, '$.metadata.difficulty'),
                json_extract(p.definition, '$.metadata.solvability'), NULL, json_extract(p.definition, '$.metadata.sourceUrl')
            FROM arrivals a CROSS JOIN nonogram_collection_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'hashi', coalesce(json_extract(p.metadata, '$.attribution.source'), 'bridges'),
                coalesce(json_extract(p.metadata, '$.attribution.sourceName'), 'Bridges'),
                coalesce(json_extract(p.metadata, '$.attribution.sourceKind'),
                    CASE WHEN json_extract(p.metadata, '$.attribution') IS NULL THEN 'generated' ELSE 'collection' END),
                json_extract(p.metadata, '$.attribution.title'), p.width, p.height,
                json_extract(p.metadata, '$.difficulty'), json_extract(p.metadata, '$.solvability'), NULL,
                json_extract(p.metadata, '$.attribution.sourceUrl')
            FROM arrivals a CROSS JOIN hashi_puzzles p ON p.content_hash = substr(a.puzzle_id, 13) AND a.puzzle_id = 'hashi-local-' || p.content_hash
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'fill-a-pix', p.source,
                CASE p.source WHEN 'janko' THEN 'Janko' WHEN 'grandgames' THEN 'GrandGames'
                    WHEN 'fillapixnet' THEN 'Fill-a-Pix.net' WHEN 'graycell' THEN 'GrayCell'
                    WHEN 'puzzle-team' THEN 'Puzzle Team' ELSE p.source END,
                'collection', p.title, p.width, p.height, json_extract(p.metadata, '$.difficulty'),
                json_extract(p.metadata, '$.solvability'), NULL, json_extract(p.metadata, '$.sourceUrl')
            FROM arrivals a CROSS JOIN fill_a_pix_puzzles p ON p.id = a.puzzle_id WHERE p.active = 1 OR p.definition IS NOT NULL
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'slitherlink', p.source, p.source_name,
                CASE WHEN p.source = $loopy THEN 'generated' ELSE 'collection' END,
                p.title, p.width, p.height, p.difficulty, json_extract(p.metadata, '$.solvability'), p.tiling,
                json_extract(p.metadata, '$.sourceUrl')
            FROM arrivals a CROSS JOIN slitherlink_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'nurikabe', p.source, p.source_name, p.source_kind,
                p.title, p.width, p.height, p.difficulty, p.solvability, NULL, json_extract(p.metadata, '$.sourceUrl')
            FROM arrivals a CROSS JOIN nurikabe_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'galaxies', p.source, p.source_name, p.source_kind,
                p.title, p.width, p.height, p.difficulty, p.solvability, NULL, json_extract(p.metadata, '$.sourceUrl')
            FROM arrivals a CROSS JOIN galaxies_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, p.game, p.source, p.source_name, p.source_kind,
                p.title, p.width, p.height, p.difficulty, p.solvability, NULL, json_extract(p.metadata, '$.sourceUrl')
            FROM arrivals a CROSS JOIN placement_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, 'link-a-pix',
                json_extract(p.metadata, '$.attributions[0].source'), json_extract(p.metadata, '$.attributions[0].sourceName'),
                'collection', json_extract(p.definition, '$.title'), p.width, p.height, p.difficulty, p.solvability, NULL,
                json_extract(p.metadata, '$.attributions[0].sourceUrl')
            FROM arrivals a CROSS JOIN link_a_pix_puzzles p ON p.id = a.puzzle_id
            UNION ALL
            SELECT a.puzzle_id, a.first_seen, a.sequence, p.game,
                json_extract(p.definition, '$.metadata.attributions[0].source'),
                json_extract(p.definition, '$.metadata.attributions[0].sourceName'),
                CASE WHEN json_extract(p.definition, '$.metadata.attributions[0].cadence') = 'generated' THEN 'generated' ELSE 'collection' END,
                json_extract(p.definition, '$.title'), p.width, p.height, json_extract(p.definition, '$.metadata.difficulty'),
                json_extract(p.definition, '$.metadata.solvability'), NULL, json_extract(p.definition, '$.metadata.attributions[0].sourceUrl')
            FROM arrivals a CROSS JOIN imported_grid_puzzles p ON p.id = a.puzzle_id
        ), activity AS (
            SELECT id, first_seen, sequence, game,
                CASE WHEN source = 'wikimedia-tentaisho' THEN 'wikimedia-commons'
                     WHEN kind = 'generated' AND source = 'local' THEN 'kobo-logic-puzzles'
                     ELSE coalesce(source, 'unknown') END publisher,
                coalesce(source_name, source, 'Unknown source') source_name, kind,
                title, width, height, difficulty, solvability, tiling, source_url
            FROM entries WHERE first_seen >= $from AND first_seen < $to
        )
        """;

    internal static long ArrivalMidnight(DateOnly day, TimeZoneInfo zone)
    {
        var local = day.ToDateTime(TimeOnly.MinValue);
        // Some time zones advance clocks at midnight.
        while (zone.IsInvalidTime(local)) local = local.AddMinutes(1);
        // In a repeated midnight choose the first occurrence of the day.
        var offset = zone.IsAmbiguousTime(local) ? zone.GetAmbiguousTimeOffsets(local).Max() : zone.GetUtcOffset(local);
        return new DateTimeOffset(local, offset).ToUnixTimeSeconds();
    }

    private static void ConfigureArrivalQuery(SqliteCommand command, DateOnly from, DateOnly to, TimeZoneInfo zone)
    {
        command.Parameters.AddWithValue("$from", ArrivalMidnight(from, zone));
        command.Parameters.AddWithValue("$to", ArrivalMidnight(to.AddDays(1), zone));
        command.Parameters.AddWithValue("$loopy", LoopyGenerator.Source);
    }

    internal IReadOnlyList<DashboardArrivalDay> ReadDashboardArrivalDays(DateOnly from, DateOnly to, TimeZoneInfo zone)
    {
        using var connection = Open();
        connection.CreateFunction<long, string>("arrival_day", value =>
            DateOnly.FromDateTime(TimeZoneInfo.ConvertTime(DateTimeOffset.FromUnixTimeSeconds(value), zone).DateTime)
                .ToString("yyyy-MM-dd", System.Globalization.CultureInfo.InvariantCulture), isDeterministic: true);
        using var command = connection.CreateCommand();
        ConfigureArrivalQuery(command, from, to, zone);
        command.CommandText = ArrivalQuery + "\n" + """
            SELECT arrival_day(first_seen), game, publisher, min(source_name), kind, count(*)
            FROM activity GROUP BY 1, 2, 3, 5 ORDER BY 1 DESC, 3, 2, 5
            """;
        using var reader = command.ExecuteReader();
        var result = new List<DashboardArrivalDay>();
        while (reader.Read())
            result.Add(new(reader.GetString(0), reader.GetString(1), reader.GetString(2), reader.GetString(3),
                reader.GetString(4), reader.GetInt32(5)));
        return result;
    }

    internal IReadOnlyList<DashboardArrival> ReadDashboardArrivals(DateOnly day, TimeZoneInfo zone,
        string game, string source, string kind, long? before, int limit)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        ConfigureArrivalQuery(command, day, day, zone);
        command.Parameters.AddWithValue("$game", game);
        command.Parameters.AddWithValue("$source", source);
        command.Parameters.AddWithValue("$kind", kind);
        command.Parameters.AddWithValue("$before", (object?)before ?? DBNull.Value);
        command.Parameters.AddWithValue("$limit", limit);
        command.CommandText = ArrivalQuery + "\n" + """
            SELECT id, first_seen, title, width, height, difficulty, solvability, tiling, source_url, sequence
            FROM activity WHERE game = $game AND publisher = $source AND kind = $kind
                AND ($before IS NULL OR sequence < $before)
            ORDER BY sequence DESC LIMIT $limit
            """;
        var result = new List<DashboardArrival>();
        using (var reader = command.ExecuteReader())
        {
            string? Optional(int index) => reader.IsDBNull(index) ? null : reader.GetString(index);
            while (reader.Read())
                result.Add(new(reader.GetString(0), reader.GetInt64(1), Optional(2), reader.GetInt32(3),
                    reader.GetInt32(4), Optional(5), Optional(6), Optional(7), Optional(8)) { Sequence = reader.GetInt64(9) });
        }
        var translations = ReadTitleTranslations(result.Select(row => row.Id));
        return result.Select(row => row with { TitleTranslations = translations.GetValueOrDefault(row.Id) }).ToArray();
    }
}
