using AngleSharp.Html.Parser;
using System.Text.RegularExpressions;
using UglyToad.PdfPig;
using UglyToad.PdfPig.Content;

namespace KoboLogicPuzzles.Server.ImportedGrids;

// These are publisher text/mark coordinates, not OCR or clue deductions.
internal static class LogigramPdfParser
{
    internal sealed record Run(string Text, double X, double Y, double EndX, double EndY, double Size, bool Vertical, bool Bold)
    {
        internal double MidX => (X + EndX) / 2;
        internal double MidY => (Y + EndY) / 2;
    }

    private sealed record Grid(LogigramCategory[] Categories, Run[] Columns, Run[] Rows, Run[] Checks);
    internal sealed record BaronDraft(string Id, LogigramCategory[] Categories, string[] Clues);
    private static readonly Regex Number = new(@"^(\d+)\.\s*(.*)$", RegexOptions.CultureInvariant);
    private static readonly Regex PuzzleNumber = new(@"^Puzzle (\d+)(?:\s+\((\d+) cats × (\d+) items\))?$", RegexOptions.CultureInvariant);

    internal static Run[][] Read(byte[] pdf)
    {
        if (pdf.Length > 4 * 1024 * 1024 || pdf.Length < 5 || !pdf.AsSpan(0, 5).SequenceEqual("%PDF-"u8))
            throw new InvalidDataException("Invalid or oversized publisher PDF.");
        using var document = PdfDocument.Open(pdf);
        if (document.NumberOfPages is < 1 or > 3) throw new InvalidDataException("Unexpected PDF page count.");
        return document.GetPages().Select(page => page.Letters.GroupBy(l => l.TextSequence).Select(sequence =>
        {
            var first = sequence.First();
            var last = sequence.Last();
            if (sequence.Any(l => l.TextOrientation != first.TextOrientation || l.FontName != first.FontName) ||
                first.TextOrientation is not (TextOrientation.Horizontal or TextOrientation.Rotate270))
                throw new InvalidDataException("Unexpected mixed/rotated publisher text.");
            return new Run(Clean(string.Concat(sequence.Select(l => l.Value))), first.StartBaseLine.X,
                page.Height - first.StartBaseLine.Y, last.EndBaseLine.X, page.Height - last.EndBaseLine.Y,
                first.PointSize, first.TextOrientation == TextOrientation.Rotate270,
                first.FontName?.Contains("Bold", StringComparison.OrdinalIgnoreCase) == true);
        }).Where(r => r.Text.Length != 0).ToArray()).ToArray();
    }

    private static string Clean(string text) => Regex.Replace(text.Trim(), @"\s+", " ");
    private static string Compact(string text) => Regex.Replace(text, @"\s+", "").ToUpperInvariant();
    private static bool Same(string a, string b) => string.Equals(Clean(a), Clean(b), StringComparison.OrdinalIgnoreCase);
    private static void Require(bool condition, string message)
    {
        if (!condition) throw new InvalidDataException(message);
    }

