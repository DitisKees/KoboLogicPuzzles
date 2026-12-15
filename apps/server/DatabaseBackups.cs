using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Data.Sqlite;
using SQLitePCL;

namespace KoboLogicPuzzles.Server;

internal sealed class BackupOptions
{
    public bool Enabled { get; set; }
    public bool GroupWritable { get; set; }
    public string? Directory { get; set; }
    public string Schedule { get; set; } = "03:00";
    public string TimeZone { get; set; } = "UTC";
    public int TimeoutMinutes { get; set; } = 30;
    public BackupRetention Retention { get; set; } = new();

    internal TimeOnly ScheduleTime => TimeOnly.ParseExact(Schedule, "HH:mm", CultureInfo.InvariantCulture);
    internal TimeZoneInfo Zone => TimeZoneInfo.FindSystemTimeZoneById(TimeZone);
    internal bool Valid()
    {
        if (Enabled && string.IsNullOrWhiteSpace(Directory)) return false;
        if (!TimeOnly.TryParseExact(Schedule, "HH:mm", CultureInfo.InvariantCulture, DateTimeStyles.None, out _) ||
            TimeoutMinutes is < 1 or > 1440 || Retention is null ||
            Retention.Daily is < 1 or > 3650 || Retention.Weekly is < 0 or > 520 || Retention.Monthly is < 0 or > 120)
            return false;
        try { _ = Zone; return true; }
        catch (Exception e) when (e is TimeZoneNotFoundException or InvalidTimeZoneException or ArgumentException) { return false; }
    }

    // One daily slot in the configured time zone. Shift a nonexistent DST time
    // forward to the first valid minute; use standard time for ambiguous times.
    internal (DateTimeOffset Due, DateTimeOffset Next) Slots(DateTimeOffset now)
    {
        var zone = Zone;
        var date = DateOnly.FromDateTime(TimeZoneInfo.ConvertTime(now, zone).DateTime);
        DateTimeOffset At(DateOnly day)
        {
            var local = day.ToDateTime(ScheduleTime);
            while (zone.IsInvalidTime(local)) local = local.AddMinutes(1);
            return new DateTimeOffset(TimeZoneInfo.ConvertTimeToUtc(local, zone));
        }
        var today = At(date);
        return now >= today ? (today, At(date.AddDays(1))) : (At(date.AddDays(-1)), today);
    }
}

internal sealed class BackupRetention
{
    public int Daily { get; set; } = 7;
    public int Weekly { get; set; } = 4;
    public int Monthly { get; set; } = 3;
}

internal sealed record DatabaseBackupFile(string Name, DateTimeOffset CreatedAt, string Kind, long SizeBytes);
internal sealed record DatabaseBackupRun(string Kind, DateTimeOffset StartedAt, DateTimeOffset? FinishedAt,
    string State, string? Message = null);
internal sealed record DatabaseBackupStatus(bool Configured, bool Enabled, string? Directory, string Schedule,
    string TimeZone, DateTimeOffset? NextScheduled, bool Running, DatabaseBackupRun? LastRun,
    DatabaseBackupFile[] Files, string? Error);

