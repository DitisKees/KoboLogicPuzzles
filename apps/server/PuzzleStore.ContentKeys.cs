using System.Text.Json;
using KoboLogicPuzzles.Server.Slitherlink;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    private static void AddCatalogContentKeys(SqliteConnection connection, SqliteTransaction transaction)
    {
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            ALTER TABLE slitherlink_puzzles ADD COLUMN content_key TEXT;
            ALTER TABLE fill_a_pix_puzzles ADD COLUMN content_key TEXT;
            """;
        command.ExecuteNonQuery();

        Backfill<SlitherlinkDefinition>("slitherlink_puzzles", puzzle => puzzle.ContentKey());
        Backfill<FillAPixPuzzleDefinition>("fill_a_pix_puzzles", puzzle => puzzle.ContentKey());
        command.CommandText = """
            CREATE INDEX slitherlink_content_key ON slitherlink_puzzles(content_key);
            CREATE INDEX fill_a_pix_content_key ON fill_a_pix_puzzles(content_key);
            """;
        command.ExecuteNonQuery();

        void Backfill<T>(string table, Func<T, string> key)
        {
            // Keep the migration's memory use independent of the size of the catalog.
            var after = "";
            using var select = connection.CreateCommand();
            select.Transaction = transaction;
            select.CommandText = $"SELECT id, definition FROM {table} WHERE id > $after AND definition IS NOT NULL ORDER BY id LIMIT 100";
            var cursor = select.Parameters.Add("$after", SqliteType.Text);
            using var update = connection.CreateCommand();
            update.Transaction = transaction;
            update.CommandText = $"UPDATE {table} SET content_key = $key WHERE id = $id";
            var idParameter = update.Parameters.Add("$id", SqliteType.Text);
            var keyParameter = update.Parameters.Add("$key", SqliteType.Text);
            while (true)
            {
                var keys = new List<(string Id, string Key)>();
                cursor.Value = after;
                using (var reader = select.ExecuteReader())
                    while (reader.Read())
                        keys.Add((reader.GetString(0), key(JsonSerializer.Deserialize<T>(reader.GetString(1), Json)!)));
                if (keys.Count == 0)
                    break;
                foreach (var (id, value) in keys)
                {
                    idParameter.Value = id;
                    keyParameter.Value = value;
                    update.ExecuteNonQuery();
                    after = id;
                }
            }
        }
    }

    internal Dictionary<string, string> ReadCatalogContentKeys(PuzzleGame game, IEnumerable<PuzzleId> ids)
    {
        var query = game switch
        {
            PuzzleGame.Nonogram => """
                SELECT requested.value, p.progress_key FROM json_each($ids) requested
                JOIN puzzles p ON p.id = substr(requested.value, length('nonogram-webpbn-') + 1)
                WHERE requested.value GLOB 'nonogram-webpbn-*'
                """,
            PuzzleGame.Slitherlink => """
                SELECT p.id, 'slitherlink:' || p.content_key FROM json_each($ids) requested
                JOIN slitherlink_puzzles p ON p.id = requested.value WHERE p.content_key IS NOT NULL
                """,
            PuzzleGame.FillAPix => """
                SELECT p.id, 'fill-a-pix:' || p.content_key FROM json_each($ids) requested
                JOIN fill_a_pix_puzzles p ON p.id = requested.value WHERE p.content_key IS NOT NULL
                """,
            _ => null,
        };
        var result = new Dictionary<string, string>(StringComparer.Ordinal);
        if (query is null)
            return result;
        var requested = ids.Select(id => id.Value).Distinct(StringComparer.Ordinal).ToArray();
        if (requested.Length == 0)
            return result;
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = query;
        command.Parameters.AddWithValue("$ids", JsonSerializer.Serialize(requested, Json));
        using var reader = command.ExecuteReader();
        while (reader.Read())
            result.Add(reader.GetString(0), reader.GetString(1));
        return result;
    }
}
