using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server;

internal sealed record CatalogOrderKey(long Round, long Value, string Id) : IComparable<CatalogOrderKey>
{
    public int CompareTo(CatalogOrderKey? other)
    {
        if (other is null) return 1;
        var result = Round.CompareTo(other.Round);
        if (result == 0) result = Value.CompareTo(other.Value);
        return result == 0 ? StringComparer.Ordinal.Compare(Id, other.Id) : result;
    }
}

internal sealed record CatalogOrdering(string Order, string Seed, long Snapshot, CatalogOrderKey? After = null)
{
    internal static bool IsValid(string order) => order is "newest" or "oldest" or "random" or "balanced";

    internal static CatalogOrdering Start(string order, long snapshot) =>
        new(order, Convert.ToHexString(RandomNumberGenerator.GetBytes(16)), snapshot);

    internal string Cursor(CatalogOrderKey key) =>
        Convert.ToBase64String(JsonSerializer.SerializeToUtf8Bytes(this with { After = key }))
            .TrimEnd('=').Replace('+', '-').Replace('/', '_');

    internal static CatalogOrdering ParseCursor(string order, string cursor, PuzzleId before)
    {
        try
        {
            if (cursor.Length > 1024) throw new FormatException();
            var value = cursor.Replace('-', '+').Replace('_', '/');
            var result = JsonSerializer.Deserialize<CatalogOrdering>(Convert.FromBase64String(value.PadRight((value.Length + 3) / 4 * 4, '=')));
            if (result is null || result.Order != order || result.Seed is not { Length: 32 } ||
                !result.Seed.All(Uri.IsHexDigit) || result.Snapshot < 0 ||
                result.After is null || result.After.Round < 0 || result.After.Id != before.Value)
                throw new FormatException();
            return result;
        }
        catch (Exception exception) when (exception is FormatException or JsonException)
        {
            throw new ArgumentException("Invalid puzzle order cursor.");
        }
    }

    // A deterministic, uniform random rank independent of insertion order and SQLite's
    // connection-local random() state. Ties are resolved by the namespaced puzzle ID.
    internal static long Shuffle(string seed, string value) =>
        BinaryPrimitives.ReadInt64BigEndian(SHA256.HashData(Encoding.UTF8.GetBytes(seed + ":" + value))) & long.MaxValue;
}

public sealed partial class PuzzleStore
{
    internal long CatalogSnapshot()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT coalesce(max(sequence), 0) FROM catalog_arrivals";
        return (long)command.ExecuteScalar()!;
    }

    // All providers supply their existing filtered/deduplicated query plus two common
    // columns. Legacy callers keep their original ordering and cursor behavior.
    private static void ApplyCatalogOrdering(SqliteCommand command, PuzzleFilter filter, string legacyOrder)
    {
        if (filter.Ordering is not { } order)
        {
            command.CommandText += $" ORDER BY {legacyOrder} LIMIT $limit";
            return;
        }

        command.Parameters["$before"].Value = DBNull.Value;
        command.Connection!.CreateFunction<string, string, long>("catalog_shuffle", CatalogOrdering.Shuffle, isDeterministic: true);
        command.Parameters.AddWithValue("$seed", order.Seed);
        command.Parameters.AddWithValue("$snapshot", order.Snapshot);
        command.Parameters.AddWithValue("$afterId", (object?)order.After?.Id ?? DBNull.Value);
        command.Parameters.AddWithValue("$afterRound", order.After?.Round ?? 0);
        command.Parameters.AddWithValue("$afterValue", order.After?.Value ?? 0);
        var (round, value) = order.Order switch
        {
            "newest" => ("0", "-arrival.sequence"),
            "oldest" => ("0", "arrival.sequence"),
            "random" => ("0", "catalog_shuffle($seed, candidates.sort_id)"),
            "balanced" => ("row_number() OVER (PARTITION BY candidates.sort_source ORDER BY catalog_shuffle($seed, candidates.sort_id), candidates.sort_id)",
                "catalog_shuffle($seed, candidates.sort_source)"),
            _ => throw new ArgumentException("Invalid puzzle order.")
        };
        command.CommandText = $"""
            WITH candidates AS ({command.CommandText}),
            ranked AS (
                SELECT candidates.*, {round} AS order_round, {value} AS order_value
                FROM candidates JOIN catalog_arrivals arrival ON arrival.puzzle_id = candidates.sort_id
                WHERE arrival.sequence <= $snapshot
            )
            SELECT * FROM ranked
            WHERE $afterId IS NULL OR (order_round, order_value, sort_id) > ($afterRound, $afterValue, $afterId)
            ORDER BY order_round, order_value, sort_id LIMIT $limit
            """;
    }

    private static GamePuzzleSummary WithCatalogOrder(GamePuzzleSummary summary, SqliteDataReader reader, PuzzleFilter filter) =>
        filter.Ordering is null ? summary : summary with
        {
            OrderKey = new(reader.GetInt64(reader.FieldCount - 2), reader.GetInt64(reader.FieldCount - 1), summary.Id)
        };

    private static void InitializeCatalogArrivals(SqliteCommand command)
    {
        command.CommandText = """
            CREATE TABLE catalog_arrivals (
                sequence INTEGER PRIMARY KEY AUTOINCREMENT,
                puzzle_id TEXT NOT NULL UNIQUE,
                first_seen INTEGER
            );
            """;
        command.ExecuteNonQuery();
        // Historical insertion times were not stored. Backfill deterministically, leaving
        // first_seen NULL rather than inventing timestamps. Future inserts keep the original
        // sequence and timestamp even when a refresh deletes/reinserts the same puzzle.
        (string Table, string Id)[] catalogs =
        [
            ("catalog", "'nonogram-webpbn-' || id"),
            ("nonogram_collection_puzzles", "id"),
            ("hashi_puzzles", "'hashi-local-' || content_hash"),
            ("fill_a_pix_puzzles", "id"),
            ("slitherlink_puzzles", "id"),
            ("nurikabe_puzzles", "id"),
            ("galaxies_puzzles", "id"),
            ("placement_puzzles", "id"),
            ("link_a_pix_puzzles", "id"),
            ("imported_grid_puzzles", "id")
        ];
        foreach (var (table, id) in catalogs)
        {
            var newId = id.EndsWith("content_hash", StringComparison.Ordinal)
                ? "'hashi-local-' || NEW.content_hash"
                : table == "catalog" ? "'nonogram-webpbn-' || NEW.id" : "NEW.id";
            command.CommandText = $"""
                INSERT INTO catalog_arrivals (puzzle_id) SELECT {id} FROM {table} ORDER BY rowid;
                CREATE TRIGGER catalog_arrival_{table} AFTER INSERT ON {table}
                BEGIN
                    INSERT INTO catalog_arrivals (puzzle_id, first_seen) VALUES ({newId}, unixepoch())
                    ON CONFLICT(puzzle_id) DO NOTHING;
                END;
                """;
            command.ExecuteNonQuery();
        }
    }
}
