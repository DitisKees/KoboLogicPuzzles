using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server;

public sealed record PuzzleTitleTranslations(string Original, IReadOnlyDictionary<string, string> Values);

internal sealed class TitleTranslationOptions
{
    public TitleTranslationOptions() { }
    public bool Enabled { get; set; }
    public string BaseUrl { get; set; } = "http://libretranslate:5000";
    public string? ApiKey { get; set; }
    public string[]? TargetLanguages { get; set; }
    internal string[] Targets => TargetLanguages ?? ["en", "nl"];
    public int BatchSize { get; set; } = 16;
    public int DelayMilliseconds { get; set; } = 250;
    public int ScanIntervalSeconds { get; set; } = 300;

    internal bool Valid() => Targets is { Length: > 0 and <= 16 } &&
        Targets.Distinct(StringComparer.Ordinal).Count() == Targets.Length &&
        Targets.All(code => code is { Length: <= 35 } && Regex.IsMatch(code, "^[a-z]{2,3}(-[a-z0-9]{2,8})*$")) &&
        BatchSize is >= 1 and <= 100 && DelayMilliseconds is >= 0 and <= 60000 &&
        ScanIntervalSeconds is >= 30 and <= 86400 &&
        Uri.TryCreate(BaseUrl, UriKind.Absolute, out var uri) && uri.Scheme is "http" or "https" &&
        string.IsNullOrEmpty(uri.UserInfo) && string.IsNullOrEmpty(uri.Query) && string.IsNullOrEmpty(uri.Fragment);
}

internal sealed record TitleTranslationJob(string Title, string Target);
internal sealed record TitleTranslationCount(string Language, int Translated, int Pending, int Failed);

internal sealed class LibreTitleTranslator(IHttpClientFactory clients, TitleTranslationOptions options)
{
    internal async Task<string> TranslateAsync(TitleTranslationJob job, CancellationToken token)
    {
        using var client = clients.CreateClient("title-translations");
        using var response = await client.PostAsJsonAsync(options.BaseUrl.TrimEnd('/') + "/translate",
            new { q = job.Title, source = "auto", target = job.Target, format = "text", api_key = options.ApiKey ?? "" }, token);
        response.EnsureSuccessStatusCode();
        var result = await response.Content.ReadFromJsonAsync<JsonElement>(cancellationToken: token);
        if (!result.TryGetProperty("translatedText", out var translated) || translated.ValueKind != JsonValueKind.String ||
            string.IsNullOrWhiteSpace(translated.GetString()) || translated.GetString()!.Length > 4096)
            throw new InvalidDataException("Translation provider returned an invalid title.");
        return translated.GetString()!.Trim();
    }
}

internal sealed class TitleTranslationWorker(PuzzleStore store, TitleTranslationOptions options, LibreTitleTranslator translator,
    TimeProvider time, ILogger<TitleTranslationWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!options.Enabled) return;
        var nextScan = DateTimeOffset.MinValue;
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                var now = time.GetUtcNow();
                if (now >= nextScan)
                {
                    store.EnqueueTitleTranslations(options.Targets);
                    nextScan = now.AddSeconds(options.ScanIntervalSeconds);
                }
                var jobs = store.PendingTitleTranslations(options.Targets, now, options.BatchSize);
                foreach (var job in jobs)
                {
                    try
                    {
                        var translated = await translator.TranslateAsync(job, stoppingToken);
                        store.SaveTitleTranslation(job, translated, null);
                    }
                    catch (Exception ex) when (!stoppingToken.IsCancellationRequested &&
                        ex is HttpRequestException or JsonException or InvalidDataException or OperationCanceledException)
                    {
                        // Bad individual titles should not prevent later titles from being translated.
                        store.SaveTitleTranslation(job, null, time.GetUtcNow().AddHours(1));
                        if (ex is not HttpRequestException { StatusCode: HttpStatusCode.BadRequest })
                            throw;
                    }
                    await Task.Delay(TimeSpan.FromMilliseconds(options.DelayMilliseconds), stoppingToken);
                }
                if (jobs.Count == 0)
                    await Task.Delay(TimeSpan.FromSeconds(30), stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested) { break; }
            catch (Exception ex)
            {
                logger.LogWarning(ex, "Title translation is temporarily unavailable; retrying in one minute.");
                await Task.Delay(TimeSpan.FromMinutes(1), stoppingToken);
            }
        }
    }
}
