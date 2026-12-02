using System.Numerics;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed class Shakashaka(int width, int height, int[] clues)
{
    internal const int Playable = -2;
    private const int Blocked = 5;
    private const int AllMarks = (1 << Blocked) - 1;
    private const int StateMask = (1 << (Blocked + 1)) - 1;
    private const string Marks = "x1234.";

    // White sides (N/E/S/W) of each tile. Triangle marks 1–4 name the black right-angle corner clockwise from NW.
    private static readonly int[] WhiteSides = [15, 6, 12, 9, 3, 0];
    private static readonly (int First, int Second)[] CornerSides = [(4, 2), (8, 4), (1, 8), (2, 1)];
    private static readonly int[][] VertexPatterns = MakePatterns(vertex: true);
    private static readonly int[][] AdjacentPatterns = MakePatterns(vertex: false);

    internal bool ValidClues() => clues.Length == width * height && clues.Contains(Playable)
        && clues.All(clue => clue is >= Playable and <= 4);

    internal bool ValidMarks(string marks, bool complete)
    {
        if (marks.Length != clues.Length)
            return false;
        var states = new int[marks.Length + 1];
        states[0] = Blocked;
        for (var index = 0; index < marks.Length; index++)
        {
            var state = Marks.IndexOf(marks[index]);
            if (state < 0 || clues[index] != Playable && state != Blocked)
                return false;
            states[index + 1] = state == Blocked ? 0 : state;
        }
        if (!complete)
            return true;
        for (var row = 0; row <= height; row++)
            for (var col = 0; col <= width; col++)
                if (!ValidCorner(states[Cell(row - 1, col - 1)], states[Cell(row - 1, col)],
                    states[Cell(row, col)], states[Cell(row, col - 1)]))
                    return false;
        for (var row = 0; row < height; row++)
            for (var col = 0; col < width; col++)
            {
                var clue = clues[row * width + col];
                if (clue >= 0 && Adjacent(row, col).Count(cell => IsTriangle(states[cell])) != clue)
                    return false;
            }
        return true;
    }

    internal GridProof Prove(ProofBudget budget)
    {
        var states = new int[clues.Length + 1];
        states[0] = 1 << Blocked;
        var constraints = new List<Constraint>();
        var watchers = new List<int>[states.Length];
        for (var cell = 1; cell < states.Length; cell++)
        {
            watchers[cell] = [];
            states[cell] = clues[cell - 1] == Playable ? AllMarks : 1 << Blocked;
        }
        for (var row = 0; row <= height; row++)
            for (var col = 0; col <= width; col++)
            {
                int[] cells = [Cell(row - 1, col - 1), Cell(row - 1, col), Cell(row, col), Cell(row, col - 1)];
                var blocked = BlockedMask(cells);
                if (blocked != 15)
                    Add(cells, VertexPatterns[blocked]);
                if (row < height && col < width && clues[row * width + col] is >= 0 and var clue)
                {
                    var neighbors = Adjacent(row, col);
                    Add(neighbors, AdjacentPatterns[BlockedMask(neighbors) * 5 + clue]);
                }
            }
        string? solution = null;
        var count = 0;
        var branched = false;
        Search(states, Enumerable.Range(0, constraints.Count));
        return new(count, solution, branched);

        void Add(int[] cells, int[] patterns)
        {
            foreach (var cell in cells)
                if (cell > 0)
                    watchers[cell].Add(constraints.Count);
            constraints.Add(new(cells, patterns));
        }

        void Search(int[] domains, IEnumerable<int> initial)
        {
            budget.Check();
            var queue = new Queue<int>(initial);
            var pending = new bool[constraints.Count];
            foreach (var item in queue)
                pending[item] = true;
            var steps = 0;
            while (queue.TryDequeue(out var index))
            {
                if (++steps % 256 == 0)
                    budget.Check();
                pending[index] = false;
                var (cells, patterns) = constraints[index];
                var allowed = domains[cells[0]] | domains[cells[1]] << 6 | domains[cells[2]] << 12 | domains[cells[3]] << 18;
                var support = 0;
                foreach (var pattern in patterns)
                {
                    if ((pattern & allowed) == pattern)
                        support |= pattern;
                    if (support == allowed)
                        break;
                }
                if (support == 0)
                    return;
                for (var side = 0; side < 4; side++)
                {
                    var cell = cells[side];
                    var domain = support >> (6 * side) & StateMask;
                    if (domain == domains[cell])
                        continue;
                    domains[cell] = domain;
                    foreach (var watcher in watchers[cell])
                        if (!pending[watcher] && watcher != index)
                        {
                            pending[watcher] = true;
                            queue.Enqueue(watcher);
                        }
                }
            }

            var next = 0;
            var fewest = 6;
            for (var cell = 1; cell < domains.Length; cell++)
            {
                var choices = BitOperations.PopCount((uint)domains[cell]);
                if (choices > 1 && (choices < fewest || choices == fewest && watchers[cell].Count > watchers[next].Count))
                {
                    next = cell;
                    fewest = choices;
                }
            }
            if (next == 0)
            {
                count++;
                solution ??= new string(domains.Skip(1).Select(value => Marks[BitOperations.TrailingZeroCount(value)]).ToArray());
                return;
            }
            branched = true;
            for (var choices = domains[next]; choices != 0 && count < 2; choices &= choices - 1)
            {
                var branch = (int[])domains.Clone();
                branch[next] = choices & -choices;
                Search(branch, watchers[next]);
            }
        }
    }

    private int Cell(int row, int col)
    {
        if (row < 0 || row >= height || col < 0 || col >= width)
            return 0;
        var index = row * width + col;
        return clues[index] == Playable ? index + 1 : 0;
    }

    private int[] Adjacent(int row, int col) => [Cell(row - 1, col), Cell(row, col + 1), Cell(row + 1, col), Cell(row, col - 1)];
    private static bool IsTriangle(int value) => value is >= 1 and <= 4;

    private static int BlockedMask(int[] cells) => (cells[0] == 0 ? 1 : 0) | (cells[1] == 0 ? 2 : 0)
        | (cells[2] == 0 ? 4 : 0) | (cells[3] == 0 ? 8 : 0);

    private static int[][] MakePatterns(bool vertex)
    {
        var lists = Enumerable.Range(0, vertex ? 16 : 80).Select(_ => new List<int>()).ToArray();
        for (var a = 0; a <= Blocked; a++)
            for (var b = 0; b <= Blocked; b++)
                for (var c = 0; c <= Blocked; c++)
                    for (var d = 0; d <= Blocked; d++)
                    {
                        if (vertex && !ValidCorner(a, b, c, d))
                            continue;
                        var blocked = (a == Blocked ? 1 : 0) | (b == Blocked ? 2 : 0)
                            | (c == Blocked ? 4 : 0) | (d == Blocked ? 8 : 0);
                        var index = vertex ? blocked : blocked * 5 + (IsTriangle(a) ? 1 : 0) + (IsTriangle(b) ? 1 : 0)
                            + (IsTriangle(c) ? 1 : 0) + (IsTriangle(d) ? 1 : 0);
                        lists[index].Add((1 << a) | (1 << (6 + b)) | (1 << (12 + c)) | (1 << (18 + d)));
                    }
        return lists.Select(list => list.ToArray()).ToArray();
    }

    // Each grid vertex has eight 45° sectors. Every contiguous white angle must be 90°, 180° or 360°.
    // Opposite white runs may touch at a point. Cell-centre diagonals are straight by construction.
    private static bool ValidCorner(int nw, int ne, int se, int sw)
    {
        var sectors = Sectors(nw, 0) | Sectors(ne, 1) | Sectors(se, 2) | Sectors(sw, 3);
        if (sectors == 255)
            return true;
        for (var start = 0; start < 8; start++)
        {
            if ((sectors & (1 << start)) == 0 || (sectors & (1 << ((start + 7) % 8))) != 0)
                continue;
            var length = 1;
            while ((sectors & (1 << ((start + length) % 8))) != 0)
                length++;
            if (length is not (2 or 4))
                return false;
        }
        return true;
    }

    private static int Sectors(int state, int corner)
    {
        var white = WhiteSides[state];
        var (first, second) = CornerSides[corner];
        return ((white & first) != 0 ? 1 << (2 * corner) : 0)
            | ((white & second) != 0 ? 1 << (2 * corner + 1) : 0);
    }

    private sealed record Constraint(int[] Cells, int[] Patterns);
}
