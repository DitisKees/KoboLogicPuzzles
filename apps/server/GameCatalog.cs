using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.Json.Nodes;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.Placement;

namespace KoboLogicPuzzles.Server;

internal sealed record PuzzleSource(string Name, string Kind);

public sealed record GamePuzzleSummary(string Id, string Game, int Width, int Height, string Status,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] object? Metadata,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Title = null,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Author = null)
{
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public PuzzleTitleTranslations? TitleTranslations { get; init; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? SourceAvailability { get; init; }

    [JsonIgnore]
    internal CatalogOrderKey? OrderKey { get; init; }

    internal static string PlayStatus(bool? completed) => completed switch { true => "solved", false => "started", null => "unstarted" };
}

public sealed record GameCatalogPage(IReadOnlyList<GamePuzzleSummary> Puzzles, string? NextBeforeId)
{
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool NextBeforeSolved { get; init; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? NextOrderCursor { get; init; }
}

public sealed record GameOfflineQueueRequest(string? Game, [property: JsonRequired] int TargetCount,
    string[]? CachedUnstartedPuzzleIds, string[]? ExcludedPuzzleIds, int? Width, int? Height, string? Difficulty, string? Solvability,
    string? WidthFilter = null, string? HeightFilter = null, string? DifficultyFilter = null, string? SolvabilityFilter = null,
    string? SizeFilter = null, string? Tiling = null, string? TilingFilter = null, string? Source = null, string? SourceFilter = null, bool IncludeCollections = false, string? Order = null,
    string? Variant = null, string? VariantFilter = null);

public sealed record GameOfflineQueueResponse(IReadOnlyList<GamePuzzleDefinition> Puzzles, int Remaining);

public sealed class GameCatalog(PuzzleProviders providers, HashiGenerationOptions hashiOptions, PuzzleStore store)
{
    internal PuzzleFilter WithOrder(PuzzleFilter filter, string? order, string? cursor = null, PuzzleId? before = null)
    {
        if (order is null && cursor is null) return filter;
        if (order is null || !CatalogOrdering.IsValid(order) || (cursor is null) != (before is null))
            throw new ArgumentException("Supply a valid puzzle order and, for subsequent pages, its matching cursor.");
        return filter with { Ordering = cursor is null
            ? CatalogOrdering.Start(order, store.CatalogSnapshot())
            : CatalogOrdering.ParseCursor(order, cursor, before!) };
    }

    public GameCatalogPage List(PuzzleFilter filter, PuzzleId? before, int limit, bool unsolvedFirst = false, bool beforeSolved = false)
    {
        var provider = providers.For(filter.Game);
        var entries = provider.ListCatalog(filter with { CatalogCompleted = unsolvedFirst ? beforeSolved : null },
            before, limit + 1, unstartedOnly: false);
        if (unsolvedFirst && !beforeSolved && entries.Count <= limit)
        {
            var solved = provider.ListCatalog(filter with { CatalogCompleted = true, Ordering = filter.Ordering is { } solvedOrder ? solvedOrder with { After = null } : null }, null, limit + 1, unstartedOnly: false);
            // Progress can change between the two reads. Keep one row per puzzle within the page.
            entries = entries.Concat(solved).DistinctBy(puzzle => puzzle.Id).Take(limit + 1).ToArray();
        }
        var page = entries.Take(limit).ToArray();
        var translations = store.ReadTitleTranslations(page.Select(puzzle => puzzle.Id));
        for (var index = 0; index < page.Length; index++)
            if (translations.TryGetValue(page[index].Id, out var title))
                page[index] = page[index] with { TitleTranslations = title };
        if (entries.Count <= limit)
            return new(page, null);
        var last = entries[limit - 1];
        return new(page, last.Id)
        {
            NextBeforeSolved = unsolvedFirst && last.Status == "solved",
            NextOrderCursor = filter.Ordering is { } order && last.OrderKey is { } key ? order.Cursor(key) : null,
        };
    }

