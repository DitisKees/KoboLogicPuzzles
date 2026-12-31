using AngleSharp.Html.Parser;
using System.Net;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server.ImportedGrids;

// phase 0: publisher download page, 1: PDF, 2: official solution, 3: complete.
internal sealed record LogigramPdfJob(string Id, string Url, int Phase, string? Payload = null);

internal sealed class LogigramPdfCollections(PuzzleStore store, IHttpClientFactory clients, IConfiguration config,
    TimeProvider time, RefreshActivity activity, ILogger<LogigramPdfCollections> logger) : BackgroundService
{
    private const string Game = "logicgrid";
    internal const string Labs = "thepuzzlelabs", Baron = "puzzlebaron";
    private const string LabsIndex = "https://www.thepuzzlelabs.com/grid-puzzles/printable";
    private const string BaronIndex = "https://www.printable-puzzles.com/printable-logic-puzzles.php";
    private const string BaronAnswer = "https://www.printable-puzzles.com/gethint-logic.php";
    internal sealed record Publisher(string Source, string Name, string Edition, string Index, TimeSpan Refresh);
    internal static readonly Publisher[] Publishers = [
        new(Labs, "ThePuzzleLabs", "PDF packs", LabsIndex, TimeSpan.FromDays(7)),
        new(Baron, "Puzzle Baron", "Recent puzzles", BaronIndex, TimeSpan.FromHours(12))];
    internal static string ScheduleKey(string source) => "logigram-publisher-" + source;
    private static string IndexKey(string source) => "logigram-pdf-index-" + source;
    private static readonly Regex LabsPath = new(@"^/printables/grid-puzzles/(easy|medium|hard|expert|einstein)/pack-(\d{1,5})\.pdf$", RegexOptions.CultureInvariant);
    private static readonly Regex BaronId = new(@"#[A-Z][0-9]{3}[A-Z]{2}\b", RegexOptions.CultureInvariant);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.GetValue("CatalogRefresh:Enabled", true)) return;
        await Task.Delay(TimeSpan.FromSeconds(15), time, stoppingToken);
        await Task.WhenAll(Publishers.Select(publisher => Run(publisher, stoppingToken)));
    }

    private async Task Run(Publisher publisher, CancellationToken token)
    {
        var source = publisher.Source;
        var edition = publisher.Edition;
        var interval = LogigramCollections.RequestInterval(config);
        using var schedule = new PublisherRequestSchedule(store, time, ScheduleKey(source));
        while (!token.IsCancellationRequested)
        {
            if (RefreshActivity.Allowed(config, source) && schedule.BackoffUntil() is null)
            {
                // A separate lease prevents another worker/process from advancing the same
                // queued item while the network request or local import is in progress.
                using var queueLease = store.TryLockExtraCollection("logigram-pdf-queue-" + source);
                if (queueLease is not null)
                    await Step(publisher, schedule, interval, token);
            }
            await Task.Delay(interval, time, token);
        }
    }

    internal async Task Step(Publisher publisher, PublisherRequestSchedule schedule, TimeSpan interval, CancellationToken token)
    {
        var source = publisher.Source;
        var edition = publisher.Edition;
        if (schedule.BackoffUntil() is not null) return;
        var now = time.GetUtcNow().ToUnixTimeMilliseconds();
        var discovery = store.ReadExtraCollectionRefresh(IndexKey(source)).CompletedAt <= now;
        var job = discovery ? null : store.NextLogigramPdf(source, now);
        if (!discovery && job is null) return;
        activity.Begin(Game, source, edition);
        var position = job?.Id ?? "Discovering public listing";
        try
        {
            using var lease = await schedule.ReserveAsync(interval, wait => new HttpRequestException($"Publisher cooldown: {wait}"), token);
            using var client = clients.CreateClient("logicgrid");
            using var request = new HttpRequestMessage(HttpMethod.Get, discovery ? publisher.Index : job!.Url);
            if (job?.Phase == 2)
            {
                request.Method = HttpMethod.Post;
                request.RequestUri = new(BaronAnswer);
                request.Headers.Referrer = new(BaronIndex);
                // This is the ordinary publisher 'Get Solution' form, not the hint or solver endpoint.
                request.Content = new FormUrlEncodedContent(new Dictionary<string, string>
                { ["puzzletype"] = "logic", ["pid"] = job.Id, ["submits.x"] = "57", ["submits.y"] = "13" });
            }
            using var response = await client.SendAsync(request, token);
            if (response.StatusCode is HttpStatusCode.TooManyRequests or HttpStatusCode.ServiceUnavailable or HttpStatusCode.Forbidden)
            {
                var delay = schedule.Pause(response.Headers.RetryAfter, TimeSpan.FromHours(6), interval);
                activity.Fail(Game, source, new HttpRequestException("Publisher requested a pause."), delay, edition, true);
                return;
            }
            response.EnsureSuccessStatusCode();
            if (discovery)
            {
                var discovered = Discover(source, await response.Content.ReadAsStringAsync(token));
                if (discovered.Count == 0) throw new InvalidDataException("No valid publisher listing links found.");
                store.EnqueueLogigramPdfs(source, discovered);
                store.SaveExtraCollectionRefresh(IndexKey(source), 0, (time.GetUtcNow() + publisher.Refresh).ToUnixTimeMilliseconds());
            }
            else if (job!.Phase == 0)
            {
                var pdfUrl = BaronDownload(job.Id, await response.Content.ReadAsStringAsync(token));
                store.SaveLogigramPdf(source, job with { Phase = 1, Url = pdfUrl });
            }
            else if (job.Phase == 1 && source == Baron)
            {
                var draft = LogigramPdfParser.ParseBaron(await response.Content.ReadAsByteArrayAsync(token), job.Id);
                store.SaveLogigramPdf(source, job with { Phase = 2, Payload = JsonSerializer.Serialize(draft) });
            }
            else
            {
                IReadOnlyList<LogigramDefinition> puzzles;
                if (source == Labs && job.Phase == 1)
                {
                    var parts = job.Id.Split('/');
                    puzzles = LogigramPdfParser.ParseLabs(await response.Content.ReadAsByteArrayAsync(token), job.Url, parts[0], int.Parse(parts[1]));
                }
                else if (source == Baron && job.Phase == 2)
                {
                    var draft = JsonSerializer.Deserialize<LogigramPdfParser.BaronDraft>(job.Payload ?? "") ?? throw new InvalidDataException("Missing PDF checkpoint.");
                    if (draft.Id != job.Id) throw new InvalidDataException("Wrong PDF checkpoint identifier.");
                    puzzles = [LogigramPdfParser.ParseBaronAnswer(draft, await response.Content.ReadAsStringAsync(token), job.Url)];
                }
                else throw new InvalidDataException("Unexpected PDF job phase.");
                int added = 0, duplicates = 0;
                foreach (var puzzle in puzzles)
                {
                    token.ThrowIfCancellationRequested();
                    if (store.SaveImportedGrid(puzzle)) added++; else duplicates++;
                }
                // A crash between saving the puzzles and closing the job is safe:
                // content IDs and attribution keys are idempotent on a subsequent retry.
                store.SaveLogigramPdf(source, job with { Phase = 3, Payload = null });
                activity.Progress(Game, source, added, duplicates, position: position, edition: edition);
            }
            var progress = store.LogigramPdfProgress(source, time.GetUtcNow().ToUnixTimeMilliseconds());
            activity.Progress(Game, source, position: $"{progress.Completed}/{progress.Total} {(source == Labs ? "packs" : "puzzles")} completed; {progress.Retrying} waiting for retry", edition: edition);
            activity.Finish(Game, source, edition, true, interval);
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { throw; }
        catch (Exception ex)
        {
            // Do not lose the rolling free listing for a week if discovery temporarily changes.
            var retry = job is not null && ex is InvalidDataException ? TimeSpan.FromDays(7) : TimeSpan.FromHours(6);
            var retryAt = (time.GetUtcNow() + retry).ToUnixTimeMilliseconds();
            if (job is null) store.SaveExtraCollectionRefresh(IndexKey(source), 0, retryAt);
            else store.SaveLogigramPdf(source, job, retryAt);
            logger.LogWarning(ex, "Logic grid PDF import failed for {Source}/{Position}; will retry in {Retry}", source, position, retry);
            // Other jobs can proceed, but a rejected job itself is not fetched again before retryAt.
            activity.Progress(Game, source, rejected: ex is InvalidDataException ? 1 : 0, position: position, edition: edition);
            activity.Fail(Game, source, ex, interval, edition);
        }
    }

    internal static IReadOnlyList<LogigramPdfJob> Discover(string source, string html)
    {
        var doc = new HtmlParser().ParseDocument(html);
        var jobs = new List<LogigramPdfJob>();
        if (source == Labs)
        {
            foreach (var a in doc.QuerySelectorAll("a[href]"))
            {
                if (!TryUrl(LabsIndex, a.GetAttribute("href"), out var url)) continue;
                var match = LabsPath.Match(url.AbsolutePath);
                if (!match.Success || url.Query.Length != 0 || !int.TryParse(match.Groups[2].Value, out var pack) || pack < 1) continue;
                jobs.Add(new($"{match.Groups[1].Value}/{pack}", url.AbsoluteUri, 1));
            }
        }
        else if (source == Baron)
        {
            foreach (var row in doc.QuerySelectorAll("tr"))
            {
                var ids = row.Children.Where(c => c.LocalName == "td").SelectMany(c => BaronId.Matches(c.TextContent))
                    .Select(m => m.Value[1..]).Distinct().ToArray();
                if (ids.Length != 1) continue;
                foreach (var a in row.QuerySelectorAll("a[href]"))
                {
                    if (!TryUrl(BaronIndex, a.GetAttribute("href"), out var url) || url.AbsolutePath != "/download.php" ||
                        !Regex.IsMatch(url.Query, @"^\?p=l&f=[A-Za-z0-9%_+\-=]+$")) continue;
                    jobs.Add(new(ids[0], url.AbsoluteUri, 0));
                }
            }
        }
        return jobs.DistinctBy(j => j.Id).ToArray();
    }

    internal static string BaronDownload(string id, string html)
    {
        var doc = new HtmlParser().ParseDocument(html);
        var links = doc.QuerySelectorAll("a[href]").Select(a => TryUrl(BaronIndex, a.GetAttribute("href"), out var uri) &&
            uri.AbsolutePath == "/dl.php" && uri.Query == "?" + id + ".pdf" ? uri.AbsoluteUri : null)
            .OfType<string>().Distinct().ToArray();
        if (links.Length != 1) throw new InvalidDataException("Missing or mismatched public Puzzle Baron PDF link.");
        return links[0];
    }

    private static bool TryUrl(string index, string? href, out Uri url)
    {
        var origin = new Uri(index);
        if (href is not null && Uri.TryCreate(origin, href, out var candidate) && candidate.Scheme == "https" &&
            candidate.Host == origin.Host && candidate.IsDefaultPort && candidate.UserInfo.Length == 0 && candidate.Fragment.Length == 0)
        {
            url = candidate;
            return true;
        }
        url = origin;
        return false;
    }
}
