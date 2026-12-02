using System.Diagnostics;
using System.Globalization;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal readonly record struct PuzzleRectangle(int Top, int Left, int Bottom, int Right)
{
    internal int Area => (Bottom - Top + 1) * (Right - Left + 1);
    internal IEnumerable<int> Cells(int width)
    {
        for (var row = Top; row <= Bottom; row++)
            for (var col = Left; col <= Right; col++)
                yield return row * width + col;
    }

    public override string ToString() => FormattableString.Invariant($"{Top},{Left},{Bottom},{Right}");
}

internal sealed class Shikaku(int width, int height, int[] clues)
{
    internal bool ValidClues() => clues.Length == width * height && clues.All(clue => clue >= 0 && clue <= clues.Length)
        && clues.Sum() == clues.Length;

    internal static string ReadPartition<T>(int width, IEnumerable<T> regions)
    {
        var rectangles = regions.Select((region, cell) => (region, row: cell / width, col: cell % width)).GroupBy(cell => cell.region)
            .Select(cells =>
            {
                var rectangle = new PuzzleRectangle(cells.Min(cell => cell.row), cells.Min(cell => cell.col),
                    cells.Max(cell => cell.row), cells.Max(cell => cell.col));
                if (rectangle.Area != cells.Count())
                    throw new InvalidDataException("A published answer region is not rectangular.");
                return rectangle;
            }).OrderBy(rectangle => rectangle.Top).ThenBy(rectangle => rectangle.Left);
        return string.Join(';', rectangles);
    }

    internal bool ValidMarks(string marks, bool complete)
    {
        if (marks.Length > clues.Length * 12)
            return false;
        var used = new bool[clues.Length];
        var previous = -1;
        var covered = 0;
        foreach (var entry in marks.Length == 0 ? [] : marks.Split(';'))
        {
            var parts = entry.Split(',');
            if (parts.Length != 4 || !ReadCoordinate(parts[0], out var top) || !ReadCoordinate(parts[1], out var left) ||
                !ReadCoordinate(parts[2], out var bottom) || !ReadCoordinate(parts[3], out var right) ||
                top > bottom || left > right || bottom >= height || right >= width)
                return false;
            var position = top * width + left;
            if (position <= previous)
                return false;
            previous = position;
            var rectangle = new PuzzleRectangle(top, left, bottom, right);
            var count = 0;
            foreach (var cell in rectangle.Cells(width))
            {
                if (used[cell])
                    return false;
                used[cell] = true;
                if (clues[cell] > 0)
                {
                    count++;
                    if (complete && clues[cell] != rectangle.Area)
                        return false;
                }
            }
            if (complete && count != 1)
                return false;
            covered += rectangle.Area;
        }
        return !complete || covered == clues.Length;
    }

    private static bool ReadCoordinate(string text, out int value) =>
        int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out value) &&
        value.ToString(CultureInfo.InvariantCulture) == text;

    internal GridProof Prove(ProofBudget budget)
    {
        var candidates = new List<PuzzleRectangle>();
        var byCell = new List<int>[clues.Length];
        for (var cell = 0; cell < byCell.Length; cell++)
            byCell[cell] = [];

        var prefix = new int[height + 1, width + 1];
        for (var row = 0; row < height; row++)
            for (var col = 0; col < width; col++)
                prefix[row + 1, col + 1] = prefix[row, col + 1] + prefix[row + 1, col] - prefix[row, col]
                    + (clues[row * width + col] > 0 ? 1 : 0);
        for (var cell = 0; cell < clues.Length; cell++)
        {
            budget.Check();
            var area = clues[cell];
            if (area == 0)
                continue;
            var row = cell / width;
            var col = cell % width;
            for (var rows = 1; rows <= height && rows <= area; rows++)
            {
                var cols = area / rows;
                if (area % rows != 0 || cols > width)
                    continue;
                for (var top = Math.Max(0, row - rows + 1); top <= Math.Min(row, height - rows); top++)
                    for (var left = Math.Max(0, col - cols + 1); left <= Math.Min(col, width - cols); left++)
                    {
                        var bottom = top + rows;
                        var right = left + cols;
                        if (prefix[bottom, right] - prefix[top, right] - prefix[bottom, left] + prefix[top, left] != 1)
                            continue;
                        var rectangle = new PuzzleRectangle(top, left, bottom - 1, right - 1);
                        foreach (var index in rectangle.Cells(width))
                            byCell[index].Add(candidates.Count);
                        candidates.Add(rectangle);
                    }
            }
        }

        var used = new bool[clues.Length];
        var conflicts = new int[candidates.Count];
        var chosen = new List<PuzzleRectangle>();
        string? solution = null;
        var count = 0;
        var branched = false;
        Search();
        return new(count, solution, branched);

        void Search()
        {
            budget.Check();
            var next = -1;
            var smallest = int.MaxValue;
            for (var cell = 0; cell < used.Length; cell++)
            {
                if (used[cell])
                    continue;
                var choices = 0;
                foreach (var option in byCell[cell])
                    if (conflicts[option] == 0)
                        choices++;
                if (choices == 0)
                    return;
                if (choices < smallest)
                {
                    next = cell;
                    smallest = choices;
                }
            }
            if (next < 0)
            {
                count++;
                solution ??= string.Join(';', chosen.OrderBy(rect => rect.Top * width + rect.Left));
                return;
            }
            branched |= smallest > 1;
            foreach (var option in byCell[next])
            {
                if (conflicts[option] != 0)
                    continue;
                var rectangle = candidates[option];
                chosen.Add(rectangle);
                Apply(rectangle, true, 1);
                Search();
                if (count == 2)
                    return;
                Apply(rectangle, false, -1);
                chosen.RemoveAt(chosen.Count - 1);
            }
        }

        void Apply(PuzzleRectangle rectangle, bool occupied, int delta)
        {
            foreach (var cell in rectangle.Cells(width))
            {
                used[cell] = occupied;
                foreach (var option in byCell[cell])
                    conflicts[option] += delta;
            }
        }
    }
}

internal sealed record GridProof(int Count, string? Solution, bool Branched);

internal sealed class ProofBudget(TimeSpan timeout, CancellationToken token)
{
    private readonly long started = Stopwatch.GetTimestamp();

    internal void Check()
    {
        token.ThrowIfCancellationRequested();
        if (Stopwatch.GetElapsedTime(started) >= timeout)
            throw new TimeoutException("The imported puzzle's uniqueness proof exceeded its time budget.");
    }
}
