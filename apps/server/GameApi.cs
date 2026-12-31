using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Slitherlink;
using Microsoft.AspNetCore.Mvc;

namespace KoboLogicPuzzles.Server;

internal static class GameApi
{
    public static void MapEndpoints(WebApplication app)
    {
        var api = app.MapGroup("/api/v2").WithMetadata(new PuzzleClientEndpoint());
        if (app.Services.GetRequiredService<RemoteAccess>().Enabled)
            api.RequireAuthorization(RemoteAccess.Policy);
        var management = app.MapGroup("/api/v2");
        api.MapGet("/capabilities", (HashiGenerationOptions options, SlitherlinkOptions slitherlink, NurikabeInventory nurikabe, PlacementInventory placement, AkariGeneration akari, PuzzleStore store, TitleTranslationOptions translations) =>
        {
            var sources = store.ListSlitherlinkSources();
            if (slitherlink.Enabled)
                sources.TryAdd(LoopyGenerator.Source, LoopyGenerator.SourceName);
            var nurikabeSources = nurikabe.Sources();
            var catalog = store.ReadDashboardCatalog();
            var linkSources = Sources(LinkSources.Game);
            var hashiSources = Sources("hashi");
            var galaxiesSources = Sources("galaxies");
            var tentsSources = placement.Sources(PuzzleGame.Tents, catalog);
            var battleshipsSources = placement.Sources(PuzzleGame.Battleships, catalog);
            var games = GetGames(options, store, sources.Count > 0, nurikabeSources.Count > 0, galaxiesSources.Count > 0);
            if (linkSources.Count > 0)
                games.Add(LinkSources.Game);
            if (tentsSources.Count > 0)
                games.Add("tents");
            if (battleshipsSources.Count > 0)
                games.Add("battleships");
            if (options.Enabled)
                hashiSources.TryAdd("bridges", new("Bridges", "generated"));
            var puzzleSources = new Dictionary<string, Dictionary<string, PuzzleSource>>
            {
                ["hashi"] = hashiSources,
                ["nonogram"] = Sources("nonogram"),
                ["fill-a-pix"] = Sources(FillAPixSources.Game),
                ["slitherlink"] = sources.ToDictionary(pair => pair.Key,
                    pair => new PuzzleSource(pair.Value, pair.Key == LoopyGenerator.Source ? "generated" : "collection")),
                ["nurikabe"] = nurikabeSources,
                ["galaxies"] = galaxiesSources,
                ["tents"] = tentsSources,
                ["battleships"] = battleshipsSources,
                ["link-a-pix"] = linkSources,
            };
            foreach (var game in ImportedGrid.StoredGames)
            {
                var slug = ImportedGrid.Slug(game);
                var gameSources = Sources(slug);
                if (game == PuzzleGame.Akari && akari.Enabled && akari.Available)
                    gameSources.TryAdd(AkariGeneration.Source, new(AkariGeneration.SourceName, "generated"));
                puzzleSources.Add(slug, gameSources);
                if (gameSources.Count > 0)
                    games.Add(slug);
            }
            return new
            {
                ApiVersion = 2,
                SchemaVersion = 1,
                AdvancedFilters = true,
                GalaxiesVariantFilter = true,
                ExtraCollections = true,
                ProgressSync = true,
                CatalogOrdering = true,
                MetadataSync = true,
                TitleLanguages = translations.Targets,
                Games = games,
                SlitherlinkSources = sources,
                PuzzleSources = puzzleSources,
            };

            Dictionary<string, PuzzleSource> Sources(string game) => catalog.Where(row => row.Game == game && (row.Total > 0 || row.Source == "webpbn"))
                .ToDictionary(row => row.Source, row => new PuzzleSource(row.SourceName, row.SourceKind), StringComparer.Ordinal);
        });
        management.MapGet("/akari/status", (AkariGeneration akari) => akari.Status());
        management.MapGet("/link-a-pix/status", (LinkAPixCollections collections) => collections.Status());
        management.MapGet("/puzzle-team/status", (PuzzleTeamCollections collections) => collections.Status());
        management.MapGet("/solvability/status", (PuzzleStore store) => store.SolvabilityStatus());
        management.MapGet("/hashi/status", (HashiInventory inventory) => inventory.GetStatus());
        management.MapGet("/slitherlink/status", (SlitherlinkInventory inventory) => inventory.GetStatus());
        management.MapGet("/nurikabe/status", (NurikabeInventory inventory) => inventory.GetStatus());
        management.MapGet("/tents/status", (PlacementInventory inventory) => inventory.GetStatus(PuzzleGame.Tents));
        management.MapGet("/battleships/status", (PlacementInventory inventory) => inventory.GetStatus(PuzzleGame.Battleships));

        api.MapGet("/puzzles", (GameCatalog catalog, string? game, int? width, int? height, string? difficulty, string? solvability,
            string? widthFilter, string? heightFilter, string? difficultyFilter, string? solvabilityFilter, string? sizeFilter,
            string? beforeId, string? tiling, string? tilingFilter, string? source, string? sourceFilter, int limit = 50, bool includeCollections = false,
            bool unsolvedFirst = false, bool beforeSolved = false, string? order = null, string? orderCursor = null, string? variant = null, string? variantFilter = null) =>
        {
            var filter = PuzzleFilter.Parse(game, width, height, difficulty, solvability,
                widthFilter, heightFilter, difficultyFilter, solvabilityFilter, sizeFilter, tiling, tilingFilter, source, sourceFilter, includeCollections, variant, variantFilter);
            if (filter is null || limit is < 1 or > 100)
                return Server.BadRequest("Supply a supported game, valid filters, and a limit of 1–100.");
            PuzzleId? before = null;
            if (beforeId is not null && (!PuzzleId.TryParse(beforeId, out before) || before.Game != filter.Game))
                return Server.BadRequest("The catalog cursor must belong to the requested game.");
            if (beforeSolved && (!unsolvedFirst || before is null))
                return Server.BadRequest("A solved cursor requires unsolvedFirst and beforeId.");
            try
            {
                filter = catalog.WithOrder(filter, order, orderCursor, before);
                return Results.Ok(catalog.List(filter, before, limit, unsolvedFirst, beforeSolved));
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        });

        api.MapGet("/puzzles/{id}", async (string id, bool? includeSolution, PuzzleProviders providers, PuzzleStore store,
            CancellationToken cancellationToken) =>
        {
            if (!PuzzleId.TryParse(id, out var puzzleId))
                return Server.BadRequest("Supply a namespaced puzzle ID such as nonogram-webpbn-12 or fill-a-pix-janko-12.");
            var definition = await providers.GetDefinitionAsync(puzzleId, includeSolution == true, cancellationToken);
            return definition is null ? Results.NotFound() : Results.Ok(store.WithTitleTranslations(definition));
        });

        api.MapGet("/puzzles/metadata", (string[] id, GameCatalog catalog) =>
        {
            try
            {
                return Results.Ok(catalog.ListMetadata(id));
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        });

        api.MapPost("/puzzles/metadata", (MetadataSyncRequest request, GameCatalog catalog, HttpContext context) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            try
            {
                return Results.Ok(new { Records = catalog.SyncMetadata(request.Versions) });
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        }).WithMetadata(new RequestSizeLimitAttribute(64 * 1024));

        api.MapPost("/offline-queue", async (GameOfflineQueueRequest request, GameCatalog catalog, CancellationToken cancellationToken) =>
        {
            try
            {
                return Results.Ok(await catalog.TopUpAsync(request, cancellationToken));
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        });

        api.MapPost("/progress", async (GameProgressUpload upload, GameProgressBackup backup, CancellationToken cancellationToken) =>
        {
            try
            {
                return Results.Ok(await backup.SaveAsync(upload, cancellationToken));
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        }).WithMetadata(new RequestSizeLimitAttribute(16 * 1024 * 1024));

        api.MapGet("/progress", (PuzzleStore store, HttpContext context) =>
        {
            context.Response.Headers.CacheControl = "no-store";
            return Results.Ok(new { Boards = store.ReadProgressIndex() });
        });
        api.MapPost("/progress/read", async (ProgressSyncRead request, GameProgressBackup backup, CancellationToken token) =>
        {
            try
            {
                return Results.Ok(new { Boards = await backup.ReadAsync(request, token) });
            }
            catch (ArgumentException exception)
            {
                return Server.BadRequest(exception.Message);
            }
        });

        api.MapGet("/restore", (PuzzleStore store, string? game, bool includeCollections = false) =>
        {
            if (game is null)
                return Results.Ok(store.RestoreGameProgress(null, includeCollections));
            return PuzzleFilter.TryParseGame(game, out var kind) ? Results.Ok(store.RestoreGameProgress(kind, includeCollections)) :
                Server.BadRequest("Supply a supported game.");
        });
    }

    private static List<string> GetGames(HashiGenerationOptions options, PuzzleStore store, bool hasSlitherlink, bool hasNurikabe, bool hasGalaxies)
    {
        var games = new List<string> { "nonogram" };
        if (options.Enabled || store.HasHashiPuzzles())
            games.Add("hashi");
        if (store.HasFillAPixPuzzles())
            games.Add(FillAPixSources.Game);
        if (hasSlitherlink)
            games.Add("slitherlink");
        if (hasNurikabe)
            games.Add("nurikabe");
        if (hasGalaxies)
            games.Add("galaxies");
        return games;
    }
}

