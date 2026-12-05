using System.Globalization;
using System.IO.Compression;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static class MindgamesFillomino
{
    internal const string Source = "mindgames";
    internal const string Url = "https://ulhaque.co.uk/math.html";

    internal static IEnumerable<PersonalPuzzle> Read(ZipArchive archive)
    {
        // Use distinct small square editions, not the duplicate consolidated file.
        foreach (int size in new[] { 5, 6, 7 })
        {
            var name = $"puz{size:D2}x{size:D2}-1k.txt";
            var file = archive.GetEntry(name);
            if (file is null) continue;
            if (file.Length > 1024 * 1024) throw new InvalidDataException("Oversized Mindgames puzzle file.");
            using var reader = new StreamReader(file.Open());
            int lineNumber = 0;
            while (reader.ReadLine() is { } line)
            {
                lineNumber++;
                if (TryRead(line, size, out var clues, out var solution))
                    yield return new("fillomino", $"{size}x{size}-{lineNumber}", Url,
                        $"Mindgames Fillomino {size}×{size} #{lineNumber}", "Mindgames", size, size,
                        Solution: solution, Clues: clues);
            }
        }
    }

    internal static bool TryRead(string line, int size, out int?[] clues, out string solution)
    {
        clues = []; solution = "";
        if (size is < 5 or > 7 || line.Length != 7 + size * size ||
            !int.TryParse(line.AsSpan(0, 2), NumberStyles.None, CultureInfo.InvariantCulture, out int width) || width != size ||
            !int.TryParse(line.AsSpan(2, 2), NumberStyles.None, CultureInfo.InvariantCulture, out int height) || height != size ||
            !int.TryParse(line.AsSpan(4, 3), NumberStyles.None, CultureInfo.InvariantCulture, out int givenCount))
            return false;
        var cells = line[7..];
        if (cells.Any(c => c is not (>= '1' and <= '9' or >= 'A' and <= 'I')) ||
            cells.Count(c => c is >= 'A' and <= 'I') != givenCount) return false;
        clues = cells.Select(c => (int?)(c is >= 'A' and <= 'I' ? c - 'A' + 1 : 0)).ToArray();
        solution = new string(cells.Select(c => c is >= 'A' and <= 'I' ? (char)('1' + c - 'A') : c).ToArray());
        return true;
    }
}
