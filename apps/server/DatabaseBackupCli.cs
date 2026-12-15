using System.Runtime.InteropServices;

namespace KoboLogicPuzzles.Server;

internal static class DatabaseBackupCli
{
    internal static async Task<int> RunAsync(string[] args)
    {
        var builder = Host.CreateApplicationBuilder(args);
        var options = builder.Configuration.GetSection("Backup").Get<BackupOptions>() ?? new();
        if (!options.Valid() || string.IsNullOrWhiteSpace(builder.Configuration["output"] ?? options.Directory))
        {
            Console.Error.WriteLine("backup [--output <existing dedicated directory>] (configure Backup:Directory and create the target marker; see DATABASE-BACKUPS.md)");
            return 2;
        }
        using var logger = LoggerFactory.Create(logging => logging.AddSimpleConsole());
        using var cancellation = new CancellationTokenSource();
        using var terminate = OperatingSystem.IsLinux() ? PosixSignalRegistration.Create(PosixSignal.SIGTERM, context =>
        {
            context.Cancel = true;
            cancellation.Cancel();
        }) : null;
        ConsoleCancelEventHandler handler = (_, eventArgs) =>
        {
            eventArgs.Cancel = true;
            cancellation.Cancel();
        };
        Console.CancelKeyPress += handler;
        try
        {
            var service = new DatabaseBackups(options, builder.Configuration, TimeProvider.System, logger.CreateLogger<DatabaseBackups>());
            return await service.RunAsync("cli", builder.Configuration["output"], cancellation.Token) ? 0 : 1;
        }
        finally { Console.CancelKeyPress -= handler; }
    }
}