    // Both publishers print a triangular grid: top categories are in display order;
    // left categories are anchor, then the top categories in reverse order (minus the first).
    private static Grid ReadGrid(Run[] runs, int k, int n)
    {
        Require(k is >= 3 and <= 5 && n is >= 4 and <= 7, "Unsupported publisher grid size.");
        var columns = runs.Where(r => r.Vertical && !r.Bold).OrderBy(r => r.X).ToArray();
        var left = runs.Where(r => r.Vertical && r.Bold).OrderBy(r => r.MidY).ToArray();
        Require(columns.Length == (k - 1) * n && left.Length == k - 1, "Incomplete rotated category/value labels.");
        Require(columns.All(c => Math.Abs(c.Y - columns[0].Y) < 1) &&
            left.All(c => Math.Abs(c.X - left[0].X) < 1), "Publisher grid labels are not aligned.");
        var groups = columns.Chunk(n).ToArray();
        // Header pieces can wrap when the publisher shrinks the answer grid.
        var headerParts = runs.Where(r => !r.Vertical && r.Bold && r.Y < columns[0].Y &&
            r.Text != "CLUES" && !Number.IsMatch(r.Text) && r.Text != "✓" && r.Size <= columns[0].Size + 1).ToArray();
        var headers = groups.Select(g =>
        {
            var center = g.Average(c => c.X);
            var half = (g[^1].X - g[0].X) / 2 + (g[1].X - g[0].X) / 2;
            var pieces = headerParts.Where(h => Math.Abs(h.MidX - center) < half).OrderBy(h => h.Y).ThenBy(h => h.X).ToArray();
            Require(pieces.Length is >= 1 and <= 2, "Missing or ambiguous top category heading.");
            return string.Concat(pieces.Select(p => p.Text));
        }).ToArray();
        // Row values share one right-aligned edge. Exclude clues and any summary table.
        var aligned = new List<List<Run>>();
        foreach (var run in runs.Where(r => !r.Vertical && !r.Bold && r.Y > columns[0].Y && r.EndX < columns[0].X &&
            Math.Abs(r.Size - columns[0].Size) < .15).OrderBy(r => r.EndX))
        {
            // PDF font metrics can differ by a fraction of a point even when
            // the publisher right-aligns the labels to the same grid edge.
            if (aligned.Count == 0 || run.EndX - aligned[^1][0].EndX > .5) aligned.Add([]);
            aligned[^1].Add(run);
        }
        var rowGroups = aligned.Where(g => g.Count == (k - 1) * n).ToArray();
        Require(rowGroups.Length == 1, "Missing or ambiguous row value labels.");
        var rows = rowGroups[0].OrderBy(r => r.Y).ToArray();
        var categories = new LogigramCategory[k];
        categories[0] = new(left[0].Text, rows.Take(n).Select(r => r.Text).ToArray());
        for (var c = 1; c < k; c++)
        {
            var label = headers[c - 1];
            var values = groups[c - 1].Select(r => r.Text).ToArray();
            if (c > 1)
            {
                var index = k - c;
                Require(Compact(label) == Compact(left[index].Text), "Row/column category headings disagree.");
                label = left[index].Text; // Unwrapped label.
                Require(rows.Skip(index * n).Take(n).Select(r => r.Text).SequenceEqual(values), "Repeated row/column values disagree.");
            }
            categories[c] = new(label, values);
        }
        Require(categories.All(c => c.Values.Distinct(StringComparer.OrdinalIgnoreCase).Count() == n &&
            c.Values.All(v => !v.Contains('\uFFFD') && !v.EndsWith('…') && !v.EndsWith("...", StringComparison.Ordinal))) &&
            categories.Select(c => Compact(c.Label)).Distinct().Count() == k, "Ambiguous or truncated publisher labels.");
        return new(categories, columns, rows, runs.Where(r => r.Text == "✓").ToArray());
    }

    private static IEnumerable<(int Number, int Cats, int Values, Run[] Runs)> Segments(Run[] page)
    {
        var starts = Enumerable.Range(0, page.Length).Where(i => PuzzleNumber.IsMatch(page[i].Text)).ToArray();
        for (var i = 0; i < starts.Length; i++)
        {
            var p = starts[i];
            var m = PuzzleNumber.Match(page[p].Text);
            yield return (int.Parse(m.Groups[1].Value), m.Groups[2].Success ? int.Parse(m.Groups[2].Value) : 0,
                m.Groups[3].Success ? int.Parse(m.Groups[3].Value) : 0, page[(p + 1)..(i + 1 == starts.Length ? page.Length : starts[i + 1])]);
        }
    }

    internal static IReadOnlyList<LogigramDefinition> ParseLabs(byte[] pdf, string url, string tier, int pack) => ParseLabs(Read(pdf), url, tier, pack);

