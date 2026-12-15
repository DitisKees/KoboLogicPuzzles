using System.Net.Http.Json;
using System.Text.Json;
using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Time.Testing;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class PuzzleTeamTests
{
    [Theory]
    [InlineData("nonogram-picture-daily", 3, 2, "2/0/1/1/1.1")]
    [InlineData("akari-daily", 2, 2, "1a0a")]
    [InlineData("masyu-daily", 3, 3, "BWBWaWBWB")]
    [InlineData("tapa-daily", 2, 2, "3c")]
    [InlineData("heyawake-daily", 2, 2, "1,1,1;0,1,1;0,1,1;0,1,1")]
    [InlineData("hashi-daily", 3, 2, "1a1c")]
    [InlineData("fill-a-pix-daily", 2, 2, "4c")]
    [InlineData("slitherlink-daily", 2, 1, "33")]
    [InlineData("nurikabe-daily", 2, 1, "1a")]
    [InlineData("galaxies-daily", 2, 1, "b")]
    [InlineData("tents-daily", 2, 1, "_a,0,1,1")]
    [InlineData("tents-daily", 2, 1, "_a,-1,-1,-1")]
    [InlineData("battleships-daily", 6, 6, "2,2,2,0,2,2,5,0,3,0,2,0;624064f64b1i1b1f")]
    public async Task VerifiedPublisherBoardsAppearInCatalogAndOfflineQueue(string key, int width, int height, string task)
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var slot = PuzzleTeamCollections.Slots.Single(slot => slot.Key == key);
        var page = PuzzleTeamCollections.Parse(slot, Html(slot, width, height, task));
        Assert.Equal(slot.Edition + "-2026-12-02", page.Attribution.SourceId);
        Assert.Equal(slot.Url.AbsoluteUri, page.Attribution.SourceUrl);
        var importer = app.Services.GetRequiredService<PuzzleTeamImporter>();
        Assert.True(await importer.StoreAsync(slot.Game, page, default));
        Assert.False(await importer.StoreAsync(slot.Game, page, default));

        await app.StartAsync();
        using var http = app.GetTestClient();
        var capabilities = await http.GetFromJsonAsync<JsonElement>("/api/v2/capabilities");
        Assert.Equal("Puzzle Team", capabilities.GetProperty("puzzleSources").GetProperty(slot.Slug)
            .GetProperty(ImportedGrid.PuzzleTeam).GetProperty("name").GetString());
        var catalog = await http.GetFromJsonAsync<GameCatalogPage>(
            $"/api/v2/puzzles?game={slot.Slug}&source=puzzle-team&width={width}&height={height}");
        var summary = Assert.Single(catalog!.Puzzles);
        Assert.Equal(page.Title, summary.Title);
        using var queue = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game = slot.Slug, source = "puzzle-team", targetCount = 1 });
        queue.EnsureSuccessStatusCode();
        var puzzle = Assert.Single((await queue.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!.Puzzles);
        Assert.Equal(summary.Id, puzzle.Id);
        Assert.Equal((width, height), (puzzle.Width, puzzle.Height));
    }

    [Fact]
    public async Task DisabledNonPictureVariantsAreSkippedAndReportedInTheDashboard()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected WebPBN request."));
        var clock = new FakeTimeProvider(new DateTimeOffset(2026, 12, 2, 12, 0, 0, TimeSpan.Zero));
        var picture = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "nonogram-picture-daily");
        var hashi = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "hashi-daily");
        string[] disabled =
        [
            "fill-a-pix-daily", "fill-a-pix-monthly", "fill-a-pix-regular", "fill-a-pix-weekly",
            "galaxies-daily", "galaxies-monthly", "galaxies-regular", "galaxies-weekly",
            "nonogram-daily", "nonogram-monthly", "nonogram-regular", "nonogram-weekly",
        ];
        var due = disabled.Append(picture.Key).Append(hashi.Key).ToHashSet();
        foreach (var slot in PuzzleTeamCollections.Slots.Where(slot => !due.Contains(slot.Key)))
            database.Store.SavePuzzleTeamRefresh(slot.Key, clock.GetUtcNow().AddDays(1).ToUnixTimeSeconds(), "verified");

        var requested = new List<Uri>();
        using var handler = new FixtureHandler(url =>
        {
            requested.Add(url);
            clock.Advance(TimeSpan.FromSeconds(20));
            if (url == picture.Url)
                return TestData.Ok(Html(picture, 3, 2, "2/0/1/1/1.1"));
            Assert.Equal(hashi.Url, url);
            return TestData.Ok(Html(hashi, 3, 2, "1a1c"));
        });
        await using var app = ApiTests.CreateApp(database, source,
            builder => builder.Configuration["PuzzleTeamCollections:NonPictureVariantsEnabled"] = "false",
            services =>
            {
                services.AddSingleton<TimeProvider>(clock);
                services.AddHttpClient("puzzle-team").ConfigurePrimaryHttpMessageHandler(() => handler);
            });
        await app.StartAsync();
        var collections = app.Services.GetRequiredService<PuzzleTeamCollections>();
        Assert.Equal(1, await collections.RefreshAsync(PuzzleGame.Nonogram, default));
        Assert.Equal(1, await collections.RefreshAsync(null, default));
        Assert.Equal(new[] { picture.Url, hashi.Url }, requested);

        using var http = app.GetTestClient();
        var status = await http.GetFromJsonAsync<JsonElement>("/api/v2/puzzle-team/status");
        Assert.Equal(disabled, status.GetProperty("slots").EnumerateObject()
            .Where(slot => !slot.Value.GetProperty("enabled").GetBoolean()).Select(slot => slot.Name).Order());
        var dashboard = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        var disabledEditions = dashboard.GetProperty("refreshes").GetProperty("feeds").EnumerateArray()
            .Where(feed => feed.GetProperty("source").GetString() == "puzzle-team" && feed.GetProperty("mode").GetString() == "disabled")
            .Select(feed => $"{feed.GetProperty("game").GetString()}-{feed.GetProperty("edition").GetString()}").Order();
        Assert.Equal(disabled, disabledEditions);
    }

    [Fact]
    public void MosaicIncludesTheClueCellAndRequiresAUniqueSolution()
    {
        Assert.Equal(".#.#", MosaicProof.UniqueSolution(4, 1, [1, 1, 2, 1], Budget()));
        Assert.Throws<InvalidDataException>(() => MosaicProof.UniqueSolution(2, 2, [1, null, null, null], Budget()));
        Assert.Throws<InvalidDataException>(() => MosaicProof.UniqueSolution(2, 1, [1, 2], Budget()));
        Assert.Throws<InvalidDataException>(() => MosaicProof.UniqueSolution(3, 1, [null, null, 1], Budget()));

        var mosaic = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "fill-a-pix-daily");
        Assert.Throws<InvalidDataException>(() => PuzzleTeamCollections.Parse(mosaic,
            Html(mosaic, 2, 2, "4c").Replace("mosaic.special", "minesweeper.special", StringComparison.Ordinal)));
    }

    private static ProofBudget Budget() => new(TimeSpan.FromSeconds(1), default);

    private static string Html(PuzzleTeamSlot slot, int width, int height, string task) =>
        $"<script>var task = '{task}'; start({{ident: '{(slot.Game == PuzzleGame.FillAPix ? "mosaic" : slot.Host)}.special.{slot.Edition}', puzzleWidth: {width}, puzzleHeight: {height}, specialDate: '2026-12-02'}});</script>";

    private sealed class FixtureHandler(Func<Uri, HttpResponseMessage> respond) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token) =>
            Task.FromResult(respond(request.RequestUri!));
    }
}
