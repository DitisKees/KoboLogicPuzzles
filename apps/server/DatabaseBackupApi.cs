namespace KoboLogicPuzzles.Server;

internal static class DatabaseBackupApi
{
    internal static void MapEndpoints(WebApplication app)
    {
        // Intentionally not tagged as PuzzleClientEndpoint: the secure listener
        // rejects all of these even for an authenticated Kobo device.
        var group = app.MapGroup("/api/v2/dashboard/backups");
        group.MapGet("", (HttpContext context, DatabaseBackups backups) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            return Results.Ok(backups.Status());
        });
        group.MapPost("", (HttpContext context, DatabaseBackups backups) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            // A cross-origin HTML form cannot supply this header. No CORS
            // policy grants third-party sites access to management endpoints.
            if (context.Request.Headers["X-Puzzle-Backup"] != "1")
                return Results.BadRequest("Backup requests require the management action header.");
            if (!backups.Configured)
                return Results.Conflict("Configure a backup directory before starting a backup.");
            if (!backups.TryQueue())
                return Results.Conflict("A backup is already queued or running, or its lock is unavailable.");
            return Results.Accepted();
        });
        group.MapGet("/files/{name}", (string name, HttpContext context, DatabaseBackups backups) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            context.Response.Headers["X-Content-Type-Options"] = "nosniff";
            try
            {
                var stream = backups.Download(name);
                return stream is null ? Results.NotFound() :
                    Results.File(stream, "application/octet-stream", fileDownloadName: name);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidOperationException)
            {
                return Results.NotFound();
            }
        });
    }
}
