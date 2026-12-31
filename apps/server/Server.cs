using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.GrandGames;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Slitherlink;
using Microsoft.AspNetCore.Diagnostics;
using Microsoft.Extensions.Diagnostics.HealthChecks;
using Microsoft.Extensions.Options;

namespace KoboLogicPuzzles.Server;

public static class Server
{
    public static void AddServices(WebApplicationBuilder builder)
    {
        var services = builder.Services;
        RemoteAccess.AddServices(builder);
        services.AddProblemDetails();
        services.AddHealthChecks().AddCheck<StorageHealthCheck>("sqlite");
        services.AddOptions<WebPbnOptions>().BindConfiguration("WebPbn").ValidateDataAnnotations().ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<WebPbnOptions>>().Value);
        services.AddOptions<HashiGenerationOptions>().BindConfiguration("HashiGeneration").ValidateDataAnnotations().ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<HashiGenerationOptions>>().Value);
        services.AddSingleton<IHashiCandidateGenerator, BridgesGenerator>();
        services.AddSingleton<HashiInventory>();
        services.AddHostedService<HashiInventoryWorker>();
        services.AddOptions<SlitherlinkOptions>().BindConfiguration("SlitherlinkGeneration").ValidateDataAnnotations().ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<SlitherlinkOptions>>().Value);
        services.AddOptions<NurikabeOptions>().BindConfiguration("NurikabeGeneration").ValidateDataAnnotations().ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<NurikabeOptions>>().Value);
        services.AddSingleton<NurikabeInventory>();
        services.AddHostedService<NurikabeInventoryWorker>();
        services.AddSingleton<NurikabeImporter>();
        services.AddSingleton(new NurikabeCollectionOptions
        {
            RefreshEnabled = builder.Configuration.GetValue("NurikabeCollections:RefreshEnabled",
                builder.Configuration.GetValue("CatalogRefresh:Enabled", true)),
        });
        services.AddHostedService<NurikabeCollectionsWorker>();
        services.AddHttpClient<NurikabeCollections>(http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        services.AddSingleton<LoopyGenerator>();
        services.AddSingleton<SlitherlinkImporter>();
        services.AddSingleton<SlitherlinkInventory>();
        services.AddHostedService<SlitherlinkInventoryWorker>();
        services.AddSingleton(provider => new PuzzleStore(
            provider.GetRequiredService<IConfiguration>()["Storage:DatabasePath"] ?? "data/kobologicpuzzles.db"));
        services.AddSingleton(TimeProvider.System);
        services.AddOptions<BackupOptions>().BindConfiguration("Backup")
            .Validate(options => options.Valid(), "Invalid database backup configuration.").ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<BackupOptions>>().Value);
        services.AddSingleton<DatabaseBackups>();
        services.AddHostedService<DatabaseBackupWorker>();
        services.AddSingleton<PuzzleLibrary>();
        services.AddSingleton<IPuzzleProvider, WebPbnPuzzleProvider>();
        services.AddSingleton<IPuzzleProvider, LocalHashiPuzzleProvider>();
        services.AddSingleton<IPuzzleProvider, FillAPixPuzzleProvider>();
        services.AddSingleton<IPuzzleProvider, SlitherlinkPuzzleProvider>();
        services.AddSingleton<IPuzzleProvider, NurikabePuzzleProvider>();
        services.AddSingleton<IPuzzleProvider, GalaxiesPuzzleProvider>();
        foreach (var game in PlacementBoard.Games)
            services.AddSingleton<IPuzzleProvider>(provider => new PlacementPuzzleProvider(provider.GetRequiredService<PuzzleStore>(), game));
        services.AddSingleton<PlacementCollections>();
        services.AddSingleton<PlacementInventory>();
        services.AddHostedService<PlacementInventoryWorker>();
        services.AddHostedService<PlacementCollectionsWorker>();
        services.AddHttpClient("placement-collections", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        services.AddSingleton<GalaxiesCollections>();
        services.AddHostedService(provider => provider.GetRequiredService<GalaxiesCollections>());
        services.AddHttpClient("galaxies", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        services.AddSingleton<IPuzzleProvider, LinkAPixPuzzleProvider>();
        foreach (var game in ImportedGrid.StoredGames)
            services.AddSingleton<IPuzzleProvider>(provider => new ImportedGridProvider(provider.GetRequiredService<PuzzleStore>(), game));
        services.AddHostedService<LogigramCollections>();
        services.AddHostedService<LogigramPdfCollections>();
        services.AddHttpClient("logicgrid", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(45);
            http.MaxResponseContentBufferSize = 4 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { AllowAutoRedirect = false,
            UseCookies = false, AutomaticDecompression = System.Net.DecompressionMethods.All });
        services.AddSingleton<AkariGeneration>();
        services.AddHostedService<AkariInventoryWorker>();
        services.AddSingleton<PuzzleTeamImporter>();
        services.AddSingleton<PuzzleTeamCollections>();
        services.AddHostedService(provider => provider.GetRequiredService<PuzzleTeamCollections>());
        services.AddHttpClient("puzzle-team", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            AllowAutoRedirect = false,
            AutomaticDecompression = System.Net.DecompressionMethods.All,
        });
        services.AddSingleton<LinkAPixCollections>();
        services.AddHostedService<LinkAPixRefreshWorker>();
        services.AddHttpClient("link-a-pix", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        services.AddSingleton<GrandGamesRequests>();
        services.AddSingleton<GrandGamesCollections>();
        services.AddHostedService<GrandGamesWorker>();
        services.AddHttpClient(KrazyDadRequests.ClientName, http =>
        {
            http.Timeout = TimeSpan.FromSeconds(45);
            http.MaxResponseContentBufferSize = 32 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            AllowAutoRedirect = false,
            AutomaticDecompression = System.Net.DecompressionMethods.All,
            PooledConnectionLifetime = TimeSpan.FromMinutes(5),
        });
        services.AddSingleton(provider => new KrazyDadRequests(provider.GetRequiredService<PuzzleStore>(),
            provider.GetRequiredService<TimeProvider>(), provider.GetRequiredService<IHttpClientFactory>().CreateClient(KrazyDadRequests.ClientName)));
        services.AddSingleton<PersonalCollectionImporter>();
        services.AddSingleton<PersonalCollections>();
        services.AddHostedService<PersonalCollectionsWorker>();
        services.AddHttpClient("personal-collections", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            AllowAutoRedirect = false,
            AutomaticDecompression = System.Net.DecompressionMethods.All,
        });
        services.AddHttpClient("grandgames", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            AutomaticDecompression = System.Net.DecompressionMethods.All,
        });
        services.AddSingleton<PuzzleProviders>();
        services.AddHostedService<Solvability.SolvabilityWorker>();
        services.AddSingleton<GameCatalog>();
        services.AddOptions<TitleTranslationOptions>().BindConfiguration("TitleTranslation")
            .Validate(options => options.Valid(), "Invalid title translation configuration.").ValidateOnStart();
        services.AddSingleton(provider => provider.GetRequiredService<IOptions<TitleTranslationOptions>>().Value);
        services.AddHttpClient("title-translations", http => http.Timeout = TimeSpan.FromSeconds(30));
        services.AddSingleton<LibreTitleTranslator>();
        services.AddHostedService<TitleTranslationWorker>();
        services.AddSingleton<GameProgressBackup>();
        services.AddSingleton<RefreshActivity>();
        services.AddSingleton<DashboardRefreshes>();
        if (builder.Configuration.GetValue("CatalogRefresh:Enabled", true) && RefreshActivity.Allowed(builder.Configuration, "webpbn"))
            services.AddHostedService<CatalogRefreshWorker>();
        if (builder.Configuration.GetValue("FillAPix:RefreshEnabled", builder.Configuration.GetValue("CatalogRefresh:Enabled", true)))
            services.AddHostedService<FillAPixRefreshWorker>();
        if (builder.Configuration.GetValue("SlitherlinkCollections:RefreshEnabled", builder.Configuration.GetValue("CatalogRefresh:Enabled", true)))
            services.AddHostedService<SlitherlinkCollectionRefreshWorker>();
        services.AddSingleton(new ExtraCollectionOptions
        {
            BundledEnabled = builder.Configuration.GetValue("ExtraCollections:BundledEnabled",
                builder.Configuration.GetValue("CatalogRefresh:Enabled", true)),
            JankoEnabled = builder.Configuration.GetValue("ExtraCollections:JankoEnabled", false),
            AllowNonCommercial = builder.Configuration.GetValue("ExtraCollections:AllowNonCommercial", false),
        });
        services.AddHostedService<ExtraCollectionWorker>();
        services.AddHttpClient<ExtraCollectionRefresh>(http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        services.AddHttpClient<PuzzleKitCollections>(http =>
        {
            http.Timeout = TimeSpan.FromSeconds(45);
            http.MaxResponseContentBufferSize = 32 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { UseCookies = false });
        if (builder.Configuration.GetValue("PuzzleKitCollections:RefreshEnabled", builder.Configuration.GetValue("CatalogRefresh:Enabled", true)))
            services.AddHostedService(provider => provider.GetRequiredService<PuzzleKitCollections>());
        services.AddHttpClient<SlitherlinkCollectionRefresh>(http =>
        {
            http.Timeout = TimeSpan.FromSeconds(45);
            http.MaxResponseContentBufferSize = 32 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            PooledConnectionLifetime = TimeSpan.FromMinutes(5),
        });
        services.AddHttpClient("fill-a-pix", http =>
        {
            http.Timeout = TimeSpan.FromSeconds(20);
            http.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            http.DefaultRequestHeaders.UserAgent.ParseAdd("KoboLogicPuzzles/1.0");
        }).ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler
        {
            UseCookies = false,
            AutomaticDecompression = System.Net.DecompressionMethods.All,
        });
        services.AddSingleton(provider => new FillAPixClient(provider.GetRequiredService<IHttpClientFactory>().CreateClient("fill-a-pix"),
            provider.GetRequiredService<GrandGamesRequests>()));
        services.AddSingleton<FillAPixLibrary>();
        services.AddSingleton(provider => new WebPbnClient(new HttpClient(new SocketsHttpHandler
        {
            PooledConnectionLifetime = TimeSpan.FromMinutes(5),
        })
        {
            BaseAddress = new Uri("https://webpbn.com/"),
            Timeout = TimeSpan.FromSeconds(20),
            MaxResponseContentBufferSize = 2 * 1024 * 1024,
        }, provider.GetRequiredService<WebPbnOptions>()));
    }

    public static void MapEndpoints(WebApplication app)
    {
        app.UseExceptionHandler(new ExceptionHandlerOptions
        {
            StatusCodeSelector = exception => exception switch
            {
                BadHttpRequestException badRequest => badRequest.StatusCode,
                HttpRequestException or InvalidDataException => StatusCodes.Status502BadGateway,
                TimeoutException or OperationCanceledException => StatusCodes.Status504GatewayTimeout,
                _ => StatusCodes.Status500InternalServerError,
            },
        });

        RemoteAccess.Configure(app);
        app.UseDefaultFiles();
        app.UseStaticFiles();
        app.MapHealthChecks("/health");
        GameApi.MapEndpoints(app);
        DashboardApi.MapEndpoints(app);
        DatabaseBackupApi.MapEndpoints(app);
    }

    internal static IResult BadRequest(string detail) => Results.Problem(detail, statusCode: StatusCodes.Status400BadRequest);
}

internal sealed class StorageHealthCheck(PuzzleStore store) : IHealthCheck
{
    public Task<HealthCheckResult> CheckHealthAsync(HealthCheckContext context, CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();
        return Task.FromResult(store.HasCurrentSchema() ? HealthCheckResult.Healthy() :
            HealthCheckResult.Unhealthy("The puzzle database has an unexpected schema version."));
    }
}