internal sealed class DatabaseBackups(BackupOptions options, IConfiguration configuration, TimeProvider time,
    ILogger<DatabaseBackups> logger)
{
    internal const string TargetMarker = ".kobologicpuzzles-backup-target";
    private const string TimestampFormat = "yyyyMMdd'T'HHmmssfffffff'Z'";
    private static readonly Regex BackupName = new(@"^kobologicpuzzles-([0-9]{8}T[0-9]{13}Z)-(manual|scheduled|cli)-[a-f0-9]{32}\.db\z", RegexOptions.CultureInvariant);
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);
    private string SourcePath => Path.GetFullPath(configuration["Storage:DatabasePath"] ?? "data/kobologicpuzzles.db");
    private string LockPath => SourcePath + ".backup.lock";
    private DatabaseBackupRun? lastLocalRun;
    private DatabaseBackupRun? lastLocalScheduled;
    private int queued;

    internal bool Configured => !string.IsNullOrWhiteSpace(options.Directory);
    internal bool Pending => Volatile.Read(ref queued) != 0;

    private string Target(string? output = null)
    {
        var directory = output ?? options.Directory;
        if (string.IsNullOrWhiteSpace(directory))
            throw new InvalidOperationException("Configure Backup:Directory first.");
        var path = Path.TrimEndingDirectorySeparator(Path.GetFullPath(directory));
        var parent = Path.GetDirectoryName(SourcePath)!;
        var relative = Path.GetRelativePath(parent, path);
        if (relative == "." || (relative != ".." && !relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal)
                && !Path.IsPathRooted(relative)))
            throw new InvalidOperationException("The backup directory must be outside the live database directory.");
        // Don't silently create an unmounted NAS share or write to the container layer.
        if (!Directory.Exists(path) || !File.Exists(Path.Combine(path, TargetMarker)))
            throw new IOException("Backup destination is unavailable or missing its target marker.");
        return path;
    }

    private FileStream AcquireLock() => new(LockPath, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
    private bool Locked()
    {
        if (!File.Exists(SourcePath)) return false;
        try { using var file = AcquireLock(); return false; }
        catch (IOException) { return true; }
        catch (UnauthorizedAccessException) { return true; }
    }

    internal bool TryQueue()
    {
        if (!Configured || Locked()) return false;
        return Interlocked.CompareExchange(ref queued, 1, 0) == 0;
    }

    internal bool TakeQueued() => Interlocked.CompareExchange(ref queued, 2, 1) == 1;
    internal void CompleteQueued() => Interlocked.Exchange(ref queued, 0);

    private static DatabaseBackupFile? Describe(FileInfo file)
    {
        var match = BackupName.Match(file.Name);
        if (!match.Success || (file.Attributes & FileAttributes.ReparsePoint) != 0 ||
            !DateTimeOffset.TryParseExact(match.Groups[1].Value, TimestampFormat, CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal, out var created)) return null;
        return new(file.Name, created, match.Groups[2].Value, file.Length);
    }

    private static DatabaseBackupFile[] List(string path) => new DirectoryInfo(path).EnumerateFiles("kobologicpuzzles-*.db")
        .Select(Describe).OfType<DatabaseBackupFile>().OrderByDescending(file => file.CreatedAt)
        .ThenByDescending(file => file.Name, StringComparer.Ordinal).ToArray();

    private static DatabaseBackupRun? ReadRun(string path, string name)
    {
        var file = Path.Combine(path, name);
        return File.Exists(file) ? JsonSerializer.Deserialize<DatabaseBackupRun>(File.ReadAllText(file), Json) : null;
    }

    private void SaveRun(string path, string name, DatabaseBackupRun run)
    {
        var temp = Path.Combine(path, "." + Guid.NewGuid().ToString("N") + ".json.tmp");
        try
        {
            using (var stream = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                JsonSerializer.Serialize(stream, run, Json);
                stream.Flush(flushToDisk: true);
            }
            ApplySharedPermissions(temp);
            File.Move(temp, Path.Combine(path, name), overwrite: true);
        }
        finally { File.Delete(temp); }
    }

    // The operator controls the group through the destination's setgid directory.
    // Keep partial databases private until verified; publish group-writable files
    // only when explicitly requested. Do not rely on the process umask.
    private void ApplySharedPermissions(string path)
    {
        if (options.GroupWritable && !OperatingSystem.IsWindows())
            File.SetUnixFileMode(path, UnixFileMode.UserRead | UnixFileMode.UserWrite |
                UnixFileMode.GroupRead | UnixFileMode.GroupWrite);
    }

    private void Record(string? path, DatabaseBackupRun run)
    {
        Volatile.Write(ref lastLocalRun, run);
        if (run.Kind == "scheduled") Volatile.Write(ref lastLocalScheduled, run);
        if (path is null) return;
        try
        {
            SaveRun(path, "last-backup.json", run);
            if (run.Kind == "scheduled") SaveRun(path, "last-scheduled-backup.json", run);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            logger.LogWarning(e, "Could not persist database backup status.");
        }
    }

    internal bool ScheduledDue()
    {
        if (!options.Enabled) return false;
        var (due, _) = options.Slots(time.GetUtcNow());
        if (Volatile.Read(ref lastLocalScheduled)?.StartedAt >= due) return false;
        try
        {
            var last = ReadRun(Target(), "last-scheduled-backup.json");
            if (last?.StartedAt >= due) return false;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException)
        {
            // Attempt once and report the unavailable destination; do not spin.
        }
        return true;
    }

    internal DatabaseBackupStatus Status()
    {
        var running = Pending || (Configured && Locked());
        DatabaseBackupRun? last = Volatile.Read(ref lastLocalRun);
        var files = Array.Empty<DatabaseBackupFile>();
        string? error = null;
        if (Configured)
        {
            try
            {
                var path = Target();
                files = List(path);
                var persisted = ReadRun(path, "last-backup.json");
                if (persisted is not null && (last is null || persisted.StartedAt >= last.StartedAt))
                    last = persisted;
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or ArgumentException)
            {
                error = "Cannot read backup destination or status. Check the directory, target marker and permissions.";
            }
        }
        if (!running && last?.State == "running")
            last = last with { State = "interrupted", Message = "The backup process stopped before recording completion." };
        DateTimeOffset? next = options.Enabled ? options.Slots(time.GetUtcNow()).Next : null;
        if (options.Enabled && !running && ScheduledDue()) next = time.GetUtcNow();
        return new(Configured, options.Enabled, options.Directory, options.Schedule, options.TimeZone, next, running, last, files, error);
    }

    internal Task<bool> RunAsync(string kind, string? output, CancellationToken cancellationToken) =>
        Task.Run(() => Run(kind, output, cancellationToken), CancellationToken.None);

    private bool Run(string kind, string? output, CancellationToken cancellationToken)
    {
        if (kind is not ("manual" or "scheduled" or "cli")) throw new ArgumentOutOfRangeException(nameof(kind));
        var started = time.GetUtcNow();
        var run = new DatabaseBackupRun(kind, started, null, "running");
        string? path = null;
        string? temp = null;
        FileStream? lease = null;
        try
        {
            if (!File.Exists(SourcePath)) throw new IOException("Live database not found. No database was created.");
            try { lease = AcquireLock(); }
            catch (IOException)
            {
                logger.LogWarning("A database backup is already running (or the backup lock is unavailable).");
                return false;
            }
            path = Target(output);
            Record(path, run);
            var basename = $"kobologicpuzzles-{started.UtcDateTime.ToString(TimestampFormat, CultureInfo.InvariantCulture)}-{kind}-{Guid.NewGuid():N}.db";
            temp = Path.Combine(path, "." + basename + ".partial");

            // Check available capacity conservatively. SQLite also reports actual
            // disk-full failures, including quotas and growth during the copy.
            var sourceSize = new FileInfo(SourcePath).Length;
            if (File.Exists(SourcePath + "-wal")) sourceSize += new FileInfo(SourcePath + "-wal").Length;
            if (new DriveInfo(path).AvailableFreeSpace < sourceSize)
                throw new IOException("Insufficient free space for the database snapshot.");

            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
            timeout.CancelAfter(TimeSpan.FromMinutes(options.TimeoutMinutes));
            CopyOnline(SourcePath, temp, timeout.Token);
            Verify(temp);
            timeout.Token.ThrowIfCancellationRequested();
            using (var file = new FileStream(temp, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                file.Flush(flushToDisk: true);
            if (File.Exists(temp + "-wal") || File.Exists(temp + "-shm") || File.Exists(temp + "-journal"))
                throw new IOException("Backup is not a standalone database.");
            ApplySharedPermissions(temp);
            File.Move(temp, Path.Combine(path, basename));
            temp = null;

            // Do not rotate anything until a complete, verified file exists.
            string? warning = null;
            try
            {
                foreach (var file in Retire(List(path), options.Retention, options.Zone))
                    if (file.Name != basename) File.Delete(Path.Combine(path, file.Name));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                warning = "Backup succeeded, but retention cleanup failed.";
                logger.LogWarning(e, "{Warning}", warning);
            }
            Record(path, run with { State = "completed", FinishedAt = time.GetUtcNow(), Message = warning });
            logger.LogInformation("Verified database backup created: {Name}", basename);
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or SqliteException or InvalidDataException
            or InvalidOperationException or OperationCanceledException or ArgumentException)
        {
            var message = e is OperationCanceledException ? "Backup cancelled or timed out." : e.Message;
            Record(path, run with { State = "failed", FinishedAt = time.GetUtcNow(), Message = message });
            logger.LogError(e, "Database backup failed.");
            return false;
        }
        finally
        {
            if (temp is not null)
            {
                foreach (var name in new[] { temp, temp + "-wal", temp + "-shm", temp + "-journal" })
                {
                    try { File.Delete(name); }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException)
                    { logger.LogWarning(e, "Could not remove partial backup."); }
                }
            }
            lease?.Dispose();
        }
    }

    private static SqliteConnection Open(string path, SqliteOpenMode mode)
    {
        var connection = new SqliteConnection(new SqliteConnectionStringBuilder
        {
            DataSource = path, Mode = mode, Pooling = false, Cache = SqliteCacheMode.Private, DefaultTimeout = 5,
        }.ToString());
        try { connection.Open(); return connection; }
        catch { connection.Dispose(); throw; }
    }

    internal static void CopyOnline(string sourcePath, string destinationPath, CancellationToken token)
    {
        using var source = Open(sourcePath, SqliteOpenMode.ReadOnly);
        // Reserve a new private file before SQLite opens it; never overwrite another database.
        var create = new FileStreamOptions { Mode = FileMode.CreateNew, Access = FileAccess.Write, Share = FileShare.None };
        if (!OperatingSystem.IsWindows()) create.UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite;
        using (var file = new FileStream(destinationPath, create)) { }
        using var destination = Open(destinationPath, SqliteOpenMode.ReadWrite);
        using var command = destination.CreateCommand();
        command.CommandText = "PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL;";
        command.ExecuteNonQuery();
        // The managed BackupDatabase wrapper performs the entire copy in one
        // sqlite3_backup_step(-1). Small steps release the source lock between batches.
        var backup = raw.sqlite3_backup_init(destination.Handle!, "main", source.Handle!, "main");
        if (backup is null || backup.IsInvalid)
            throw new IOException("SQLite could not initialize the online backup.");
        int result;
        int finish;
        try
        {
            do
            {
                token.ThrowIfCancellationRequested();
                result = raw.sqlite3_backup_step(backup, 128);
                if (result == raw.SQLITE_DONE) break;
                if (result != raw.SQLITE_OK && result != raw.SQLITE_BUSY && result != raw.SQLITE_LOCKED)
                    throw new IOException($"SQLite backup step failed (code {result}).");
                // Yield to catalog imports and progress writes; retry contention until bounded timeout.
                token.WaitHandle.WaitOne(result == raw.SQLITE_OK ? 10 : 100);
            } while (true);
        }
        finally
        {
            finish = raw.sqlite3_backup_finish(backup);
        }
        if (finish != raw.SQLITE_OK) throw new IOException($"SQLite backup finish failed (code {finish}).");
        command.CommandText = "PRAGMA journal_mode=DELETE;";
        if (!string.Equals(command.ExecuteScalar() as string, "delete", StringComparison.OrdinalIgnoreCase))
            throw new IOException("Could not finalize the standalone backup.");
    }

    internal static void Verify(string path)
    {
        using var connection = Open(path, SqliteOpenMode.ReadOnly);
        using var command = connection.CreateCommand();
        command.CommandText = "PRAGMA user_version";
        if (command.ExecuteScalar() is not long version || version <= 0)
            throw new InvalidDataException("Backup does not contain a versioned puzzle database.");
        command.CommandText = "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name IN ('catalog','puzzles','progress')";
        if (command.ExecuteScalar() is not 3L)
            throw new InvalidDataException("Backup does not contain the expected puzzle tables.");
        command.CommandText = "PRAGMA integrity_check";
        using var reader = command.ExecuteReader();
        if (!reader.Read() || reader.GetString(0) != "ok" || reader.Read())
            throw new InvalidDataException("Backup failed SQLite integrity verification.");
    }

    internal static DatabaseBackupFile[] Retire(DatabaseBackupFile[] files, BackupRetention retention, TimeZoneInfo zone)
    {
        var sorted = files.OrderByDescending(file => file.CreatedAt).ThenByDescending(file => file.Name, StringComparer.Ordinal).ToArray();
        DateTime Local(DatabaseBackupFile file) => TimeZoneInfo.ConvertTime(file.CreatedAt, zone).DateTime;
        var keep = new HashSet<string>(StringComparer.Ordinal);
        void Keep<TKey>(Func<DatabaseBackupFile, TKey> key, int count) =>
            keep.UnionWith(sorted.GroupBy(key).Take(count).Select(group => group.First().Name));
        Keep(file => Local(file).Date, retention.Daily);
        Keep(file => (ISOWeek.GetYear(Local(file)), ISOWeek.GetWeekOfYear(Local(file))), retention.Weekly);
        Keep(file => (Local(file).Year, Local(file).Month), retention.Monthly);
        return sorted.Where(file => !keep.Contains(file.Name)).ToArray();
    }

    internal FileStream? Download(string name)
    {
        if (!Configured || !BackupName.IsMatch(name)) return null;
        var path = Path.Combine(Target(), name);
        var file = new FileInfo(path);
        try
        {
            if (!file.Exists || Describe(file) is null) return null;
            return new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
        }
        catch (FileNotFoundException) { return null; }
    }
}

internal sealed class DatabaseBackupWorker(DatabaseBackups backups, ILogger<DatabaseBackupWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                if (backups.TakeQueued())
                {
                    try { await backups.RunAsync("manual", null, stoppingToken); }
                    finally { backups.CompleteQueued(); }
                }
                else if (backups.ScheduledDue())
                {
                    // A CLI backup may own the lock; the next poll can retry the daily slot.
                    await backups.RunAsync("scheduled", null, stoppingToken);
                }
            }
            catch (Exception e) when (!stoppingToken.IsCancellationRequested)
            {
                logger.LogError(e, "Backup worker encountered an unexpected error.");
            }
            await Task.Delay(TimeSpan.FromSeconds(5), stoppingToken);
        }
    }
}
