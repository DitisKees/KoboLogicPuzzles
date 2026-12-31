using KoboLogicPuzzles.Server.GrandGames;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal sealed record DashboardRefreshFeed(string Source, string SourceName, string Game, string Mode,
    string? Edition = null, DateTimeOffset? CheckedAt = null, DateTimeOffset? NextCheck = null,
    string? Progress = null, string? Result = null, int Rejected = 0, int Inconclusive = 0, string? OperationalStatus = null, DateTimeOffset? LastAttempt = null,
    DateTimeOffset? LastSuccess = null, string? Error = null, int Processed = 0, int Added = 0, int Duplicates = 0, int CatalogTotal = 0, int? AttemptTotal = null);

internal sealed record DashboardRefreshStatus(IReadOnlyList<DashboardRefreshFeed> Feeds,
    IReadOnlyDictionary<string, DateTimeOffset> PausedUntil);

internal sealed class DashboardRefreshes(PuzzleStore store, IConfiguration config, ExtraCollectionOptions extra,
    NurikabeCollectionOptions nurikabe, PlacementCollections placement, GrandGamesRequests grandGames, KrazyDadRequests krazyDad,
    RefreshActivity activity)
{
    private static readonly Dictionary<string, string> Names = new(StringComparer.Ordinal)
    {
        ["puzzle-team"] = "Puzzle Team", ["janko"] = "Janko", ["grandgames"] = "GrandGames", ["webpbn"] = "WebPBN",
        ["fillapixnet"] = "Fill-a-Pix.net", ["puzzlekit"] = "PuzzleKit", ["mindgames"] = "Mindgames", ["krazydad"] = "KrazyDad",
        ["graycell"] = "GrayCell", ["playsudoku"] = "PlaySudoku", ["puzzle-square-jp"] = "Puzzle Square JP",
        ["nonograms-ru"] = "Nonograms.ru", ["ivan-koswara"] = "Ivan Koswara", ["sen-ltd"] = "Sen Ltd",
        ["world-at-play"] = "The World at Play", ["wikimedia-commons"] = "Wikimedia Commons",
    };

    internal DashboardRefreshStatus Read(IReadOnlyList<DashboardCatalogCount> catalog,
        PuzzleTeamRefreshStatus puzzleTeam, IReadOnlyDictionary<string, LinkRefreshStatus> linkSources)
    {
        var feeds = new List<DashboardRefreshFeed>();
        var pauses = new Dictionary<string, DateTimeOffset>(StringComparer.Ordinal);
        var catalogRefresh = config.GetValue("CatalogRefresh:Enabled", true);
        var attempts = activity.Snapshot();

        if (puzzleTeam.BackoffUntil is { } teamPause)
            pauses.Add(ImportedGrid.PuzzleTeam, teamPause);
        if (grandGames.BackoffUntil() is { } gamesPause)
            pauses.Add(GrandGamesCollections.Source, gamesPause);
        if (krazyDad.BackoffUntil() is { } krazyDadPause)
            pauses.Add(PersonalSource.KrazyDad, krazyDadPause);

        foreach (var slot in puzzleTeam.Slots.Values)
        {
            var edition = slot.Cadence + (slot.Series == "picture" ? " picture" : "");
            feeds.Add(new(ImportedGrid.PuzzleTeam, Names[ImportedGrid.PuzzleTeam], slot.Game, slot.Enabled
                ? puzzleTeam.AutomaticRefresh ? "automatic" : "manual" : "disabled", edition,
                slot.CheckedAt, slot.NextCheck, Result: slot.Result.Length > 0 ? slot.Result : null));
        }

        Add("nonogram", "webpbn", catalogRefresh, store.GetCatalogRefreshState().CompletedAt);

        var fillAPix = config.GetValue("FillAPix:RefreshEnabled", catalogRefresh);
        foreach (var source in FillAPixSources.Catalogs)
        {
            var state = store.GetFillAPixRefreshState(source);
            var nextPage = source == FillAPixSource.GrandGames ? store.GetGrandGamesNextPage(state.Revision) : null;
            Add("fill-a-pix", source.Slug(), fillAPix, state.CompletedAt, nextPage > 1 ? $"Next page {nextPage}" : null);
        }

        var slitherlink = config.GetValue("SlitherlinkCollections:RefreshEnabled", catalogRefresh);
        foreach (var source in new[]
        {
            SlitherlinkCollectionRefresh.PuzzleKit, SlitherlinkCollectionRefresh.Mindgames, SlitherlinkCollectionRefresh.Janko,
            SlitherlinkCollectionRefresh.GrandGames, SlitherlinkCollectionRefresh.KrazyDad,
        })
        {
            var page = source == SlitherlinkCollectionRefresh.GrandGames
                ? store.GetSlitherlinkCollectionRefreshState(source + "/page")?.Version?.Split('/')[0] : null;
            Add("slitherlink", source, slitherlink, store.GetSlitherlinkCollectionRefreshState(source)?.CompletedAt,
                page is null ? null : $"Next page {page}");
        }

        var puzzleKit = config.GetValue("PuzzleKitCollections:RefreshEnabled", catalogRefresh);
        foreach (var game in PuzzleKitCollections.Games)
            Add(ImportedGrid.Slug(game), PuzzleKitCollections.Source, puzzleKit,
                store.GetSlitherlinkCollectionRefreshState(PuzzleKitCollections.Resource(game))?.CompletedAt);

        var (nextIndex, nurikabeChecked) = store.GetNurikabeRefresh();
        Add("nurikabe", "janko", nurikabe.RefreshEnabled, Date(nurikabeChecked), nextIndex > 0 ? $"{nextIndex} checked" : null);
        foreach (var game in PlacementBoard.Games)
        {
            var (cursor, checkedAt) = store.GetPlacementRefresh(game);
            Add(PlacementBoard.Slug(game), "janko", placement.Enabled(game), Date(checkedAt), NumberedCheckpoint(cursor));
        }

        var galaxies = config.GetValue("GalaxiesCollections:RefreshEnabled", catalogRefresh);
        var nonCommercial = config.GetValue("GalaxiesCollections:AllowNonCommercial", extra.AllowNonCommercial);
        var (galaxiesCursor, galaxiesChecked) = store.GetGalaxiesRefresh("janko");
        Add("galaxies", "janko", galaxies && nonCommercial, Date(galaxiesChecked), NumberedCheckpoint(galaxiesCursor));
        foreach (var (source, name) in new[]
        {
            ("galaxies-pictures", "Kobo Logic Puzzles Pictures"), ("tatham-galaxies", "Simon Tatham’s Galaxies"),
            ("spiral-galaxies-font", "Spiral Galaxies Font"), ("wikimedia-tentaisho", "Wikimedia Commons"),
            ("artists-block", "Artist’s Block"),
        })
            Bundled("galaxies", source, galaxies && (source != "artists-block" || nonCommercial),
                store.GetGalaxiesRefresh(source).CompletedAt, name);

        var grandGamesEnabled = config.GetValue("GrandGamesCollections:Enabled", false);
        foreach (var feed in GrandGamesCollections.Feeds.Where(feed => feed.Game != PuzzleGame.LinkAPix))
        {
            var (cursor, checkedAt) = store.ReadExtraCollectionRefresh("grandgames-" + feed.Catalog);
            Add(GameSlug(feed.Game), "grandgames", grandGamesEnabled, Date(checkedAt), PageCheckpoint(cursor));
        }

        foreach (var (source, status) in linkSources)
            Add("link-a-pix", source, status.Enabled, status.CheckedAt,
                source == "grandgames" && int.TryParse(status.Cursor, out var cursor) ? PageCheckpoint(cursor) :
                source == "janko" ? NumberedCheckpoint(status.Cursor) : status.Cursor.Length > 0 ? "Checkpoint saved" : null,
                source == "graycell" ? "Public archive" : null, status.Rejected, status.Inconclusive);

        foreach (var game in new[] { "nonogram", "hashi", "shikaku", "shakashaka", "akari", "masyu", "tapa", "yajilin", "heyawake", "fillomino" })
        {
            var resource = $"janko-{game}" + (extra.AllowNonCommercial ? "-noncommercial" : "");
            var (cursor, checkedAt) = store.ReadExtraCollectionRefresh(resource);
            var progress = cursor > 0 ? $"Through puzzle {cursor}" : null;
            var scanning = progress is not null && (game is "nonogram" or "hashi" || checkedAt == 0);
            Add(game, "janko", extra.JankoEnabled, Date(checkedAt), progress, scanning: scanning);
        }

        foreach (var (game, source, resource) in new[]
        {
            ("nonogram", "world-at-play", "world-at-play-cc0-v1"), ("nonogram", "sen-ltd", "sen-ltd-nonogram-v1"),
            ("hashi", "sen-ltd", "sen-ltd-hashiwokakero-v1"), ("shikaku", "sen-ltd", "bundled-grid-shikaku-sen-ltd-v1"),
            ("shikaku", "wikimedia-commons", "bundled-grid-shikaku-wikimedia-commons-v1"),
            ("shakashaka", "wikimedia-commons", "bundled-grid-shakashaka-wikimedia-commons-v1"),
        })
            Bundled(game, source, extra.BundledEnabled, store.ReadExtraCollectionRefresh(resource).CompletedAt);

        bool PersonalEnabled(string source) => config.GetValue("PersonalCollections:Enabled", false) &&
            config.GetValue($"PersonalCollections:Sources:{source}", true);
        foreach (var (game, source) in GrayCellCollections.Feeds.Select(feed => (feed.Game, "graycell"))
            .Concat([("nonogram", "nonograms-ru"), ("nurikabe", "ivan-koswara"), ("slitherlink", "ivan-koswara")]))
        {
            var (cursor, checkedAt) = store.ReadExtraCollectionRefresh($"personal-{source}-{game}");
            Add(game, source, PersonalEnabled(source), Date(checkedAt), PageCheckpoint(cursor),
                source == "graycell" && game == "link-a-pix" ? "Vector catalog" : null);
        }
        foreach (var feed in KrazyDadFormats.Feeds)
        {
            var (cursor, checkedAt) = store.ReadExtraCollectionRefresh($"personal-krazydad-{feed.Game}");
            Add(feed.Game, PersonalSource.KrazyDad, PersonalEnabled(PersonalSource.KrazyDad), Date(checkedAt),
                cursor == 0 ? null : "Checkpoint saved", feed.Edition);
        }
        var puzzleSquare = store.ReadExtraCollectionRefresh("personal-puzzle-square-jp-examples").CompletedAt;
        foreach (var game in new[] { "nurikabe", "slitherlink", "battleships" })
            Bundled(game, "puzzle-square-jp", PersonalEnabled("puzzle-square-jp"), puzzleSquare);

        foreach (var feed in LogigramCollections.Feeds())
        {
            var name = feed.Source switch { "logiquiz" => "Logiquiz", "logicdogs" => "Logic Dogs", "logicpuzzle-io" => "LogicPuzzle.io",
                "multi-zebra-logic" => "Multi-ZebraLogic", _ => "MysteryZebra" };
            feeds.Add(new(feed.Source, name, "logicgrid", catalogRefresh ? "automatic" : "disabled", feed.Edition,
                attempts.GetValueOrDefault(RefreshActivity.Key("logicgrid", feed.Source, feed.Edition))?.SuccessfulAt));
        }

        foreach (var publisher in LogigramPdfCollections.Publishers)
        {
            var progress = store.LogigramPdfProgress(publisher.Source, DateTimeOffset.UtcNow.ToUnixTimeMilliseconds());
            feeds.Add(new(publisher.Source, publisher.Name, "logicgrid", catalogRefresh ? "automatic" : "disabled", publisher.Edition,
                attempts.GetValueOrDefault(RefreshActivity.Key("logicgrid", publisher.Source, publisher.Edition))?.SuccessfulAt,
                Progress: $"{progress.Completed}/{progress.Total} {(publisher.Source == LogigramPdfCollections.Labs ? "packs" : "puzzles")} completed; {progress.Retrying} waiting for retry"));
            var (limited, next) = store.ReadExtraCollectionRefresh(LogigramPdfCollections.ScheduleKey(publisher.Source));
            if (limited != 0 && next > DateTimeOffset.UtcNow.ToUnixTimeMilliseconds())
                pauses[publisher.Source] = DateTimeOffset.FromUnixTimeMilliseconds(next);
        }

        var reported = feeds.Select(feed => (feed.Game, feed.Source)).ToHashSet();
        foreach (var source in catalog.Where(row => row.SourceKind == "collection" && row.Total > 0 && !reported.Contains((row.Game, row.Source))))
            feeds.Add(new(source.Source, source.SourceName, source.Game, "manual", Result: "Imported"));

        return new(feeds.Select(Decorate).Select(feed => feed.Mode is "automatic" or "manual" &&
            pauses.TryGetValue(feed.Source, out var until) && (feed.NextCheck is null || feed.NextCheck < until)
                ? feed with { NextCheck = until, OperationalStatus = "rate limited", Error = feed.Error ?? "Publisher requests paused." } : feed).ToArray(), pauses);

        DashboardRefreshFeed Decorate(DashboardRefreshFeed feed)
        {
            if (!(feed.Mode == "manual" && feed.Result == "Imported") && !activity.Allowed(feed.Source))
                feed = feed with { Mode = "disabled" };
            var edition = feed.Game == "logicgrid" || feed.Source is "puzzle-team" or PersonalSource.KrazyDad || feed.Source == "graycell" && feed.Game == "link-a-pix"
                ? feed.Edition : null;
            var key = RefreshActivity.Key(feed.Game, feed.Source, edition);
            var attempt = attempts.GetValueOrDefault(key);
            var success = feed.Source == "puzzle-team"
                ? attempt?.SuccessfulAt ?? (feed.Result == "verified" ? feed.CheckedAt : null)
                : feed.CheckedAt;
            var status = feed.Mode == "disabled" ? "disabled" : attempt?.State switch
            {
                "running" => success is null ? "importing" : "refreshing",
                "retry scheduled" or "rate limited" or "failed" or "interrupted" => attempt.State,
                _ => feed.Result ?? (feed.Progress is not null && feed.NextCheck is null ? "checkpoint saved" :
                    success is not null ? "checked" : feed.Mode is "automatic" or "bundled" ? "pending" : feed.Mode),
            };
            return feed with
            {
                OperationalStatus = status, LastAttempt = attempt?.AttemptedAt ?? feed.CheckedAt, LastSuccess = success,
                NextCheck = feed.Mode == "disabled" || attempt?.State == "running" ? null : attempt?.RetryAt ?? attempt?.NextEligibleAt ?? feed.NextCheck,
                Error = attempt?.Error, Processed = attempt?.Processed ?? 0, Added = attempt?.Added ?? 0,
                Duplicates = attempt?.Duplicates ?? 0, Rejected = Math.Max(feed.Rejected, attempt?.Rejected ?? 0),
                Inconclusive = Math.Max(feed.Inconclusive, attempt?.Inconclusive ?? 0),
                Progress = attempt?.Position ?? feed.Progress,
                AttemptTotal = attempt?.Total,
                CatalogTotal = catalog.Where(row => row.Game == feed.Game && row.Source == feed.Source).Sum(row => row.Total),
            };
        }

        void Add(string game, string source, bool enabled, DateTimeOffset? checkedAt, string? progress = null, string? edition = null,
            int rejected = 0, int inconclusive = 0, bool? scanning = null) =>
            feeds.Add(new(source, Names[source], game, enabled ? "automatic" : "disabled", edition, checkedAt,
                enabled && !(scanning ?? progress is not null) ? checkedAt?.AddDays(7) : null,
                progress, Rejected: rejected, Inconclusive: inconclusive));

        void Bundled(string game, string source, bool enabled, long checkedAt, string? name = null) =>
            feeds.Add(new(source, name ?? Names[source], game, enabled ? "bundled" : "disabled", CheckedAt: Date(checkedAt)));
    }

    private static DateTimeOffset? Date(long timestamp) => timestamp == 0 ? null : DateTimeOffset.FromUnixTimeSeconds(timestamp);
    private static string GameSlug(PuzzleGame game) => game.ToString().ToLowerInvariant();
    private static string? NumberedCheckpoint(string cursor) => cursor.Length == 0 ? null : $"Through puzzle {cursor.Split('.')[0]}";
    private static string? PageCheckpoint(int cursor) => cursor > 0 ? $"Page {Math.Max(1, cursor / 1000)}" : null;
}
