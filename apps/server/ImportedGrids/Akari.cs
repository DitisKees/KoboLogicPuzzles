namespace KoboLogicPuzzles.Server.ImportedGrids;

/// <summary>Exact Light Up rule validation and bounded solution counting. One Boolean variable per white cell.</summary>
internal sealed class Akari(int width, int height, int[] clues)
{
    internal const int Playable = -2;
    internal const int Wall = -1;
    private const byte Empty = 1, Lamp = 2, Unknown = Empty | Lamp;

    internal bool ValidClues() => width is >= 1 and <= ImportedGrid.MaxDimension
        && height is >= 1 and <= ImportedGrid.MaxDimension
        && clues.Length == width * height && clues.Contains(Playable)
        && clues.All(c => c is >= Playable and <= 4);

    internal bool ValidMarks(string marks, bool complete)
    {
        if (!ValidClues() || marks.Length != clues.Length)
            return false;
        for (var i = 0; i < clues.Length; i++)
            if (clues[i] == Playable ? marks[i] is not ('.' or 'x' or '#') : marks[i] != '.')
                return false;
        if (!complete)
            return true;
        return Constraints().All(c =>
        {
            var count = c.Cells.Count(cell => marks[cell] == '#');
            return count >= c.Min && count <= c.Max;
        });
    }

    // Every uninterrupted horizontal and vertical white segment admits at most one bulb.
    // A white cell is illuminated iff the union of its two segments contains a bulb.
    // Clues are exact cardinality constraints on orthogonally adjacent white cells.
    private List<Constraint> Constraints()
    {
        var constraints = new List<Constraint>();
        var horizontal = new int[clues.Length][];
        var vertical = new int[clues.Length][];
        for (var row = 0; row < height; row++)
            AddSegments(row * width, width, 1, horizontal);
        for (var col = 0; col < width; col++)
            AddSegments(col, height, width, vertical);

        for (var cell = 0; cell < clues.Length; cell++)
        {
            if (clues[cell] == Playable)
            {
                var rays = horizontal[cell].Union(vertical[cell]).ToArray();
                constraints.Add(new(rays, 1, rays.Length));
            }
            else if (clues[cell] >= 0)
            {
                var neighbors = new List<int>(4);
                if (cell >= width) Add(cell - width);
                if (cell < clues.Length - width) Add(cell + width);
                if (cell % width > 0) Add(cell - 1);
                if (cell % width < width - 1) Add(cell + 1);
                constraints.Add(new(neighbors.ToArray(), clues[cell], clues[cell]));

                void Add(int other)
                {
                    if (clues[other] == Playable) neighbors.Add(other);
                }
            }
        }
        return constraints;

        void AddSegments(int start, int length, int stride, int[][] lookup)
        {
            for (var offset = 0; offset < length;)
            {
                if (clues[start + offset * stride] != Playable)
                {
                    offset++;
                    continue;
                }
                var first = offset;
                while (offset < length && clues[start + offset * stride] == Playable)
                    offset++;
                var segment = Enumerable.Range(first, offset - first).Select(i => start + i * stride).ToArray();
                foreach (var cell in segment) lookup[cell] = segment;
                constraints.Add(new(segment, 0, 1));
            }
        }
    }

    internal GridProof Prove(ProofBudget budget)
    {
        budget.Check();
        if (!ValidClues())
            throw new InvalidDataException("Invalid Akari clues.");

        var constraints = Constraints();
        var watchers = Enumerable.Range(0, clues.Length).Select(_ => new List<int>()).ToArray();
        for (var i = 0; i < constraints.Count; i++)
            foreach (var cell in constraints[i].Cells)
                watchers[cell].Add(i);

        var initial = clues.Select(clue => clue == Playable ? Unknown : Empty).ToArray();
        var pending = new Stack<(byte[] Domains, int[] Changed)>();
        pending.Push((initial, Enumerable.Range(0, constraints.Count).ToArray()));
        var count = 0;
        var branched = false;
        string? solution = null;
        while (count < 2 && pending.TryPop(out var item))
        {
            budget.Check();
            var (domains, changes) = item;
            if (!Propagate(domains, changes))
                continue;

            var branch = -1;
            for (var cell = 0; cell < domains.Length; cell++)
                if (domains[cell] == Unknown && (branch < 0 || watchers[cell].Count > watchers[branch].Count))
                    branch = cell;

            if (branch < 0)
            {
                count++;
                solution ??= new string(domains.Select((d, i) => clues[i] != Playable ? '.' : d == Lamp ? '#' : 'x').ToArray());
                continue;
            }

            branched = true;
            var alternative = (byte[])domains.Clone();
            domains[branch] = Lamp;
            alternative[branch] = Empty;
            var affected = watchers[branch].ToArray();
            pending.Push((alternative, affected));
            pending.Push((domains, affected));
        }
        return new(count, solution, branched);

        bool Propagate(byte[] domains, int[] changes)
        {
            var queue = new Queue<int>(changes);
            var queued = new bool[constraints.Count];
            foreach (var i in changes) queued[i] = true;
            var steps = 0;
            while (queue.TryDequeue(out var index))
            {
                if (++steps % 128 == 0) budget.Check();
                queued[index] = false;
                var constraint = constraints[index];
                var lamps = 0;
                var free = 0;
                foreach (var cell in constraint.Cells)
                {
                    if (domains[cell] == Lamp) lamps++;
                    else if (domains[cell] == Unknown) free++;
                }
                if (lamps > constraint.Max || lamps + free < constraint.Min)
                    return false;
                if (free == 0) continue;
                var forced = lamps == constraint.Max ? Empty : lamps + free == constraint.Min ? Lamp : Unknown;
                if (forced == Unknown) continue;
                foreach (var cell in constraint.Cells)
                {
                    if (domains[cell] != Unknown) continue;
                    domains[cell] = forced;
                    foreach (var watcher in watchers[cell])
                        if (watcher != index && !queued[watcher])
                        {
                            queued[watcher] = true;
                            queue.Enqueue(watcher);
                        }
                }
            }
            return true;
        }
    }

    private sealed record Constraint(int[] Cells, int Min, int Max);
}
