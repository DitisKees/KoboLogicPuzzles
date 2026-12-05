using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Time.Testing;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class ImportedGridTests
{
    private static readonly GridAttribution Source = new("puzzle-team", "Puzzle Team", "daily-2026-12-01",
        "https://example.test/board", "Fixture", "daily");
    private static ProofBudget Budget() => new(TimeSpan.FromSeconds(5), default);

    [Fact]
    public void ShikakuValidatesRectanglesAndCountsDifferentPartitions()
    {
        var board = new Shikaku(3, 2, [2, 0, 4, 0, 0, 0]);
        Assert.True(board.ValidClues());
        Assert.True(board.ValidMarks("", false));
        Assert.False(board.ValidMarks("0,0,1,1;0,1,1,2", false));
        Assert.False(board.ValidMarks("0,0,1,0", true));
        Assert.False(board.ValidMarks("0,0,1,2", true));
        Assert.False(board.ValidMarks("0,0,0,0;0,1,1,2;1,0,1,0", true));
        Assert.False(board.ValidMarks("00,0,1,0", false));
        Assert.False(board.ValidMarks("0,0,2,0", false));
        var proof = board.Prove(Budget());
        Assert.Equal(1, proof.Count);
        Assert.Equal("0,0,1,0;0,1,1,2", proof.Solution);
        Assert.True(board.ValidMarks(proof.Solution!, true));
        Assert.Equal(2, new Shikaku(2, 2, [2, 0, 0, 2]).Prove(Budget()).Count);
        Assert.Equal(0, new Shikaku(2, 2, [1, 0, 0, 3]).Prove(Budget()).Count);
        Assert.Throws<TimeoutException>(() => board.Prove(new(TimeSpan.Zero, default)));
    }

    [Fact]
    public void ShakashakaValidatesBothRectangleOrientationsAndCornerContacts()
    {
        var white = Shakashaka.Playable;
        var diamond = new Shakashaka(3, 2, [1, white, white, -1, white, white]);
        Assert.True(diamond.ValidClues());
        Assert.True(diamond.ValidMarks(".12.43", true));
        Assert.False(diamond.ValidMarks(".xx.xx", true));
        Assert.False(diamond.ValidMarks(".21.43", true));
        Assert.False(diamond.ValidMarks("x12.43", false));
        var proof = diamond.Prove(Budget());
        Assert.Equal(1, proof.Count);
        Assert.Equal(".12.43", proof.Solution);
        var square = new Shakashaka(2, 2, [white, white, white, white]);
        Assert.True(square.ValidMarks("xxxx", true));
        Assert.True(square.ValidMarks("1243", true));
        Assert.Equal(2, square.Prove(Budget()).Count);
        Assert.False(new Shakashaka(3, 3, [white, white, white, white, -1, white, white, white, white])
            .ValidMarks("xxxx.xxxx", true));
        Assert.True(new Shakashaka(2, 2, [white, -1, -1, white]).ValidMarks("x..x", true));
        Assert.Equal(0, new Shakashaka(2, 1, [1, white]).Prove(Budget()).Count);
        Assert.Throws<OperationCanceledException>(() => diamond.Prove(new(TimeSpan.FromSeconds(1), new CancellationToken(true))));
    }

    [Fact]
    public void PublisherPageParserKeepsDatesIdsAndClueRuns()
    {
        var daily = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "shakashaka-daily");
        var triangle = PuzzleTeamCollections.Parse(daily, Payload(3, 2, "1bBb", "specialDate: '2026-12-01'"));
        Assert.Equal([1, -2, -2, -1, -2, -2], PuzzleTeamFormats.Clues(daily.Game, triangle));
        Assert.Equal("daily-2026-12-01", triangle.Attribution.SourceId);
        Assert.EndsWith("?size=5", triangle.Attribution.SourceUrl);
        var regular = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "shikaku-regular");
        var rectangle = PuzzleTeamCollections.Parse(regular, Payload(3, 2, "2a4c", "") +
            "<div class='puzzleInfo'>Puzzle ID: <span>1,042</span></div>");
        Assert.Equal([2, 0, 4, 0, 0, 0], PuzzleTeamFormats.Clues(regular.Game, rectangle));
        Assert.Equal("5-1042", rectangle.Attribution.SourceId);
        Assert.EndsWith("/specific.php", rectangle.Attribution.SourceUrl);
        var shikaku = PuzzleTeamCollections.Slots.Single(slot => slot.Key == "shikaku-daily");
        Assert.Equal([1, 1], PuzzleTeamFormats.Clues(shikaku.Game,
            PuzzleTeamCollections.Parse(shikaku, Payload(2, 1, "1_1", "specialDate: '2026-12-01'"))));
        Assert.Equal(12, PuzzleTeamFormats.Clues(shikaku.Game,
            PuzzleTeamCollections.Parse(shikaku, Payload(12, 1, "12k", "specialDate: '2026-12-01'")))[0]);
        Assert.Throws<InvalidDataException>(() => PuzzleTeamFormats.Clues(daily.Game,
            PuzzleTeamCollections.Parse(daily, Payload(3, 2, "z", "specialDate: '2026-12-01'"))));
        Assert.Throws<InvalidDataException>(() => PuzzleTeamCollections.Parse(daily, Payload(3, 2, "1bBb", "")));
    }

    [Theory]
    [InlineData("shikaku", PuzzleGame.Shikaku, "0,0,1,0", "0,0,1,2")]
    [InlineData("shakashaka", PuzzleGame.Shakashaka, ".1....", ".xx.xx")]
    [InlineData("akari", PuzzleGame.Akari, "#....", "##.x#")]
    [InlineData("masyu", PuzzleGame.Masyu, "6........", ".........")]
    [InlineData("tapa", PuzzleGame.Tapa, ".#..", "....")]
    [InlineData("yajilin", PuzzleGame.Yajilin, "6........", ".........")]
    [InlineData("heyawake", PuzzleGame.Heyawake, "#...", "##..")]
    [InlineData("fillomino", PuzzleGame.Fillomino, "333.", "3333")]
    public async Task CatalogQueueBackupAndRestoreRoundTrip(string game, PuzzleGame kind, string partial, string invalid)
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var clues = kind switch
        {
            PuzzleGame.Shikaku => new[] {2, 0, 4, 0, 0, 0},
            PuzzleGame.Akari => new[] {-2, -2, 0, -2, -2},
            PuzzleGame.Masyu => new[] {2,1,2,1,0,1,2,1,2},
            PuzzleGame.Yajilin => new[] {-1,-1,-1,-1,0,-1,-1,-1,-1},
            PuzzleGame.Tapa => new[] {3,-1,-1,-1},
            PuzzleGame.Heyawake => new[] {2,1001,2001,3001},
            PuzzleGame.Fillomino => new[] {3,3,3,0},
            _ => new[] {1, -2, -2, -1, -2, -2},
        };
        var width = kind == PuzzleGame.Akari ? 5 : kind is PuzzleGame.Tapa or PuzzleGame.Heyawake or PuzzleGame.Fillomino ? 2 : 3;
        var height = kind == PuzzleGame.Akari ? 1 : kind is PuzzleGame.Masyu or PuzzleGame.Yajilin ? 3 : 2;
        var attribution = kind == PuzzleGame.Akari || LogicGrid.Games.Contains(kind) ? Source with { Source = "local" } : Source;
        var puzzle = ImportedGrid.Verify(kind, width, height, clues, "Fixture", attribution, Budget());
        database.Store.SaveImportedGrid(puzzle);
        database.Store.SaveImportedGrid(puzzle with { Metadata = puzzle.Metadata with
        { Attributions = [attribution with { Cadence = "weekly", SourceId = "weekly-2026-12-01" }] } });
        Assert.Equal(2, database.Store.FindImportedGrid(puzzle.Id)!.Metadata.Attributions.Count);
        await app.StartAsync();
        using var http = app.GetTestClient();
        var capabilities = await http.GetFromJsonAsync<JsonElement>("/api/v2/capabilities");
        Assert.Contains(game, capabilities.GetProperty("games").EnumerateArray().Select(value => value.GetString()));
        Assert.Equal("collection", capabilities.GetProperty("puzzleSources").GetProperty(game).GetProperty(attribution.Source).GetProperty("kind").GetString());
        var catalog = await http.GetFromJsonAsync<GameCatalogPage>($"/api/v2/puzzles?game={game}&source={attribution.Source}&width={width}&height={height}");
        Assert.Equal(puzzle.Id, Assert.Single(catalog!.Puzzles).Id);
        var definition = await http.GetFromJsonAsync<GamePuzzleDefinition>($"/api/v2/puzzles/{puzzle.Id}");
        Assert.Null(Assert.IsAssignableFrom<ImportedGridDefinition>(definition).Solution);
        using var queue = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game, targetCount = 1 });
        queue.EnsureSuccessStatusCode();
        var downloaded = Assert.IsAssignableFrom<ImportedGridDefinition>(Assert.Single((await queue.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!.Puzzles));
        Assert.Equal(puzzle.Solution, downloaded.Solution);
        using var badProgress = await http.PostAsJsonAsync("/api/v2/progress", Upload(invalid, true));
        Assert.Equal(HttpStatusCode.BadRequest, badProgress.StatusCode);
        using var progress = await http.PostAsJsonAsync("/api/v2/progress", Upload(partial, false));
        progress.EnsureSuccessStatusCode();
        var receipt = await progress.Content.ReadFromJsonAsync<ProgressReceipt>();
        var index = Assert.Single(database.Store.ReadProgressIndex());
        Assert.Equal(puzzle.Id, index.ProgressKey);
        Assert.Equal(1, receipt!.SavedCount);
        using var complete = await http.PostAsJsonAsync("/api/v2/progress", Upload(puzzle.Solution!, true, index.Revision));
        complete.EnsureSuccessStatusCode();
        var restored = Assert.Single((await http.GetFromJsonAsync<GameSavedBoard[]>($"/api/v2/restore?game={game}"))!);
        Assert.Equal(puzzle.Solution, restored.Progress.Marks.GetString());
        Assert.True(restored.Progress.Completed);
        Assert.Equal(puzzle.Id, restored.Puzzle.Id);
        var dashboard = Assert.Single(database.Store.ReadDashboardCatalog(), row => row.Game == game);
        Assert.Equal(1, dashboard.Solved);

        GameProgressUpload Upload(string marks, bool completed, string? revision = null) => new(1,
            [new(puzzle.Id, JsonSerializer.SerializeToElement(marks), completed, revision)]);
    }

    [Fact]
    public async Task PublisherRefreshResumesAndHonorsRetryAfter()
    {
        using var database = new TestDatabase();
        var time = new FakeTimeProvider(new DateTimeOffset(2026, 12, 1, 10, 0, 0, TimeSpan.Zero));
        var config = new ConfigurationManager { ["PuzzleTeamCollections:Enabled"] = "true" };
        foreach (var slot in PuzzleTeamCollections.Slots.Where(slot => slot.Key != "shikaku-monthly"))
            database.Store.SavePuzzleTeamRefresh(slot.Key, time.GetUtcNow().AddDays(1).ToUnixTimeSeconds(), "fixture");
        using var factory = new FixtureFactory();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var refresh = new PuzzleTeamCollections(database.Store, app.Services.GetRequiredService<PuzzleTeamImporter>(),
            factory, time, config, NullLogger<PuzzleTeamCollections>.Instance);
        Assert.Equal(1, await refresh.RefreshAsync(null, default));
        Assert.Equal(0, await refresh.RefreshAsync(null, default));
        Assert.Equal(1, factory.Calls);
        time.Advance(TimeSpan.FromDays(2));
        Assert.Equal(0, await refresh.RefreshAsync(null, default));
        Assert.Equal(0, await refresh.RefreshAsync(null, default));
        Assert.Equal(2, factory.Calls);
        Assert.Equal("backoff", database.Store.ReadPuzzleTeamRefresh("puzzle-team").Result);
        Assert.Equal(time.GetUtcNow().AddHours(12).ToUnixTimeSeconds(), database.Store.ReadPuzzleTeamRefresh("puzzle-team").NextCheck);
    }

    private static string Payload(int width, int height, string task, string attributes) =>
        $"<script>var task = '{task}'; start({{puzzleWidth: {width}, puzzleHeight: {height}, {attributes}}});</script>";

    private sealed class FixtureFactory : IHttpClientFactory, IDisposable
    {
        private readonly Handler handler = new();
        internal int Calls => handler.Calls;
        public HttpClient CreateClient(string name) => new(handler, disposeHandler: false);
        public void Dispose() => handler.Dispose();

        private sealed class Handler : HttpMessageHandler
        {
            internal int Calls { get; private set; }
            protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
            {
                Calls++;
                if (Calls == 1)
                    return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK)
                    { Content = new StringContent(Payload(3, 2, "2a4c", "specialDate: '2026-12-01'")) });
                var limited = new HttpResponseMessage(HttpStatusCode.TooManyRequests);
                limited.Headers.RetryAfter = new(TimeSpan.FromHours(12));
                return Task.FromResult(limited);
            }
        }
    }
}
