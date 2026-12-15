using KoboLogicPuzzles.Server;
using Microsoft.Data.Sqlite;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Time.Testing;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class DatabaseBackupTests
{
    private static SqliteConnection Open(string path, SqliteOpenMode mode = SqliteOpenMode.ReadWrite)
    {
        var connection = new SqliteConnection(new SqliteConnectionStringBuilder
        {
            DataSource = path, Mode = mode, Pooling = false,
        }.ToString());
        connection.Open();
        return connection;
    }

    private static object? Sql(SqliteConnection connection, string sql)
    {
        using var command = connection.CreateCommand();
        command.CommandText = sql;
        return command.ExecuteScalar();
    }

    private sealed class Destination : IDisposable
    {
        private readonly DirectoryInfo folder = Directory.CreateTempSubdirectory("puzzle-backup-test-");
        public string Path => folder.FullName;
        public Destination() => File.WriteAllText(System.IO.Path.Combine(Path, DatabaseBackups.TargetMarker), "");
        public void Dispose() => folder.Delete(recursive: true);
    }

    private static DatabaseBackups Service(string source, BackupOptions options, TimeProvider? time = null) =>
        new(options, new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string, string?>
        {
            ["Storage:DatabasePath"] = source,
        }).Build(), time ?? TimeProvider.System, NullLogger<DatabaseBackups>.Instance);

    [Fact]
    public async Task BackupIncludesWalCommitsAndAllowsConcurrentWrites()
    {
        using var db = new TestDatabase();
        using var destination = new Destination();
        var service = Service(db.Path, new() { Directory = destination.Path });
        using var writer = Open(db.Path);
        Sql(writer, "PRAGMA wal_autocheckpoint=0; CREATE TABLE backup_probe (a INTEGER, b INTEGER, payload BLOB); INSERT INTO backup_probe VALUES(1,1,zeroblob(8388608));");
        Assert.True(File.Exists(db.Path + "-wal"));
        var task = service.RunAsync("manual", null, CancellationToken.None);
        // Wait until the output is being made, while the source stays open.
        using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        while (!task.IsCompleted && !Directory.EnumerateFiles(destination.Path, "*.partial").Any())
            await Task.Delay(10, limit.Token);
        var wroteWhileRunning = !task.IsCompleted;
        Sql(writer, "UPDATE backup_probe SET a=2,b=2");
        Assert.True(wroteWhileRunning);
        Assert.True(await task);
        var file = Assert.Single(service.Status().Files);
        var path = Path.Combine(destination.Path, file.Name);
        Assert.False(File.Exists(path + "-wal"));
        Assert.False(File.Exists(path + "-shm"));
        DatabaseBackups.Verify(path);
        using var snapshot = Open(path, SqliteOpenMode.ReadOnly);
        Assert.Equal(1L, Sql(snapshot, "SELECT count(*) FROM backup_probe WHERE a=b AND a IN (1,2) AND length(payload)=8388608"));
        Assert.Equal(2L, Sql(writer, "SELECT a FROM backup_probe"));
        Assert.Equal("completed", service.Status().LastRun?.State);
        using var download = service.Download(file.Name);
        Assert.NotNull(download);
        Assert.Equal(file.SizeBytes, download.Length);
        Assert.Null(service.Download("../test.db"));
        Assert.Null(service.Download("last-backup.json"));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public async Task PublishedBackupPermissionsRespectSharedGroupOption(bool shared)
    {
        if (OperatingSystem.IsWindows()) return;
        using var db = new TestDatabase();
        using var destination = new Destination();
        var service = Service(db.Path, new() { Directory = destination.Path, GroupWritable = shared });
        var privateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite;
        var sharedMode = privateMode | UnixFileMode.GroupRead | UnixFileMode.GroupWrite;
        var partial = Path.Combine(destination.Path, ".permission-probe.partial");
        DatabaseBackups.CopyOnline(db.Path, partial, CancellationToken.None);
        Assert.Equal(privateMode, File.GetUnixFileMode(partial));
        File.Delete(partial);

        Assert.True(await service.RunAsync("scheduled", null, CancellationToken.None));
        var file = Assert.Single(service.Status().Files);
        var path = Path.Combine(destination.Path, file.Name);
        Assert.Equal(shared ? sharedMode : privateMode, File.GetUnixFileMode(path));
        DatabaseBackups.Verify(path);
        if (shared)
        {
            Assert.Equal(sharedMode, File.GetUnixFileMode(Path.Combine(destination.Path, "last-backup.json")));
            Assert.Equal(sharedMode, File.GetUnixFileMode(Path.Combine(destination.Path, "last-scheduled-backup.json")));
        }
        Assert.Empty(Directory.GetFiles(destination.Path, "*.partial"));
    }

    [Fact]
    public async Task CancelledOrUnavailableBackupDoesNotRotatePreviousFiles()
    {
        using var db = new TestDatabase();
        using var destination = new Destination();
        var service = Service(db.Path, new() { Directory = destination.Path, Retention = new() { Daily=1, Weekly=0, Monthly=0 } });
        Assert.True(await service.RunAsync("manual", null, CancellationToken.None));
        var old = Assert.Single(service.Status().Files);
        using var cancel = new CancellationTokenSource();
        cancel.Cancel();
        Assert.False(await service.RunAsync("manual", null, cancel.Token));
        Assert.Equal(old, Assert.Single(service.Status().Files));
        Assert.Empty(Directory.GetFiles(destination.Path, "*.partial"));
        Assert.Equal("failed", service.Status().LastRun?.State);
        File.Delete(Path.Combine(destination.Path, DatabaseBackups.TargetMarker));
        Assert.False(await service.RunAsync("manual", null, CancellationToken.None));
        Assert.NotNull(service.Status().Error);
        Assert.True(File.Exists(Path.Combine(destination.Path, old.Name)));
    }

    [Fact]
    public async Task DoesNotCreateMissingSourceOrBackupDirectoryAndSerializesAcrossInstances()
    {
        using var db = new TestDatabase();
        using var destination = new Destination();
        var options = new BackupOptions { Directory = destination.Path };
        var nonexistent = db.Path + ".missing";
        Assert.False(await Service(nonexistent, options).RunAsync("cli", null, CancellationToken.None));
        Assert.False(File.Exists(nonexistent));
        var service = Service(db.Path, options);
        using (var locked = new FileStream(db.Path+".backup.lock", FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            Assert.False(service.TryQueue());
            Assert.False(await service.RunAsync("cli", null, CancellationToken.None));
        }
        Assert.True(service.TryQueue());
        Assert.False(service.TryQueue());
        Assert.True(service.TakeQueued());
        service.CompleteQueued();
        Assert.Empty(service.Status().Files);
        var absent = Path.Combine(destination.Path, "unmounted");
        Assert.False(await service.RunAsync("cli", absent, CancellationToken.None));
        Assert.False(Directory.Exists(absent));
    }

    [Fact]
    public async Task DailySchedulePersistsAcrossServiceRestartsAndUsesConfiguredTimeZone()
    {
        using var db = new TestDatabase();
        using var destination = new Destination();
        var time = new FakeTimeProvider(new DateTimeOffset(2026, 12, 15, 2, 0, 0, TimeSpan.Zero));
        var options = new BackupOptions { Directory = destination.Path, Enabled = true, TimeZone = "Europe/Amsterdam" };
        var service = Service(db.Path, options, time);
        Assert.True(service.ScheduledDue());
        Assert.True(await service.RunAsync("scheduled", null, CancellationToken.None));
        Assert.False(Service(db.Path, options, time).ScheduledDue());
        time.Advance(TimeSpan.FromHours(24));
        Assert.True(Service(db.Path, options, time).ScheduledDue());
    }

    [Fact]
    public void RetentionKeepsNewestOfEachDistinctPeriodWithoutOverlappingCopies()
    {
        DatabaseBackupFile File(string name, int month, int day, int hour = 3) =>
            new(name, new DateTimeOffset(2026, month, day, hour, 0, 0, TimeSpan.Zero), "manual", 1);
        var files = new[]
        {
            File("today",12,15,12), File("earlier",12,15), File("yesterday",12,14),
            File("last-week",12,8), File("older-week",12,5), File("last-month",11,15), File("older-month",10,15)
        };
        var retired = DatabaseBackups.Retire(files, new() { Daily=2, Weekly=2, Monthly=2 }, TimeZoneInfo.Utc);
        Assert.Equal(new[] { "earlier", "older-week", "older-month" }, retired.Select(f=>f.Name));
    }
}
