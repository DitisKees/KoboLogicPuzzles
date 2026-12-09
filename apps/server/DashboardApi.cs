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
}
