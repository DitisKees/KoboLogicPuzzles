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
            PuzzleGame.Shakashaka => CellRuns(page.Task, length, Shakashaka.Playable, 0, 4, black: true),
            PuzzleGame.Hashi => CellRuns(page.Task, length, 0, 1, 8),
            PuzzleGame.Slitherlink => CellRuns(page.Task, length, -1, 0, 3),
            PuzzleGame.FillAPix => CellRuns(page.Task, length, -1, 0, 9),
            _ => throw new ArgumentOutOfRangeException(nameof(game)),
        };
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
