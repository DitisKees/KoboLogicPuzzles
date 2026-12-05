using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.ImportedGrids;

namespace KoboLogicPuzzles.Server;

internal sealed record KrazyDadFeed(string Game, string Path, string RecordType, string? Edition = null)
{
    internal Uri Player => new($"https://krazydad.com/play/{Path}/");
}

internal static partial class KrazyDadFormats
{
    internal static readonly KrazyDadFeed[] Feeds =
    [
        new("nonogram", "konograms", "Konogram"),
        new("hashi", "bridges", "Bridge"),
        new("akari", "akari", "Akari"),
        new("masyu", "masyu", "Masyu"),
        new("galaxies", "galaxies", "Galaxy"),
        new("battleships", "battleships", "Battleships"),
        new("slitherlink", "slitherlink", "Slitherlink", "Square"),
    ];

    internal static bool Supports(KrazyDadFeed feed, string kind, string name) =>
        (feed.Game is "slitherlink" or "masyu" ? SlitherlinkKind() : GridKind()).IsMatch(kind) &&
        (feed.Game is not ("masyu" or "akari") || Dimensions().Match(kind) is { Success: true } size &&
            ParseNumber(size.Groups[1].Value) <= 12 && ParseNumber(size.Groups[2].Value) <= 12) &&
        (feed.Game != "nonogram" || name.EndsWith("(BW)", StringComparison.OrdinalIgnoreCase));

    internal static PersonalPuzzle Decode(KrazyDadFeed feed, string kind, string name, KrazyDadPosition position, Uri url, JsonElement data)
    {
        var dimensions = Dimensions().Match(kind);
        var width = Number(data, "width");
        var height = Number(data, "height");
        if (!dimensions.Success || width != ParseNumber(dimensions.Groups[1].Value) || height != ParseNumber(dimensions.Groups[2].Value))
            throw new InvalidDataException($"Unexpected KrazyDad board dimensions at {url}.");

        var title = $"{(feed.Game == "hashi" ? "Bridges" : feed.RecordType)} {name} {position}";
        var entry = new PersonalPuzzle(feed.Game, position.PuzzleId(feed.RecordType, kind), url.AbsoluteUri, title, "Jim Bumgardner", width, height);
        if (feed.Game == "nonogram")
            return Nonogram(entry, data);

        var puzzle = ReadString(data, "puzz");
        return feed.Game switch
        {
            "hashi" => entry with { Islands = ReadIslands(puzzle, width, height) },
            "masyu" when puzzle.Length == width * height => entry with
            {
                Clues = puzzle.Select(c => (int?)(c switch { '_' => 0, 'O' => 1, '@' => 2,
                    _ => throw new InvalidDataException("Invalid Masyu pearl.") })).ToArray(),
            },
            "akari" when puzzle.Length == width * height => ReadAkari(entry, puzzle, ReadString(data, "solved")),
            "galaxies" => Galaxies(entry, puzzle, ReadString(data, "solved")),
            "battleships" => Battleships(entry, puzzle, ReadString(data, "solved")),
            "slitherlink" when puzzle.Length == width * height => entry with
            {
                Clues = puzzle.Select(symbol => symbol switch
                {
                    '.' => (int?)null,
                    >= '0' and <= '3' => symbol - '0',
                    _ => throw new InvalidDataException("Invalid KrazyDad Slitherlink clue."),
                }).ToArray(),
            },
            _ => throw new InvalidDataException($"Unsupported KrazyDad board at {url}."),
        };
    }

    private static PersonalPuzzle ReadAkari(PersonalPuzzle entry, string puzzle, string answer)
    {
        if (answer.Length != puzzle.Length || answer.Any(c => c is not ('0' or '1')))
            throw new InvalidDataException("Invalid KrazyDad Akari answer.");
        var clues = puzzle.Select(c => c switch
        {
            '.' => Akari.Playable, '#' => Akari.Wall,
            >= '0' and <= '4' => c - '0', _ => throw new InvalidDataException("Invalid Akari clue."),
        }).ToArray();
        if (clues.Where((c, i) => c != Akari.Playable && answer[i] != '0').Any())
            throw new InvalidDataException("Akari answer puts a lamp on a wall.");
        return entry with { Clues = clues.Select(c => (int?)c).ToArray(),
            Solution = new string(clues.Select((c, i) => c != Akari.Playable ? '.' : answer[i] == '1' ? '#' : 'x').ToArray()) };
    }

    private static PersonalPuzzle Nonogram(PersonalPuzzle entry, JsonElement data)
    {
        if (Number(data, "ncolors") != 1)
            throw new InvalidDataException("Expected a black-and-white Konogram.");
        return entry with
        {
            Title = Field(data, "art_title") is { Length: > 0 } artTitle ? artTitle : entry.Title,
            Rows = ReadRuns(ReadString(data, "rows")),
            Columns = ReadRuns(ReadString(data, "cols")),
            Solution = new string(ReadString(data, "solved").Select(symbol => symbol switch
            {
                '.' => '.',
                '1' => '#',
                _ => throw new InvalidDataException("Invalid black-and-white Konogram answer."),
            }).ToArray()),
        };

        static int[][] ReadRuns(string lines) => lines.Split(';').Select(line => line.Length == 0 ? [] :
            line.Split(',').Select(run => ParseNumber(run.EndsWith(".1", StringComparison.Ordinal) ? run[..^2] : run)).ToArray()).ToArray();
    }

