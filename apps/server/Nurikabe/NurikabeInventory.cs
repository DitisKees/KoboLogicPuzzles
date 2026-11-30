using System.ComponentModel.DataAnnotations;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;

namespace KoboLogicPuzzles.Server.Nurikabe;

internal readonly record struct NurikabeBucket(int Size, string Difficulty, string Solvability);

public sealed class NurikabeOptions : IValidatableObject
{
    public bool Enabled { get; init; }
    private static readonly string[] PreferredDifficulties = ["easy", "medium", "hard", "expert"];

    public int[]? Sizes { get; init; }
    public string[]? Difficulties { get; init; }
    public bool IncludeRequiresSearch { get; init; }
    [Range(1, 100)] public int TargetPerDifficulty { get; init; } = 5;
    [Range(1, 1800)] public int ProofTimeoutSeconds { get; init; } = 180;
    [Range(1, 30)] public int AttemptsPerSize { get; init; } = 10;
    [Range(1, 86400)] public int PollIntervalSeconds { get; init; } = 300;

    internal int[] SelectedSizes => Sizes ?? NurikabeGenerator.Sizes;
    internal string[] SelectedDifficulties => Difficulties ?? PreferredDifficulties;

    public IEnumerable<ValidationResult> Validate(ValidationContext validationContext)
    {
        if (SelectedSizes.Length == 0 || SelectedSizes.Any(size => !NurikabeGenerator.Sizes.Contains(size)) ||
            SelectedSizes.Distinct().Count() != SelectedSizes.Length)
            yield return new ValidationResult("NurikabeGeneration sizes must be distinct tested sizes from 25 to 50 in increments of five.");
        if (SelectedDifficulties.Length == 0 || SelectedDifficulties.Any(tier => !NurikabeGenerator.Difficulties.Contains(tier)) ||
            SelectedDifficulties.Distinct().Count() != SelectedDifficulties.Length)
            yield return new ValidationResult("NurikabeGeneration difficulties must be distinct valid tiers.");
    }
}

internal sealed class NurikabeInventory(PuzzleStore store, NurikabeOptions options, NurikabeCollectionOptions collections, TimeProvider time)
{
    private static readonly int[] IslandProfiles = [0, 1, 2, 3, 4];
    private readonly GenerationActivity activity = new(time);
    private readonly Dictionary<(int Size, string Difficulty), GenerationTuning<int>> tuning = [];
    private uint pass;

    internal Dictionary<string, PuzzleSource> Sources()
    {
        var sources = store.ListNurikabeSources();
        if (options.Enabled)
            sources.TryAdd(NurikabeGenerator.Source, new(NurikabeGenerator.SourceName, "generated"));
        return sources;
    }

    internal object GetStatus()
    {
        var stock = store.CountUnstartedNurikabe();
        var counts = TargetCounts(stock);
        var refresh = store.GetNurikabeRefresh();
        return new
        {
            options.Enabled,
            TimeoutSeconds = options.ProofTimeoutSeconds,
            Sources = Sources(),
            Stock = options.SelectedSizes.SelectMany(size => options.SelectedDifficulties.Select(difficulty => new
            {
                Size = size,
                Difficulty = difficulty,
                Target = options.TargetPerDifficulty,
                Unstarted = counts.GetValueOrDefault((size, difficulty)),
            })).ToArray(),
            ActualStock = stock.Select(pair => new
            {
                pair.Key.Size,
                pair.Key.Difficulty,
                pair.Key.Solvability,
                Unstarted = pair.Value,
            }).ToArray(),
            Collection = new
            {
                Source = "janko",
                Enabled = collections.RefreshEnabled,
                refresh.NextIndex,
                CheckedAt = refresh.CheckedAt == 0 ? (DateTimeOffset?)null : DateTimeOffset.FromUnixTimeSeconds(refresh.CheckedAt),
            },
            Activity = activity.Snapshot(),
        };
    }

    private Dictionary<(int Size, string Difficulty), int> TargetCounts(Dictionary<NurikabeBucket, int> stock) => stock
        .Where(pair => options.IncludeRequiresSearch || pair.Key.Solvability != "requires_search")
        .GroupBy(pair => (pair.Key.Size, pair.Key.Difficulty))
        .ToDictionary(group => group.Key, group => group.Sum(pair => pair.Value));

