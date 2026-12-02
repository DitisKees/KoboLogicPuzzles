using System.Globalization;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.Nurikabe;

namespace KoboLogicPuzzles.Server;

// These are the board encodings used in shared pzprjs URLs. The remote player need not be executed or fetched.
internal static class PuzzLinkCollection
{
    internal static bool TryRead(string? text, out PuzzleGame game, out int width, out int height, out string data)
    {
        game = default;
        width = height = 0;
        data = "";
        if (!NurikabeImporter.TryWebUri(text, out var url) || !url.IsDefaultPort ||
            url.Host is not ("puzz.link" or "pzv.jp" or "pzprxs.vercel.app") ||
            url.AbsolutePath is not ("/p" or "/p.html") || url.Fragment.Length != 0 || url.Query.Length > 35000 ||
            url.Query.TrimStart('?').TrimEnd('/').Split('/') is not [var kind, var w, var h, var payload] ||
            !int.TryParse(w, NumberStyles.None, CultureInfo.InvariantCulture, out width) || width is < 1 or > 100 ||
            !int.TryParse(h, NumberStyles.None, CultureInfo.InvariantCulture, out height) || height is < 1 or > 100)
            return false;
        var parsed = kind switch
        {
            "nonogram" => PuzzleGame.Nonogram,
            "nurikabe" => PuzzleGame.Nurikabe,
            "slither" => PuzzleGame.Slitherlink,
            "hashikake" or "hashi" => PuzzleGame.Hashi,
            "tentaisho" => PuzzleGame.Galaxies,
            "tents" => PuzzleGame.Tents,
            "shikaku" => PuzzleGame.Shikaku,
            "shakashaka" => PuzzleGame.Shakashaka,
            _ => (PuzzleGame?)null,
        };
        if (parsed is null)
            return false;
        game = parsed.Value;
        data = payload;
        return true;
    }

    internal static PersonalPuzzle Decode(PersonalPuzzle entry, PuzzleGame game)
    {
        if (!TryRead(entry.PuzzleUrl, out var actual, out var width, out var height, out var data) || actual != game)
            throw new InvalidDataException("Unsupported puzzle-editor URL or mismatched puzzle type.");
        entry = entry with { Width = width, Height = height };
        if (game == PuzzleGame.Nonogram)
            return ReadNonogram(entry, data);
        if (game == PuzzleGame.Nurikabe)
        {
            var board = NurikabeImporter.DecodePuzzLink($"https://puzz.link/p?nurikabe/{width}/{height}/{data}");
            return entry with { Clues = board.Clues.Select(clue => (int?)clue).ToArray() };
        }
        if (game == PuzzleGame.Galaxies)
            return entry with { Centers = Centers(width, height, data) };
        if (game == PuzzleGame.Tents)
            return ReadTents(entry, data);
        if (game == PuzzleGame.Hashi)
        {
            var numbers = ReadNumbers(data, width * height, out var consumed);
            if (consumed != data.Length)
                throw new InvalidDataException("Unsupported Hashi editor data.");
            var islands = numbers.Select((clue, cell) => (clue, cell)).Where(value => value.clue.HasValue)
                .Select(value => new HashiIsland(value.cell % width, value.cell / width, value.clue!.Value)).ToArray();
            return entry with { Islands = islands };
        }
        if (game == PuzzleGame.Shikaku)
        {
            var numbers = ReadNumbers(data, width * height, out var consumed);
            if (consumed != data.Length)
                throw new InvalidDataException("Unsupported Shikaku editor data.");
            return entry with { Clues = numbers };
        }

        // Both editors pack a clue from 0 to 4 and up to two following empty cells into one symbol.
        var clues = new int?[width * height];
        var index = 0;
        foreach (var symbol in data)
        {
            if (index >= clues.Length)
                throw new InvalidDataException("Editor clues overrun the board.");
            var value = Digit(symbol);
            if (value is >= 0 and <= 14)
            {
                clues[index] = value % 5;
                index += 1 + value / 5;
            }
            else if (value >= 16)
                index += value - 15;
            else if (game == PuzzleGame.Shakashaka && symbol == '.')
                clues[index++] = -1;
            else
                throw new InvalidDataException("Unsupported editor clue.");
        }
        if (index < clues.Length || index > clues.Length + 2)
            throw new InvalidDataException("Editor clues do not cover the board.");
        return entry with { Clues = clues };
    }

