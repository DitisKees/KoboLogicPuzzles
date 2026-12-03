using System.Net;

namespace KoboLogicPuzzles.Server;

internal sealed class KrazyDadPaused(TimeSpan delay, HttpStatusCode? status = null)
    : HttpRequestException("KrazyDad requests are paused.", null, status)
{
    internal TimeSpan CheckAgainIn => delay < TimeSpan.FromDays(1) ? delay : TimeSpan.FromDays(1);
}

internal sealed class KrazyDadRequests(PuzzleStore store, TimeProvider time, HttpClient http) : IDisposable
{
    internal const string ClientName = PersonalSource.KrazyDad;
    internal static readonly TimeSpan RequestInterval = TimeSpan.FromSeconds(10);
    internal static readonly TimeSpan DefaultCooldown = TimeSpan.FromMinutes(10);
    private static readonly TimeSpan MinimumCooldown = TimeSpan.FromMinutes(1);
    private readonly PublisherRequestSchedule schedule = new(store, time, "krazydad-requests");

    internal DateTimeOffset? BackoffUntil() => schedule.BackoffUntil();

    internal async Task<string> GetTextAsync(Uri url, CancellationToken token)
    {
        if (url.Scheme != Uri.UriSchemeHttps || url.IdnHost is not ("krazydad.com" or "files.krazydad.com") ||
            !url.IsDefaultPort || url.UserInfo.Length != 0)
            throw new InvalidDataException("Unexpected KrazyDad request URL.");

        // Waiting for a request slot does not consume the HTTP client's timeout.
        using var lease = await schedule.ReserveAsync(RequestInterval, delay => new KrazyDadPaused(delay), token);
        try
        {
            using var response = await http.GetAsync(url, token);
            if (response.StatusCode is HttpStatusCode.TooManyRequests or HttpStatusCode.ServiceUnavailable)
                throw new KrazyDadPaused(schedule.Pause(response.Headers.RetryAfter, DefaultCooldown, MinimumCooldown), response.StatusCode);
            response.EnsureSuccessStatusCode();
            return await response.Content.ReadAsStringAsync(token);
        }
        catch (OperationCanceledException) when (!token.IsCancellationRequested)
        {
            schedule.Pause(null, DefaultCooldown, MinimumCooldown);
            throw;
        }
    }

    public void Dispose()
    {
        schedule.Dispose();
        http.Dispose();
    }
}
