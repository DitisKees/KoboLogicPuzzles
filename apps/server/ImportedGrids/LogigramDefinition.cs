using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server.ImportedGrids;

public sealed record LogigramCategory(string Label, string[] Values);

// Width is the number of values per category; height is the category count.
public sealed record LogigramDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution, LogigramCategory[] Categories, string[] Hints, string Story)
    : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Logicgrid;
    internal int CellCount => Height * (Height - 1) / 2 * Width * Width;

    internal override bool ValidMarks(string marks, bool complete)
    {
        if (marks.Length != CellCount + Hints.Length ||
            !marks.Take(CellCount).All(c => c is '.' or '+' or 'x') ||
            !marks.Skip(CellCount).All(c => c is '0' or '1')) return false;
        if (!complete) return true;
        if (Solution?.Length != CellCount) return false;
        for (var i = 0; i < CellCount; i++)
            if (Solution[i] == '+' ? marks[i] != '+' : marks[i] == '+') return false;
        return true;
    }

    // Only imports an actual publisher answer. No search or inference from clues.
    // answer[c][r] is the value in category c corresponding to anchor row r.
    internal static LogigramDefinition Create(string title, string story, string[] hints,
        LogigramCategory[] categories, string[][] answer, string language, string difficulty, GridAttribution attribution)
    {
        var k = categories.Length;
        var n = k == 0 ? 0 : categories[0].Values.Length;
        if (k is < 2 or > 8 || n is < 2 or > 8 || hints.Length is < 1 or > 200 ||
            categories.Any(c => string.IsNullOrWhiteSpace(c.Label) || c.Values.Length != n ||
                c.Values.Any(string.IsNullOrWhiteSpace) || c.Values.Distinct().Count() != n) ||
            categories.Select(c => Normalize(c.Label)).Distinct().Count() != k ||
            hints.Any(h => string.IsNullOrWhiteSpace(h) || h.Length > 4000) || story.Length > 10000 ||
            answer.Length != k || language is not ("en" or "nl"))
            throw new InvalidDataException("Invalid logic grid categories, clues or answer.");
        var indices = new int[k][];
        for (var c = 0; c < k; c++)
        {
            if (answer[c].Length != n || !categories[c].Values.ToHashSet().SetEquals(answer[c]))
                throw new InvalidDataException("Publisher answer must be a complete bijection.");
            indices[c] = answer[c].Select(v => Array.IndexOf(categories[c].Values, v)).ToArray();
        }
        var cells = new StringBuilder();
        for (var a = 0; a < k; a++)
            for (var b = a + 1; b < k; b++)
                for (var r = 0; r < n; r++)
                    for (var c = 0; c < n; c++)
                        cells.Append(indices[b][Array.IndexOf(indices[a], r)] == c ? '+' : 'x');

        // Canonical identity is independent of publisher, title, clue order, category
        // ordering and value ordering. Keep the first stored layout for stable progress.
        var order = Enumerable.Range(0, k).OrderBy(c => Normalize(categories[c].Label), StringComparer.Ordinal).ToArray();
        var canonicalCategories = order.Select(c => new { Label = Normalize(categories[c].Label),
            Values = categories[c].Values.Select(Normalize).Order(StringComparer.Ordinal).ToArray() }).ToArray();
        var canonicalRows = Enumerable.Range(0, n)
            .Select(r => JsonSerializer.Serialize(order.Select(c => Normalize(answer[c][r])).ToArray()))
            .Order(StringComparer.Ordinal).ToArray();
        var key = JsonSerializer.SerializeToUtf8Bytes(new { Version = 1, Language = language, Story = Normalize(story),
            Hints = hints.Select(Normalize).Order(StringComparer.Ordinal).ToArray(), Categories = canonicalCategories, Answer = canonicalRows });
        var hash = Convert.ToHexStringLower(SHA256.HashData(key));
        return new(PuzzleId.FromImportedGrid(PuzzleGame.Logicgrid, hash).Value, n, k, title, [],
            new(difficulty, "unknown", [attribution], false, hash, language), cells.ToString(), categories, hints, story);
    }

    private static string Normalize(string s) => Regex.Replace(s.Normalize().Trim(), @"\s+", " ").ToLowerInvariant();
}
