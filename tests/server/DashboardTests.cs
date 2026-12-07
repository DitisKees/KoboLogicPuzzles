using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Slitherlink;
using Microsoft.AspNetCore.TestHost;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class DashboardTests
{
    [Fact]
    public async Task SnapshotReportsCatalogCountsAndGeneratorsWithoutPuzzleDefinitions()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(12), TestData.Summary(13), TestData.Summary(14)]);
        database.Store.CachePuzzle(TestData.Puzzle(12) with { RowClues = [[2], [1]], ColumnClues = [[1], [1], [1]] });
        database.Store.CachePuzzle(TestData.Puzzle(13));
        database.Store.SaveProgress([new ProgressUpdate(12, "#.....", false), new ProgressUpdate(13, "#x#x##", true)],
            DateTimeOffset.UtcNow);
        Assert.True(database.Store.SaveHashiPuzzle(TestData.VerifyHashi(TestData.HashiPair())));
        var puzzle = NativeLoopBoard.Square([[4]]).ToDefinition(1, 1, new("square", "example", "Example collection", 0))
            with
        { Solution = "####" };
        Assert.True(database.Store.SaveSlitherlink(puzzle));

        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var http = app.GetTestClient();
        using var response = await http.GetAsync("/api/v2/dashboard");
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.True(response.Headers.CacheControl?.NoStore);
        var snapshot = await response.Content.ReadFromJsonAsync<JsonElement>();
        var catalog = snapshot.GetProperty("catalog").EnumerateArray().ToArray();
        var nonogram = Assert.Single(catalog, row => row.GetProperty("game").GetString() == "nonogram");
        Assert.Equal(3, nonogram.GetProperty("total").GetInt32());
        Assert.Equal(1, nonogram.GetProperty("unstarted").GetInt32());
        Assert.Equal(1, nonogram.GetProperty("solved").GetInt32());
        var hashi = Assert.Single(catalog, row => row.GetProperty("game").GetString() == "hashi");
        Assert.Equal(1, hashi.GetProperty("unstarted").GetInt32());
        Assert.Equal(0, hashi.GetProperty("solved").GetInt32());
        Assert.Equal("generated", hashi.GetProperty("sourceKind").GetString());
        var slitherlink = Assert.Single(catalog, row => row.GetProperty("game").GetString() == "slitherlink");
        Assert.Equal("Example collection", slitherlink.GetProperty("sourceName").GetString());
        Assert.Equal("collection", slitherlink.GetProperty("sourceKind").GetString());
        Assert.Equal(1, slitherlink.GetProperty("total").GetInt32());
        Assert.False(slitherlink.TryGetProperty("solution", out _));
        Assert.False(slitherlink.TryGetProperty("marks", out _));

        Assert.True(snapshot.GetProperty("hashi").GetProperty("targets").GetArrayLength() > 0);
        Assert.Equal(NurikabeGenerator.Sizes.Length * NurikabeGenerator.Difficulties.Length,
            snapshot.GetProperty("nurikabe").GetProperty("stock").GetArrayLength());
        Assert.Equal(216, snapshot.GetProperty("slitherlink").GetProperty("stock").GetArrayLength());
        var akari = snapshot.GetProperty("akari");
        Assert.Contains("Expert is unsupported", akari.GetProperty("stockNote").GetString());
        var akariStock = akari.GetProperty("stock").EnumerateArray().ToArray();
        Assert.Equal(18, akariStock.Length);
        foreach (var size in new[] { 45, 50 })
        {
            var hard = Assert.Single(akariStock, row => row.GetProperty("size").GetInt32() == size &&
                row.GetProperty("difficulty").GetString() == "hard");
            Assert.Equal(120, hard.GetProperty("timeoutSeconds").GetInt32());
        }
        Assert.Equal(JsonValueKind.Null, snapshot.GetProperty("hashi").GetProperty("activity").GetProperty("current").ValueKind);
        Assert.True(snapshot.GetProperty("sampledAt").TryGetDateTimeOffset(out _));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public async Task SnapshotReportsPuzzleTeamFeedsWhenAutomaticRefreshIsOff(bool enabled)
    {
        using var database = new TestDatabase();
        var next = DateTimeOffset.UtcNow.AddDays(1).ToUnixTimeSeconds();
        database.Store.SavePuzzleTeamRefresh("nurikabe-daily", next, "proof timed out");
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source,
            builder => builder.Configuration["PuzzleTeamCollections:Enabled"] = enabled.ToString());
        await app.StartAsync();
        using var http = app.GetTestClient();
        var snapshot = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        var puzzleTeam = snapshot.GetProperty("puzzleTeam");
        Assert.Equal(enabled, puzzleTeam.GetProperty("enabled").GetBoolean());
        Assert.False(puzzleTeam.GetProperty("automaticRefresh").GetBoolean());
        var slots = puzzleTeam.GetProperty("slots");
        Assert.Equal(14, slots.EnumerateObject().Select(slot => slot.Value.GetProperty("game").GetString()).Distinct().Count());
        Assert.All(slots.EnumerateObject(), slot => Assert.Equal(enabled, slot.Value.GetProperty("enabled").GetBoolean()));
        Assert.Equal("picture", slots.GetProperty("nonogram-picture-daily").GetProperty("series").GetString());
        var nurikabe = slots.GetProperty("nurikabe-daily");
        Assert.Equal("proof timed out", nurikabe.GetProperty("result").GetString());
        Assert.Equal(next, nurikabe.GetProperty("nextCheck").GetDateTimeOffset().ToUnixTimeSeconds());
    }

    [Fact]
    public async Task RefreshActivityIncludesWorkerCollectionsAndPublisherPauses()
    {
        using var database = new TestDatabase();
        var now = DateTimeOffset.UtcNow;
        var checkedAt = now.AddDays(-1).ToUnixTimeSeconds();
        var pause = now.AddHours(1).ToUnixTimeSeconds();
        database.Store.SaveNurikabeRefresh(5, checkedAt);
        database.Store.SavePlacementRefresh(PuzzleGame.Tents, "023.a.htm", checkedAt);
        database.Store.SaveLinkRefresh("playsudoku", new("fixture-checkpoint", checkedAt, 2, 3));
        database.Store.SaveExtraCollectionRefresh("personal-graycell-nonogram", 2005, checkedAt);
        database.Store.SaveExtraCollectionRefresh("grandgames-requests", 1, now.AddHours(2).ToUnixTimeMilliseconds());
        database.Store.SavePuzzleTeamRefresh("puzzle-team", pause, "backoff");
        database.Store.SavePuzzleTeamRefresh("nurikabe-daily", now.AddMinutes(10).ToUnixTimeSeconds(), "proof timed out", checkedAt);

        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var http = app.GetTestClient();
        var snapshot = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        var activity = snapshot.GetProperty("refreshes");
        var feeds = activity.GetProperty("feeds").EnumerateArray().ToArray();
        Assert.Equal(59, feeds.Count(feed => feed.GetProperty("source").GetString() == "puzzle-team"));
        Assert.Equal("5 checked", Feed("janko", "nurikabe").GetProperty("progress").GetString());
        Assert.Equal("Through puzzle 023", Feed("janko", "tents").GetProperty("progress").GetString());
        Assert.Equal("Page 2", Feed("graycell", "nonogram").GetProperty("progress").GetString());
        Assert.Equal(3, Feed("playsudoku", "link-a-pix").GetProperty("inconclusive").GetInt32());
        Assert.Equal("disabled", Feed("webpbn", "nonogram").GetProperty("mode").GetString());
        var daily = Feed("puzzle-team", "nurikabe", "daily");
        Assert.Equal("manual", daily.GetProperty("mode").GetString());
        Assert.Equal("proof timed out", daily.GetProperty("result").GetString());
        Assert.Equal(checkedAt, daily.GetProperty("checkedAt").GetDateTimeOffset().ToUnixTimeSeconds());
        Assert.Equal(pause, daily.GetProperty("nextCheck").GetDateTimeOffset().ToUnixTimeSeconds());
        Assert.Equal(pause, activity.GetProperty("pausedUntil").GetProperty("puzzle-team").GetDateTimeOffset().ToUnixTimeSeconds());
        Assert.True(activity.GetProperty("pausedUntil").TryGetProperty("grandgames", out _));
        Assert.Equal(checkedAt, Feed("janko", "tents").GetProperty("checkedAt").GetDateTimeOffset().ToUnixTimeSeconds());

        JsonElement Feed(string publisher, string game, string? edition = null) => Assert.Single(feeds, feed =>
            feed.GetProperty("source").GetString() == publisher && feed.GetProperty("game").GetString() == game &&
            feed.GetProperty("edition").GetString() == edition);
    }
}
