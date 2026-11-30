using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;
using AngleSharp.Html.Parser;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.Placement;
using static KoboLogicPuzzles.Server.LinkAPix.LinkAPixGrayCell;

namespace KoboLogicPuzzles.Server;

internal sealed record GrayCellFeed(string Game, string Catalog, string FilePrefix);
internal sealed record GrayCellItem(Uri Page, Uri File, string Id, string Title, int Width, int Height);

internal static partial class GrayCellCollections
{
    internal const string Author = "Алексей Пискунов";
    internal static readonly Uri Site = new("https://www.graycell.ru/");
    internal static readonly GrayCellFeed[] Feeds =
    [
        new("nonogram", "japan", "japan"), new("hashi", "bridges", "Bridges"),
        new("slitherlink", "loopy", "Loopy"), new("galaxies", "galaxy", "Galaxy"),
        new("tents", "tents", "Tents"), new("battleships", "battle", "Battle"),
        new("fill-a-pix", "mosaic", "Mosaic"), new("link-a-pix", "filip", "Filip"),
    ];

    internal static (GrayCellItem[] Entries, bool More) ReadIndex(GrayCellFeed feed, string html, Uri page, int pageNumber)
    {
        var document = new HtmlParser().ParseDocument(html);
        var entries = new List<GrayCellItem>();
        foreach (var link in document.QuerySelectorAll("a.greenbutton[href]"))
        {
            var href = link.GetAttribute("href") ?? "";
            if (!Uri.TryCreate(Site, href, out var uri) || uri.Authority != Site.Authority || uri.Scheme != Site.Scheme ||
                uri.UserInfo.Length != 0 || uri.Query.Length != 0 || uri.Fragment.Length != 0 ||
                !uri.AbsolutePath.StartsWith("/download/zip/" + feed.FilePrefix, StringComparison.OrdinalIgnoreCase) ||
                !uri.AbsolutePath.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                continue;
            var id = uri.AbsolutePath[("/download/zip/" + feed.FilePrefix).Length..^4];
            if (!int.TryParse(id, NumberStyles.None, CultureInfo.InvariantCulture, out var number) || number <= 0)
                continue;
            var container = link.Closest(".workfield");
            var title = container?.QuerySelector(".workpic img[alt]")?.GetAttribute("alt")?.Trim();
            var size = Size().Match(container?.QuerySelector(".workdescbar")?.TextContent ?? "");
            entries.Add(new(page, uri, number.ToString(CultureInfo.InvariantCulture),
                string.IsNullOrWhiteSpace(title) ? $"GrayCell {feed.Game} #{id}" : title,
                size.Success ? int.Parse(size.Groups[1].Value, CultureInfo.InvariantCulture) : 0,
                size.Success ? int.Parse(size.Groups[2].Value, CultureInfo.InvariantCulture) : 0));
        }
        if (entries.Count == 0)
            throw new InvalidDataException("No printable GrayCell boards on the catalog page.");
        var more = document.QuerySelectorAll("a[href]").Any(link => link.GetAttribute("href") ==
            FormattableString.Invariant($"works/{feed.Catalog}/{pageNumber + 1}.html"));
        return (entries.DistinctBy(entry => entry.Id).ToArray(), more);
    }

    internal static PersonalPuzzle Decode(GrayCellFeed feed, GrayCellItem item, byte[] archive)
    {
        var entry = new PersonalPuzzle(feed.Game, item.Id, item.Page.AbsoluteUri, item.Title, Author, item.Width, item.Height);
        if (feed.Game == "link-a-pix")
        {
            var link = LinkAPixGrayCell.Decode(archive, item.Width, item.Height,
                new("graycell", item.Id, item.Page.AbsoluteUri, Author, item.Title, PersonalSource.PersonalUse));
            return entry with { LinkClues = link.Clues, Paths = link.Paths };
        }

        var drawings = ReadPair(archive).Select(ReadDrawing).ToArray();
        var puzzle = drawings.MinBy(drawing => drawing.Shapes.Count + drawing.Lines)!;
        var answer = drawings.First(drawing => drawing != puzzle);
        if (feed.Game == "hashi")
        {
            var islands = puzzle.Shapes.Where(shape => shape.Kind == 42).Select(shape => shape.Box).ToArray();
            var sample = islands.FirstOrDefault();
            if (sample.Width <= 0 || sample.Height <= 0 || islands.Length != puzzle.Labels.Count)
                throw new InvalidDataException("Missing GrayCell island symbols.");
            var islandGrid = new Grid(islands.Min(box => box.Left), islands.Min(box => box.Top), sample.Width, sample.Height,
                (islands.Max(box => box.Right) - islands.Min(box => box.Left)) / sample.Width,
                (islands.Max(box => box.Bottom) - islands.Min(box => box.Top)) / sample.Height);
            var positions = islands.Select(box => islandGrid.Cell(box.Center)).ToHashSet();
            var clues = puzzle.Labels.Select(label => (Cell: islandGrid.Cell(label.Point), label.Value)).ToArray();
            if (positions.Count != islands.Length || !positions.SetEquals(clues.Select(clue => clue.Cell)) || positions.Contains(-1))
                throw new InvalidDataException("GrayCell island numbers do not match the grid.");
            return Sized(entry, islandGrid) with { Islands = clues.Select(clue =>
                new HashiIsland(clue.Cell % islandGrid.Width, clue.Cell / islandGrid.Width, clue.Value)).ToArray() };
        }

        if (feed.Game == "slitherlink")
        {
            var dots = puzzle.Shapes.Where(shape => shape.Kind == 42).Select(shape => shape.Box.Center).ToHashSet();
            var xs = dots.Select(point => point.X).Distinct().Order().ToArray();
            var ys = dots.Select(point => point.Y).Distinct().Order().ToArray();
            if (xs.Length < 2 || ys.Length < 2 || (long)xs.Length * ys.Length != dots.Count ||
                !Regular(xs) || !Regular(ys))
                throw new InvalidDataException("The GrayCell loop is not on a regular square grid.");
            var loopGrid = new Grid(xs[0], ys[0], xs[1] - xs[0], ys[1] - ys[0], xs.Length - 1, ys.Length - 1);
            return Sized(entry, loopGrid) with { Clues = Clues(puzzle, loopGrid) };
        }

        var grid = FindGrid(puzzle, item.Width, item.Height, feed.Game == "nonogram");
        entry = Sized(entry, grid);
        return feed.Game switch
        {
            "nonogram" => entry with { Solution = Picture(drawings, grid) },
            "fill-a-pix" => entry with { Clues = Clues(puzzle, grid), Solution = Picture(drawings, grid) },
            "galaxies" => entry with { Centers = puzzle.Shapes.Where(shape => shape.Kind == 42).Select(shape =>
                new GalaxyCenter(HalfCell(shape.Box.Center.X - grid.X, grid.Dx),
                    HalfCell(shape.Box.Center.Y - grid.Y, grid.Dy), false)).ToArray() },
            "tents" => Placement(entry, puzzle, answer, grid, tents: true),
            "battleships" => Placement(entry, puzzle, answer, grid, tents: false),
            _ => throw new InvalidDataException("Unsupported GrayCell format."),
        };
    }

    private static PersonalPuzzle Placement(PersonalPuzzle entry, Drawing puzzle, Drawing answer, Grid grid, bool tents)
    {
        var columns = new int?[grid.Width];
        var rows = new int?[grid.Height];
        foreach (var (point, value) in puzzle.Labels)
        {
            if (point.X >= grid.X + grid.Width * grid.Dx && point.Y >= grid.Y && point.Y < grid.Y + grid.Height * grid.Dy)
                rows[(point.Y - grid.Y) / grid.Dy] = value;
            if (point.Y >= grid.Y + grid.Height * grid.Dy && point.X >= grid.X && point.X < grid.X + grid.Width * grid.Dx)
                columns[(point.X - grid.X) / grid.Dx] = value;
        }
        if (rows.Any(value => value is null) || columns.Any(value => value is null))
            throw new InvalidDataException("GrayCell placement totals are incomplete.");
        var givens = new string('.', grid.Area).ToCharArray();
        var fleet = Array.Empty<int>();
        string? solution = null;
        if (tents)
        {
            foreach (var shape in puzzle.Shapes.Where(shape => shape.Kind is 86 or 3 &&
                shape.Box.Height * 2 == grid.Dy && shape.Box.Width * 5 <= grid.Dx))
                if (grid.Cell(shape.Box.Center) is var cell && cell >= 0)
                    givens[cell] = 't';
        }
        else
        {
            var occupied = ShipMarks(answer, grid);
            var supplied = ShipMarks(puzzle, grid);
            var segments = new char[grid.Area];
            fleet = new int[PlacementBoard.MaxDimension];
            foreach (var cell in occupied.Order())
            {
                var (row, col) = Math.DivRem(cell, grid.Width);
                if (col > 0 && occupied.Contains(cell - 1) || row > 0 && occupied.Contains(cell - grid.Width))
                    continue;
                var horizontal = col + 1 < grid.Width && occupied.Contains(cell + 1);
                var stride = horizontal ? 1 : grid.Width;
                var length = 1;
                var limit = horizontal ? grid.Width - col : grid.Height - row;
                while (length < limit && occupied.Contains(cell + length * stride))
                    length++;
                fleet[length - 1]++;
                for (var offset = 0; offset < length; offset++)
                    segments[cell + offset * stride] = PlacementBoard.Segment(offset, length, horizontal);
            }
            if (occupied.Count == 0 || occupied.Any(cell => segments[cell] == 0) || !supplied.IsSubsetOf(occupied))
                throw new InvalidDataException("The GrayCell fleet cannot be read from its answer.");
            foreach (var cell in supplied)
                givens[cell] = segments[cell];
            fleet = fleet[..(Array.FindLastIndex(fleet, count => count > 0) + 1)];
            solution = new string(Enumerable.Range(0, grid.Area).Select(cell => occupied.Contains(cell) ? '#' : 'x').ToArray());
        }
        return entry with { Givens = new string(givens), Fleet = fleet, Solution = solution,
            RowTotals = rows.Select(value => value!.Value).ToArray(), ColumnTotals = columns.Select(value => value!.Value).ToArray() };
    }

    private static HashSet<int> ShipMarks(Drawing drawing, Grid grid) =>
        drawing.Shapes.Where(shape => shape.Kind is 42 or 43 && shape.Box.Width < grid.Dx &&
            shape.Box.Height < grid.Dy && shape.Box.Width >= grid.Dx / 3 && shape.Box.Height >= grid.Dy / 3)
            .Select(shape => grid.Cell(shape.Box.Center)).Where(cell => cell >= 0).ToHashSet();

    private static string Picture(Drawing[] drawings, Grid grid)
    {
        var pixels = drawings.Select(drawing => drawing.Shapes.Where(shape => shape.Kind == 43 && shape.Color == 0 &&
            shape.Box.Width == grid.Dx && shape.Box.Height == grid.Dy).Select(shape => grid.Cell(shape.Box.Center))
            .Where(cell => cell >= 0).ToHashSet()).MaxBy(cells => cells.Count)!;
        if (pixels.Count == 0)
            throw new InvalidDataException("The GrayCell answer has no monochrome pixels.");
        return new string(Enumerable.Range(0, grid.Area).Select(cell => pixels.Contains(cell) ? '#' : '.').ToArray());
    }

    private static int?[] Clues(Drawing drawing, Grid grid)
    {
        var clues = new int?[grid.Area];
        foreach (var (point, value) in drawing.Labels)
        {
            var cell = grid.Cell(point);
            if (cell < 0 || clues[cell] is not null)
                throw new InvalidDataException("Invalid GrayCell cell clue position.");
            clues[cell] = value;
        }
        return clues;
    }

    private static Grid FindGrid(Drawing drawing, int width, int height, bool hasMargins)
    {
        var rectangles = drawing.Shapes.Where(shape => shape.Kind == 43).Select(shape => shape.Box).ToArray();
        var tiles = rectangles.GroupBy(box => (box.Width, box.Height)).MaxBy(group => group.Count());
        if (tiles is null || tiles.Key.Width <= 0 || tiles.Key.Height <= 0)
            throw new InvalidDataException("The GrayCell grid has no tiles.");
        var (dx, dy) = tiles.Key;
        var x = tiles.Min(box => box.Left);
        var y = tiles.Min(box => box.Top);
        if (hasMargins)
        {
            var right = tiles.Max(box => box.Right);
            var bottom = tiles.Max(box => box.Bottom);
            x = right - width * dx;
            y = bottom - height * dy;
        }
        width = width > 0 ? width : (tiles.Max(box => box.Right) - x) / dx;
        height = height > 0 ? height : (tiles.Max(box => box.Bottom) - y) / dy;
        var grid = new Grid(x, y, dx, dy, width, height);
        if (width is < 1 or > 200 || height is < 1 or > 200 ||
            tiles.Select(box => grid.Cell(box.Center)).Where(cell => cell >= 0).Distinct().Count() != grid.Area)
            throw new InvalidDataException("The GrayCell tile grid does not match its dimensions.");
        return grid;
    }

    private static PersonalPuzzle Sized(PersonalPuzzle entry, Grid grid) => entry with { Width = grid.Width, Height = grid.Height };
    private static bool Regular(int[] positions) => positions.Zip(positions.Skip(1)).All(pair => pair.Second - pair.First == positions[1] - positions[0]);
    private static int HalfCell(int position, int step) => (2 * position + step / 2) / step;

    private static Drawing ReadDrawing(byte[] bytes)
    {
        var drawing = new Drawing();
        var brushes = new Dictionary<int, int>();
        var color = 0xffffff;
        foreach (var (kind, offset, end) in Records(bytes))
        {
            if (kind == 39)
                brushes[Word(bytes, offset + 8, end)] = Word(bytes, offset + 16, end);
            else if (kind == 40)
                brushes.Remove(Word(bytes, offset + 8, end));
            else if (kind == 37)
            {
                var handle = Word(bytes, offset + 8, end);
                if (brushes.TryGetValue(handle, out var shade))
                    color = shade;
                else if (handle is unchecked((int)0x80000000) or unchecked((int)0x80000004))
                    color = handle == unchecked((int)0x80000004) ? 0 : 0xffffff;
            }
            else if (kind is 42 or 43 or 86 or 3)
            {
                var first = At(bytes, offset + 8, end);
                var last = At(bytes, offset + 16, end);
                if (Math.Abs((long)first.X) > 1_000_000 || Math.Abs((long)first.Y) > 1_000_000 ||
                    Math.Abs((long)last.X) > 1_000_000 || Math.Abs((long)last.Y) > 1_000_000)
                    throw new InvalidDataException("GrayCell coordinates are outside the supported range.");
                drawing.Shapes.Add((kind, new(first.X, first.Y, last.X, last.Y), color));
            }
            else if (kind == 54)
                drawing.Lines++;
            else if (kind == 84)
            {
                var point = At(bytes, offset + 36, end);
                var count = Word(bytes, offset + 44, end);
                var text = Word(bytes, offset + 48, end);
                if (count is >= 1 and <= 5 && text >= 76 && text <= end - offset - count * 2 &&
                    int.TryParse(Encoding.Unicode.GetString(bytes, offset + text, count * 2), NumberStyles.None,
                        CultureInfo.InvariantCulture, out var value))
                    drawing.Labels.Add((point, value));
            }
        }
        return drawing;
    }

    private sealed class Drawing
    {
        internal List<(int Kind, Box Box, int Color)> Shapes { get; } = [];
        internal List<(Point Point, int Value)> Labels { get; } = [];
        internal int Lines { get; set; }
    }

    private readonly record struct Box(int Left, int Top, int Right, int Bottom)
    {
        internal int Width => Right - Left;
        internal int Height => Bottom - Top;
        internal Point Center => new((Left + Right) / 2, (Top + Bottom) / 2);
    }

    private readonly record struct Grid(int X, int Y, int Dx, int Dy, int Width, int Height)
    {
        internal int Area => Width * Height;
        internal int Cell(Point point) => point.X < X || point.X >= X + Width * Dx || point.Y < Y || point.Y >= Y + Height * Dy
            ? -1 : (point.Y - Y) / Dy * Width + (point.X - X) / Dx;
    }

    [GeneratedRegex(@"(\d{1,3})\s*[xх×]\s*(\d{1,3})", RegexOptions.IgnoreCase)]
    private static partial Regex Size();
}