    internal bool Replenish(CancellationToken token)
    {
        using var generation = store.TryLockNurikabe("generation");
        if (generation is null)
            return false;

        var currentPass = pass++;
        var counts = TargetCounts(store.CountUnstartedNurikabe());
        var timeout = TimeSpan.FromSeconds(options.ProofTimeoutSeconds);
        var proofBudget = GenerationProofBudget.FirstAttempt(timeout);
        var timedOut = new Dictionary<int, (string Target, int Seed, int Profile)>();
        var added = false;
        for (var round = 0; round < options.AttemptsPerSize; round++)
        {
            foreach (var size in options.SelectedSizes)
            {
                token.ThrowIfCancellationRequested();
                var shortfalls = Shortfalls(size);
                if (shortfalls.Length == 0)
                    continue;
                var target = shortfalls[(int)((currentPass + round) % shortfalls.Length)];
                var key = (size, target);
                if (!tuning.TryGetValue(key, out var learner))
                    tuning[key] = learner = new();
                var preferred = target switch
                {
                    "easy" => 0,
                    "expert" => 2,
                    _ => 1,
                };
                var profiles = IslandProfiles.OrderBy(percent => Math.Abs(percent - preferred)).ToArray();
                TryTarget(size, target, NewSeed(), learner.Choose(profiles), shortfalls, proofBudget);
            }
        }

        var retries = timedOut.Where(entry => Shortfalls(entry.Key).Contains(entry.Value.Target)).ToArray();
        if (retries.Length > 0)
        {
            var (size, (target, seed, profile)) = retries[(int)(currentPass % retries.Length)];
            TryTarget(size, target, seed, profile, Shortfalls(size), timeout, retry: true);
        }
        return added;

        string[] Shortfalls(int size) => options.SelectedDifficulties
            .Where(tier => counts.GetValueOrDefault((size, tier)) < options.TargetPerDifficulty).ToArray();

        void TryTarget(int size, string target, int seed, int profile, string[] shortfalls, TimeSpan budget, bool retry = false)
        {
            var started = Stopwatch.GetTimestamp();
            var result = Generate(size, seed, shortfalls, diagnostic: false, token, profile, budget, target, retry);
            var stored = result.Status == "stored";
            tuning[(size, target)].Record(profile, stored && result.Difficulty == target, Stopwatch.GetElapsedTime(started));
            if (stored)
            {
                var key = (size, result.Difficulty!);
                counts[key] = counts.GetValueOrDefault(key) + 1;
                added = true;
            }
            if (result.Status == "verification_timeout" && budget < timeout)
                timedOut.TryAdd(size, (target, seed, profile));
        }
    }

    internal (string Status, string? Id, string? Difficulty) Generate(int size, int seed, string[]? requested, bool diagnostic,
        CancellationToken token, int? islandPercent = null, TimeSpan? proofBudget = null, string? target = null, bool proofRetry = false)
    {
        if (!NurikabeGenerator.Sizes.Contains(size))
            throw new ArgumentException("Use a size of 25, 30, 35, 40, 45 or 50.");
        activity.Begin(size, target ?? (requested is [var difficulty] ? difficulty : null), proofRetry: proofRetry);
        try
        {
            var (board, solution) = NurikabeGenerator.Candidate(size, seed, token, islandPercent);
            activity.Verifying();
            var solver = new NurikabeSolver(board, proofBudget ?? TimeSpan.FromSeconds(options.ProofTimeoutSeconds), token);
            var allowSearch = target is null || options.IncludeRequiresSearch && requested?.Contains("expert") == true;
            var proof = allowSearch ? solver.CountSolutions() : solver.ProveWithLogic();
            if (proof is null)
                return Finish("search_required");
            if (proof.Count != 1 || proof.Solution != solution || !board.IsSolved(solution))
                return Finish(proof.Count > 1 ? "multiple_solutions" : "invalid");
            if (requested is not null && (!requested.Contains(proof.Difficulty!) ||
                !options.IncludeRequiresSearch && proof.Solvability == "requires_search"))
                return Finish("outside_target", proof: proof);

            token.ThrowIfCancellationRequested();
            var id = board.Id();
            var seedId = seed.ToString(CultureInfo.InvariantCulture);
            var sourceId = islandPercent is { } percent ? FormattableString.Invariant($"{size}/{seedId}/{percent}") : $"{size}/{seedId}";
            var metadata = new NurikabeMetadata(NurikabeGenerator.Source, NurikabeGenerator.SourceName, "generated",
                sourceId, null, null, seedId, islandPercent is null ? NurikabeGenerator.Version : NurikabeGenerator.TargetedVersion,
                proof.Difficulty!, proof.Solvability!);
            var stored = !diagnostic && store.SaveNurikabe(new(id, size, size, board.Clues, $"Nurikabe {id[^6..]}", null, metadata, solution));
            return Finish(diagnostic ? "verified" : stored ? "stored" : "duplicate", id, proof);
        }
        catch (TimeoutException)
        {
            return Finish("verification_timeout");
        }
        finally
        {
            activity.Clear();
        }

        (string, string?, string?) Finish(string status, string? id = null, NurikabeProof? proof = null)
        {
            activity.Finish(status, proof?.Difficulty, proof?.Solvability);
            return (status, id, proof?.Difficulty);
        }
    }

    internal static int NewSeed() => RandomNumberGenerator.GetInt32(int.MaxValue);
}

internal sealed class NurikabeInventoryWorker(NurikabeInventory inventory, NurikabeOptions options,
    TimeProvider time, ILogger<NurikabeInventoryWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!options.Enabled)
            return;

        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                if (inventory.Replenish(stoppingToken))
                    continue;
            }
            catch (Exception exception) when (!stoppingToken.IsCancellationRequested)
            {
                logger.LogWarning(exception, "Nurikabe inventory could not complete a pass.");
            }
            await Task.Delay(TimeSpan.FromSeconds(options.PollIntervalSeconds), time, stoppingToken);
        }
    }
}
