using System.Net;

namespace KoboLogicPuzzles.Server.GrandGames;

internal sealed class GrandGamesRateLimited(TimeSpan delay)
    : HttpRequestException("GrandGames asked the importer to slow down.", null, HttpStatusCode.TooManyRequests)
{
    internal TimeSpan Delay { get; } = delay;
    internal TimeSpan CheckAgainIn => Delay < TimeSpan.FromDays(1) ? Delay : TimeSpan.FromDays(1);
}

internal sealed class GrandGamesRequests(PuzzleStore store, TimeProvider time, TimeSpan? minimumInterval = null) : IDisposable
{
    internal static readonly TimeSpan RequestInterval = TimeSpan.FromSeconds(5);
    internal static readonly TimeSpan MissingRetryAfter = TimeSpan.FromMinutes(10);
    private static readonly TimeSpan MinimumCooldown = TimeSpan.FromMinutes(1);
    private readonly PublisherRequestSchedule schedule = new(store, time, "grandgames-requests");

    internal DateTimeOffset? BackoffUntil() => schedule.BackoffUntil();

    internal async Task<HttpResponseMessage> SendAsync(HttpClient http, HttpRequestMessage request, CancellationToken token)
    {
        using var lease = await schedule.ReserveAsync(minimumInterval ?? RequestInterval, delay => new GrandGamesRateLimited(delay), token);
        var response = await http.SendAsync(request, token);
        if (response.StatusCode != HttpStatusCode.TooManyRequests)
            return response;

        using (response)
            throw new GrandGamesRateLimited(schedule.Pause(response.Headers.RetryAfter, MissingRetryAfter, MinimumCooldown));
    }

    public void Dispose() => schedule.Dispose();
}
