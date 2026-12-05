using System.Text.Json;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static class AkariPack
{
    internal sealed record Entry(int Width, int Height, string Title, int[] Clues, string SourceId,
        string SourceUrl, string Author, string License, string? Solution = null);

    internal static async Task<int> ImportAsync(PuzzleStore store, string file, CancellationToken token)
    {
        await using var stream = File.OpenRead(file);
        if (stream.Length > 16 * 1024 * 1024)
            throw new InvalidDataException("Akari pack exceeds 16 MiB.");
        var entries = await JsonSerializer.DeserializeAsync<Entry[]>(stream, new JsonSerializerOptions(JsonSerializerDefaults.Web), token)
            ?? throw new InvalidDataException("Expected an Akari board array.");
        var added = 0;
        foreach (var entry in entries)
        {
            token.ThrowIfCancellationRequested();
            if (entry is null || entry.Clues is null || string.IsNullOrWhiteSpace(entry.Title)
                || string.IsNullOrWhiteSpace(entry.SourceId) || string.IsNullOrWhiteSpace(entry.Author)
                || string.IsNullOrWhiteSpace(entry.License) || !Uri.TryCreate(entry.SourceUrl, UriKind.Absolute, out var url)
                || url.Scheme != Uri.UriSchemeHttps || !string.IsNullOrEmpty(url.UserInfo))
                throw new InvalidDataException("Each Akari entry requires clues, title, source ID, HTTPS source URL, author and license.");
            if (ImportedGrid.Store(store, PuzzleGame.Akari, entry.Width, entry.Height, entry.Clues, entry.Title,
                new("local", "Authorized local pack", entry.SourceId, entry.SourceUrl, entry.Author, "archive", entry.License),
                token, entry.Solution))
                added++;
        }
        return added;
    }
}
