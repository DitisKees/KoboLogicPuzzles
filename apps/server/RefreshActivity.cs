using System.Collections.Concurrent;
using System.Text.Json;

namespace KoboLogicPuzzles.Server;

internal sealed record RefreshAttempt(DateTimeOffset AttemptedAt, string State, DateTimeOffset? RetryAt = null,
    string? Error = null, DateTimeOffset? SuccessfulAt = null, int Processed = 0, int Added = 0,
    int Duplicates = 0, int Rejected = 0, int Inconclusive = 0, string? Position = null, DateTimeOffset? NextEligibleAt = null, int? Total = null, string? AttemptId = null, DateTimeOffset? EndedAt = null, bool? Successful = null);

// Keep attempt telemetry separate from the importer's authoritative catalog/checkpoint state.
public sealed class RefreshActivity(PuzzleStore store, IConfiguration config, TimeProvider time)
{
    private readonly ConcurrentDictionary<string, RefreshAttempt> running = new(StringComparer.Ordinal);

    internal static string Game(PuzzleGame game) => game switch
    {
        PuzzleGame.FillAPix => "fill-a-pix",
        PuzzleGame.LinkAPix => "link-a-pix",
        _ => game.ToString().ToLowerInvariant(),
    };

    internal static bool Allowed(IConfiguration config, string source) =>
        config.GetValue($"CatalogRefresh:Sources:{(source == "wikimedia-tentaisho" ? "wikimedia-commons" : source)}", true);

    internal bool Allowed(string source) => Allowed(config, source);
    internal static string Key(string game, string source, string? edition) => $"{game}/{source}/{edition}";

    internal RefreshAttempt? Read(string game, string source, string? edition = null)
    {
        var key = Key(game, source, edition);
        if (running.TryGetValue(key, out var current))
            return current;
        var saved = store.ReadRefreshAttempt(key);
        return saved?.State == "running" ? saved with { State = "interrupted" } : saved;
    }

    internal IReadOnlyDictionary<string, RefreshAttempt> Snapshot()
    {
        var result = store.ReadRefreshAttempts();
        foreach (var (key, attempt) in result.ToArray())
            if (attempt.State == "running")
                result[key] = attempt with { State = "interrupted" };
        foreach (var (key, attempt) in running)
            result[key] = attempt;
        return result;
    }

    internal void Plan(string game, string source, int total, string? edition = null)
    {
        var key = Key(game, source, edition);
        if (!running.TryGetValue(key, out var attempt))
            return;
        var next = attempt with { Total = total };
        store.SaveRefreshAttempt(key, next);
        running[key] = next;
    }

    internal void Begin(string game, string source, string? edition = null, DateTimeOffset? previousSuccess = null)
    {
        var key = Key(game, source, edition);
        var previous = store.ReadRefreshAttempt(key);
        var attempt = new RefreshAttempt(time.GetUtcNow(), "running", SuccessfulAt: previous?.SuccessfulAt ?? previousSuccess, AttemptId: Guid.NewGuid().ToString("N"));
        store.SaveRefreshAttempt(key, attempt);
        running[key] = attempt;
    }

    internal void Progress(string game, string source, int added = 0, int duplicates = 0, int rejected = 0,
        int inconclusive = 0, string? position = null, string? edition = null)
    {
        var key = Key(game, source, edition);
        if (!running.TryGetValue(key, out var current))
            return;
        var next = current with { Processed = current.Processed + added + duplicates + rejected + inconclusive,
            Added = current.Added + added, Duplicates = current.Duplicates + duplicates,
            Rejected = current.Rejected + rejected, Inconclusive = current.Inconclusive + inconclusive,
            Position = position ?? current.Position };
        store.SaveRefreshAttempt(key, next);
        running[key] = next;
    }

    internal void Finish(string game, string source, string? edition = null, bool successful = false, TimeSpan? next = null)
        => End(game, source, edition, "idle", null, null, successful, next);

    internal void Fail(string game, string source, Exception error, TimeSpan? retry, string? edition = null, bool rateLimited = false)
    {
        if (!running.ContainsKey(Key(game, source, edition)))
            Begin(game, source, edition);
        End(game, source, edition, rateLimited ? "rate limited" : retry is null ? "failed" : "retry scheduled",
            retry is { } delay ? time.GetUtcNow() + delay : null, error.Message, false);
    }

    // A worker with multiple feeds may wake early for another feed. Do not retry
    // this feed earlier than its own persisted retry/eligibility time.
    internal bool Eligible(string game, string source, string? edition = null)
    {
        var attempt = Read(game, source, edition);
        var next = attempt?.RetryAt ?? attempt?.NextEligibleAt;
        return next is null || next <= time.GetUtcNow();
    }

    internal static string? LinkEdition(string source) => source == "graycell" ? "Public archive" : null;

    internal void Backoff(string game, string source, string edition, DateTimeOffset until)
        => End(game, source, edition, "rate limited", until, "Upstream requested a pause.", false);

    private void End(string game, string source, string? edition, string state, DateTimeOffset? retry, string? error, bool successful, TimeSpan? nextEligible = null)
    {
        var key = Key(game, source, edition);
        if (!running.TryGetValue(key, out var attempt))
            return;
        var next = attempt with { State = state, RetryAt = retry, Error = error, EndedAt = time.GetUtcNow(), Successful = successful,
            NextEligibleAt = nextEligible is { } delay ? time.GetUtcNow() + delay : null,
            SuccessfulAt = successful ? time.GetUtcNow() : attempt.SuccessfulAt };
        store.SaveRefreshAttempt(key, next);
        running.TryRemove(key, out _);
    }
}

public sealed partial class PuzzleStore
{
    internal RefreshAttempt? ReadRefreshAttempt(string key)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT state FROM refresh_activity WHERE feed = $feed";
        command.Parameters.AddWithValue("$feed", key);
        return command.ExecuteScalar() is string json ? JsonSerializer.Deserialize<RefreshAttempt>(json, Json) : null;
    }

    internal Dictionary<string, RefreshAttempt> ReadRefreshAttempts()
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT feed, state FROM refresh_activity";
        using var reader = command.ExecuteReader();
        var result = new Dictionary<string, RefreshAttempt>(StringComparer.Ordinal);
        while (reader.Read())
            if (JsonSerializer.Deserialize<RefreshAttempt>(reader.GetString(1), Json) is { } state)
                result[reader.GetString(0)] = state;
        return result;
    }

    internal void SaveRefreshAttempt(string key, RefreshAttempt state)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        using var transaction = connection.BeginTransaction();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO refresh_activity (feed, state) VALUES ($feed, $state)
            ON CONFLICT(feed) DO UPDATE SET state = excluded.state
            """;
        command.Parameters.AddWithValue("$feed", key);
        command.Parameters.AddWithValue("$state", JsonSerializer.Serialize(state, Json));
        command.ExecuteNonQuery();
        if (state.AttemptId is not null)
        {
            command.CommandText = """
                INSERT INTO refresh_attempt_history(attempt_id,feed,started,state) VALUES($id,$feed,$start,$state)
                ON CONFLICT(attempt_id) DO UPDATE SET state=excluded.state;
                DELETE FROM refresh_attempt_history WHERE started < $cutoff;
                """;
            command.Parameters.AddWithValue("$id",state.AttemptId);
            command.Parameters.AddWithValue("$start",state.AttemptedAt.ToUnixTimeSeconds());
            command.Parameters.AddWithValue("$cutoff",state.AttemptedAt.AddDays(-180).ToUnixTimeSeconds());
            command.ExecuteNonQuery();
        }
        transaction.Commit();
    }
}
