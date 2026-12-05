using System.Globalization;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static partial class PzlArchive
{
    private const int MaxDataBytes = 2 * 1024 * 1024;
    internal const string Source = "pzl";
    internal const string Downloads = "https://pzl.org.uk/Downloads.html";

    internal static IEnumerable<PersonalPuzzle> Read(ZipArchive archive, PuzzleGame? game, string archiveId)
    {
        foreach (var kind in ImportedGrid.ArchiveGames.Where(kind => game is null || kind == game))
        {
            var name = kind == PuzzleGame.Shikaku ? "shikaku.pyw" : "shakashaka_data.py";
            var file = archive.GetEntry($"pzl3_download/{name}");
            if (file is null || file.Length > MaxDataBytes)
                throw new InvalidDataException($"Missing or oversized PZL archive file {name}.");
            using var stream = file.Open();
            var contents = ReadText(stream);
            var data = EncodedBoards().Match(contents);
            if (!data.Success)
                throw new InvalidDataException($"PZL archive file {name} has no stored puzzle table.");
            var encoded = data.Groups[1].Value.Replace("\\\r\n", "").Replace("\\\n", "");
            using var source = new MemoryStream(Convert.FromBase64String(encoded));
            using var decoder = new ZLibStream(source, CompressionMode.Decompress);
            var values = ReadText(decoder).Split(',');
            var offset = 0;
            var ordinal = 0;
            while (offset < values.Length)
            {
                if (values.Length - offset < 3)
                    throw new InvalidDataException("Incomplete PZL puzzle header.");
                var width = Number(values[offset + 1]);
                var height = Number(values[offset + 2]);
                offset += 3;
                if (width is < 1 or > ImportedGrid.MaxDimension || height is < 1 or > ImportedGrid.MaxDimension ||
                    width * height > values.Length - offset)
                    throw new InvalidDataException("Invalid PZL puzzle dimensions.");
                var clues = new int?[width * height];
                var marks = kind == PuzzleGame.Shakashaka ? new char[clues.Length] : null;
                for (var cell = 0; cell < clues.Length; cell++)
                {
                    var value = Number(values[offset++]);
                    if (marks is null)
                    {
                        clues[cell] = value;
                        continue;
                    }
                    if (value is < -5 or > 5)
                        throw new InvalidDataException("Invalid PZL Shakashaka cell.");
                    clues[cell] = value < 0 ? -value - 1 : value == 5 ? -1 : null;
                    marks[cell] = value < 0 ? '.' : "x2143."[value];
                }
                var slug = ImportedGrid.Slug(kind);
                yield return new(slug, $"{slug}-{archiveId}-{++ordinal}", Downloads,
                    $"{ImportedGrid.Title(kind)} · PZL {ordinal}", "Rod Engerstad", width, height,
                    Solution: marks is null ? null : new string(marks), Clues: clues);
            }
        }
    }

    private static string ReadText(Stream stream)
    {
        var buffer = new byte[MaxDataBytes + 1];
        var size = stream.ReadAtLeast(buffer, buffer.Length, throwOnEndOfStream: false);
        if (size > MaxDataBytes)
            throw new InvalidDataException("The PZL puzzle table exceeds the supported size.");
        return Encoding.UTF8.GetString(buffer, 0, size);
    }

    private static int Number(string text) => int.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var value)
        ? value : throw new InvalidDataException("Invalid number in the PZL puzzle table.");

    [GeneratedRegex(@"\bself\.puzzles\s*=\s*'([A-Za-z0-9+/=\\\r\n]+)'", RegexOptions.CultureInvariant)]
    private static partial Regex EncodedBoards();
}