    public async Task<GameOfflineQueueResponse> TopUpAsync(GameOfflineQueueRequest request, CancellationToken cancellationToken)
    {
        var filter = PuzzleFilter.Parse(request.Game, request.Width, request.Height, request.Difficulty, request.Solvability,
            request.WidthFilter, request.HeightFilter, request.DifficultyFilter, request.SolvabilityFilter, request.SizeFilter,
            request.Tiling, request.TilingFilter, request.Source, request.SourceFilter, request.IncludeCollections, request.Variant, request.VariantFilter)
            ?? throw new ArgumentException("Supply a supported game and valid puzzle filters.");
        filter = WithOrder(filter, request.Order);
        if (request.TargetCount is < 0 or > 100 || request.CachedUnstartedPuzzleIds is { Length: > 100 } ||
            request.ExcludedPuzzleIds is { Length: > 1000 })
            throw new ArgumentException("Use a targetCount of 0–100, at most 100 cached IDs, and at most 1000 excluded IDs.");

        var provider = providers.For(filter.Game);
        var cached = ParseIds(request.CachedUnstartedPuzzleIds, filter.Game);
        var excluded = ParseIds(request.ExcludedPuzzleIds, filter.Game);
        var knownKeys = store.ReadCatalogContentKeys(filter.Game, cached.Concat(excluded));
        string Key(PuzzleId id) => knownKeys.GetValueOrDefault(id.Value, id.Value);
        var seenKeys = excluded.Select(Key).ToHashSet(StringComparer.Ordinal);
        var needed = request.TargetCount - cached.Where(id => !seenKeys.Contains(Key(id)) &&
            provider.IsMatchingUnstartedCache(id, filter)).Select(Key).Distinct(StringComparer.Ordinal).Count();
        if (needed <= 0)
            return new GameOfflineQueueResponse([], 0);

        excluded.UnionWith(cached);
        seenKeys.UnionWith(cached.Select(Key));
        var puzzles = new List<GamePuzzleDefinition>();
        if (filter.Ordering is null && filter.Game == PuzzleGame.Hashi && filter.Difficulties is null && filter.Solvabilities is null)
        {
            var preferred = filter with
            {
                Difficulties = hashiOptions.SelectedDifficulties.Select(tier => (int)tier).ToArray(),
                Solvabilities = hashiOptions.SelectedSolvabilities.Select(level => (int)level).ToArray(),
            };
            await FillAsync(provider, preferred, needed, excluded, seenKeys, puzzles, cancellationToken);
        }
        if (filter.Ordering is null && filter.Game == PuzzleGame.Nurikabe && filter.NurikabeDifficulties is null && filter.NurikabeSolvabilities is null)
        {
            var preferred = filter with
            {
                NurikabeDifficulties = ["hard", "expert"],
                NurikabeSolvabilities = ["basic_logic", "advanced_logic", "bounded_lookahead"],
            };
            if (filter.Widths is null && filter.Heights is null)
            {
                var large = Enumerable.Range(25, 26).ToArray();
                await FillAsync(provider, preferred with { Widths = large, Heights = large }, needed, excluded, seenKeys, puzzles, cancellationToken);
            }
            if (puzzles.Count < needed)
                await FillAsync(provider, preferred, needed, excluded, seenKeys, puzzles, cancellationToken);
        }
        if (filter.Ordering is null && PlacementBoard.Games.Contains(filter.Game) && filter.PlacementDifficulties is null && filter.PlacementSolvabilities is null)
        {
            var preferred = filter with
            {
                PlacementDifficulties = ["hard", "expert"],
                PlacementSolvabilities = ["basic_logic", "advanced_logic", "bounded_lookahead"],
            };
            if (filter.Widths is null && filter.Heights is null)
            {
                var min = filter.Game == PuzzleGame.Tents ? 25 : 20;
                var large = Enumerable.Range(min, PlacementBoard.MaxDimension - min + 1).ToArray();
                await FillAsync(provider, preferred with { Widths = large, Heights = large }, needed, excluded, seenKeys, puzzles, cancellationToken);
            }
            if (puzzles.Count < needed)
                await FillAsync(provider, preferred, needed, excluded, seenKeys, puzzles, cancellationToken);
        }
        if (filter.Ordering is null && ImportedGrid.Games.Contains(filter.Game) && filter.ImportedGridDifficulties is null && filter.ImportedGridSolvabilities is null)
            await FillAsync(provider, filter with
            {
                ImportedGridDifficulties = ["hard", "expert"],
                ImportedGridSolvabilities = ["basic_logic"],
            }, needed, excluded, seenKeys, puzzles, cancellationToken);
        if (puzzles.Count < needed)
            await FillAsync(provider, filter, needed, excluded, seenKeys, puzzles, cancellationToken);

        var translations = store.ReadTitleTranslations(puzzles.Select(puzzle => puzzle.Id));
        return new GameOfflineQueueResponse(puzzles.Select(puzzle => puzzle with
        { TitleTranslations = translations.GetValueOrDefault(puzzle.Id) }).ToArray(), needed - puzzles.Count);
    }