    private static HashiIsland[] ReadIslands(string puzzle, int width, int height)
    {
        var islands = new List<HashiIsland>();
        var cell = 0;
        foreach (var symbol in puzzle)
        {
            if (cell >= width * height)
                throw new InvalidDataException("KrazyDad Bridges clues exceed the board size.");
            switch (symbol)
            {
                case >= 'a' and <= 'z':
                    cell += symbol - 'a' + 1;
                    break;
                case >= '1' and <= '8':
                    islands.Add(new(cell % width, cell / width, symbol - '0'));
                    cell++;
                    break;
                default:
                    throw new InvalidDataException("Invalid KrazyDad Bridges clue.");
            }
        }
        if (cell != width * height)
            throw new InvalidDataException("KrazyDad Bridges clues do not fill the board.");
        return islands.ToArray();
    }

    private static PersonalPuzzle Galaxies(PersonalPuzzle entry, string puzzle, string answer)
    {
        var stride = 2 * entry.Width - 1;
        var area = stride * (2 * entry.Height - 1);
        var centers = new List<GalaxyCenter>();
        var offset = 0;
        // A letter skips that many half-cell positions from 'a'. 'z' skips 25 positions without a center.
        foreach (var symbol in puzzle)
        {
            if (symbol is < 'a' or > 'z')
                throw new InvalidDataException("Invalid KrazyDad Galaxies center.");
            offset += symbol - 'a';
            if (offset > area || offset == area && symbol != 'z')
                throw new InvalidDataException("KrazyDad Galaxies centers exceed the board size.");
            if (symbol != 'z')
            {
                centers.Add(new(offset % stride + 1, offset / stride + 1, false));
                offset++;
            }
        }
        var board = new GalaxiesBoard(entry.Width, entry.Height, centers);
        if (answer.Length != 2 * board.CellCount)
            throw new InvalidDataException("Invalid KrazyDad Galaxies answer size.");
        var owners = new int[board.CellCount];
        for (var i = 0; i < owners.Length; i++)
            if (!int.TryParse(answer.AsSpan(2 * i, 2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out owners[i]))
                throw new InvalidDataException("Invalid KrazyDad Galaxies region.");
        return entry with { Centers = board.Centers, Solution = board.ToEdges(owners) };
    }

    private static PersonalPuzzle Battleships(PersonalPuzzle entry, string puzzle, string answer)
    {
        var fields = puzzle.Split(';');
        if (fields.Length != 4 || fields[1].Length != entry.Width || fields[2].Length != entry.Height ||
            fields[3].Length != entry.Width * entry.Height || answer.Length != fields[3].Length)
            throw new InvalidDataException("Invalid KrazyDad Battleships board size.");
        return entry with
        {
            Fleet = fields[0].Split(',').Select(ParseNumber).ToArray(),
            ColumnTotals = fields[1].Select(Total).ToArray(),
            RowTotals = fields[2].Select(Total).ToArray(),
            Givens = new string(fields[3].Select(symbol => symbol switch
            {
                '.' or 'o' => symbol,
                '~' => 'x', 's' => '#', '+' => 'm',
                '^' => 'n', 'v' => 's', '<' => 'w', '>' => 'e',
                _ => throw new InvalidDataException("Invalid KrazyDad Battleships given."),
            }).ToArray()),
            Solution = new string(answer.Select(symbol => symbol switch
            {
                '#' => '#', '~' => 'x',
                _ => throw new InvalidDataException("Invalid KrazyDad Battleships answer."),
            }).ToArray()),
        };

        static int Total(char symbol) => symbol switch
        {
            '0' => 0,
            >= 'A' and <= 'Z' => symbol - 'A' + 1,
            _ => throw new InvalidDataException("Invalid KrazyDad Battleships total."),
        };
    }

    private static string? Field(JsonElement data, string name) =>
        data.ValueKind == JsonValueKind.Object && data.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String
            ? value.GetString() : null;

    private static string ReadString(JsonElement data, string name) =>
        Field(data, name) ?? throw new InvalidDataException($"Missing KrazyDad {name} field.");

    private static int Number(JsonElement data, string name) =>
        data.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.Number && value.TryGetInt32(out var number)
            ? number : throw new InvalidDataException($"Invalid KrazyDad {name} field.");

    private static int ParseNumber(string value) => int.Parse(value, NumberStyles.None, CultureInfo.InvariantCulture);

    [GeneratedRegex(@"\A[1-9][0-9]{0,2}x[1-9][0-9]{0,2}\z")]
    private static partial Regex GridKind();

    [GeneratedRegex(@"\A[1-9][0-9]{0,2}x[1-9][0-9]{0,2}_d[0-9]+\z")]
    private static partial Regex SlitherlinkKind();

    [GeneratedRegex(@"\A([1-9][0-9]{0,2})x([1-9][0-9]{0,2})")]
    private static partial Regex Dimensions();
}
