using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Time.Testing;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class KrazyDadCollectionsTests
{
    private static readonly PersonalSource Publisher = PersonalSource.All.Single(source => source.Slug == PersonalSource.KrazyDad);

    [Theory]
    [InlineData("nonogram", "3x2", "Example (BW)", """{"width":3,"height":2,"ncolors":1,"rows":"3;1","cols":"1;2;1","solved":"111.1."}""")]
    [InlineData("hashi", "3x1", "3 x 1", """{"width":3,"height":1,"puzz":"1a1"}""")]
    [InlineData("galaxies", "2x1", "2 x 1", """{"width":2,"height":1,"puzz":"ab","solved":"0001"}""")]
    [InlineData("battleships", "3x2", "3 x 2", """{"width":3,"height":2,"puzz":"0,1;AA0;B0;<>....","solved":"##~~~~"}""")]
    [InlineData("slitherlink", "2x1_d0", "2 x 1 Easy", """{"width":2,"height":1,"puzz":"33"}""")]
    public async Task ImportsVerifiedPuzzlesIntoTheExistingCatalog(string game, string kind, string name, string data)
    {
        using var database = new TestDatabase();
        using var webPbn = TestData.Source(_ => throw new InvalidOperationException("Unexpected WebPBN request."));
        var feed = KrazyDadFormats.Feeds.Single(feed => feed.Game == game);
        var first = KrazyDadPosition.First;
        var url = new Uri(feed.Player, first.Query(kind));
        await using var app = ApiTests.CreateApp(database, webPbn, configureServices: services => Configure(services, RequestClock(), request =>
        {
            if (request == feed.Player)
                return TestData.Ok($"<select id='kind'><option value='{kind}'>{name}</option>{(game == "nonogram" ? "<option value='4x4'>Colour</option>" : "")}</select>");
            Assert.Equal(url, request);
            return Page(first, first, 1, data, feed.RecordType, kind);
        }));
        var collections = app.Services.GetRequiredService<PersonalCollections>();
        var activity = app.Services.GetRequiredService<RefreshActivity>();
        Assert.True(PuzzleFilter.TryParseGame(game, out var type));

        var result = await collections.RefreshAsync(Publisher, type, true, default, activity);
        Assert.Equal((1, 0, 0, false), (result.Added, result.Skipped, result.Inconclusive, result.More));

        await app.StartAsync();
        using var client = app.GetTestClient();
        using var response = await client.PostAsJsonAsync("/api/v2/offline-queue", new { game, source = Publisher.Slug, targetCount = 1 });
        response.EnsureSuccessStatusCode();
        var queue = await response.Content.ReadFromJsonAsync<JsonElement>();
        var puzzle = Assert.Single(queue.GetProperty("puzzles").EnumerateArray());
        var metadata = puzzle.GetProperty("metadata");
        Assert.Equal(Publisher.Slug, metadata.GetProperty("source").GetString());
        Assert.Equal(url.AbsoluteUri, metadata.GetProperty("sourceUrl").GetString());

        var dashboard = await client.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        var status = Assert.Single(dashboard.GetProperty("refreshes").GetProperty("feeds").EnumerateArray(),
            item => item.GetProperty("game").GetString() == game && item.GetProperty("source").GetString() == Publisher.Slug &&
                item.GetProperty("edition").GetString() == feed.Edition);
        Assert.Equal(1, status.GetProperty("added").GetInt32());
    }

    [Fact]
    public async Task ResumesAtNextVolumeAndChecksForNewVolumes()
    {
        using var database = new TestDatabase();
        using var webPbn = TestData.Source(_ => throw new InvalidOperationException("Unexpected WebPBN request."));
        const string kind = "3x1";
        const string data = """{"width":3,"height":1,"puzz":"1a1"}""";
        var feed = KrazyDadFormats.Feeds.Single(feed => feed.Game == "hashi");
        var maxVolume = 2;
        var visits = new List<KrazyDadPosition>();
        var clock = RequestClock();

        void SetUp(IServiceCollection services) => Configure(services, clock, request =>
        {
            if (request == feed.Player)
                return TestData.Ok("<select id='kind'><option value='3x1'>3 x 1</option></select>");
            var current = KrazyDadPages.ReadPosition(request.Query, kind);
            visits.Add(current);
            var next = current.Volume == 1 && current.Puzzle < 8
                ? current with { Puzzle = current.Puzzle + 1 } : new KrazyDadPosition(current.Volume, 1, 1);
            return Page(current, next, maxVolume, data, feed.RecordType, kind);
        });

        await using (var app = ApiTests.CreateApp(database, webPbn, configureServices: SetUp))
        {
            var result = await app.Services.GetRequiredService<PersonalCollections>().RefreshAsync(Publisher, PuzzleGame.Hashi, true, default);
            Assert.Equal((1, 7, true), (result.Added, result.Present, result.More));
        }
        Assert.Equal(Enumerable.Range(1, 8).Select(puzzle => new KrazyDadPosition(1, 1, puzzle)), visits);

        var nextVolume = new KrazyDadPosition(2, 1, 1);
        visits.Clear();
        await using var restarted = ApiTests.CreateApp(database, webPbn, configureServices: SetUp);
        var collections = restarted.Services.GetRequiredService<PersonalCollections>();
        var resumed = await collections.RefreshAsync(Publisher, PuzzleGame.Hashi, true, default);
        Assert.Equal((0, 1, false), (resumed.Added, resumed.Present, resumed.More));
        Assert.Equal(nextVolume, Assert.Single(visits));

        maxVolume = 3;
        visits.Clear();
        var updated = await collections.RefreshAsync(Publisher, PuzzleGame.Hashi, true, default);
        Assert.Equal((0, 1, false), (updated.Added, updated.Present, updated.More));
        Assert.Equal([nextVolume, new KrazyDadPosition(3, 1, 1)], visits);
    }

    private static FakeTimeProvider RequestClock() => new(new DateTimeOffset(2026, 12, 3, 10, 0, 0, TimeSpan.Zero))
    {
        AutoAdvanceAmount = KrazyDadRequests.RequestInterval,
    };

    private static void Configure(IServiceCollection services, TimeProvider clock, Func<Uri, HttpResponseMessage> respond)
    {
        services.AddSingleton(clock);
        services.AddHttpClient(KrazyDadRequests.ClientName).ConfigurePrimaryHttpMessageHandler(() => new FeedHandler(respond));
    }

    private static HttpResponseMessage Page(KrazyDadPosition current, KrazyDadPosition next, int volumes, string data, string recordType, string kind) =>
        TestData.Ok($$"""
            <script>
            var nextPuz = '{{next.Query(kind)}}';
            const maxVolume = {{volumes}};
            const pRec = {"puzzle_id":"{{current.PuzzleId(recordType, kind)}}","puzzle_data":{{data}}};
            </script>
            """);

    private sealed class FeedHandler(Func<Uri, HttpResponseMessage> respond) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
        {
            token.ThrowIfCancellationRequested();
            return Task.FromResult(respond(request.RequestUri!));
        }
    }
}