    private async Task FillAsync(IPuzzleProvider provider, PuzzleFilter filter, int needed, HashSet<PuzzleId> excluded,
        HashSet<string> seenKeys, List<GamePuzzleDefinition> puzzles, CancellationToken cancellationToken)
    {
        PuzzleId? before = null;
        const int pageSize = 100;
        IReadOnlyList<GamePuzzleSummary> page;
        do
        {
            cancellationToken.ThrowIfCancellationRequested();
            page = provider.ListCatalog(filter, before, pageSize, unstartedOnly: true);
            foreach (var item in page)
            {
                cancellationToken.ThrowIfCancellationRequested();
                if (!PuzzleId.TryParse(item.Id, out before))
                    throw new InvalidOperationException("The catalog returned an invalid puzzle ID.");
                if (!excluded.Add(before))
                    continue;
                var puzzle = await provider.GetOfflineDefinitionAsync(before, cancellationToken);
                if (puzzle is null || !filter.Matches(puzzle))
                    continue;
                var key = puzzle.ProgressKey;
                if (!seenKeys.Add(key) ||
                    (puzzle is NonogramPuzzleDefinition or FillAPixPuzzleDefinition && store.HasProgress(key)))
                    continue;
                puzzles.Add(puzzle);
                if (puzzles.Count == needed)
                    return;
            }
            if (filter.Ordering is { } order && page.LastOrDefault()?.OrderKey is { } lastKey)
                filter = filter with { Ordering = order with { After = lastKey } };
        } while (page.Count == pageSize);
    }

    public IReadOnlyDictionary<string, object> ListMetadata(string[] values, int limit = 100)
    {
        if (values.Length > limit)
            throw new ArgumentException($"Supply at most {limit} puzzle IDs.");
        var ids = ParseIds(values, null);
        var metadata = new Dictionary<string, object>(StringComparer.Ordinal);
        foreach (var group in ids.GroupBy(id => id.Game))
            foreach (var (id, rating) in providers.For(group.Key).ListMetadata(group.ToArray()))
                metadata.Add(id, rating);
        foreach (var (id, title) in store.ReadTitleTranslations(ids.Select(id => id.Value)))
        {
            var enriched = metadata.TryGetValue(id, out var existing)
                ? JsonSerializer.SerializeToNode(existing, JsonSerializerOptions.Web) as JsonObject : new JsonObject();
            if (enriched is null) continue;
            enriched["titleTranslations"] = JsonSerializer.SerializeToNode(title, JsonSerializerOptions.Web);
            metadata[id] = enriched;
        }
        return metadata;
    }

    internal const int MetadataBatchLimit = 200;

    internal IReadOnlyDictionary<string, MetadataSyncEntry> SyncMetadata(Dictionary<string, string?>? versions)
    {
        if (versions is null || versions.Count is < 1 or > MetadataBatchLimit)
            throw new ArgumentException($"Supply 1–{MetadataBatchLimit} puzzle IDs.");
        foreach (var version in versions.Values)
            if (version is null || version.Length != 0 && (version.Length != 64 ||
                version.Any(character => character is not (>= '0' and <= '9' or >= 'a' and <= 'f'))))
                throw new ArgumentException("Supply an empty or 64-character lowercase metadata fingerprint.");
        var metadata = ListMetadata(versions.Keys.ToArray(), MetadataBatchLimit);
        var result = new Dictionary<string, MetadataSyncEntry>(StringComparer.Ordinal);
        foreach (var (id, known) in versions)
        {
            if (!metadata.TryGetValue(id, out var value))
            {
                result[id] = new("missing");
                continue;
            }
            // Hash the exact payload returned to the client, including translations.
            // No clocks, global revisions or cache invalidation triggers are needed.
            var payload = JsonSerializer.SerializeToElement(value, JsonSerializerOptions.Web);
            var fingerprint = Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(payload.GetRawText())));
            result[id] = known == fingerprint ? new("unchanged", fingerprint) : new("changed", fingerprint, payload);
        }
        return result;
    }

    private static HashSet<PuzzleId> ParseIds(string[]? values, PuzzleGame? game)
    {
        var ids = new HashSet<PuzzleId>();
        foreach (var value in values ?? [])
        {
            if (!PuzzleId.TryParse(value, out var id) || game is { } kind && id.Game != kind)
                throw new ArgumentException("Supply valid namespaced puzzle IDs for the requested game.");
            ids.Add(id);
        }
        return ids;
    }
}

