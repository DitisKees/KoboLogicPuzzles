using System.Globalization;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Placement;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static class PuzzleTeamFormats
{
    internal static (int[][] Rows, int[][] Columns) Nonogram(PuzzleTeamPage page)
    {
        var lines = page.Task.Split('/');
        if (lines.Length != page.Width + page.Height)
            throw new InvalidDataException("The Nonogram has the wrong number of clue lines.");

        var runs = lines.Select(line => line is "" or "0" ? [] : Numbers(line, '.')).ToArray();
        return (runs[page.Width..], runs[..page.Width]);
    }

    internal static int[] Clues(PuzzleGame game, PuzzleTeamPage page)
    {
        var length = page.Width * page.Height;
        return game switch
        {
            PuzzleGame.Shikaku or PuzzleGame.Nurikabe => CellRuns(page.Task, length, 0, 1, length, multiDigit: true),
            PuzzleGame.Akari => CellRuns(page.Task, length, Akari.Playable, 0, 4, black: true),
            PuzzleGame.Masyu => Pearls(page.Task, length),
            PuzzleGame.Tapa => Tapa(page.Task, length),
            PuzzleGame.Heyawake => Rooms(page.Task, page.Width, page.Height),
            PuzzleGame.Shakashaka => CellRuns(page.Task, length, Shakashaka.Playable, 0, 4, black: true),
            PuzzleGame.Hashi => CellRuns(page.Task, length, 0, 1, 8),
            PuzzleGame.Slitherlink => CellRuns(page.Task, length, -1, 0, 3),
            PuzzleGame.FillAPix => CellRuns(page.Task, length, -1, 0, 9),
            _ => throw new ArgumentOutOfRangeException(nameof(game)),
        };
    }

    private static int[] Pearls(string task, int length)
    {
        var clues = new int[length];
        int cell = 0;
        foreach (var c in task)
        {
            if (c is >= 'a' and <= 'z') cell += c - 'a' + 1;
            else if (cell < length && c is 'B' or 'W') clues[cell++] = c == 'B' ? 2 : 1;
            else throw new InvalidDataException("Invalid Puzzle Team pearl.");
            if (cell > length) throw new InvalidDataException("Pearls exceed board.");
        }
        if (cell != length) throw new InvalidDataException("Pearls do not cover board.");
        return clues;
    }

    private static int[] Tapa(string task, int length)
    {
        var clues = Enumerable.Repeat(-1, length).ToArray();
        int i = 0, cell = 0;
        while (i < task.Length)
        {
            char c = task[i++];
            if (c is >= 'a' and <= 'z') cell += c - 'a' + 1;
            else if (cell < length && c is >= '0' and <= '8')
            {
                var runs = new List<int> { c - '0' };
                while (i < task.Length && char.IsAsciiDigit(task[i]))
                {
                    if (task[i] is < '1' or > '8' || runs.Count >= 4) throw new InvalidDataException("Invalid Tapa run.");
                    runs.Add(task[i++] - '0');
                }
                // Adjacent numeric clues are separated with an underscore.
                if (i < task.Length && task[i] == '_')
                {
                    i++;
                    if (i >= task.Length || !char.IsAsciiDigit(task[i])) throw new InvalidDataException("Invalid Tapa separator.");
                }
                clues[cell++] = runs.OrderDescending().Aggregate(0, (a, b) => a * 10 + b);
            }
            else throw new InvalidDataException("Invalid Tapa clue.");
            if (cell > length) throw new InvalidDataException("Tapa clues exceed board.");
        }
        if (cell != length) throw new InvalidDataException("Tapa clues do not cover board.");
        return clues;
    }

    private static int[] Rooms(string task, int width, int height)
    {
        var clues = Enumerable.Repeat(-1, width * height).ToArray();
        int room = 0;
        foreach (var descriptor in task.Split(';'))
        {
            var parts = descriptor.Split(',');
            if (parts.Length != 3) throw new InvalidDataException("Invalid Heyawake room.");
            int count = parts[0] == "b" ? -1 : Number(parts[0]);
            int w = Number(parts[1]), h = Number(parts[2]), start = Array.IndexOf(clues, -1);
            if (start < 0 || w < 1 || h < 1 || w > width - start % width || h > height - start / width ||
                count < -1 || count > w * h) throw new InvalidDataException("Invalid Heyawake room dimensions.");
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
            {
                int cell = start + y * width + x;
                if (clues[cell] != -1) throw new InvalidDataException("Overlapping Heyawake rooms.");
                clues[cell] = room * 1000 + count + 1;
            }
            room++;
        }
        if (clues.Contains(-1)) throw new InvalidDataException("Heyawake rooms do not cover board.");
        return clues;
    }

    internal static GalaxiesBoard Galaxies(PuzzleTeamPage page)
    {
        // Centers occupy the interior lattice of points spaced half a cell apart.
        var stride = 2 * page.Width - 1;
        var centers = Positions(page.Task, stride * (2 * page.Height - 1), includeZeroGap: false)
            .Select(cell => new GalaxyCenter(cell % stride + 1, cell / stride + 1, false));
        return new(page.Width, page.Height, centers);
    }

    internal static PlacementBoard Placement(PuzzleGame game, PuzzleTeamPage page)
    {
        var length = page.Width * page.Height;
        var givens = new string('.', length).ToCharArray();
        int[] totals;
        int[] fleet;
        if (game == PuzzleGame.Tents)
        {
            var end = page.Task.IndexOf(',');
            if (end < 1)
                throw new InvalidDataException("The Tents board has no tree list or totals.");
            foreach (var tree in Positions(page.Task[..end], length, includeZeroGap: true))
                givens[tree] = 't';
            totals = Numbers(page.Task[(end + 1)..], ',');
            fleet = [];
        }
        else
        {
            var parts = page.Task.Split(';');
            if (parts.Length != 2)
                throw new InvalidDataException("The Battleships board has invalid totals or givens.");
            totals = Numbers(parts[0], ',');
            var cells = CellRuns(parts[1], length, -1, 0, 6, allowTrailingBlanks: true);
            const string segments = "xomnesw";
            for (var cell = 0; cell < cells.Length; cell++)
                if (cells[cell] >= 0)
                    givens[cell] = segments[cells[cell]];
            fleet = page.Width switch
            {
                6 => [3, 2, 1],
                8 => [3, 3, 2, 1],
                10 => [4, 3, 2, 1],
                15 => [5, 4, 3, 2, 1],
                20 => [7, 6, 5, 4, 3, 2, 1],
                25 => [8, 7, 6, 5, 4, 3, 2, 1],
                30 => [9, 8, 7, 6, 5, 4, 3, 2, 1],
                _ => throw new InvalidDataException("Unknown Puzzle Team Battleships fleet."),
            };
        }

        if (totals.Length != page.Width + page.Height)
            throw new InvalidDataException("The placement board has the wrong number of totals.");
        return new(game, page.Width, page.Height, totals[page.Width..], totals[..page.Width], new string(givens), fleet);
    }

    private static int[] CellRuns(string task, int length, int empty, int minimum, int maximum,
        bool multiDigit = false, bool black = false, bool allowTrailingBlanks = false)
    {
        var clues = new int[length];
        Array.Fill(clues, empty);
        var cell = 0;
        for (var index = 0; index < task.Length; index++)
        {
            var symbol = task[index];
            if (symbol is >= 'a' and <= 'z')
            {
                cell += symbol - 'a' + 1;
                if (cell > length)
                    throw new InvalidDataException("The puzzle clues exceed the grid dimensions.");
                continue;
            }

            if (multiDigit && symbol == '_' && index > 0 && index + 1 < task.Length &&
                char.IsAsciiDigit(task[index - 1]) && char.IsAsciiDigit(task[index + 1]))
                continue;

            if (cell >= length)
                throw new InvalidDataException("The puzzle clues exceed the grid dimensions.");

            if (black && symbol == 'B')
            {
                clues[cell++] = -1;
                continue;
            }

            if (!char.IsAsciiDigit(symbol))
                throw new InvalidDataException("The puzzle contains an unknown clue symbol.");
            var start = index;
            if (multiDigit)
                while (index + 1 < task.Length && char.IsAsciiDigit(task[index + 1]))
                    index++;
            var clue = Number(task.AsSpan(start, index - start + 1));
            if (clue < minimum || clue > maximum)
                throw new InvalidDataException("The puzzle contains an invalid clue.");
            clues[cell++] = clue;
        }
        if (!allowTrailingBlanks && cell != length)
            throw new InvalidDataException("The puzzle clues do not match the grid dimensions.");
        return clues;
    }

    private static IEnumerable<int> Positions(string task, int length, bool includeZeroGap)
    {
        var cell = 0;
        for (var index = 0; index < task.Length; index++)
        {
            // z skips 25 positions without emitting a marker. Tents uses _ for consecutive trees.
            var gap = task[index] switch
            {
                'z' => 25,
                >= 'a' and <= 'y' => task[index] - 'a' + (includeZeroGap ? 1 : 0),
                '_' when includeZeroGap => 0,
                _ => throw new InvalidDataException("The puzzle contains an invalid position gap."),
            };
            cell += gap;
            if (cell == length && includeZeroGap && index == task.Length - 1)
                yield break;
            if (cell >= length)
                throw new InvalidDataException("A puzzle marker is outside the grid.");
            if (task[index] != 'z')
                yield return cell++;
        }
    }

    private static int[] Numbers(string text, char delimiter) => text.Split(delimiter).Select(part => Number(part)).ToArray();

    private static int Number(ReadOnlySpan<char> text) =>
        int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new InvalidDataException("The puzzle contains an invalid number.");
}
