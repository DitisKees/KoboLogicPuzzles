using System.Text.Json;

namespace KoboLogicPuzzles.Server;

internal static class PersonalCollectionsCli
{
    internal static async Task<int> RunAsync(WebApplication app, CancellationToken token)
    {
        var config = app.Configuration;
        var source = PersonalSource.All.FirstOrDefault(item => item.Slug == config["source"]);
        PuzzleGame? game = null;
        if (config["game"] is { } kind)
        {
            if (!PuzzleFilter.TryParseGame(kind, out var parsed))
                return Usage();
            game = parsed;
        }

        var file = config["file"];
        var page = config["url"];
        var editor = config["puzzle-url"];
        if (source is null || file is not null && page is not null || editor is not null && page is null)
            return Usage();
        try
        {
            var collections = app.Services.GetRequiredService<PersonalCollections>();
            var result = file is not null
                ? await app.Services.GetRequiredService<PersonalCollectionImporter>().ImportFileAsync(source, file, game, app.Logger, token)
                : page is not null
                  ? await collections.ReadPageAsync(source, page, editor, game, token)
                  : await collections.RefreshAsync(source, game, true, token);
            Console.WriteLine(JsonSerializer.Serialize(result, JsonSerializerOptions.Web));
            return result.Added + result.Present > 0 || result.Skipped + result.Inconclusive == 0 ? 0 : 1;
        }
        catch (Exception exception) when (exception is IOException or InvalidDataException or JsonException or HttpRequestException or FormatException)
        {
            Console.Error.WriteLine(exception.Message);
            return 1;
        }
    }

    private static int Usage()
    {
        Console.Error.WriteLine("personal-collections --source " + string.Join('|', PersonalSource.All.Select(source => source.Slug)) +
            " [--game GAME] [--file FILE | --url PUZZLE_PAGE [--puzzle-url EDITOR_URL]]");
        return 2;
    }
}
