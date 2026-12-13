using System.Text.Json;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    // One cache entry per original title and target language, irrespective of game or source.
    // The catalog view is intentionally read-only; puzzle definitions and progress never change.
    internal void EnqueueTitleTranslations(string[] languages)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            INSERT OR IGNORE INTO title_translations (title, target)
            SELECT DISTINCT p.title, l.value
            FROM (SELECT title FROM puzzle_titles UNION SELECT title FROM catalog_source_state) p CROSS JOIN json_each($languages) l
            WHERE length(trim(p.title)) BETWEEN 1 AND 1024
            """;
        command.Parameters.AddWithValue("$languages", JsonSerializer.Serialize(languages, Json));
        command.ExecuteNonQuery();
    }

    internal IReadOnlyList<TitleTranslationJob> PendingTitleTranslations(string[] languages, DateTimeOffset now, int limit)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT title, target FROM title_translations
            WHERE translation IS NULL AND retry_at <= $now AND target IN (SELECT value FROM json_each($languages))
            ORDER BY retry_at, title GLOB '*[^ -~]*' DESC, title, target LIMIT $limit
            """;
        command.Parameters.AddWithValue("$languages", JsonSerializer.Serialize(languages, Json));
        command.Parameters.AddWithValue("$now", now.ToUnixTimeSeconds());
        command.Parameters.AddWithValue("$limit", limit);
        using var reader = command.ExecuteReader();
        var result = new List<TitleTranslationJob>();
        while (reader.Read()) result.Add(new(reader.GetString(0), reader.GetString(1)));
        return result;
    }

    internal void SaveTitleTranslation(TitleTranslationJob job, string? translation, DateTimeOffset? retryAt)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            UPDATE title_translations SET translation = $translation, retry_at = $retry
            WHERE title = $title AND target = $target
            """;
        command.Parameters.AddWithValue("$title", job.Title);
        command.Parameters.AddWithValue("$target", job.Target);
        command.Parameters.AddWithValue("$translation", (object?)translation ?? DBNull.Value);
        command.Parameters.AddWithValue("$retry", retryAt?.ToUnixTimeSeconds() ?? 0);
        command.ExecuteNonQuery();
    }

    internal IReadOnlyList<TitleTranslationCount> CountTitleTranslations(string[] languages)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT target, count(translation),
                count(*) FILTER (WHERE translation IS NULL AND retry_at = 0),
                count(*) FILTER (WHERE translation IS NULL AND retry_at > 0)
            FROM title_translations WHERE target IN (SELECT value FROM json_each($languages)) GROUP BY target
            """;
        command.Parameters.AddWithValue("$languages", JsonSerializer.Serialize(languages, Json));
        using var reader = command.ExecuteReader();
        var result = new Dictionary<string, TitleTranslationCount>(StringComparer.Ordinal);
        while (reader.Read()) result.Add(reader.GetString(0), new(reader.GetString(0), reader.GetInt32(1), reader.GetInt32(2), reader.GetInt32(3)));
        return languages.Select(language => result.GetValueOrDefault(language, new(language, 0, 0, 0))).ToArray();
    }

    internal Dictionary<string, PuzzleTitleTranslations> ReadTitleTranslations(IEnumerable<string> ids)
    {
        var requested = ids.Distinct(StringComparer.Ordinal).ToArray();
        var result = new Dictionary<string, PuzzleTitleTranslations>(StringComparer.Ordinal);
        if (requested.Length == 0) return result;
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT 1 FROM title_translations WHERE translation IS NOT NULL LIMIT 1";
        if (command.ExecuteScalar() is null) return result;
        command.CommandText = """
            SELECT p.id, p.title, t.target, t.translation FROM puzzle_titles p
            CROSS JOIN title_translations t ON t.title = p.title AND t.translation IS NOT NULL
            WHERE p.id IN (SELECT value FROM json_each($ids))
            ORDER BY p.id, t.target
            """;
        command.Parameters.AddWithValue("$ids", JsonSerializer.Serialize(requested, Json));
        using var reader = command.ExecuteReader();
        while (reader.Read())
        {
            var id = reader.GetString(0);
            if (!result.TryGetValue(id, out var translations))
                result[id] = translations = new(reader.GetString(1), new Dictionary<string, string>(StringComparer.Ordinal));
            ((Dictionary<string, string>)translations.Values)[reader.GetString(2)] = reader.GetString(3);
        }
        return result;
    }

    internal GamePuzzleDefinition WithTitleTranslations(GamePuzzleDefinition puzzle)
        => puzzle with { TitleTranslations = ReadTitleTranslations([puzzle.Id]).GetValueOrDefault(puzzle.Id) };
}
