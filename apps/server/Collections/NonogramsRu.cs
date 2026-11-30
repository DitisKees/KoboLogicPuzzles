using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;
using AngleSharp.Html.Parser;

namespace KoboLogicPuzzles.Server;

internal static partial class NonogramsRu
{
    internal static (Uri[] Entries, bool More) ReadIndex(string html, Uri page)
    {
        var document = new HtmlParser().ParseDocument(html);
        var entries = document.QuerySelectorAll("a.nonogram_title[href]")
            .Select(anchor => Uri.TryCreate(page, anchor.GetAttribute("href"), out var url) ? url : null)
            .OfType<Uri>().Where(url => url.Authority == page.Authority && url.Scheme == page.Scheme &&
                url.UserInfo.Length == 0 && BoardPath().IsMatch(url.AbsolutePath) && url.Query.Length == 0)
            .Distinct().ToArray();
        if (entries.Length == 0)
            throw new InvalidDataException("No monochrome boards on the Nonograms.ru catalog page.");
        var more = document.QuerySelectorAll("a[href]").Any(anchor =>
            anchor.TextContent.Contains("Следующая", StringComparison.Ordinal) &&
            (anchor.GetAttribute("href") ?? "").Contains("/nonograms/p/", StringComparison.Ordinal));
        return (entries, more);
    }

    internal static PersonalPuzzle Decode(string html, Uri url)
    {
        var document = new HtmlParser().ParseDocument(html);
        var title = document.QuerySelector("#nonogram_title")?.TextContent.Trim();
        var author = document.QuerySelector("#nonogram_author_name")?.TextContent.Trim();
        var embedded = document.Scripts.Select(script => PlayerData().Match(script.TextContent))
            .FirstOrDefault(match => match.Success);
        if (embedded is null || string.IsNullOrWhiteSpace(title) || string.IsNullOrWhiteSpace(author))
            throw new InvalidDataException("The Nonograms.ru playable board or its attribution is missing.");

        var values = JsonSerializer.Deserialize<int[][]>(embedded.Groups[1].Value);
        if (values is null || values.Length < 8 || values.Any(value => value is not { Length: 4 } ||
            value.Any(number => number is < 0 or > 10_000_000)))
            throw new InvalidDataException("Invalid Nonograms.ru player data.");

        var width = Header(1);
        var height = Header(2);
        if (width is < 1 or > 100 || height is < 1 or > 100 || Header(3) != 1)
            throw new InvalidDataException("The board must be a monochrome Nonogram within 100×100.");

        // The browser payload represents horizontal runs relative to a reference record.
        // The row after the palette encodes the run count.
        var header = values[6];
        var modulus = header[3];
        if (modulus == 0)
            throw new InvalidDataException("Invalid Nonograms.ru run count.");
        var lead = header[0] % modulus;
        var count = (long)lead * lead + 2L * (header[1] % modulus) + header[2] % modulus;
        if (count is < 1 || count > width * height || count > values.Length - 8)
            throw new InvalidDataException("Invalid Nonograms.ru run count.");

        var solution = new string('.', width * height).ToCharArray();
        var reference = values[7];
        for (var i = 0; i < count; i++)
        {
            var run = values[8 + i];
            var x = run[0] - reference[0] - 1;
            var length = run[1] - reference[1];
            var y = run[3] - reference[3] - 1;
            if (x < 0 || y < 0 || y >= height || length < 1 || x + length > width || run[2] - reference[2] != 1 ||
                solution.AsSpan(y * width + x, length).Contains('#'))
                throw new InvalidDataException("Invalid Nonograms.ru image run.");
            solution.AsSpan(y * width + x, length).Fill('#');
        }
        var id = BoardPath().Match(url.AbsolutePath).Groups[1].Value;
        return new("nonogram", id, url.AbsoluteUri, title, author, width, height, Solution: new string(solution));

        int Header(int index)
        {
            var row = values[index];
            var divisor = row[3];
            return divisor == 0 ? 0 : row[0] % divisor + row[1] % divisor - row[2] % divisor;
        }
    }

    [GeneratedRegex(@"^/nonograms/i/([1-9][0-9]{0,9})$")]
    private static partial Regex BoardPath();

    [GeneratedRegex(@"\bvar\s+d\s*=\s*(\[\s*\[[^;]+\])\s*;")]
    private static partial Regex PlayerData();
}
