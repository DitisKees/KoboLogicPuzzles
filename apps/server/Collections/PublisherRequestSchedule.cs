using System.Net.Http.Headers;

namespace KoboLogicPuzzles.Server;

internal sealed class PublisherRequestSchedule(PuzzleStore store, TimeProvider time, string resource) : IDisposable
{
    private readonly SemaphoreSlim pending = new(1);

    internal DateTimeOffset? BackoffUntil()
    {
        var (limited, nextRequestAt) = store.ReadExtraCollectionRefresh(resource);
        return limited != 0 && nextRequestAt > time.GetUtcNow().ToUnixTimeMilliseconds()
            ? DateTimeOffset.FromUnixTimeMilliseconds(nextRequestAt) : null;
    }

    internal async Task<IDisposable> ReserveAsync(TimeSpan interval, Func<TimeSpan, HttpRequestException> paused, CancellationToken token)
    {
        await pending.WaitAsync(token);
        FileStream? lease = null;
        try
        {
            lease = await LockAsync(token);
            // Share the next request time and cooldown across the worker and manual commands.
            var (limited, nextRequestAt) = store.ReadExtraCollectionRefresh(resource);
            var wait = DateTimeOffset.FromUnixTimeMilliseconds(nextRequestAt) - time.GetUtcNow();
            if (wait > TimeSpan.Zero)
            {
                if (limited != 0)
                    throw paused(wait);
                await Task.Delay(wait, time, token);
            }

            token.ThrowIfCancellationRequested();
            SaveWindow(time.GetUtcNow() + interval, limited: false);
            return new Lease(lease, pending);
        }
        catch
        {
            lease?.Dispose();
            pending.Release();
            throw;
        }
    }

    internal TimeSpan Pause(RetryConditionHeaderValue? header, TimeSpan fallback, TimeSpan minimum)
    {
        var now = time.GetUtcNow();
        var delay = header?.Delta ?? (header?.Date - now) ?? fallback;
        if (delay < minimum)
            delay = minimum;
        SaveWindow(now + delay, limited: true);
        return delay;
    }

    private async Task<FileStream> LockAsync(CancellationToken token)
    {
        while (true)
        {
            if (store.TryLockExtraCollection(resource) is { } lease)
                return lease;
            await Task.Delay(TimeSpan.FromMilliseconds(250), time, token);
        }
    }

    private void SaveWindow(DateTimeOffset nextRequest, bool limited) =>
        store.SaveExtraCollectionRefresh(resource, limited ? 1 : 0, nextRequest.ToUnixTimeMilliseconds());

    public void Dispose() => pending.Dispose();

    private sealed class Lease(FileStream file, SemaphoreSlim pending) : IDisposable
    {
        public void Dispose()
        {
            try
            {
                file.Dispose();
            }
            finally
            {
                pending.Release();
            }
        }
    }
}
