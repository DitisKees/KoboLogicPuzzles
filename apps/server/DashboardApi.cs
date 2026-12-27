using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal static class DashboardApi
{
    public static void MapEndpoints(WebApplication app)
    {
        app.MapGet("/dashboard", (HttpRequest request) => Results.Redirect($"{request.PathBase}/"));
        app.MapGet("/api/v2/dashboard/activity", (HttpContext context, PuzzleStore store, TimeProvider time,
            DateOnly from, DateOnly to, string? timeZone) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var zone = FindZone(timeZone);
            if (zone is null || !ValidRange(from, to))
                return Results.BadRequest("Invalid date range or time zone (maximum 366 days).");
            var today = DateOnly.FromDateTime(TimeZoneInfo.ConvertTime(time.GetUtcNow(), zone).DateTime);
            var summaryFrom = today.AddDays(-29);
            var days = store.ReadDashboardArrivalDays(from, to, zone);
            var summary = from <= summaryFrom && to >= today
                ? days.Where(row => string.CompareOrdinal(row.Day, summaryFrom.ToString("yyyy-MM-dd", System.Globalization.CultureInfo.InvariantCulture)) >= 0
                    && string.CompareOrdinal(row.Day, today.ToString("yyyy-MM-dd", System.Globalization.CultureInfo.InvariantCulture)) <= 0).ToArray()
                : store.ReadDashboardArrivalDays(summaryFrom, today, zone);
            return Results.Ok(new { Today = today, Days = days, Summary = summary });
        });
        app.MapGet("/api/v2/dashboard/activity/puzzles", (HttpContext context, PuzzleStore store,
            DateOnly day, string game, string source, string kind, string? timeZone, long? before) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var zone = FindZone(timeZone);
            if (zone is null || !ValidRange(day, day) || game.Length > 80 || source.Length > 200 ||
                kind is not ("collection" or "generated") || before <= 0)
                return Results.BadRequest("Invalid activity group or cursor.");
            const int pageSize = 50;
            var rows = store.ReadDashboardArrivals(day, zone, game, source, kind, before, pageSize + 1);
            var page = rows.Take(pageSize).ToArray();
            return Results.Ok(new { Puzzles = page, Next = rows.Count > pageSize ? (long?)page[^1].Sequence : null });
        });
        app.MapGet("/api/v2/dashboard/history", (HttpContext context, PuzzleStore store, RefreshActivity activity,
            DateOnly from, DateOnly to, string? timeZone, string? game, string? source, string? status, string? kind, long? before) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var zone = FindZone(timeZone);
            if (zone is null || !ValidRange(from, to) || before <= 0 ||
                game?.Length > 80 || source?.Length > 200 || status?.Length > 40 || kind is not ("catalog" or "refresh"))
                return Results.BadRequest("Invalid history filter.");
            var start = PuzzleStore.ArrivalMidnight(from, zone);
            var end = PuzzleStore.ArrivalMidnight(to.AddDays(1), zone);
            const int pageSize = 50;
            if (kind == "refresh")
            {
                var snapshot = activity.Snapshot();
                var rows = store.ReadRefreshHistory(start, end, game, source, status, before, pageSize + 1, snapshot);
                var page = rows.Take(pageSize).ToArray();
                var days = before is null ? store.ReadRefreshHistory(start, end, game, source, status, null, int.MaxValue, snapshot)
                    .GroupBy(row => DateOnly.FromDateTime(TimeZoneInfo.ConvertTime(row.Attempt.AttemptedAt, zone).DateTime))
                    .OrderBy(group => group.Key)
                    .Select(group => new RefreshHistoryDay(group.Key.ToString("yyyy-MM-dd", System.Globalization.CultureInfo.InvariantCulture),
                        group.Count(), group.Count(row => row.Attempt.Successful == true),
                        group.Count(row => row.Attempt.State is "failed" or "retry scheduled" or "rate limited"),
                        group.Count(row => row.Attempt.State == "interrupted"), group.Sum(row => row.Attempt.Processed),
                        group.Sum(row => row.Attempt.Added), group.Sum(row => row.Attempt.Duplicates),
                        group.Sum(row => row.Attempt.Rejected), group.Sum(row => row.Attempt.Inconclusive))).ToArray() : null;
                return Results.Ok(new { Rows = page, Days = days, Next = rows.Count > pageSize ? (long?)page[^1].Sequence : null });
            }
            else
            {
                var rows = store.ReadCatalogHistory(start, end, game, source, status, before, pageSize + 1);
                var page = rows.Take(pageSize).ToArray();
                var days = before is null ? store.ReadCatalogHistoryDays(from, to, zone, game, source, status) : null;
                return Results.Ok(new { Rows = page, Days = days, Next = rows.Count > pageSize ? (long?)page[^1].Sequence : null });
            }
        });
        app.MapGet("/api/v2/dashboard/solvability", (HttpContext context, PuzzleStore store, TimeProvider time, IConfiguration config) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var now = time.GetUtcNow();
            return Results.Ok(new
            {
                SampledAt = now,
                Enabled = config.GetValue("Solvability:Enabled", config.GetValue("CatalogRefresh:Enabled", true)),
                FetchMissingDefinitions = config.GetValue("Solvability:FetchMissingDefinitions", true),
                Version = Solvability.PuzzleSolvability.Version,
                Rows = store.ReadDashboardSolvability(now),
            });
        });
        app.MapGet("/api/v2/dashboard/duplicates", (HttpContext context, PuzzleStore store, string? game, bool? archived) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            return game?.Length > 80 ? Results.BadRequest("Invalid game.") : Results.Ok(store.ReadDuplicateOverview(game, archived ?? true));
        });
        app.MapGet("/api/v2/dashboard/duplicates/groups", (HttpContext context, PuzzleStore store,
            string? game, string? source, string? other, string? search, bool? archived, bool? transformed, string? afterGame, string? afterKey) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            if (game?.Length > 80 || source?.Length > 200 || other?.Length > 200 || search?.Length > 200 ||
                afterGame?.Length > 80 || afterKey?.Length > 200 || (afterGame is null) != (afterKey is null))
                return Results.BadRequest("Invalid duplicate filters.");
            const int size = 25;
            var rows = store.ReadDuplicateGroups(game, source, other, search, archived ?? true, transformed ?? false, afterGame, afterKey, size + 1);
            var page = rows.Take(size).ToArray();
            return Results.Ok(new { Groups = page, Next = rows.Count > size ? page[^1] : null });
        });
        app.MapGet("/api/v2/dashboard/duplicates/members", (HttpContext context, PuzzleStore store,
            string game, string key, bool? archived, bool? transformed, int? offset) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            if (game.Length > 80 || key.Length > 200 || offset is < 0 or > 1000000) return Results.BadRequest("Invalid group.");
            const int size = 50;
            var start = offset ?? 0;
            var rows = store.ReadDuplicateMembers(game, key, archived ?? true, transformed ?? false, start, size + 1);
            return Results.Ok(new { Members = rows.Take(size), Next = rows.Count > size ? (int?)(start + size) : null });
        });
        app.MapGet("/api/v2/dashboard/duplicates/history", (HttpContext context, PuzzleStore store,
            DateOnly from, DateOnly to, string? timeZone, string? game, string? source) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var zone = FindZone(timeZone);
            if (zone is null || !ValidRange(from, to) || game?.Length > 80 || source?.Length > 200)
                return Results.BadRequest("Invalid history range or filter.");
            return Results.Ok(store.ReadDuplicateDays(from,to,zone,game,source));
        });
        app.MapGet("/api/v2/dashboard", (HttpContext context, PuzzleStore store, HashiInventory hashi,
            SlitherlinkInventory slitherlink, NurikabeInventory nurikabe, PlacementInventory placement, LinkAPixCollections links,
            AkariGeneration akari, PuzzleTeamCollections puzzleTeam, DashboardRefreshes refreshes, TimeProvider time, TitleTranslationOptions translations) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            var linksCount = store.CountLinkAPix();
            var linkSources = links.Status();
            var teamStatus = puzzleTeam.Status();
            var catalog = store.ReadDashboardCatalog();
            return new
            {
                Catalog = catalog,
                Availability = store.ReadCatalogAvailability(),
                Hashi = hashi.GetStatus(),
                Slitherlink = slitherlink.GetStatus(),
                Nurikabe = nurikabe.GetStatus(),
                Tents = placement.GetStatus(PuzzleGame.Tents),
                Battleships = placement.GetStatus(PuzzleGame.Battleships),
                Akari = akari.Status(),
                LinkAPix = new { linksCount.Total, linksCount.Unstarted, linksCount.Solved, Sources = linkSources },
                ImportedGrids = store.CountImportedGrids(),
                DistinctCatalog = store.CountDashboardContentKeys(),
                PuzzleTeam = teamStatus,
                Refreshes = refreshes.Read(catalog, teamStatus, linkSources),
                TitleTranslations = new { translations.Enabled, Languages = store.CountTitleTranslations(translations.Targets) },
                SampledAt = time.GetUtcNow(),
            };
        });
    }

    private static bool ValidRange(DateOnly from, DateOnly to) =>
        from.Year >= 2000 && to.Year < 9999 && to.DayNumber - from.DayNumber is >= 0 and < 366;

    private static TimeZoneInfo? FindZone(string? id)
    {
        if (string.IsNullOrEmpty(id)) return TimeZoneInfo.Utc;
        try { return TimeZoneInfo.FindSystemTimeZoneById(id); }
        catch (TimeZoneNotFoundException) { return null; }
        catch (InvalidTimeZoneException) { return null; }
    }
}
