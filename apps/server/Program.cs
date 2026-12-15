using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Placement;
using System.Runtime.InteropServices;
using KoboLogicPuzzles.Server;
using KoboLogicPuzzles.Server.GrandGames;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Slitherlink;

// Backup is a read-only operation on an existing database; do not initialize
// or migrate the source, start Kestrel, or create catalog workers.
if (args.FirstOrDefault() == "backup")
    return await DatabaseBackupCli.RunAsync(args[1..]);

var command = args.FirstOrDefault() is "refresh" or "refresh-fill-a-pix" or "hashi-generate" or "hashi-status"
    or "slitherlink-generate" or "slitherlink-import" or "slitherlink-status"
    or "refresh-extra-collections" or "nurikabe-generate" or "nurikabe-import" or "nurikabe-refresh" or "nurikabe-status"
    or "placement-generate" or "placement-refresh" or "placement-status" or "link-a-pix-import" or "link-a-pix-refresh" or "link-a-pix-status"
    or "akari-generate" or "akari-import" or "grandgames-refresh" or "personal-collections" or "puzzle-team-refresh" ? args[0] : null;
var builder = WebApplication.CreateBuilder(command is null ? args : args[1..]);
Server.AddServices(builder);
await using var app = builder.Build();
app.Services.GetRequiredService<PuzzleStore>().Initialize();

if (command is null)
{
    Server.MapEndpoints(app);
    await app.RunAsync();
    return 0;
}

using var cancellation = new CancellationTokenSource();
using var terminate = OperatingSystem.IsLinux() ? PosixSignalRegistration.Create(PosixSignal.SIGTERM, context =>
{
    context.Cancel = true;
    cancellation.Cancel();
}) : null;
Console.CancelKeyPress += (_, eventArgs) =>
{
    eventArgs.Cancel = true;
    cancellation.Cancel();
};

