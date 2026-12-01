using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class ProgressSyncTests
{
    [Theory]
    [InlineData("nonogram")]
    [InlineData("fill-a-pix")]
    [InlineData("slitherlink")]
    public async Task PublisherCopiesShareOneRevisionWhileKeepingTheirDefinitions(string game)
    {
        using var database = new TestDatabase();
        var (original, alias, _, completed) = game switch
        {
            "slitherlink" => CatalogDeduplicationTests.SaveSlitherlinks(database.Store),
            "fill-a-pix" => CatalogDeduplicationTests.SaveMosaics(database.Store),
            _ => SaveNonograms(database),
        };
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var first = app.GetTestClient();
        using var second = app.GetTestClient();

        var initial = Assert.Single((await Save(first, Board(original, completed, true))).Boards!);
        Assert.Equal("saved", initial.Status);
        Assert.NotNull(initial.Revision);
        var index = await first.GetFromJsonAsync<Index>("/api/v2/progress");
        Assert.Equal(new ProgressIndexEntry(original, initial.ProgressKey, initial.Revision!), Assert.Single(index!.Boards));

        using var pull = await second.PostAsJsonAsync("/api/v2/progress/read",
            new ProgressSyncRead([new(alias, true), new(original)]));
        pull.EnsureSuccessStatusCode();
        var entries = (await pull.Content.ReadFromJsonAsync<Entries>())!.Boards;
        Assert.Equal(alias, entries[0].Puzzle!.Id);
        Assert.Equal(initial.ProgressKey, entries[0].Puzzle!.ProgressKey);
        Assert.Equal(alias, entries[0].Progress!.PuzzleId);
        Assert.Equal(initial.Revision, entries[0].Progress!.Revision);
        Assert.Equal(completed, entries[0].Progress!.Marks.GetString());
        Assert.Null(entries[1].Puzzle);
        Assert.Equal(initial.Revision, entries[1].Progress!.Revision);

        var partial = new string('.', completed.Length);
        var unversioned = await Save(second, Board(alias, partial, false));
        Assert.Equal(0, unversioned.SavedCount);
        Assert.Equal("conflict", Assert.Single(unversioned.Boards!).Status);
        var updated = Assert.Single((await Save(second, Board(alias, partial, false, initial.Revision))).Boards!);
        Assert.Equal("saved", updated.Status);
        Assert.NotEqual(initial.Revision, updated.Revision);
        var stale = Assert.Single((await Save(first, Board(original, completed, true, initial.Revision))).Boards!);
        Assert.Equal("conflict", stale.Status);
        Assert.Equal(updated.Revision, stale.Revision);
        var retried = Assert.Single((await Save(second, Board(alias, partial, false, initial.Revision))).Boards!);
        Assert.Equal("unchanged", retried.Status);
        Assert.Equal(updated.Revision, retried.Revision);
        var catalog = await second.GetFromJsonAsync<GameCatalogPage>($"/api/v2/puzzles?game={game}&includeCollections=true");
        Assert.Contains(catalog!.Puzzles, puzzle => (puzzle.Id == alias || puzzle.Id == original) && puzzle.Status == "started");
    }

    [Fact]
    public async Task ConcurrentEditsFromOneRevisionCommitOnlyOnceAndOtherBoardsCanStillSync()
    {
        using var database = new TestDatabase();
        database.Store.CachePuzzle(TestData.Puzzle(12));
        database.Store.CachePuzzle(TestData.Puzzle(13) with { RowClues = [[2], [1]], ColumnClues = [[1], [1], [1]] });
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var first = app.GetTestClient();
        using var second = app.GetTestClient();
        const string id = "nonogram-webpbn-12";
        var basis = Assert.Single((await Save(first, Board(id, "#x....", false))).Boards!).Revision;

        var parallel = await Task.WhenAll(
            Save(first, Board(id, "#xx...", false, basis)),
            Save(second, Board(id, "#x#x##", true, basis)));
        Assert.Equal(new[] { "conflict", "saved" }, parallel.Select(item => Assert.Single(item.Boards!).Status).Order());

        var batch = await Save(first, Board(id, "......", false, basis), Board("nonogram-webpbn-13", "......", false));
        Assert.Equal(1, batch.SavedCount);
        Assert.Equal(new[] { "conflict", "saved" }, batch.Boards!.Select(item => item.Status));
    }

    private static (string Original, string Alias, string Unique, string Marks) SaveNonograms(TestDatabase database)
    {
        var original = TestData.Puzzle(12);
        database.SeedCatalog([TestData.Summary(12)]);
        database.Store.CachePuzzle(original);
        var alias = CollectionNonogram.Create(3, 2, original.RowClues, original.ColumnClues, "#.#.##",
            new("grandgames", "GrandGames", "1", "https://example.test/1", "CC0", "Copy", "Author"), default);
        Assert.True(database.Store.SaveCollectionNonogram(alias));
        return ("nonogram-webpbn-12", alias.Id, "", "#x#x##");
    }

    private static GameProgressUpdate Board(string id, string marks, bool completed, string? revision = null) =>
        new(id, JsonSerializer.SerializeToElement(marks), completed, revision);

    private static async Task<ProgressReceipt> Save(HttpClient client, params GameProgressUpdate[] boards)
    {
        using var response = await client.PostAsJsonAsync("/api/v2/progress", new GameProgressUpload(1, boards));
        response.EnsureSuccessStatusCode();
        return (await response.Content.ReadFromJsonAsync<ProgressReceipt>())!;
    }

    private sealed record Index(ProgressIndexEntry[] Boards);
    private sealed record Entries(ProgressSyncEntry[] Boards);
}
