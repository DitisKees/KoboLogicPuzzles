using Microsoft.Data.Sqlite;
using System.Text.Json;

namespace KoboLogicPuzzles.Server;

internal sealed record CatalogHistoryEvent(long Sequence, long At, string Game, string Source, string PuzzleId,
    string SourceId, string Event, string? Title, bool Playable, int CatalogDelta, int SourceDelta);
internal sealed record CatalogHistoryDay(string Day, int Added, int Attributions, int Removed, int Reactivated, int CatalogDelta, int SourceDelta);
internal sealed record RefreshHistoryDay(string Day, int Attempts, int Successful, int Failed, int Interrupted, int Processed, int Added, int Duplicates, int Rejected, int Inconclusive);
internal sealed record RefreshHistoryRow(long Sequence, string Feed, RefreshAttempt Attempt);
internal sealed record CatalogAvailability(string Game, string Source, int Archived, int Unavailable);

public sealed partial class PuzzleStore
{
    // All changes are recorded by triggers in the same transaction as the catalog
    // write. Migration seeds the baseline silently: no invented historical events.
    private static void InitializeCatalogHistory(SqliteCommand command)
    {
        command.CommandText = """
            ALTER TABLE catalog ADD COLUMN active INTEGER NOT NULL DEFAULT 1;
            ALTER TABLE catalog ADD COLUMN seen_revision INTEGER NOT NULL DEFAULT 0;
            INSERT INTO catalog(id,title,author,width,height,active)
                SELECT id, coalesce(json_extract(definition,'$.title'),''), coalesce(json_extract(definition,'$.author'),''),
                    json_extract(definition,'$.width'), json_extract(definition,'$.height'), 0
                FROM puzzles WHERE id NOT IN (SELECT id FROM catalog)
                    AND EXISTS(SELECT 1 FROM catalog_arrivals a WHERE a.puzzle_id='nonogram-webpbn-' || puzzles.id);
            CREATE TABLE catalog_source_state (
                game TEXT NOT NULL, source TEXT NOT NULL, puzzle_id TEXT NOT NULL, source_id TEXT NOT NULL,
                identity TEXT NOT NULL, title TEXT, active INTEGER NOT NULL, playable INTEGER NOT NULL,
                PRIMARY KEY(game, source, puzzle_id, source_id)
            ) WITHOUT ROWID;
            CREATE INDEX catalog_source_identity ON catalog_source_state(game, identity, playable);
            CREATE INDEX catalog_source_puzzle ON catalog_source_state(puzzle_id);
            CREATE TABLE catalog_source_events (
                sequence INTEGER PRIMARY KEY AUTOINCREMENT, at INTEGER NOT NULL,
                game TEXT NOT NULL, source TEXT NOT NULL, puzzle_id TEXT NOT NULL, source_id TEXT NOT NULL,
                event TEXT NOT NULL, title TEXT, playable INTEGER NOT NULL,
                catalog_delta INTEGER NOT NULL, source_delta INTEGER NOT NULL
            );
            CREATE INDEX catalog_source_events_at ON catalog_source_events(at, sequence);
            CREATE INDEX catalog_source_events_feed ON catalog_source_events(game, source, at);
            CREATE TABLE refresh_attempt_history (
                sequence INTEGER PRIMARY KEY AUTOINCREMENT, attempt_id TEXT NOT NULL UNIQUE,
                feed TEXT NOT NULL, started INTEGER NOT NULL, state TEXT NOT NULL
            );
            CREATE INDEX refresh_attempt_history_started ON refresh_attempt_history(started, sequence);
            """;
        command.ExecuteNonQuery();

        // Expressions use p for both the migration's existing rows and the row
        // inside a trigger. The identity follows the existing catalog dedup policy.
        var feeds = new (string Table, string Game, string Source, string Id, string SourceId, string Identity,
            string Title, string Active, string Playable, string Join)[]
        {
            ("catalog", "'nonogram'", "'webpbn'", "'nonogram-webpbn-' || p.id", "CAST(p.id AS TEXT)",
                "'nonogram-webpbn-' || p.id", "p.title", "p.active", "p.active OR EXISTS(SELECT 1 FROM puzzles d WHERE d.id=p.id)", ""),
            ("fill_a_pix_puzzles", "'fill-a-pix'", "p.source", "p.id", "p.id", "coalesce(p.content_key,p.id)",
                "p.title", "p.active", "p.active OR p.definition IS NOT NULL", ""),
            ("slitherlink_puzzles", "'slitherlink'", "p.source", "p.id", "p.id", "coalesce(p.content_key,p.id)", "p.title", "1", "1", ""),
            ("hashi_puzzles", "'hashi'", "coalesce(json_extract(p.metadata,'$.attribution.source'),'bridges')",
                "'hashi-local-' || p.content_hash", "coalesce(json_extract(p.metadata,'$.attribution.sourceId'),p.content_hash)",
                "p.content_hash", "json_extract(p.metadata,'$.attribution.title')", "1", "1", ""),
            ("nonogram_collection_puzzles", "'nonogram'", "p.source", "p.id", "p.id", "p.id", "json_extract(p.definition,'$.title')", "1", "1", ""),
            ("nurikabe_puzzles", "'nurikabe'", "p.source", "p.id", "p.id", "p.id", "p.title", "1", "1", ""),
            ("galaxies_puzzles", "'galaxies'", "p.source", "p.id", "p.id", "p.id", "p.title", "1", "1", ""),
            ("placement_puzzles", "p.game", "p.source", "p.id", "p.id", "p.id", "p.title", "1", "1", ""),
            ("link_a_pix_puzzles", "'link-a-pix'", "json_extract(a.value,'$.source')", "p.id",
                "coalesce(json_extract(a.value,'$.sourceId'),p.id)", "p.id", "json_extract(p.definition,'$.title')", "1", "1",
                ", json_each(p.metadata,'$.attributions') a"),
            ("imported_grid_puzzles", "p.game", "json_extract(a.value,'$.source')", "p.id",
                "coalesce(json_extract(a.value,'$.sourceId'),p.id)", "p.id", "json_extract(p.definition,'$.title')", "1", "1",
                ", json_each(p.definition,'$.metadata.attributions') a")
        };
        foreach (var f in feeds)
        {
            var key = f.Table == "hashi_puzzles" ? "content_hash" : "id";
            var insert = $"""
                INSERT INTO catalog_source_state(game,source,puzzle_id,source_id,identity,title,active,playable)
                SELECT {f.Game},{f.Source},{f.Id},{f.SourceId},{f.Identity},{f.Title},{f.Active},{f.Playable}
                FROM {f.Table} p {f.Join} WHERE {f.Source} IS NOT NULL
                """;
            const string upsert = """
                ON CONFLICT(game,source,puzzle_id,source_id) DO UPDATE SET
                    identity=excluded.identity, title=excluded.title, active=excluded.active, playable=excluded.playable
                WHERE identity<>excluded.identity OR active<>excluded.active OR playable<>excluded.playable OR title IS NOT excluded.title
                """;
            command.CommandText = insert + " " + upsert;
            command.ExecuteNonQuery();
            foreach (var operation in new[] { "INSERT", "UPDATE" })
            {
                command.CommandText = $"""
                    CREATE TRIGGER history_{f.Table}_{operation} AFTER {operation} ON {f.Table}
                    BEGIN
                        {insert} AND p.{key}=NEW.{key} {upsert};
                    END;
                    """;
                command.ExecuteNonQuery();
            }
        }
        command.CommandText = """
            CREATE TRIGGER history_cached_nonogram AFTER INSERT ON puzzles
            BEGIN
                UPDATE catalog_source_state SET playable=1 WHERE puzzle_id='nonogram-webpbn-' || NEW.id;
            END;
            CREATE TRIGGER history_attribution_insert AFTER INSERT ON catalog_source_state
            BEGIN
                INSERT INTO catalog_source_events(at,game,source,puzzle_id,source_id,event,title,playable,catalog_delta,source_delta)
                VALUES(unixepoch(),NEW.game,NEW.source,NEW.puzzle_id,NEW.source_id,
                    CASE WHEN EXISTS(SELECT 1 FROM catalog_source_state s WHERE s.game=NEW.game AND s.identity=NEW.identity
                        AND (s.source<>NEW.source OR s.puzzle_id<>NEW.puzzle_id OR s.source_id<>NEW.source_id))
                        THEN 'attribution added' ELSE 'added' END,NEW.title,NEW.playable,
                    CASE WHEN NEW.playable=1 AND (SELECT count(*) FROM catalog_source_state s
                        WHERE s.game=NEW.game AND s.identity=NEW.identity AND s.playable=1)=1 THEN 1 ELSE 0 END,NEW.active);
            END;
            CREATE TRIGGER history_attribution_update AFTER UPDATE ON catalog_source_state
            WHEN OLD.active<>NEW.active OR OLD.playable<>NEW.playable OR OLD.identity<>NEW.identity
            BEGIN
                INSERT INTO catalog_source_events(at,game,source,puzzle_id,source_id,event,title,playable,catalog_delta,source_delta)
                VALUES(unixepoch(),NEW.game,NEW.source,NEW.puzzle_id,NEW.source_id,
                    CASE WHEN OLD.active>NEW.active THEN 'removed' WHEN OLD.active<NEW.active THEN 'reactivated'
                         WHEN OLD.identity<>NEW.identity THEN 'identity resolved' ELSE 'cached' END,NEW.title,NEW.playable,
                    (CASE WHEN NEW.playable=1 AND (OLD.playable=0 OR OLD.identity<>NEW.identity) AND
                        (SELECT count(*) FROM catalog_source_state s WHERE s.game=NEW.game AND s.identity=NEW.identity AND s.playable=1)=1 THEN 1 ELSE 0 END)
                    -(CASE WHEN OLD.playable=1 AND (NEW.playable=0 OR OLD.identity<>NEW.identity) AND
                        NOT EXISTS(SELECT 1 FROM catalog_source_state s WHERE s.game=OLD.game AND s.identity=OLD.identity AND s.playable=1) THEN 1 ELSE 0 END),
                    NEW.active-OLD.active);
            END;
            """;
        command.ExecuteNonQuery();
    }