try
{
    if (command == "akari-generate")
    {
        var size = app.Configuration.GetValue("size", 25);
        var seed = app.Configuration.GetValue("seed", Random.Shared.Next());
        var difficulty = app.Configuration["difficulty"] ?? "medium";
        var diagnostic = app.Configuration.GetValue("diagnostic", false);
        var (status, id) = await app.Services.GetRequiredService<AkariGeneration>().GenerateAsync(
            size, difficulty, seed, diagnostic, cancellation.Token);
        Console.WriteLine($"{status}: {id}");
        return status is "stored" or "duplicate" or "verified" ? 0 : 1;
    }
    if (command == "akari-import")
    {
        var file = app.Configuration["file"];
        if (string.IsNullOrWhiteSpace(file))
        {
            Console.Error.WriteLine("akari-import --file <authorized JSON pack>");
            return 2;
        }
        var added = await AkariPack.ImportAsync(app.Services.GetRequiredService<PuzzleStore>(), file, cancellation.Token);
        Console.WriteLine($"Imported {added} new verified Akari boards.");
        return 0;
    }
    if (command == "personal-collections")
        return await PersonalCollectionsCli.RunAsync(app, cancellation.Token);
    if (command == "puzzle-team-refresh")
    {
        var target = app.Configuration["game"];
        PuzzleGame? game = null;
        if (target is not null)
        {
            if (!PuzzleFilter.TryParseGame(target, out var selected) || !PuzzleTeamCollections.Slots.Any(slot => slot.Game == selected))
            {
                var games = string.Join('|', PuzzleTeamCollections.Slots.Select(slot => slot.Slug).Distinct().Order());
                Console.Error.WriteLine($"puzzle-team-refresh [--game {games}]");
                return 2;
            }
            game = selected;
        }
        var source = app.Services.GetRequiredService<PuzzleTeamCollections>();
        if (!source.Enabled)
        {
            Console.Error.WriteLine("Set PuzzleTeamCollections__Enabled=true to import Puzzle Team puzzles.");
            return 2;
        }
        var added = await source.RefreshAsync(game, cancellation.Token);
        Console.WriteLine($"Puzzle Team imported {added} new verified puzzles.");
        return 0;
    }
    if (command == "refresh-extra-collections")
    {
        var refresh = app.Services.GetRequiredService<ExtraCollectionRefresh>();
        var target = app.Configuration["game"];
        var source = app.Configuration["source"];
        var supported = new[] { PuzzleGame.Nonogram, PuzzleGame.Hashi, PuzzleGame.Shikaku, PuzzleGame.Shakashaka, PuzzleGame.Akari }.Concat(LogicGrid.Games).ToArray();
        PuzzleGame? chosen = PuzzleFilter.TryParseGame(target, out var selected) && supported.Contains(selected) ? selected : null;
        if (target is not null && chosen is null || source is not (null or "janko" or "world-at-play" or "sen-ltd" or "wikimedia-commons") ||
            source == "world-at-play" && chosen is not (null or PuzzleGame.Nonogram) ||
            source == "wikimedia-commons" && chosen is PuzzleGame.Nonogram or PuzzleGame.Hashi ||
            source == "sen-ltd" && chosen == PuzzleGame.Shakashaka ||
            chosen is { } selectedGame && (LogicGrid.Games.Contains(selectedGame) || selectedGame == PuzzleGame.Akari) && source is not (null or "janko"))
        {
            Console.Error.WriteLine("refresh-extra-collections [--game nonogram|hashi|shikaku|shakashaka|akari|masyu|tapa|yajilin|heyawake|fillomino] [--source world-at-play|sen-ltd|wikimedia-commons|janko] [--allow-non-commercial true]");
            return 2;
        }
        if (source != "janko")
        {
            var (nonograms, hashi) = await refresh.ImportBundledAsync(source, chosen, cancellation.Token);
            var grids = await refresh.ImportGridExamplesAsync(source, chosen, cancellation.Token);
            Console.WriteLine($"Bundled sources imported {nonograms} Nonograms, {hashi} Hashi boards and {grids} Shikaku or Shakashaka boards.");
        }
        if (source is null or "janko")
        {
            var options = app.Services.GetRequiredService<ExtraCollectionOptions>();
            var nonCommercial = app.Configuration.GetValue("allow-non-commercial", options.AllowNonCommercial);
            foreach (var game in supported)
            {
                if (chosen is not null && chosen != game)
                    continue;
                var (added, more) = await refresh.RefreshJankoAsync(game, nonCommercial, true, cancellation.Token);
                Console.WriteLine($"Janko imported {added} {game} puzzles." +
                    (more ? " Run the command again to continue the archive scan." : ""));
            }
        }
        return 0;
    }
    if (command == "refresh-fill-a-pix")
    {
        var results = await Task.WhenAll(FillAPixSources.Catalogs.Select(RefreshFillAPixAsync));
        return results.All(success => success) ? 0 : 1;
    }
    if (command == "grandgames-refresh")
    {
        var collections = app.Services.GetRequiredService<GrandGamesCollections>();
        var selected = app.Configuration["game"];
        var feeds = GrandGamesCollections.Feeds;
        if (selected is not null)
        {
            if (!PuzzleFilter.TryParseGame(selected, out var game) || !feeds.Any(feed => feed.Game == game))
            {
                Console.Error.WriteLine("grandgames-refresh [--game nonogram|hashi|nurikabe|galaxies|tents|battleships|link-a-pix|shikaku]");
                return 2;
            }
            feeds = feeds.Where(feed => feed.Game == game).ToArray();
        }
        foreach (var feed in feeds)
        {
            var result = await collections.Refresh(feed, true, cancellation.Token);
            Console.WriteLine($"GrandGames {feed.Game} added {result.Added}, already had {result.Present}, skipped {result.Skipped}, and reached the proof limit on {result.Inconclusive}." +
                (result.More ? " Run the command again to continue the catalog." : ""));
        }
        return 0;
    }
    if (command.StartsWith("slitherlink-", StringComparison.Ordinal))
        return await SlitherlinkCli.RunAsync(command, app, cancellation.Token);
    if (command.StartsWith("nurikabe-", StringComparison.Ordinal))
        return await NurikabeCli.RunAsync(command, app, cancellation.Token);
    if (command.StartsWith("placement-", StringComparison.Ordinal))
        return await PlacementCli.RunAsync(command, app, cancellation.Token);
    if (command.StartsWith("link-a-pix-", StringComparison.Ordinal))
        return await LinkAPixCli.RunAsync(command, app, cancellation.Token);
    if (command != "refresh")
        return await HashiCli.RunAsync(command, app, cancellation.Token);
    var count = await app.Services.GetRequiredService<PuzzleLibrary>().RefreshAsync(cancellation.Token);
    Console.WriteLine(count is null ? "Another refresh updated the WebPBN catalog."
        : $"WebPBN catalog refreshed with {count} puzzles.");
    return 0;
}
catch (GrandGamesRateLimited exception)
{
    Console.Error.WriteLine($"GrandGames requested a pause of {exception.Delay} before continuing. The refresh position was saved.");
    return 1;
}
catch (Exception exception) when (exception is HttpRequestException or InvalidDataException or OperationCanceledException)
{
    if (command == "refresh")
        app.Logger.LogError(exception, "WebPBN refresh failed. The previous catalog remains available.");
    else if (command == "refresh-extra-collections")
        app.Logger.LogError(exception, "Extra collection refresh stopped.");
    else if (command == "refresh-fill-a-pix")
        app.Logger.LogError(exception, "Fill-a-Pix refresh stopped.");
    else if (command == "grandgames-refresh")
        app.Logger.LogError(exception, "GrandGames refresh stopped.");
    else if (command == "personal-collections")
        app.Logger.LogError(exception, "Personal collection import stopped.");
    else if (command == "puzzle-team-refresh")
        app.Logger.LogError(exception, "Puzzle Team collection refresh stopped.");
    else if (command.StartsWith("slitherlink-", StringComparison.Ordinal))
        app.Logger.LogError(exception, "Slitherlink command stopped.");
    else if (command.StartsWith("nurikabe-", StringComparison.Ordinal))
        app.Logger.LogError(exception, "Nurikabe command stopped.");
    else if (command.StartsWith("akari-", StringComparison.Ordinal))
        app.Logger.LogError(exception, "Akari command stopped.");
    else if (command.StartsWith("placement-", StringComparison.Ordinal))
        app.Logger.LogError(exception, "Placement command stopped.");
    else if (command.StartsWith("link-a-pix-", StringComparison.Ordinal))
        app.Logger.LogError(exception, "Link-a-Pix command stopped.");
    else
        app.Logger.LogError(exception, "Hashi command stopped.");
    return 1;
}

async Task<bool> RefreshFillAPixAsync(FillAPixSource source)
{
    try
    {
        var store = app.Services.GetRequiredService<PuzzleStore>();
        var count = await app.Services.GetRequiredService<FillAPixLibrary>()
            .RefreshAsync(source, store.GetFillAPixRefreshState(source), cancellation.Token);
        Console.WriteLine(count is null ? $"Another refresh updated {source.Slug()}."
            : $"Fill-a-Pix refreshed {source.Slug()} with {count} puzzles.");
        return true;
    }
    catch (GrandGamesRateLimited exception)
    {
        Console.Error.WriteLine($"GrandGames requests are paused for {exception.Delay}. The Fill-a-Pix catalog position was saved.");
        return false;
    }
    catch (Exception exception) when (!cancellation.IsCancellationRequested &&
        exception is (HttpRequestException or InvalidDataException or OperationCanceledException))
    {
        app.Logger.LogError(exception, "Fill-a-Pix refresh failed for {Source}. The previous catalog remains available.", source.Slug());
        return false;
    }
}

public partial class Program;
