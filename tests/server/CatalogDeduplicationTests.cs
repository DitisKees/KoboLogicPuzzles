using System.Net.Http.Json;
using System.Text.Json;
using KoboLogicPuzzles.Server.Slitherlink;
using Microsoft.AspNetCore.TestHost;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class CatalogDeduplicationTests
{
    [Theory]
    [InlineData("slitherlink")]
    [InlineData("fill-a-pix")]
    public async Task DuplicateLayoutsShareCatalogAndQueueStatusAcrossPublisherIds(string game)
    {
        using var database = new TestDatabase();
        var (original, duplicate, unique, completedMarks) = game == "slitherlink"
            ? SaveSlitherlinks(database.Store)
            : SaveMosaics(database.Store);
        using var upstream = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, upstream);
        await app.StartAsync();
        using var http = app.GetTestClient();
        const string janko = "janko";
        const string graycell = "graycell";
        var catalog = $"/api/v2/puzzles?game={game}";
        var listed = (await http.GetFromJsonAsync<GameCatalogPage>(catalog))!.Puzzles;
        Assert.Equal(2, listed.Count);
        Assert.Contains(listed, item => item.Id == unique);
        Assert.Single(listed, item => item.Id == original || item.Id == duplicate);
        var first = (await http.GetFromJsonAsync<GameCatalogPage>(catalog + "&limit=1"))!;
        var second = (await http.GetFromJsonAsync<GameCatalogPage>(catalog + $"&limit=1&beforeId={first.NextBeforeId}"))!;
        Assert.Equal(listed.Select(item => item.Id), first.Puzzles.Concat(second.Puzzles).Select(item => item.Id));
        Assert.Null(second.NextBeforeId);
        Assert.Equal(original, Assert.Single((await http.GetFromJsonAsync<GameCatalogPage>(
            catalog + $"&source={janko}"))!.Puzzles).Id);
        Assert.Contains((await http.GetFromJsonAsync<GameCatalogPage>(catalog + $"&source={graycell}"))!.Puzzles,
            item => item.Id == duplicate && item.Author == "Second publisher");

        var cached = await Queue(new { game, targetCount = 2, cachedUnstartedPuzzleIds = new[] { original, duplicate } });
        Assert.Equal(unique, Assert.Single(cached.Puzzles).Id);
        Assert.Equal(0, cached.Remaining);
        var excluded = await Queue(new { game, targetCount = 2, source = graycell, excludedPuzzleIds = new[] { original } });
        Assert.Equal(unique, Assert.Single(excluded.Puzzles).Id);
        Assert.Equal(1, excluded.Remaining);

        using var progress = await http.PostAsJsonAsync("/api/v2/progress", new
        {
            schemaVersion = 1,
            boards = new[] { new { puzzleId = original, marks = completedMarks, completed = true } },
        });
        progress.EnsureSuccessStatusCode();
        var grayCatalog = (await http.GetFromJsonAsync<GameCatalogPage>(catalog + $"&source={graycell}"))!;
        Assert.Equal("solved", Assert.Single(grayCatalog.Puzzles, puzzle => puzzle.Id == duplicate).Status);
        var orderedPath = catalog + $"&source={graycell}&unsolvedFirst=true&limit=1";
        var unsolvedPage = (await http.GetFromJsonAsync<GameCatalogPage>(orderedPath))!;
        Assert.Equal(unique, Assert.Single(unsolvedPage.Puzzles).Id);
        var solvedPage = (await http.GetFromJsonAsync<GameCatalogPage>(orderedPath + $"&beforeId={unsolvedPage.NextBeforeId}"))!;
        Assert.Equal(duplicate, Assert.Single(solvedPage.Puzzles).Id);
        Assert.Null(solvedPage.NextBeforeId);
        var dashboard = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        var distinct = dashboard.GetProperty("distinctCatalog").GetProperty(game);
        Assert.Equal(2, distinct.GetProperty("total").GetInt32());
        Assert.Equal(1, distinct.GetProperty("solved").GetInt32());
        var dashboardSources = dashboard.GetProperty("catalog").EnumerateArray()
            .Where(row => row.GetProperty("game").GetString() == game)
            .ToDictionary(row => row.GetProperty("source").GetString()!);
        Assert.Equal(1, dashboardSources[janko].GetProperty("total").GetInt32());
        Assert.Equal(1, dashboardSources[janko].GetProperty("solved").GetInt32());
        Assert.Equal(2, dashboardSources[graycell].GetProperty("total").GetInt32());
        Assert.Equal(1, dashboardSources[graycell].GetProperty("solved").GetInt32());
        var afterProgress = await Queue(new { game, targetCount = 2, source = graycell });
        Assert.Equal(unique, Assert.Single(afterProgress.Puzzles).Id);
        Assert.Equal(1, afterProgress.Remaining);
        var restored = Assert.Single((await http.GetFromJsonAsync<GameSavedBoard[]>($"/api/v2/restore?game={game}"))!);
        Assert.Equal(original, restored.Puzzle.Id);
        Assert.Equal(completedMarks, restored.Progress.Marks.GetString());
        var alias = await http.GetFromJsonAsync<JsonElement>($"/api/v2/puzzles/{duplicate}");
        Assert.Equal(duplicate, alias.GetProperty("id").GetString());

        async Task<GameOfflineQueueResponse> Queue(object request)
        {
            using var response = await http.PostAsJsonAsync("/api/v2/offline-queue", request);
            response.EnsureSuccessStatusCode();
            return (await response.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!;
        }
    }

    internal static (string Original, string Duplicate, string Unique, string Marks) SaveSlitherlinks(PuzzleStore store)
    {
        var square = NativeLoopBoard.Square([[4]]);
        var original = square.ToDefinition(1, 1, new("square", "janko", "Janko", 0), "Original", "First publisher")
            with { Solution = "####" };
        var scaled = square with { Vertices = square.Vertices.Select(vertex => new[] { vertex[0] * 2, vertex[1] * 2 }).ToArray() };
        var duplicate = scaled.ToDefinition(1, 1, new("square", "graycell", "GrayCell", 0), "Duplicate", "Second publisher")
            with { Solution = "####" };
        var unique = NativeLoopBoard.Square([[null]]).ToDefinition(1, 1, new("square", "graycell", "GrayCell", 0))
            with { Solution = "####" };
        foreach (var puzzle in new[] { original, duplicate, unique })
            Assert.True(store.SaveSlitherlink(puzzle));
        return (original.Id, duplicate.Id, unique.Id, "####");
    }

    internal static (string Original, string Duplicate, string Unique, string Marks) SaveMosaics(PuzzleStore store)
    {
        var janko = PuzzleId.FromFillAPix(FillAPixSource.Janko, 1);
        var entry = new FillAPixCatalogEntry(janko, 2, 2, "Original", "First publisher", new("janko", "https://example.test/1"));
        var first = entry.Define([1, null, null, null], "#...");
        Assert.Equal(1, store.ReplaceFillAPixCatalog(FillAPixSource.Janko, [entry with { Definition = first }],
            0, DateTimeOffset.UtcNow, default));
        var graycell = PuzzleId.FromFillAPix(FillAPixSource.GrayCell, 1);
        var duplicate = new FillAPixCatalogEntry(graycell, 2, 2, "Duplicate", "Second publisher", new("graycell", "https://example.test/2"))
            .Define([1, null, null, null], "...#");
        var other = PuzzleId.FromFillAPix(FillAPixSource.GrayCell, 2);
        var unique = new FillAPixCatalogEntry(other, 2, 2, "Other", "Third publisher", new("graycell", "https://example.test/3"))
            .Define([0, null, null, null], "....");
        Assert.True(store.SaveCollectionFillAPix(duplicate));
        Assert.True(store.SaveCollectionFillAPix(unique));
        return (first.Id, duplicate.Id, unique.Id, "#xxx");
    }
}
