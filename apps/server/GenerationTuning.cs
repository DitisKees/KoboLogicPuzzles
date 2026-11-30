namespace KoboLogicPuzzles.Server;

// One instance per stock target. All access occurs under its generator's inventory lock.
internal sealed class GenerationTuning<T> where T : notnull
{
    private readonly Dictionary<T, (int Attempts, int Hits, double Seconds)> results = [];
    private int attempts;

    public T Choose(IReadOnlyList<T> profiles)
    {
        foreach (var profile in profiles)
            if (!results.ContainsKey(profile))
                return profile;

        // Keep sampling alternatives, including profiles that had an unlucky first seed.
        if (attempts % 5 == 0)
            return profiles.MinBy(profile => results[profile].Attempts)!;

        return profiles.MaxBy(profile =>
        {
            var result = results[profile];
            return (result.Hits + 1.0) / (result.Seconds + result.Attempts + 3);
        })!;
    }

    public void Record(T profile, bool hit, TimeSpan elapsed)
    {
        var previous = results.GetValueOrDefault(profile);
        results[profile] = (previous.Attempts + 1, previous.Hits + (hit ? 1 : 0), previous.Seconds + elapsed.TotalSeconds);
        attempts++;
    }
}

internal static class GenerationProofBudget
{
    // Give typical candidates a short first proof and reserve the full budget for a retry.
    public static TimeSpan FirstAttempt(TimeSpan limit) => TimeSpan.FromSeconds(Math.Min(5, limit.TotalSeconds));
}
