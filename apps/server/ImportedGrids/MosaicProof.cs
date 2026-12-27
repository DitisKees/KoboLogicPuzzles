namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static class MosaicProof
{
    private const byte Blank = 1, Filled = 2;

    internal static string UniqueSolution(int width, int height, int?[] clues, ProofBudget budget)
    {
        var proof = Analyze(width, height, clues, budget);
        return proof.Count == 1 ? proof.Solution! : throw new InvalidDataException(
            proof.Count == 0 ? "The Mosaic has no solution." : "The Mosaic has multiple solutions.");
    }

    internal static (int Count, string? Solution, string Solvability) Analyze(int width, int height, int?[] clues, ProofBudget budget)
    {
        if (width <= 0 || height <= 0 || (long)width * height != clues.Length)
            throw new InvalidDataException("Invalid Mosaic dimensions.");
        bool branched = false, advanced = false;
        var equations = new List<Equation>();
        var covering = Enumerable.Range(0, clues.Length).Select(_ => new List<int>()).ToArray();
        for (var cell = 0; cell < clues.Length; cell++)
        {
            if (clues[cell] is not { } target)
                continue;
            var (row, column) = Math.DivRem(cell, width);
            var cells = new List<int>(9);
            for (var y = Math.Max(0, row - 1); y <= Math.Min(height - 1, row + 1); y++)
                for (var x = Math.Max(0, column - 1); x <= Math.Min(width - 1, column + 1); x++)
                {
                    var neighbor = y * width + x;
                    cells.Add(neighbor);
                    covering[neighbor].Add(equations.Count);
                }
            equations.Add(new(cells.ToArray(), target));
        }

        var overlaps = new List<Overlap>();
        for (var index = 0; index < equations.Count; index++)
        {
            budget.Check();
            var first = equations[index];
            foreach (var other in first.Cells.SelectMany(cell => covering[cell]).Where(other => other > index).Distinct())
            {
                var second = equations[other];
                overlaps.Add(new(first.Cells.Except(second.Cells).ToArray(), second.Cells.Except(first.Cells).ToArray(),
                    first.Cells.Intersect(second.Cells).ToArray(), first.Target, second.Target));
            }
        }

        string? solution = null;
        var pending = new Stack<byte[]>();
        pending.Push(new byte[clues.Length]);
        while (pending.TryPop(out var marks))
        {
            budget.Check();
            if (!Propagate(marks))
                continue;
            var branch = -1;
            var mostClues = -1;
            for (var cell = 0; cell < marks.Length; cell++)
                if (marks[cell] == 0 && covering[cell].Count > mostClues)
                {
                    branch = cell;
                    mostClues = covering[cell].Count;
                }
            if (branch < 0)
            {
                if (solution is not null)
                    return (2, solution, "unknown");
                solution = new string(marks.Select(mark => mark == Filled ? '#' : '.').ToArray());
                continue;
            }

            branched = true;
            if ((long)(pending.Count + 2) * clues.Length > 16_000_000)
                throw new TimeoutException("Mosaic search memory bound reached.");
            var alternative = (byte[])marks.Clone();
            alternative[branch] = Filled;
            marks[branch] = Blank;
            pending.Push(alternative);
            pending.Push(marks);
        }
        return (solution is null ? 0 : 1, solution, branched ? "requires_search" : advanced ? "advanced_logic" : "basic_logic");

        bool Propagate(byte[] marks)
        {
            bool changed;
            do
            {
                budget.Check();
                changed = false;
                foreach (var equation in equations)
                {
                    var (filled, unknown) = Count(equation.Cells);
                    var needed = equation.Target - filled;
                    if (needed < 0 || needed > unknown)
                        return false;
                    Apply(equation.Cells, unknown, needed, needed);
                }
                if (changed) continue;
                foreach (var pair in overlaps)
                {
                    var (firstFilled, firstUnknown) = Count(pair.FirstOnly);
                    var (secondFilled, secondUnknown) = Count(pair.SecondOnly);
                    var (sharedFilled, sharedUnknown) = Count(pair.Shared);
                    var firstNeeded = pair.FirstTarget - sharedFilled - firstFilled;
                    var secondNeeded = pair.SecondTarget - sharedFilled - secondFilled;
                    var leastShared = Math.Max(0, Math.Max(firstNeeded - firstUnknown, secondNeeded - secondUnknown));
                    var mostShared = Math.Min(sharedUnknown, Math.Min(firstNeeded, secondNeeded));
                    if (leastShared > mostShared)
                        return false;
                    Apply(pair.Shared, sharedUnknown, leastShared, mostShared);
                    Apply(pair.FirstOnly, firstUnknown, firstNeeded - mostShared, firstNeeded - leastShared);
                    Apply(pair.SecondOnly, secondUnknown, secondNeeded - mostShared, secondNeeded - leastShared);
                }
                if (changed) advanced = true;
            } while (changed);
            return true;

            (int Filled, int Unknown) Count(int[] cells)
            {
                int filled = 0, unknown = 0;
                foreach (var cell in cells)
                    if (marks[cell] == Filled)
                        filled++;
                    else if (marks[cell] == 0)
                        unknown++;
                return (filled, unknown);
            }

            void Apply(int[] cells, int unknown, int minimum, int maximum)
            {
                if (unknown == 0 || maximum != 0 && minimum != unknown)
                    return;
                var mark = maximum == 0 ? Blank : Filled;
                foreach (var cell in cells)
                    if (marks[cell] == 0)
                        marks[cell] = mark;
                changed = true;
            }
        }
    }

    private sealed record Equation(int[] Cells, int Target);
    private sealed record Overlap(int[] FirstOnly, int[] SecondOnly, int[] Shared, int FirstTarget, int SecondTarget);
}