    private static PersonalPuzzle ReadNonogram(PersonalPuzzle entry, string data)
    {
        var columnSlots = (entry.Height + 1) / 2;
        var rowSlots = (entry.Width + 1) / 2;
        var rowStart = entry.Width * columnSlots;
        var numbers = ReadNumbers(data, rowStart + entry.Height * rowSlots, out var consumed);
        if (consumed != data.Length)
            throw new InvalidDataException("Unexpected data after the Nonogram clues.");
        // The editor numbers each line from the grid outwards, columns before rows.
        return entry with
        {
            Columns = Lines(entry.Width, columnSlots, 0),
            Rows = Lines(entry.Height, rowSlots, rowStart),
        };

        int[][] Lines(int count, int slots, int start) => Enumerable.Range(0, count)
            .Select(line => numbers.Skip(start + line * slots).Take(slots).OfType<int>().Reverse().ToArray()).ToArray();
    }

    private static int?[] ReadNumbers(string data, int length, out int consumed)
    {
        var cells = new int?[length];
        var cell = 0;
        var offset = 0;
        while (offset < data.Length && cell < length)
        {
            var character = data[offset++];
            var value = Digit(character);
            if (value >= 16)
            {
                cell += value - 15;
                continue;
            }
            var digits = character switch { '-' => 2, '+' => 3, _ => 0 };
            if (digits > 0 && offset + digits <= data.Length &&
                int.TryParse(data.AsSpan(offset, digits), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var extended))
            {
                offset += digits;
                value = extended;
            }
            if (value < 0)
                throw new InvalidDataException("Unsupported numbered editor clue.");
            cells[cell++] = value;
        }
        if (cell != length)
            throw new InvalidDataException("Numbered editor clues do not cover the board.");
        consumed = offset;
        return cells;
    }

    private static PersonalPuzzle ReadTents(PersonalPuzzle entry, string data)
    {
        var totals = ReadNumbers(data, entry.Width + entry.Height + 1, out var offset);
        if (totals[..^1].Any(value => !value.HasValue) || totals[^1].HasValue)
            throw new InvalidDataException("Tents requires all row and column totals.");
        var givens = new string('.', entry.Width * entry.Height).ToCharArray();
        var cell = 0;
        foreach (var symbol in data.AsSpan(offset))
        {
            var value = Digit(symbol);
            if (cell >= givens.Length || value < 0)
                throw new InvalidDataException("Invalid editor tree grid.");
            if (value < 18)
            {
                givens[cell] = 't';
                cell += value + 1;
            }
            else
                cell += value - 17;
        }
        if (cell < givens.Length)
            throw new InvalidDataException("Tree data does not cover the board.");
        return entry with
        {
            ColumnTotals = totals[..entry.Width].Select(value => value!.Value).ToArray(),
            RowTotals = totals[entry.Width..^1].Select(value => value!.Value).ToArray(),
            Givens = new string(givens),
        };
    }

    private static GalaxyCenter[] Centers(int width, int height, string data)
    {
        var latticeWidth = 2 * width - 1;
        var area = latticeWidth * (2 * height - 1);
        var position = 0;
        var offset = 0;
        var centers = new List<GalaxyCenter>();
        while (position < area && offset < data.Length)
        {
            var value = Digit(data[offset++]);
            if (value < 0)
                throw new InvalidDataException("Invalid Galaxies editor center.");
            if (value < 16)
            {
                centers.Add(new(position % latticeWidth + 1, position / latticeWidth + 1, value % 2 == 1));
                position += value / 2 + 1;
            }
            else
                position += value - 15;
        }
        if (position < area || offset != data.Length)
            throw new InvalidDataException("Galaxies boards with missing cells or incomplete editor data are unsupported.");
        return centers.ToArray();
    }

    private static int Digit(char value) => value is >= '0' and <= '9' ? value - '0' :
        value is >= 'a' and <= 'z' ? value - 'a' + 10 : -1;
}
