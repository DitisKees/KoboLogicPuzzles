using Microsoft.Data.Sqlite;
using System.Security.Cryptography;
using System.Text.Json;

namespace KoboLogicPuzzles.Server;

internal sealed record DuplicateCount(string Game, int Entries, int Compared, int Unique, int DuplicateEntries, int Groups, int TransformedGroups);
internal sealed record DuplicateSource(string Source, int Entries, int Compared, int Exclusive, int Shared);
internal sealed record DuplicateOverlap(string First, string Second, int Shared);
internal sealed record DuplicateGroup(string Game, string Key, int Entries, int Sources, int ExactVariants, string? Title, int Width, int Height);
internal sealed record DuplicateMember(string PuzzleId, string Source, string SourceId, string? Title, string? Url, int Width, int Height,
    bool Active, bool Playable, string Status, long? FirstSeen, string ExactKey, long? DetectedAt, PuzzleTitleTranslations? TitleTranslations = null);
internal sealed record DuplicateDay(string Day, int Unique, int Duplicates, int Transformed);

public sealed partial class PuzzleStore
{
    // Hash only puzzle rules, never title, publisher or solution. The canonical
    // symmetry key is informational; it does not change catalog/progress identities.
    internal static string? DuplicateSymmetry(string game, string? definition)
    {
        if (definition is null || game is not ("nonogram" or "fill-a-pix" or "nurikabe" or "hashi" or "galaxies" or "link-a-pix" or "shikaku" or "akari" or "masyu" or "fillomino")) return null;
        using var doc = JsonDocument.Parse(definition);
        var root = doc.RootElement;
        var width = root.GetProperty("width").GetInt32();
        var height = root.GetProperty("height").GetInt32();
        var keys = new List<string>(8);
        if (game == "nonogram")
        {
            var rows = root.GetProperty("rowClues").Deserialize<int[][]>(Json)!;
            var cols = root.GetProperty("columnClues").Deserialize<int[][]>(Json)!;
            foreach (var transpose in new[] { false, true })
            foreach (var flipX in new[] { false, true })
            foreach (var flipY in new[] { false, true })
            {
                var r = transpose ? cols : rows;
                var c = transpose ? rows : cols;
                var rr = (flipY ? r.Reverse() : r).Select(line => flipX ? line.Reverse().ToArray() : line).ToArray();
                var cc = (flipX ? c.Reverse() : c).Select(line => flipY ? line.Reverse().ToArray() : line).ToArray();
                keys.Add(ProgressIdentity.Nonogram(transpose ? height : width, transpose ? width : height, rr, cc));
            }
        }
        else if (game is "hashi" or "galaxies" or "link-a-pix")
        {
            var property = game == "hashi" ? "islands" : game == "galaxies" ? "centers" : "clues";
            var points = root.GetProperty(property).EnumerateArray().Select(p =>
            {
                if (game == "link-a-pix")
                {
                    var cell = p.GetProperty("cell").GetInt32();
                    return (X:cell % width,Y:cell / width,Value:p.GetProperty("length").GetRawText() + ":" +
                        (p.TryGetProperty("color",out var color) ? color.GetRawText() : ""));
                }
                return (X:p.GetProperty("x").GetInt32(),Y:p.GetProperty("y").GetInt32(),
                    Value:p.GetProperty(game == "hashi" ? "clue" : "black").GetRawText());
            }).ToArray();
            foreach (var transpose in new[] { false, true })
            foreach (var flipX in new[] { false, true })
            foreach (var flipY in new[] { false, true })
            {
                var w=transpose?height:width;
                var h=transpose?width:height;
                var maxX=game=="galaxies"?2*w:w-1;
                var maxY=game=="galaxies"?2*h:h-1;
                var transformed=points.Select(p =>
                {
                    var x=transpose?p.Y:p.X;
                    var y=transpose?p.X:p.Y;
                    return new { X=flipX?maxX-x:x, Y=flipY?maxY-y:y, p.Value };
                }).OrderBy(p=>p.Y).ThenBy(p=>p.X).ThenBy(p=>p.Value,StringComparer.Ordinal).ToArray();
                keys.Add(Convert.ToHexStringLower(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes<object[]>([game,w,h,transformed]))));
            }
        }
        else
        {
            var clues = root.GetProperty("clues").Deserialize<int?[]>(Json)!;
            if ((long)width * height != clues.Length) return null;
            foreach (var transpose in new[] { false, true })
            foreach (var flipX in new[] { false, true })
            foreach (var flipY in new[] { false, true })
            {
                var w = transpose ? height : width;
                var h = transpose ? width : height;
                var transformed = new int?[clues.Length];
                for (var y = 0; y < height; y++)
                for (var x = 0; x < width; x++)
                {
                    var nx = transpose ? y : x;
                    var ny = transpose ? x : y;
                    if (flipX) nx = w - nx - 1;
                    if (flipY) ny = h - ny - 1;
                    transformed[ny*w+nx] = clues[y*width+x];
                }
                keys.Add(Convert.ToHexStringLower(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes<object[]>([game,w,h,transformed]))));
            }
        }
        return keys.Order(StringComparer.Ordinal).First();
    }

    private static void InitializeDuplicates(SqliteCommand command)
    {
        command.CommandText = """
            CREATE TABLE duplicate_boards(
                puzzle_id TEXT PRIMARY KEY, game TEXT NOT NULL, width INTEGER NOT NULL, height INTEGER NOT NULL,
                exact_key TEXT, symmetry_key TEXT, primary_source TEXT, primary_source_id TEXT, url TEXT
            ) WITHOUT ROWID;
            CREATE INDEX duplicate_boards_exact ON duplicate_boards(game,exact_key);
            CREATE INDEX duplicate_boards_symmetry ON duplicate_boards(game,symmetry_key);
            CREATE TABLE duplicate_publication_metadata(
                game TEXT NOT NULL, source TEXT NOT NULL, puzzle_id TEXT NOT NULL, source_id TEXT NOT NULL,
                url TEXT, PRIMARY KEY(game,source,puzzle_id,source_id)
            ) WITHOUT ROWID;
            CREATE TABLE duplicate_discoveries(
                sequence INTEGER PRIMARY KEY AUTOINCREMENT, game TEXT NOT NULL, source TEXT NOT NULL,
                puzzle_id TEXT NOT NULL, source_id TEXT NOT NULL, exact_key TEXT NOT NULL, symmetry_key TEXT,
                at INTEGER, kind TEXT NOT NULL, UNIQUE(game,source,puzzle_id,source_id)
            );
            CREATE INDEX duplicate_discoveries_at ON duplicate_discoveries(at);
            CREATE INDEX duplicate_discoveries_exact ON duplicate_discoveries(game,exact_key);
            CREATE INDEX duplicate_discoveries_symmetry ON duplicate_discoveries(game,symmetry_key);
            """;
        command.ExecuteNonQuery();
        // Board facts are maintained with the authoritative data. No expensive
        // definition scans on dashboard polling; only a newly cached board is hashed.
        var feeds = new (string Table,string Id,string Game,string Exact,string Definition,string Source,string SourceId,string Url,string RowKey,string Join)[]
        {
            ("catalog","'nonogram-webpbn-'||p.id","'nonogram'","d.progress_key","d.definition","'webpbn'","CAST(p.id AS TEXT)","'https://webpbn.com/play.cgi?id='||p.id","id","LEFT JOIN puzzles d ON d.id=p.id"),
            ("puzzles","'nonogram-webpbn-'||p.id","'nonogram'","p.progress_key","p.definition","'webpbn'","CAST(p.id AS TEXT)","'https://webpbn.com/play.cgi?id='||p.id","id",""),
            ("nonogram_collection_puzzles","p.id","'nonogram'","p.id","p.definition","p.source","json_extract(p.definition,'$.metadata.sourceId')","json_extract(p.definition,'$.metadata.sourceUrl')","id",""),
            ("fill_a_pix_puzzles","p.id","'fill-a-pix'","p.content_key","p.definition","p.source","p.id","json_extract(p.metadata,'$.sourceUrl')","id",""),
            ("slitherlink_puzzles","p.id","'slitherlink'","p.content_key","NULL","p.source","json_extract(p.metadata,'$.sourceId')","json_extract(p.metadata,'$.sourceUrl')","id",""),
            ("hashi_puzzles","'hashi-local-'||p.content_hash","'hashi'","p.content_hash","json_object('width',p.width,'height',p.height,'islands',json(p.islands))","coalesce(json_extract(p.metadata,'$.attribution.source'),'bridges')","json_extract(p.metadata,'$.attribution.sourceId')","json_extract(p.metadata,'$.attribution.sourceUrl')","content_hash",""),
            ("nurikabe_puzzles","p.id","'nurikabe'","p.id","p.definition","p.source","json_extract(p.metadata,'$.sourceId')","json_extract(p.metadata,'$.sourceUrl')","id",""),
            ("galaxies_puzzles","p.id","'galaxies'","p.id","p.definition","p.source","json_extract(p.metadata,'$.sourceId')","json_extract(p.metadata,'$.sourceUrl')","id",""),
            ("placement_puzzles","p.id","p.game","p.id","NULL","p.source","json_extract(p.metadata,'$.sourceId')","json_extract(p.metadata,'$.sourceUrl')","id",""),
            ("link_a_pix_puzzles","p.id","'link-a-pix'","p.id","p.definition","NULL","NULL","NULL","id",""),
            ("imported_grid_puzzles","p.id","p.game","p.id","p.definition","NULL","NULL","NULL","id","")
        };
        foreach(var f in feeds)
        {
            var w=f.Table=="puzzles"?"json_extract(p.definition,'$.width')":"p.width";
            var h=f.Table=="puzzles"?"json_extract(p.definition,'$.height')":"p.height";
            var select=$"""
                INSERT INTO duplicate_boards(puzzle_id,game,width,height,exact_key,symmetry_key,primary_source,primary_source_id,url)
                SELECT {f.Id},{f.Game},{w},{h},{f.Exact},duplicate_symmetry({f.Game},{f.Definition}),{f.Source},{f.SourceId},{f.Url}
                FROM {f.Table} p {f.Join} WHERE 1
                """;
            const string update="""
                ON CONFLICT(puzzle_id) DO UPDATE SET width=excluded.width,height=excluded.height,
                    exact_key=coalesce(excluded.exact_key,duplicate_boards.exact_key),
                    symmetry_key=coalesce(excluded.symmetry_key,duplicate_boards.symmetry_key),
                    primary_source=excluded.primary_source,primary_source_id=excluded.primary_source_id,url=excluded.url
                """;
            command.CommandText=select+" "+update;
            command.ExecuteNonQuery();
            // The definitions of stored boards are immutable; caching is the only
            // operation that resolves an unknown key. Avoid rehashing on metadata refresh.
            foreach(var op in new[]{"INSERT","UPDATE"})
            {
                if(op=="UPDATE" && f.Table!="fill_a_pix_puzzles") continue;
                var when=op=="UPDATE"?"WHEN OLD.definition IS NULL AND NEW.definition IS NOT NULL":"";
                command.CommandText=$"""
                    CREATE TRIGGER duplicate_{f.Table}_{op} AFTER {op} ON {f.Table} {when}
                    BEGIN {select} AND p.{f.RowKey}=NEW.{f.RowKey} {update}; END;
                    """;
                command.ExecuteNonQuery();
            }
        }
        command.CommandText="""
            CREATE VIEW duplicate_members AS
            SELECT s.game,s.source,s.puzzle_id,s.source_id,
                CASE WHEN s.source=b.primary_source AND s.source_id=s.puzzle_id
                    THEN coalesce(b.primary_source_id,s.source_id) ELSE s.source_id END publication_id,
                coalesce((SELECT json_extract(a.value,'$.title') FROM link_a_pix_puzzles p,json_each(p.metadata,'$.attributions') a
                        WHERE p.id=s.puzzle_id AND json_extract(a.value,'$.source')=s.source AND json_extract(a.value,'$.sourceId')=s.source_id LIMIT 1),s.title) title,
                s.active,s.playable,b.width,b.height,b.exact_key,b.symmetry_key,
                coalesce(m.url, CASE WHEN s.source=b.primary_source AND
                    (s.source_id=s.puzzle_id OR s.source_id=b.primary_source_id) THEN b.url END,
                    (SELECT json_extract(a.value,'$.sourceUrl') FROM link_a_pix_puzzles p,json_each(p.metadata,'$.attributions') a
                        WHERE p.id=s.puzzle_id AND json_extract(a.value,'$.source')=s.source AND json_extract(a.value,'$.sourceId')=s.source_id LIMIT 1),
                    (SELECT json_extract(a.value,'$.sourceUrl') FROM imported_grid_puzzles p,json_each(p.definition,'$.metadata.attributions') a
                        WHERE p.id=s.puzzle_id AND json_extract(a.value,'$.source')=s.source AND json_extract(a.value,'$.sourceId')=s.source_id LIMIT 1)) url
            FROM catalog_source_state s JOIN duplicate_boards b ON b.puzzle_id=s.puzzle_id
            LEFT JOIN duplicate_publication_metadata m ON m.game=s.game AND m.source=s.source AND m.puzzle_id=s.puzzle_id AND m.source_id=s.source_id;
            INSERT INTO duplicate_discoveries(game,source,puzzle_id,source_id,exact_key,symmetry_key,at,kind)
                SELECT game,source,puzzle_id,source_id,exact_key,symmetry_key,NULL,'baseline'
                FROM duplicate_members WHERE exact_key IS NOT NULL;
            """;
        command.ExecuteNonQuery();
        // A persistent observation for every known source entry. The unique key
        // prevents repeated scans or reactivations from repeating a discovery.
        const string observe="""
            INSERT INTO duplicate_discoveries(game,source,puzzle_id,source_id,exact_key,symmetry_key,at,kind)
                SELECT m.game,m.source,m.puzzle_id,m.source_id,m.exact_key,m.symmetry_key,unixepoch(),
                    CASE WHEN EXISTS(SELECT 1 FROM duplicate_discoveries d WHERE d.game=m.game AND d.exact_key=m.exact_key) THEN 'duplicate'
                         WHEN m.symmetry_key IS NOT NULL AND EXISTS(SELECT 1 FROM duplicate_discoveries d WHERE d.game=m.game AND d.symmetry_key=m.symmetry_key) THEN 'transformed'
                         ELSE 'unique' END
                FROM duplicate_members m WHERE m.exact_key IS NOT NULL AND
                """;
        foreach(var (table,op,condition) in new[]{
            ("catalog_source_state","INSERT","m.puzzle_id=NEW.puzzle_id AND m.source=NEW.source AND m.source_id=NEW.source_id"),
            ("duplicate_boards","INSERT","m.puzzle_id=NEW.puzzle_id"),
            ("duplicate_boards","UPDATE","m.puzzle_id=NEW.puzzle_id AND OLD.exact_key IS NULL")})
        {
            command.CommandText=$"""
                CREATE TRIGGER duplicate_observe_{table}_{op} AFTER {op} ON {table}
                BEGIN {observe} {condition} ON CONFLICT(game,source,puzzle_id,source_id) DO NOTHING; END;
                """;
            command.ExecuteNonQuery();
        }
    }

    // Existing importers deliberately keep the first stored definition. A second
    // publisher is therefore an attribution, not an overwrite or a new board.
    private static void RememberDuplicatePublication(SqliteCommand command,string id,string? source,string? sourceId,string? title,string? url)
    {
        if(string.IsNullOrEmpty(source)||string.IsNullOrEmpty(sourceId)) return;
        command.Parameters.Clear();
        command.CommandText="""
            INSERT INTO catalog_source_state(game,source,puzzle_id,source_id,identity,title,active,playable)
            SELECT s.game,$source,s.puzzle_id,$sourceId,s.identity,$title,1,1
            FROM catalog_source_state s WHERE s.puzzle_id=$id
                AND NOT EXISTS(SELECT 1 FROM duplicate_members m WHERE m.puzzle_id=$id AND m.source=$source AND m.publication_id=$sourceId)
            LIMIT 1;
            INSERT INTO duplicate_publication_metadata(game,source,puzzle_id,source_id,url)
            SELECT game,$source,puzzle_id,$sourceId,$url FROM catalog_source_state
                WHERE puzzle_id=$id AND source=$source AND source_id=$sourceId
            ON CONFLICT(game,source,puzzle_id,source_id) DO NOTHING;
            """;
        command.Parameters.AddWithValue("$id",id);
        command.Parameters.AddWithValue("$source",source);
        command.Parameters.AddWithValue("$sourceId",sourceId);
        command.Parameters.AddWithValue("$title",(object?)title??DBNull.Value);
        command.Parameters.AddWithValue("$url",(object?)url??DBNull.Value);
        command.ExecuteNonQuery();
    }

    private static void DuplicateParameters(SqliteCommand command,string? game,string? source,string? other,string? search,bool archived)
    {
        command.Parameters.AddWithValue("$game",(object?)game??DBNull.Value);
        command.Parameters.AddWithValue("$source",(object?)source??DBNull.Value);
        command.Parameters.AddWithValue("$other",(object?)other??DBNull.Value);
        command.Parameters.AddWithValue("$search",(object?)search??DBNull.Value);
        command.Parameters.AddWithValue("$archived",archived);
    }

    private const string DuplicateScope="""
        WITH members AS (
            SELECT game,source,puzzle_id,source_id,publication_id,title,active,playable,width,height,exact_key,symmetry_key,url FROM duplicate_members WHERE ($game IS NULL OR game=$game) AND ($archived=1 OR active=1)
        )
        """;

    internal object ReadDuplicateOverview(string? game,bool archived)
    {
        using var connection=Open();
        using var command=connection.CreateCommand();
        DuplicateParameters(command,game,null,null,null,archived);
        command.CommandText=DuplicateScope+"""
            , exact_groups AS (SELECT game,exact_key,count(*) n FROM members WHERE exact_key IS NOT NULL GROUP BY game,exact_key),
            symmetry_groups AS (SELECT game,symmetry_key FROM members WHERE symmetry_key IS NOT NULL GROUP BY game,symmetry_key HAVING count(DISTINCT exact_key)>1)
            SELECT m.game,count(*),count(m.exact_key),count(DISTINCT m.exact_key),
                count(m.exact_key)-count(DISTINCT m.exact_key),
                (SELECT count(*) FROM exact_groups g WHERE g.game=m.game AND n>1),
                (SELECT count(*) FROM symmetry_groups g WHERE g.game=m.game)
            FROM members m GROUP BY m.game ORDER BY m.game
            """;
        var games=new List<DuplicateCount>();
        using(var r=command.ExecuteReader())
            while(r.Read()) games.Add(new(r.GetString(0),r.GetInt32(1),r.GetInt32(2),r.GetInt32(3),r.GetInt32(4),r.GetInt32(5),r.GetInt32(6)));
        command.CommandText=DuplicateScope+"""
            , keys AS (SELECT game,exact_key,count(DISTINCT source) n FROM members WHERE exact_key IS NOT NULL GROUP BY game,exact_key),
            source_keys AS (SELECT DISTINCT game,source,exact_key FROM members WHERE exact_key IS NOT NULL),
            contributions AS (SELECT s.source,count(*) FILTER(WHERE k.n=1) exclusive,count(*) FILTER(WHERE k.n>1) shared
                FROM source_keys s JOIN keys k USING(game,exact_key) GROUP BY s.source)
            SELECT m.source,count(*),count(m.exact_key),coalesce(c.exclusive,0),coalesce(c.shared,0)
            FROM members m LEFT JOIN contributions c ON c.source=m.source GROUP BY m.source ORDER BY m.source
            """;
        var sources=new List<DuplicateSource>();
        using(var r=command.ExecuteReader())
            while(r.Read()) sources.Add(new(r.GetString(0),r.GetInt32(1),r.GetInt32(2),r.GetInt32(3),r.GetInt32(4)));
        command.CommandText=DuplicateScope+"""
            , keys AS MATERIALIZED (SELECT DISTINCT game,source,exact_key FROM members WHERE exact_key IS NOT NULL)
            SELECT a.source,b.source,count(*) FROM keys a JOIN keys b ON a.game=b.game AND a.exact_key=b.exact_key AND a.source<b.source
            GROUP BY a.source,b.source ORDER BY a.source,b.source
            """;
        var overlaps=new List<DuplicateOverlap>();
        using(var r=command.ExecuteReader())
            while(r.Read()) overlaps.Add(new(r.GetString(0),r.GetString(1),r.GetInt32(2)));
        return new { Games=games,Sources=sources,Overlaps=overlaps };
    }

    internal IReadOnlyList<DuplicateGroup> ReadDuplicateGroups(string? game,string? source,string? other,string? search,bool archived,bool transformed,
        string? afterGame,string? afterKey,int limit)
    {
        using var connection=Open();
        using var command=connection.CreateCommand();
        DuplicateParameters(command,game,source,other,search,archived);
        command.Parameters.AddWithValue("$afterGame",(object?)afterGame??DBNull.Value);
        command.Parameters.AddWithValue("$afterKey",(object?)afterKey??DBNull.Value);
        command.Parameters.AddWithValue("$limit",limit);
        var key=transformed?"symmetry_key":"exact_key";
        var having=transformed?"count(DISTINCT exact_key)>1":"count(*)>1";
        command.CommandText=DuplicateScope+$"""
            SELECT game,{key},count(*),count(DISTINCT source),count(DISTINCT exact_key),min(title),min(width),min(height)
            FROM members WHERE {key} IS NOT NULL
            GROUP BY game,{key} HAVING {having}
                AND ($source IS NULL OR count(*) FILTER(WHERE source=$source)>0)
                AND ($other IS NULL OR count(*) FILTER(WHERE source=$other)>0)
                AND ($search IS NULL OR count(*) FILTER(WHERE instr(lower(coalesce(title,'')),lower($search))>0 OR instr(puzzle_id,$search)>0)>0)
                AND ($afterGame IS NULL OR (game,{key})>($afterGame,$afterKey))
            ORDER BY game,{key} LIMIT $limit
            """;
        var rows=new List<DuplicateGroup>();
        using var r=command.ExecuteReader();
        while(r.Read()) rows.Add(new(r.GetString(0),r.GetString(1),r.GetInt32(2),r.GetInt32(3),r.GetInt32(4),r.IsDBNull(5)?null:r.GetString(5),r.GetInt32(6),r.GetInt32(7)));
        return rows;
    }

    internal IReadOnlyList<DuplicateMember> ReadDuplicateMembers(string game,string key,bool archived,bool transformed,int offset,int limit)
    {
        using var connection=Open();
        using var command=connection.CreateCommand();
        DuplicateParameters(command,game,null,null,null,archived);
        command.Parameters.AddWithValue("$key",key);
        command.Parameters.AddWithValue("$offset",offset);
        command.Parameters.AddWithValue("$limit",limit);
        var match=transformed?"symmetry_key":"exact_key";
        command.CommandText=DuplicateScope+$"""
            SELECT m.puzzle_id,m.source,m.publication_id,m.title,m.url,m.width,m.height,m.active,m.playable,
                CASE WHEN p.completed=1 THEN 'solved' WHEN p.puzzle_id IS NOT NULL THEN 'started' ELSE 'unstarted' END,
                coalesce((SELECT min(e.at) FROM catalog_source_events e WHERE e.puzzle_id=m.puzzle_id AND e.source=m.source AND e.source_id=m.source_id
                    AND e.event IN ('added','attribution added')),CASE WHEN m.source_id=m.puzzle_id THEN a.first_seen END),m.exact_key,d.at
            FROM members m LEFT JOIN catalog_arrivals a ON a.puzzle_id=m.puzzle_id
            LEFT JOIN duplicate_discoveries d ON d.game=m.game AND d.source=m.source AND d.puzzle_id=m.puzzle_id AND d.source_id=m.source_id
            LEFT JOIN progress_revisions p ON p.progress_key=CASE WHEN m.game='nonogram' THEN m.exact_key
                WHEN m.game IN ('fill-a-pix','slitherlink') THEN m.game||':'||m.exact_key ELSE m.puzzle_id END
            WHERE m.{match}=$key ORDER BY m.source,m.puzzle_id,m.source_id LIMIT $limit OFFSET $offset
            """;
        var rows=new List<DuplicateMember>();
        using(var r=command.ExecuteReader())
            while(r.Read()) rows.Add(new(r.GetString(0),r.GetString(1),r.GetString(2),r.IsDBNull(3)?null:r.GetString(3),r.IsDBNull(4)?null:r.GetString(4),
                r.GetInt32(5),r.GetInt32(6),r.GetBoolean(7),r.GetBoolean(8),r.GetString(9),r.IsDBNull(10)?null:r.GetInt64(10),r.GetString(11),r.IsDBNull(12)?null:r.GetInt64(12)));
        command.Parameters.Clear();
        command.CommandText = """
            SELECT title,target,translation FROM title_translations
            WHERE translation IS NOT NULL AND title IN (SELECT value FROM json_each($titles))
            """;
        command.Parameters.AddWithValue("$titles",JsonSerializer.Serialize(rows.Select(r=>r.Title).Where(t=>t is not null).Distinct(),Json));
        var titles=new Dictionary<string,PuzzleTitleTranslations>(StringComparer.Ordinal);
        using(var reader=command.ExecuteReader())
            while(reader.Read())
            {
                var title=reader.GetString(0);
                if(!titles.TryGetValue(title,out var values)) titles[title]=values=new(title,new Dictionary<string,string>());
                ((Dictionary<string,string>)values.Values)[reader.GetString(1)]=reader.GetString(2);
            }
        return rows.Select(r=>r with {TitleTranslations=r.Title is null?null:titles.GetValueOrDefault(r.Title)}).ToArray();
    }

    internal IReadOnlyList<DuplicateDay> ReadDuplicateDays(DateOnly from,DateOnly to,TimeZoneInfo zone,string? game,string? source)
    {
        using var connection=Open();
        using var command=connection.CreateCommand();
        DuplicateParameters(command,game,source,null,null,true);
        connection.CreateFunction<long,string>("duplicate_day",at=>DateOnly.FromDateTime(TimeZoneInfo.ConvertTime(DateTimeOffset.FromUnixTimeSeconds(at),zone).DateTime).ToString("yyyy-MM-dd",System.Globalization.CultureInfo.InvariantCulture),isDeterministic:true);
        command.Parameters.AddWithValue("$from",ArrivalMidnight(from,zone));
        command.Parameters.AddWithValue("$to",ArrivalMidnight(to.AddDays(1),zone));
        command.CommandText="""
            SELECT duplicate_day(at),count(*) FILTER(WHERE kind='unique'),count(*) FILTER(WHERE kind='duplicate'),count(*) FILTER(WHERE kind='transformed')
            FROM duplicate_discoveries WHERE at >= $from AND at < $to AND ($game IS NULL OR game=$game) AND ($source IS NULL OR source=$source)
            GROUP BY 1 ORDER BY 1
            """;
        var rows=new List<DuplicateDay>();
        using var r=command.ExecuteReader();
        while(r.Read()) rows.Add(new(r.GetString(0),r.GetInt32(1),r.GetInt32(2),r.GetInt32(3)));
        return rows;
    }
}
