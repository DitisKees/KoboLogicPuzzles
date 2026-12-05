using System.Globalization;
using System.Net;
using System.Text.RegularExpressions;
using AngleSharp.Html.Parser;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed record PuzzleTeamSlot(PuzzleGame Game, string Host, string Path, string Cadence, string? Series = null)
{
    internal string Slug => Game == PuzzleGame.FillAPix ? FillAPixSources.Game : Game.ToString().ToLowerInvariant();
    internal string Edition => Series is null ? Cadence : $"{Series}-{Cadence}";
    internal string Key => $"{Slug}-{Edition}";
    internal Uri Url => new($"https://www.puzzle-{Host}.com{Path}");
}

internal sealed record PuzzleTeamPage(int Width, int Height, string Task, string Title, GridAttribution Attribution,
    string Reference, DateOnly? EditionDate);
internal sealed record PuzzleTeamFeedStatus(string Game, string Cadence, string? Series, bool Enabled, string Result, DateTimeOffset? NextCheck,
    DateTimeOffset? CheckedAt);
internal sealed record PuzzleTeamRefreshStatus(bool Enabled, bool AutomaticRefresh, IReadOnlyDictionary<string, PuzzleTeamFeedStatus> Slots,
    DateTimeOffset? BackoffUntil);

internal sealed partial class PuzzleTeamCollections(PuzzleStore store, PuzzleTeamImporter importer, IHttpClientFactory clients, TimeProvider time,
    IConfiguration configuration, ILogger<PuzzleTeamCollections> logger, RefreshActivity? activity = null) : BackgroundService
{
    private static readonly string[] Cadences = ["monthly", "weekly", "daily", "regular"];
    internal static readonly PuzzleTeamSlot[] Slots = BuildSlots();

    private static PuzzleTeamSlot[] BuildSlots()
    {
        return Cadences.SelectMany(cadence => new PuzzleTeamSlot[]
        {
            Feed(PuzzleGame.Shikaku, "shikaku", 8, 6, 7, 5, cadence),
            Feed(PuzzleGame.Shakashaka, "shakashaka", 7, 6, 5, 4, cadence),
            Feed(PuzzleGame.Akari, "light-up", 14, 12, 13, 0, cadence),
            Feed(PuzzleGame.Masyu, "masyu", 15, 14, 13, 0, cadence),
            Feed(PuzzleGame.Tapa, "tapa", 10, 9, 8, 0, cadence),
            Feed(PuzzleGame.Heyawake, "heyawake", 17, 16, 15, 0, cadence),
            Feed(PuzzleGame.Nonogram, "nonograms", 7, 5, 6, 4, cadence),
            Feed(PuzzleGame.Hashi, "bridges", 14, 12, 13, 10, cadence),
            new(PuzzleGame.FillAPix, "minesweeper", cadence == "regular" ? "/mosaic-20x20-easy/" : $"/{cadence}-mosaic/", cadence),
            Feed(PuzzleGame.Slitherlink, "loop", 14, 12, 13, 8, cadence),
            Feed(PuzzleGame.Nurikabe, "nurikabe", 13, 12, 11, 4, cadence),
            Feed(PuzzleGame.Galaxies, "galaxies", 10, 9, 8, 6, cadence),
            Feed(PuzzleGame.Tents, "tents", 10, 9, 8, 6, cadence),
            Feed(PuzzleGame.Battleships, "battleships", 10, 9, 8, 6, cadence),
        }).Concat(Cadences.Take(3).Select((cadence, index) =>
            new PuzzleTeamSlot(PuzzleGame.Nonogram, "nonograms", $"/?size={10 - index}", cadence, "picture"))).ToArray();

        static PuzzleTeamSlot Feed(PuzzleGame game, string host, int monthly, int weekly, int daily, int regular, string cadence)
        {
            var size = cadence switch { "monthly" => monthly, "weekly" => weekly, "daily" => daily, _ => regular };
            return new(game, host, $"/?size={size}", cadence);
        }
    }

    private const string RequestBudget = "puzzle-team";
    internal bool Enabled => configuration.GetValue("PuzzleTeamCollections:Enabled", true);
    private bool AutomaticRefresh => Enabled && configuration.GetValue("CatalogRefresh:Enabled", true) &&
        RefreshActivity.Allowed(configuration, "puzzle-team");

    private bool IsSlotEnabled(PuzzleTeamSlot slot) => Enabled &&
        (configuration.GetValue("PuzzleTeamCollections:NonPictureVariantsEnabled", true) || slot.Game switch
        {
            PuzzleGame.Nonogram => slot.Series == "picture",
            PuzzleGame.FillAPix or PuzzleGame.LinkAPix or PuzzleGame.Galaxies => false,
            _ => true,
        });

    internal PuzzleTeamRefreshStatus Status()
    {
        var (nextRequest, result, _) = store.ReadPuzzleTeamRefresh(RequestBudget);
        var backoff = result == "backoff" && nextRequest > time.GetUtcNow().ToUnixTimeSeconds()
            ? DateTimeOffset.FromUnixTimeSeconds(nextRequest) : (DateTimeOffset?)null;
        var slots = Slots.ToDictionary(slot => slot.Key, slot =>
        {
            var state = store.ReadPuzzleTeamRefresh(slot.Key);
            return new PuzzleTeamFeedStatus(slot.Slug, slot.Cadence, slot.Series, IsSlotEnabled(slot), state.Result,
                state.NextCheck == 0 ? null : DateTimeOffset.FromUnixTimeSeconds(state.NextCheck),
                state.CheckedAt == 0 ? null : DateTimeOffset.FromUnixTimeSeconds(state.CheckedAt));
        }, StringComparer.Ordinal);
        return new(Enabled, AutomaticRefresh, slots, backoff);
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!AutomaticRefresh)
            return;
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await RefreshAsync(null, stoppingToken);
            }
            catch (Exception exception) when (!stoppingToken.IsCancellationRequested)
            {
                logger.LogWarning(exception, "The Puzzle Team refresh failed and will be checked later.");
            }
            await Task.Delay(TimeSpan.FromMinutes(15), time, stoppingToken);
        }
    }

    internal async Task<int> RefreshAsync(PuzzleGame? game, CancellationToken token)
    {
        if (!Enabled)
            return 0;
        using var guard = store.TryLockPuzzleTeamRefresh();
        if (guard is null)
            return 0;
        using var http = clients.CreateClient("puzzle-team");
        var accepted = 0;
        foreach (var slot in Slots)
        {
            token.ThrowIfCancellationRequested();
            if (game is not null && slot.Game != game || !IsSlotEnabled(slot) ||
                store.ReadPuzzleTeamRefresh(slot.Key).NextCheck > time.GetUtcNow().ToUnixTimeSeconds())
                continue;
            var requestState = store.ReadPuzzleTeamRefresh(RequestBudget);
            var wait = DateTimeOffset.FromUnixTimeSeconds(requestState.NextCheck) - time.GetUtcNow();
            if (wait > TimeSpan.Zero)
            {
                if (requestState.Result == "backoff")
                    break;
                await Task.Delay(wait, time, token);
            }
            var nextAllowed = time.GetUtcNow().AddSeconds(20).ToUnixTimeSeconds();
            store.SavePuzzleTeamRefresh(RequestBudget, nextAllowed, "paced");
            var edition = slot.Cadence + (slot.Series == "picture" ? " picture" : "");
            var prior = store.ReadPuzzleTeamRefresh(slot.Key);
            activity?.Begin(slot.Slug, "puzzle-team", edition, prior.Result == "verified" && prior.CheckedAt > 0
                ? DateTimeOffset.FromUnixTimeSeconds(prior.CheckedAt) : null);
            activity?.Plan(slot.Slug, "puzzle-team", 1, edition);
            try
            {
                using var response = await http.GetAsync(slot.Url, token);
                if (response.StatusCode is HttpStatusCode.TooManyRequests or HttpStatusCode.ServiceUnavailable ||
                    !response.IsSuccessStatusCode && response.Headers.RetryAfter is not null)
                {
                    var minimum = time.GetUtcNow().AddHours(6);
                    var retry = response.Headers.RetryAfter?.Date ?? time.GetUtcNow() + (response.Headers.RetryAfter?.Delta ?? TimeSpan.Zero);
                    var until = retry > minimum ? retry : minimum;
                    store.SavePuzzleTeamRefresh(RequestBudget, until.ToUnixTimeSeconds(), "backoff");
                    store.SavePuzzleTeamRefresh(slot.Key, until.ToUnixTimeSeconds(), "upstream backoff", time.GetUtcNow().ToUnixTimeSeconds());
                    activity?.Backoff(slot.Slug, "puzzle-team", edition, until);
                    break;
                }
                response.EnsureSuccessStatusCode();
                var board = Parse(slot, await response.Content.ReadAsStringAsync(token));
                var next = NextCheck(slot, board, time.GetUtcNow());
                try
                {
                    if (await importer.StoreAsync(slot.Game, board, token))
                    {
                        accepted++;
                        activity?.Progress(slot.Slug, "puzzle-team", added: 1, edition: edition);
                    }
                    else
                        activity?.Progress(slot.Slug, "puzzle-team", duplicates: 1, edition: edition);
                    store.SavePuzzleTeamRefresh(slot.Key, next, "verified", time.GetUtcNow().ToUnixTimeSeconds());
                    activity?.Finish(slot.Slug, "puzzle-team", edition, successful: true);
                }
                catch (Exception exception) when (exception is InvalidDataException or TimeoutException)
                {
                    activity?.Progress(slot.Slug, "puzzle-team", rejected: exception is TimeoutException ? 0 : 1,
                        inconclusive: exception is TimeoutException ? 1 : 0, edition: edition);
                    activity?.Finish(slot.Slug, "puzzle-team", edition);
                    logger.LogWarning("Skipped Puzzle Team {Slot} {SourceId}. {Reason}", slot.Key, board.Attribution.SourceId, exception.Message);
                    store.SavePuzzleTeamRefresh(slot.Key, next, exception is TimeoutException ? "proof timed out" : "rejected",
                        time.GetUtcNow().ToUnixTimeSeconds());
                }
            }
            catch (Exception exception) when (!token.IsCancellationRequested && exception is HttpRequestException or TaskCanceledException or InvalidDataException)
            {
                activity?.Fail(slot.Slug, "puzzle-team", exception, TimeSpan.FromHours(6), edition);
                logger.LogWarning("Puzzle Team slot {Slot} will retry in six hours. {Reason}", slot.Key, exception.Message);
                var now = time.GetUtcNow();
                store.SavePuzzleTeamRefresh(slot.Key, now.AddHours(6).ToUnixTimeSeconds(), "fetch failed", now.ToUnixTimeSeconds());
            }
        }
        return accepted;
    }

    private static long NextCheck(PuzzleTeamSlot slot, PuzzleTeamPage board, DateTimeOffset now)
    {
        if (board.EditionDate is not { } sourceDate)
            return now.AddDays(7).ToUnixTimeSeconds();
        var next = slot.Cadence switch { "monthly" => sourceDate.AddMonths(1), "weekly" => sourceDate.AddDays(7), _ => sourceDate.AddDays(1) };
        var expected = new DateTimeOffset(next.ToDateTime(new TimeOnly(6, 0), DateTimeKind.Utc));
        return (expected > now.AddHours(6) ? expected : now.AddHours(6)).ToUnixTimeSeconds();
    }

    internal static PuzzleTeamPage Parse(PuzzleTeamSlot slot, string html)
    {
        var document = new HtmlParser().ParseDocument(html);
        var script = document.Scripts.Select(item => item.TextContent).FirstOrDefault(item => TaskPattern().IsMatch(item))
            ?? throw new InvalidDataException("The page has no structured puzzle clues.");
        var task = TaskPattern().Match(script).Groups[1].Value;
        var width = Dimension(WidthPattern().Match(script));
        var height = Dimension(HeightPattern().Match(script));
        if (slot.Game == PuzzleGame.FillAPix && !MosaicPattern().IsMatch(script))
            throw new InvalidDataException("Expected a Puzzle Team Mosaic board.");
        var sourceName = slot.Cadence == "regular" ? "Puzzle Team" :
            "Puzzle Team " + CultureInfo.InvariantCulture.TextInfo.ToTitleCase(slot.Edition.Replace('-', ' '));
        string reference;
        string id;
        var url = slot.Url;
        DateOnly? editionDate = null;
        if (slot.Cadence == "regular")
        {
            reference = PuzzleNumberPattern().Match(document.QuerySelector(".puzzleInfo")?.TextContent ?? "").Groups[1].Value.Replace(",", "");
            if (reference.Length == 0)
                throw new InvalidDataException("The regular board has no publisher puzzle ID.");
            id = slot.Path.StartsWith("/?size=", StringComparison.Ordinal) ? $"{slot.Path[7..]}-{reference}" : reference;
            url = new Uri(url, "/specific.php");
        }
        else
        {
            reference = DatePattern().Match(script).Groups[1].Value;
            if (!DateOnly.TryParseExact(reference, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out var date) ||
                date.Year is < 2000 or >= 9999)
                throw new InvalidDataException("The special board has no publisher date.");
            editionDate = date;
            id = $"{slot.Edition}-{reference}";
        }
        var attribution = new GridAttribution(ImportedGrid.PuzzleTeam, "Puzzle Team", id, url.AbsoluteUri, "Puzzle Team", slot.Edition);
        var name = slot.Game switch { PuzzleGame.FillAPix => "Fill-a-Pix", PuzzleGame.Tents => "Tents and Trees", _ => slot.Game.ToString() };
        return new(width, height, task, $"{name} · {sourceName} · {reference}", attribution, reference, editionDate);
    }

    private static int Dimension(Match match) => int.TryParse(match.Groups[1].Value, CultureInfo.InvariantCulture, out var value)
        && value is >= 1 and <= 100 ? value : throw new InvalidDataException("Unsupported Puzzle Team dimensions.");

    [GeneratedRegex(@"\bvar\s+task\s*=\s*'([A-Za-z0-9_./,;\-]+)'", RegexOptions.CultureInvariant)]
    private static partial Regex TaskPattern();
    [GeneratedRegex(@"\bident\s*:\s*'mosaic\.", RegexOptions.CultureInvariant)]
    private static partial Regex MosaicPattern();
    [GeneratedRegex("\\bpuzzleWidth\\s*:\\s*([0-9]+)", RegexOptions.CultureInvariant)]
    private static partial Regex WidthPattern();
    [GeneratedRegex("\\bpuzzleHeight\\s*:\\s*([0-9]+)", RegexOptions.CultureInvariant)]
    private static partial Regex HeightPattern();
    [GeneratedRegex("\\bspecialDate\\s*:\\s*'([0-9-]+)'", RegexOptions.CultureInvariant)]
    private static partial Regex DatePattern();
    [GeneratedRegex("Puzzle ID:\\s*([0-9,]+)", RegexOptions.CultureInvariant)]
    private static partial Regex PuzzleNumberPattern();
}