    internal IReadOnlyList<CatalogAvailability> ReadCatalogAvailability()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT game, source, count(DISTINCT puzzle_id) FILTER (WHERE playable=1),
                count(DISTINCT puzzle_id) FILTER (WHERE playable=0)
            FROM catalog_source_state WHERE active=0 GROUP BY game,source
            """;
        using var reader = command.ExecuteReader();
        var rows = new List<CatalogAvailability>();
        while (reader.Read()) rows.Add(new(reader.GetString(0),reader.GetString(1),reader.GetInt32(2),reader.GetInt32(3)));
        return rows;
    }

    private static void HistoryFilters(SqliteCommand command, long from, long to, string? game, string? source, string? status, long? before)
    {
        command.Parameters.AddWithValue("$from", from);
        command.Parameters.AddWithValue("$to", to);
        command.Parameters.AddWithValue("$game", (object?)game ?? DBNull.Value);
        command.Parameters.AddWithValue("$source", (object?)source ?? DBNull.Value);
        command.Parameters.AddWithValue("$status", (object?)status ?? DBNull.Value);
        command.Parameters.AddWithValue("$before", (object?)before ?? DBNull.Value);
    }

    internal IReadOnlyList<CatalogHistoryEvent> ReadCatalogHistory(long from, long to, string? game, string? source, string? status, long? before, int limit)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT sequence,at,game,source,puzzle_id,source_id,event,title,playable,catalog_delta,source_delta
            FROM catalog_source_events
            WHERE at >= $from AND at < $to AND ($game IS NULL OR game=$game)
                AND ($source IS NULL OR source=$source) AND ($status IS NULL OR event=$status)
                AND ($before IS NULL OR sequence<$before)
            ORDER BY sequence DESC LIMIT $limit
            """;
        HistoryFilters(command,from,to,game,source,status,before);
        command.Parameters.AddWithValue("$limit",limit);
        using var r=command.ExecuteReader();
        var rows=new List<CatalogHistoryEvent>();
        while(r.Read()) rows.Add(new(r.GetInt64(0),r.GetInt64(1),r.GetString(2),r.GetString(3),r.GetString(4),
            r.GetString(5),r.GetString(6),r.IsDBNull(7)?null:r.GetString(7),r.GetBoolean(8),r.GetInt32(9),r.GetInt32(10)));
        return rows;
    }

    internal IReadOnlyList<CatalogHistoryDay> ReadCatalogHistoryDays(DateOnly from, DateOnly to, TimeZoneInfo zone, string? game, string? source, string? status)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        // Aggregate in SQL by local day boundaries (including DST), without reading all events.
        command.CommandText = """
            SELECT count(*) FILTER(WHERE event='added'), count(*) FILTER(WHERE event='attribution added'),
                count(*) FILTER(WHERE event='removed'), count(*) FILTER(WHERE event='reactivated'),
                coalesce(sum(catalog_delta),0),coalesce(sum(source_delta),0)
            FROM catalog_source_events
            WHERE at >= $from AND at < $to AND ($game IS NULL OR game=$game)
                AND ($source IS NULL OR source=$source) AND ($status IS NULL OR event=$status)
            """;
        HistoryFilters(command,0,0,game,source,status,null);
        var rows=new List<CatalogHistoryDay>();
        for(var day=from; day<=to; day=day.AddDays(1))
        {
            command.Parameters["$from"].Value=ArrivalMidnight(day,zone);
            command.Parameters["$to"].Value=ArrivalMidnight(day.AddDays(1),zone);
            using var r=command.ExecuteReader();
            r.Read();
            rows.Add(new(day.ToString("yyyy-MM-dd",System.Globalization.CultureInfo.InvariantCulture),r.GetInt32(0),r.GetInt32(1),
                r.GetInt32(2),r.GetInt32(3),r.GetInt32(4),r.GetInt32(5)));
        }
        return rows;
    }

    internal IReadOnlyList<RefreshHistoryRow> ReadRefreshHistory(long from,long to,string? game,string? source,string? status,long? before,int limit,
        IReadOnlyDictionary<string,RefreshAttempt> current)
    {
        using var connection=Open();
        using var command=connection.CreateCommand();
        command.CommandText="""
            SELECT sequence,feed,state FROM refresh_attempt_history
            WHERE started >= $from AND started < $to AND ($before IS NULL OR sequence<$before)
                AND ($game IS NULL OR substr(feed,1,instr(feed,'/')-1)=$game)
                AND ($source IS NULL OR substr(feed,instr(feed,'/')+1,length($source)+1)=$source || '/')
            ORDER BY sequence DESC
            """;
        HistoryFilters(command,from,to,game,source,status,before);
        using var r=command.ExecuteReader();
        var rows=new List<RefreshHistoryRow>();
        while(r.Read() && rows.Count<limit)
        {
            var feed=r.GetString(1);
            if(JsonSerializer.Deserialize<RefreshAttempt>(r.GetString(2),Json) is not { } attempt) continue;
            if(attempt.State=="running" && (!current.TryGetValue(feed,out var active) || active.AttemptId!=attempt.AttemptId || active.State!="running"))
                attempt=attempt with { State="interrupted" };
            if(status is not null && attempt.State!=status) continue;
            rows.Add(new(r.GetInt64(0),feed,attempt));
        }
        return rows;
    }
}