    internal static IReadOnlyList<LogigramDefinition> ParseLabs(Run[][] pages, string url, string tier, int pack)
    {
        var k = tier switch { "easy" => 3, "medium" or "hard" => 4, "expert" or "einstein" => 5,
            _ => throw new InvalidDataException("Unknown ThePuzzleLabs tier.") };
        const int n = 4;
        var expected = tier == "easy" ? 4 : 2;
        Require(pages.Length == 3 && pages[2].Any(r => r.Text == "Answer Key"), "Missing ThePuzzleLabs answer page.");
        var puzzles = pages.Take(2).SelectMany(Segments).ToArray();
        var answers = Segments(pages[2]).ToArray();
        Require(puzzles.Length == expected && answers.Length == expected &&
            puzzles.Select(p => p.Number).SequenceEqual(Enumerable.Range(1, expected)) &&
            answers.Select(p => p.Number).SequenceEqual(Enumerable.Range(1, expected)) &&
            puzzles.All(p => p.Cats == k && p.Values == n) && answers.All(p => p.Cats == 0 && p.Values == 0), "Puzzle and answer page numbering/size mismatch.");
        var titlePrefix = char.ToUpperInvariant(tier[0]) + tier[1..];
        Require(pages.Take(2).All(page => page.Any(r => r.Text == $"Logic Grid — {titlePrefix} — Pack {pack}")),
            "Wrong ThePuzzleLabs pack identifier or difficulty.");
        var result = new List<LogigramDefinition>();
        for (var i = 0; i < expected; i++)
        {
            var puzzle = ReadGrid(puzzles[i].Runs, k, n);
            var answer = ReadGrid(answers[i].Runs, k, n);
            Require(puzzle.Checks.Length == 0, "Unexpected marks on blank puzzle page.");
            Require(puzzle.Categories.Zip(answer.Categories).All(pair => Compact(pair.First.Label) == Compact(pair.Second.Label) &&
                pair.First.Values.SequenceEqual(pair.Second.Values)), "Answer grid labels do not match the puzzle.");
            var hints = LabsClues(puzzles[i].Runs);
            var mapping = LabsMapping(answer, k, n);
            result.Add(LogigramDefinition.Create($"ThePuzzleLabs {titlePrefix} {pack}/{i + 1}", "", hints, puzzle.Categories,
                mapping, "en", tier == "einstein" ? "expert" : tier,
                new("thepuzzlelabs", "ThePuzzleLabs", $"{tier}/{pack}/{i + 1}", url, "ThePuzzleLabs", "collection")));
        }
        return result;
    }

    private static string[] LabsClues(Run[] runs)
    {
        var start = Array.FindIndex(runs, r => r.Text == "CLUES" && r.Bold);
        Require(start >= 0, "Missing clue section.");
        var clues = new List<string>();
        foreach (var run in runs.Skip(start + 1))
        {
            var match = Number.Match(run.Text);
            if (run.Vertical || run.Bold && !match.Success) break;
            if (run.Bold)
            {
                Require(int.Parse(match.Groups[1].Value) == clues.Count + 1, "Clue numbers are incomplete or out of order.");
                clues.Add(match.Groups[2].Value);
            }
            else
            {
                Require(clues.Count > 0, "Clue is missing its number.");
                clues[^1] = Clean(clues[^1] + " " + run.Text);
            }
        }
        Require(clues.Count > 0 && clues.All(c => c.Length > 0), "Incomplete clue text.");
        return clues.ToArray();
    }

    private static string[][] LabsMapping(Grid grid, int k, int n)
    {
        var pitch = grid.Columns[1].X - grid.Columns[0].X;
        Require(pitch > 0 && grid.Checks.Length == k * (k - 1) / 2 * n, "Incomplete publisher checkmark set.");
        Require(grid.Columns.Zip(grid.Columns.Skip(1)).All(p => Math.Abs(p.Second.X - p.First.X - pitch) < .2) &&
            grid.Rows.Zip(grid.Rows.Skip(1)).All(p => Math.Abs(p.Second.Y - p.First.Y - pitch) < .2), "Unexpected answer grid spacing.");
        var marks = new HashSet<(int A, int B, int R, int C)>();
        foreach (var check in grid.Checks)
        {
            // Baselines of rotated values are slightly to the right of their cell centers.
            var col = Nearest(grid.Columns.Select(r => r.X - r.Size * .4).ToArray(), check.MidX, pitch);
            var row = Nearest(grid.Rows.Select(r => r.Y).ToArray(), check.Y, pitch);
            var a = row / n == 0 ? 0 : k - row / n;
            var b = col / n + 1;
            Require(a != b && (a == 0 || b < a), "Checkmark falls outside a playable subgrid.");
            Require(marks.Add(a < b ? (a, b, row % n, col % n) : (b, a, col % n, row % n)), "Duplicate answer checkmark.");
        }
        var index = new int[k][];
        index[0] = Enumerable.Range(0, n).ToArray();
        for (var c = 1; c < k; c++)
        {
            var anchor = marks.Where(m => m.A == 0 && m.B == c).OrderBy(m => m.R).ToArray();
            Require(anchor.Select(m => m.R).SequenceEqual(index[0]) && anchor.Select(m => m.C).Distinct().Count() == n,
                "Publisher answer is not a bijection.");
            index[c] = anchor.Select(m => m.C).ToArray();
        }
        // Every other independently printed pair must agree with the anchor answer.
        for (var a = 0; a < k; a++)
            for (var b = a + 1; b < k; b++)
                for (var r = 0; r < n; r++)
                    Require(marks.Contains((a, b, index[a][r], index[b][r])), "Publisher answer subgrids disagree.");
        return index.Select((values, c) => values.Select(v => grid.Categories[c].Values[v]).ToArray()).ToArray();
    }

