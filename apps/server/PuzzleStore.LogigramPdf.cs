using KoboLogicPuzzles.Server.ImportedGrids;

namespace KoboLogicPuzzles.Server;

public sealed partial class PuzzleStore
{
    // Queue items are identified by publisher's stable pack/puzzle ID, not by
    // a transient discovery URL or by the position on the publisher listing.
    internal static void InitializeLogigramPdf(Microsoft.Data.Sqlite.SqliteCommand command)
    {
        command.CommandText = """
            CREATE TABLE IF NOT EXISTS logigram_pdf_jobs (
                source TEXT NOT NULL, source_id TEXT NOT NULL, url TEXT NOT NULL,
                phase INTEGER NOT NULL, payload TEXT, retry_at INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY(source, source_id)
            );
            CREATE INDEX IF NOT EXISTS logigram_pdf_pending ON logigram_pdf_jobs(source, retry_at, phase) WHERE phase < 3;
            """;
        command.ExecuteNonQuery();
    }

    internal void EnqueueLogigramPdfs(string source, IReadOnlyList<LogigramPdfJob> jobs)
    {
        using var connection = Open();
        using var transaction = connection.BeginTransaction(deferred: false);
        using var command = connection.CreateCommand();
        command.Transaction = transaction;
        command.CommandText = """
            INSERT INTO logigram_pdf_jobs(source, source_id, url, phase) VALUES ($source, $id, $url, $phase)
            ON CONFLICT(source, source_id) DO UPDATE SET url=excluded.url WHERE logigram_pdf_jobs.phase=0
            """;
        command.Parameters.AddWithValue("$source", source);
        var id = command.Parameters.AddWithValue("$id", "");
        var url = command.Parameters.AddWithValue("$url", "");
        var phase = command.Parameters.AddWithValue("$phase", 0);
        foreach (var job in jobs)
        {
            id.Value = job.Id; url.Value = job.Url; phase.Value = job.Phase;
            command.ExecuteNonQuery();
        }
        transaction.Commit();
    }

    internal LogigramPdfJob? NextLogigramPdf(string source, long now)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        // Finish a puzzle whose PDF has already been fetched before starting another.
        // ROWID preserves discovery order (and the order of the static publisher packs).
        command.CommandText = """
            SELECT source_id, url, phase, payload FROM logigram_pdf_jobs
            WHERE source=$source AND phase<3 AND retry_at<=$now
            ORDER BY phase DESC, rowid LIMIT 1
            """;
        command.Parameters.AddWithValue("$source", source);
        command.Parameters.AddWithValue("$now", now);
        using var reader = command.ExecuteReader();
        return reader.Read() ? new(reader.GetString(0), reader.GetString(1), reader.GetInt32(2),
            reader.IsDBNull(3) ? null : reader.GetString(3)) : null;
    }

    internal void SaveLogigramPdf(string source, LogigramPdfJob job, long retryAt = 0)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            UPDATE logigram_pdf_jobs SET url=$url,phase=$phase,payload=$payload,retry_at=$retry
            WHERE source=$source AND source_id=$id
            """;
        command.Parameters.AddWithValue("$source", source);
        command.Parameters.AddWithValue("$id", job.Id);
        command.Parameters.AddWithValue("$url", job.Url);
        command.Parameters.AddWithValue("$phase", job.Phase);
        command.Parameters.AddWithValue("$payload", (object?)job.Payload ?? DBNull.Value);
        command.Parameters.AddWithValue("$retry", retryAt);
        command.ExecuteNonQuery();
    }

    internal (int Completed, int Total, int Retrying) LogigramPdfProgress(string source, long now)
    {
        using var connection = Open();
        using var command = connection.CreateCommand();
        command.CommandText = """
            SELECT count(*) FILTER(WHERE phase=3),count(*),count(*) FILTER(WHERE phase<3 AND retry_at>$now)
            FROM logigram_pdf_jobs WHERE source=$source
            """;
        command.Parameters.AddWithValue("$source", source);
        command.Parameters.AddWithValue("$now", now);
        using var reader = command.ExecuteReader();
        reader.Read();
        return (reader.GetInt32(0), reader.GetInt32(1), reader.GetInt32(2));
    }
}
