using KoboLogicPuzzles.Server.ImportedGrids;

namespace KoboLogicPuzzles.Server.Solvability;

// A line is represented by a DAG of (next run, next cell). Every valid line
// corresponds to exactly one path; forward/backward reachability finds all
// possible marks without enumerating exponentially many line patterns.
internal static class NonogramSolver
{
    internal static (int Count, int Level) Solve(NonogramPuzzleDefinition puzzle, ProofBudget budget)
    {
        if (puzzle.Width is < 1 or > 512 || puzzle.Height is < 1 or > 512 ||
            (long)puzzle.Width * puzzle.Height > 40_000 ||
            puzzle.RowClues.Length != puzzle.Height || puzzle.ColumnClues.Length != puzzle.Width)
            throw new InvalidDataException("Unsupported nonogram dimensions.");
        var size = puzzle.Width * puzzle.Height;
        var stack = new Stack<byte[]>();
        stack.Push(new byte[size]); // 0 unknown, 1 empty, 2 filled
        int count = 0, level = 1, remainingProbes = Math.Min(size * 2, 128);
        while (stack.TryPop(out var marks))
        {
            budget.Check();
            if (level == 1 && !Propagate(marks, ref level, onlyUnique: true)) continue;
            if (!Propagate(marks, ref level)) continue;
            // Single-cell contradiction lookahead is still a deduction. Only
            // attempt it on the unbranched board, with a fixed probe budget.
            bool valid = true;
            if (level < 5)
            {
                bool forced;
                do
                {
                    forced = false;
                    for (int i = 0; i < size && remainingProbes >= 2; i++)
                    {
                        if (marks[i] != 0) continue;
                        remainingProbes -= 2;
                        var left = (byte[])marks.Clone();
                        var right = (byte[])marks.Clone();
                        left[i] = 1;
                        right[i] = 2;
                        int trialLevel = 1;
                        var leftValid = Propagate(left, ref trialLevel);
                        var rightValid = Propagate(right, ref trialLevel);
                        if (!leftValid && !rightValid) { valid = false; break; }
                        if (leftValid == rightValid) continue;
                        marks = leftValid ? left : right;
                        level = Math.Max(level, 3);
                        forced = true;
                        break;
                    }
                } while (valid && forced);
            }
            if (!valid) continue;
            var branch = Array.IndexOf(marks, (byte)0);
            if (branch < 0)
            {
                if (++count == 2) return (2, 0);
                continue;
            }

            // Bound memory independently of the wall-clock budget.
            if ((long)(stack.Count + 2) * size > 16_000_000)
                throw new TimeoutException("Nonogram search memory bound reached.");
            level = 5;
            var alternative = (byte[])marks.Clone();
            marks[branch] = 1;
            alternative[branch] = 2;
            stack.Push(alternative);
            stack.Push(marks);
        }
        return (count, count == 1 ? level : 0);

        bool Propagate(byte[] state, ref int classification, bool onlyUnique = false)
        {
            bool changed, valid = true;
            int localLevel = classification;
            do
            {
                changed = false;
                for (int y = 0; y < puzzle.Height && valid; y++)
                    valid = Apply(y * puzzle.Width, 1, puzzle.Width, puzzle.RowClues[y]);
                for (int x = 0; x < puzzle.Width && valid; x++)
                    valid = Apply(x, puzzle.Width, puzzle.Height, puzzle.ColumnClues[x]);
            } while (valid && changed);
            classification = localLevel;
            return valid;

            bool Apply(int start, int stride, int length, int[] clues)
            {
                budget.Check();
                var line = new byte[length];
                for (int i = 0; i < length; i++) line[i] = state[start + i * stride];
                var possibilities = AnalyzeLine(line, clues, budget);
                if (possibilities is null) return false;
                var (allowed, unique) = possibilities.Value;
                if (onlyUnique && !unique) return true;
                for (int i = 0; i < length; i++)
                    if (line[i] == 0 && allowed[i] is 1 or 2)
                    {
                        state[start + i * stride] = allowed[i];
                        changed = true;
                        if (!unique) localLevel = Math.Max(localLevel, 2);
                    }
                return true;
            }
        }
    }

    internal static (byte[] Allowed, bool Unique)? AnalyzeLine(byte[] line, int[] clues, ProofBudget budget)
    {
        int n = line.Length, k = clues.Length;
        if (clues.Any(c => c <= 0) || clues.Sum(c => (long)c) + Math.Max(0, k - 1) > n)
            return null;
        var blanks = new int[n + 1];
        for (int p = 0; p < n; p++) blanks[p + 1] = blanks[p] + (line[p] == 1 ? 1 : 0);
        var forward = new byte[k + 1, n + 1];
        var backward = new bool[k + 1, n + 1];
        forward[0, 0] = 1;
        backward[k, n] = true;
        for (int r = k; r >= 0; r--)
        {
            budget.Check();
            for (int p = n - 1; p >= 0; p--)
            {
                if (line[p] != 2 && backward[r, p + 1]) backward[r, p] = true;
                if (Run(r, p, out _, out int next) && backward[r + 1, next]) backward[r, p] = true;
            }
        }
        if (!backward[0, 0]) return null;
        var allowed = new byte[n];
        var filled = new int[n + 1];
        for (int r = 0; r <= k; r++)
        {
            budget.Check();
            for (int p = 0; p < n; p++)
            {
                if (forward[r, p] == 0) continue;
                if (line[p] != 2 && backward[r, p + 1])
                {
                    allowed[p] |= 1;
                    Add(r, p + 1, forward[r, p]);
                }
                if (Run(r, p, out int end, out int next) && backward[r + 1, next])
                {
                    filled[p]++;
                    filled[end]--;
                    if (next > end) allowed[end] |= 1;
                    Add(r + 1, next, forward[r, p]);
                }
            }
        }
        int active = 0;
        for (int p = 0; p < n; p++)
        {
            active += filled[p];
            if (active > 0) allowed[p] |= 2;
        }
        return (allowed, forward[k, n] == 1);

        bool Run(int r, int p, out int end, out int next)
        {
            end = next = p;
            if (r == k) return false;
            end = p + clues[r];
            if (end > n || blanks[end] != blanks[p]) return false;
            next = end;
            if (r + 1 == k) return true;
            if (end == n || line[end] == 2) return false;
            next++;
            return true;
        }
        void Add(int r, int p, byte count) => forward[r, p] = (byte)Math.Min(2, forward[r, p] + count);
    }
}