    private static int Nearest(double[] positions, double coordinate, double pitch)
    {
        var matches = Enumerable.Range(0, positions.Length).Where(i => Math.Abs(positions[i] - coordinate) < pitch * .45).ToArray();
        Require(matches.Length == 1, "Publisher checkmark does not uniquely match a cell.");
        return matches[0];
    }

    internal static BaronDraft ParseBaron(byte[] pdf, string id) => ParseBaron(Read(pdf), id);

    internal static BaronDraft ParseBaron(Run[][] pages, string id)
    {
        Require(pages.Length is 1 or 2 && pages.SelectMany(p => p).Any(r => r.Text == "Puzzle ID: " + id), "Wrong Puzzle Baron PDF identifier.");
        var n = pages[0].Count(r => r.Vertical && !r.Bold) / 3;
        Require(n is >= 4 and <= 7, "Unsupported Puzzle Baron size.");
        var grid = ReadGrid(pages[0], 4, n);
        Require(grid.Checks.Length == 0, "Unexpected marks on the puzzle page.");
        // Baron uses one column of numbered clues, sometimes on a second page.
        // Only the clue column (same font, left margin and consecutive numbers)
        // is used; the grid, answer worksheet, and publisher notices are excluded.
        if (pages.Length == 2)
            Require(pages[1].Any(r => r.Text == "Clues for Logic Puzzle: " + id), "Wrong Puzzle Baron clue page identifier.");
        var candidates = pages[^1].Where(r => !r.Vertical && !r.Bold &&
            (pages.Length == 2 || r.Y > grid.Rows[^1].Y)).OrderBy(r => r.Y).ThenBy(r => r.X).ToArray();
        var first = Array.FindIndex(candidates, r => Number.Match(r.Text) is { Success: true } m && m.Groups[1].Value == "1");
        Require(first >= 0, "Missing Puzzle Baron clues.");
        var left = candidates[first].X;
        var clues = new List<string>();
        var previousY = candidates[first].Y;
        foreach (var run in candidates.Skip(first).Where(r => r.X >= left - 1 && r.X <= left + 20 &&
            Math.Abs(r.Size - candidates[first].Size) < .15))
        {
            var m = Number.Match(run.Text);
            if (m.Success)
            {
                Require(int.Parse(m.Groups[1].Value) == clues.Count + 1, "Puzzle Baron clue numbering is incomplete.");
                clues.Add(m.Groups[2].Value);
            }
            else if (clues.Count > 0)
            {
                Require(run.Y - previousY > 0 && run.Y - previousY < run.Size * 1.8, "Unexpected unnumbered text in Puzzle Baron clues.");
                clues[^1] = Clean(clues[^1] + " " + run.Text);
            }
            previousY = run.Y;
        }
        Require(clues.Count > 0 && clues.All(c => c.Length > 0), "Missing Puzzle Baron clue text.");
        return new(id, grid.Categories, clues.ToArray());
    }

    internal static LogigramDefinition ParseBaronAnswer(BaronDraft draft, string html, string url)
    {
        var document = new HtmlParser().ParseDocument(html);
        Require(document.QuerySelectorAll("h2").Any(h => Clean(h.TextContent) == "Solution for Logic Puzzle #" + draft.Id), "Missing or wrong publisher solution identifier.");
        var n = draft.Categories[0].Values.Length;
        var k = draft.Categories.Length;
        var matches = new List<string[][]>();
        foreach (var table in document.QuerySelectorAll("table"))
        {
            var rows = table.QuerySelectorAll("tr").Select(r => r.Children.Where(c => c.LocalName == "td").Select(c => Clean(c.TextContent)).ToArray()).ToArray();
            if (rows.Length != n || rows.Any(r => r.Length != k)) continue;
            var answer = new string[k][];
            for (var c = 0; c < k; c++)
                answer[c] = rows.Select(r => draft.Categories[c].Values.SingleOrDefault(v => Same(v, r[c])) ?? "").ToArray();
            if (answer.Select((column, c) => column.ToHashSet().SetEquals(draft.Categories[c].Values)).All(v => v)) matches.Add(answer);
        }
        Require(matches.Count == 1, "Missing, ambiguous or incomplete Puzzle Baron answer table.");
        return LogigramDefinition.Create("Puzzle Baron #" + draft.Id, "", draft.Clues, draft.Categories, matches[0], "en", "unknown",
            new("puzzlebaron", "Puzzle Baron", draft.Id, url, "Puzzle Baron", "collection"));
    }
}
