using System.Globalization;
using System.Net;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using AngleSharp.Dom;

namespace KoboLogicPuzzles.Server;

internal readonly record struct KrazyDadPosition(int Volume, int Book, int Puzzle)
{
    private const int Stride = 100000;
    internal static readonly KrazyDadPosition First = new(1, 1, 1);

    internal long Cursor => ((long)Volume * Stride + Book) * Stride + Puzzle;
    internal static KrazyDadPosition FromCursor(long cursor) =>
        new((int)(cursor / Stride / Stride), (int)(cursor / Stride % Stride), (int)(cursor % Stride));

    internal string Query(string kind) =>
        FormattableString.Invariant($"?kind={kind}&volumeNumber={Volume}&bookNumber={Book}&puzzleNumber={Puzzle}");

    internal string PuzzleId(string prefix, string kind) => FormattableString.Invariant($"KD_{prefix}_{kind}_V{Volume}-B{Book}-P{Puzzle}");
    public override string ToString() => FormattableString.Invariant($"{Volume}-{Book}-{Puzzle}");
}

internal static partial class KrazyDadPages
{
    internal static (string Kind, string Name)[] ReadKinds(IDocument document) =>
        document.QuerySelectorAll("select#kind option[value]")
            .Select(option => (Kind: option.GetAttribute("value")!, Name: option.TextContent.Trim()))
            .DistinctBy(option => option.Kind).ToArray();

    internal static KrazyDadPosition ReadPosition(string query, string kind)
    {
        var match = PuzzleQuery().Match(query);
        if (!match.Success || match.Groups[1].Value != kind)
            throw new InvalidDataException("Unexpected KrazyDad puzzle link.");
        return new(Number(match.Groups[2].Value), Number(match.Groups[3].Value), Number(match.Groups[4].Value));
    }

    internal static KrazyDadPosition ReadNavigation(IDocument document, string name, string kind)
    {
        var link = document.Scripts.SelectMany(script => Navigation().Matches(script.TextContent))
            .FirstOrDefault(match => match.Groups[1].Value == name);
        return ReadPosition(WebUtility.HtmlDecode(link?.Groups[2].Value ?? ""), kind);
    }

    internal static int ReadMaxVolume(IDocument document)
    {
        var match = document.Scripts.Select(script => MaxVolume().Match(script.TextContent)).FirstOrDefault(match => match.Success);
        return match is null ? throw new InvalidDataException("Missing KrazyDad volume count.") : Number(match.Groups[1].Value);
    }

    internal static JsonDocument ReadRecord(IDocument document, Uri url)
    {
        foreach (var script in document.Scripts)
        {
            var text = script.TextContent;
            var assignment = Record().Match(text);
            if (assignment.Success)
            {
                var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes(text[(assignment.Index + assignment.Length)..]));
                return JsonDocument.ParseValue(ref reader);
            }
        }
        throw new InvalidDataException($"Missing KrazyDad puzzle record at {url}.");
    }

    internal static JsonElement ReadPuzzleData(JsonElement record, string expectedId, Uri url)
    {
        if (record.ValueKind != JsonValueKind.Object || !record.TryGetProperty("puzzle_id", out var id) ||
            id.ValueKind != JsonValueKind.String || id.GetString() != expectedId ||
            !record.TryGetProperty("puzzle_data", out var data) || data.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException($"Unexpected KrazyDad puzzle record at {url}.");
        return data;
    }

    private static int Number(string value) => int.Parse(value, CultureInfo.InvariantCulture);

    [GeneratedRegex(@"\A\?kind=([a-z0-9_]+)&volumeNumber=([1-9][0-9]{0,4})&bookNumber=([1-9][0-9]{0,4})&puzzleNumber=([1-9][0-9]{0,4})\z")]
    private static partial Regex PuzzleQuery();

    [GeneratedRegex(@"\b(prevPuz|nextPuz)\s*=\s*['""]([^'""]+)['""]")]
    private static partial Regex Navigation();

    [GeneratedRegex(@"\bconst\s+maxVolume\s*=\s*([1-9][0-9]{0,4})\s*;")]
    private static partial Regex MaxVolume();

    [GeneratedRegex(@"\bconst\s+pRec\s*=\s*(?=\{)")]
    private static partial Regex Record();
}
