using System.Net;
using System.Net.Http.Headers;
using Microsoft.Extensions.Time.Testing;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class KrazyDadRequestsTests
{
    private static readonly Uri Player = new("https://krazydad.com/play/bridges/");
    private static readonly Uri Geometry = new("https://files.krazydad.com/play/js/tiling_altair.min.js");

    [Fact]
    public async Task PlayerAndGeometryRequestsShareTheIntervalAcrossClientsAndStores()
    {
        using var database = new TestDatabase();
        var clock = new FakeTimeProvider();
        var calls = new List<(Uri Url, DateTimeOffset At)>();
        using var server = CreateRequests(database.Store);
        using var manual = CreateRequests(new PuzzleStore(database.Path));

        await server.GetTextAsync(Player, default);
        var next = manual.GetTextAsync(Geometry, default);
        clock.Advance(TimeSpan.FromSeconds(9));
        Assert.Single(calls);
        clock.Advance(TimeSpan.FromSeconds(1));
        await next.WaitAsync(TimeSpan.FromSeconds(5));

        Assert.Equal([Player, Geometry], calls.Select(call => call.Url));
        Assert.Equal(TimeSpan.FromSeconds(10), calls[1].At - calls[0].At);

        KrazyDadRequests CreateRequests(PuzzleStore store) => new(store, clock, new HttpClient(new Feed((url, _) =>
        {
            calls.Add((url, clock.GetUtcNow()));
            return Task.FromResult(TestData.Ok("page"));
        })));
    }

    [Fact]
    public async Task SlowRequestKeepsTheNextFeedQueued()
    {
        using var database = new TestDatabase();
        var clock = new FakeTimeProvider();
        var calls = new List<Uri>();
        var completion = new TaskCompletionSource<HttpResponseMessage>(TaskCreationOptions.RunContinuationsAsynchronously);
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        using var requests = new KrazyDadRequests(database.Store, clock, new HttpClient(new Feed((url, token) =>
        {
            calls.Add(url);
            return url == Player ? completion.Task.WaitAsync(token) : Task.FromResult(TestData.Ok("geometry"));
        })));

        var player = requests.GetTextAsync(Player, deadline.Token);
        var geometry = requests.GetTextAsync(Geometry, deadline.Token);
        clock.Advance(TimeSpan.FromSeconds(20));
        Assert.Equal(Player, Assert.Single(calls));
        completion.SetResult(TestData.Ok("player"));

        Assert.Equal("player", await player);
        Assert.Equal("geometry", await geometry);
        Assert.Equal([Player, Geometry], calls);
    }

    [Theory]
    [InlineData(HttpStatusCode.TooManyRequests, 4, 4)]
    [InlineData(HttpStatusCode.ServiceUnavailable, null, 10)]
    public async Task PublisherCooldownSurvivesReopeningTheStore(HttpStatusCode status, int? retryAfter, int expectedMinutes)
    {
        using var database = new TestDatabase();
        var clock = new FakeTimeProvider();
        var calls = 0;
        using var server = CreateRequests(database.Store);
        var paused = await Assert.ThrowsAsync<KrazyDadPaused>(() => server.GetTextAsync(Player, default));
        Assert.Equal(status, paused.StatusCode);
        Assert.Equal(TimeSpan.FromMinutes(expectedMinutes), paused.CheckAgainIn);

        using var manual = CreateRequests(new PuzzleStore(database.Path));
        Assert.Equal(clock.GetUtcNow().AddMinutes(expectedMinutes), manual.BackoffUntil());
        await Assert.ThrowsAsync<KrazyDadPaused>(() => manual.GetTextAsync(Geometry, default));
        Assert.Equal(1, calls);
        clock.Advance(TimeSpan.FromMinutes(expectedMinutes));
        Assert.Equal("recovered", await manual.GetTextAsync(Geometry, default));
        Assert.Null(server.BackoffUntil());

        KrazyDadRequests CreateRequests(PuzzleStore store) => new(store, clock, new HttpClient(new Feed((_, _) =>
        {
            if (++calls != 1)
                return Task.FromResult(TestData.Ok("recovered"));
            var response = new HttpResponseMessage(status);
            if (retryAfter is { } minutes)
                response.Headers.RetryAfter = new RetryConditionHeaderValue(TimeSpan.FromMinutes(minutes));
            return Task.FromResult(response);
        })));
    }

    private sealed class Feed(Func<Uri, CancellationToken, Task<HttpResponseMessage>> send) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token) =>
            send(request.RequestUri!, token);
    }
}
