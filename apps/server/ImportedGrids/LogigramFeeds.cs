using AngleSharp.Dom;
using AngleSharp.Html.Parser;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace KoboLogicPuzzles.Server.ImportedGrids;

internal sealed partial class LogigramCollections
{

    private static IEnumerable<Feed> AdditionalFeeds()
    {
        foreach (var type in new[] { "logic-grid-puzzles", "zebra-puzzles" })
        {
            var path = $"https://logicpuzzle.io/{type}/print/";
            yield return new("logicpuzzle-io", type + " daily", "logicpuzzle.io",
                _ => path + DateTime.UtcNow.ToString("yyyy-MM-dd") + "/",
                (html, _) => ParseLogicPuzzle(html, path + DateTime.UtcNow.ToString("yyyy-MM-dd") + "/"));
            yield return new("logicpuzzle-io", type + " archive", "logicpuzzle.io",
                i => path + DateOnly.FromDayNumber(i).ToString("yyyy-MM-dd") + "/",
                (html, i) => ParseLogicPuzzle(html, path + DateOnly.FromDayNumber(i).ToString("yyyy-MM-dd") + "/"), true, -1);
        }
        const string dogs = "https://logicdogs.com/puzzles/";
        yield return new("logicdogs", "Daily", "logicdogs.com",
            _ => dogs + DateTime.UtcNow.ToString("yyyy-MM-dd") + "/",
            (html, _) => ParseDogs(html, dogs + DateTime.UtcNow.ToString("yyyy-MM-dd") + "/"));
        yield return new("logicdogs", "Archive", "logicdogs.com",
            i => dogs + DateOnly.FromDayNumber(i).ToString("yyyy-MM-dd") + "/",
            (html, i) => ParseDogs(html, dogs + DateOnly.FromDayNumber(i).ToString("yyyy-MM-dd") + "/"), true, -1);
        yield return new("mysteryzebra", "Train", "datasets-server.huggingface.co",
            offset => $"https://datasets-server.huggingface.co/rows?dataset=arg-tech%2FMysteryZebra&config=default&split=train&offset={offset}&length=50",
            (json, _) => ParseMysteryZebra(json), true, 50);
        foreach (var (language, theme) in new[] { ("en", "houses"), ("nl", "huizen") })
            foreach (var size in new[] { "4x5", "2x3" })
                foreach (var split in new[] { "train", "val", "test" })
                {
                    var configuration = $"dataset_{language}_{theme}_{size}_5rh";
                    var edition = configuration + "/" + split;
                    yield return new("multi-zebra-logic", edition, "datasets-server.huggingface.co",
                        offset => $"https://datasets-server.huggingface.co/rows?dataset=alexandrainst%2Fmulti-zebra-logic&config={configuration}&split={split}&offset={offset}&length=50",
                        (json, _) => ParseMultiZebra(json, language, edition), true, 50);
                }
    }

    private static string Text(IElement? element) => element?.TextContent.Trim() ?? "";
    private static string[] Cells(IElement row, string tag) => row.QuerySelectorAll(tag).Select(Text).ToArray();
    private static string[] Sorted(string[] values) => values.Order(StringComparer.Ordinal).ToArray();

    internal static IReadOnlyList<LogigramDefinition> ParseLogicPuzzle(string html, string url)
    {
        var doc = new HtmlParser().ParseDocument(html);
        var table = doc.QuerySelector("table.p-answer") ?? throw new InvalidDataException("Missing publisher solution table.");
        var labels = table.QuerySelectorAll("thead th").Select(Text).ToArray();
        var rows = table.QuerySelectorAll("tbody tr").Select(r => Cells(r, "td")).ToArray();
        if (rows.Length == 0 || rows.Any(r => r.Length != labels.Length)) throw new InvalidDataException("Incomplete answer.");
        var answer = Enumerable.Range(0, labels.Length).Select(i => rows.Select(r => r[i]).ToArray()).ToArray();
        var categories = labels.Select((l, i) => new LogigramCategory(l, Sorted(answer[i]))).ToArray();
        var meta = Text(doc.QuerySelector(".print-meta"));
        var difficulty = new[] { "easy", "medium", "hard", "expert" }.FirstOrDefault(d => meta.Contains(d, StringComparison.OrdinalIgnoreCase)) ?? "unknown";
        return [LogigramDefinition.Create(Text(doc.QuerySelector("h1")), Text(doc.QuerySelector(".print-story")),
            doc.QuerySelectorAll("ol li").Select(Text).ToArray(), categories, answer, "en", difficulty,
            new("logicpuzzle-io", "LogicPuzzle.io", url, url, "LogicPuzzle.io", "collection"))];
    }

    internal static IReadOnlyList<LogigramDefinition> ParseDogs(string html, string url)
    {
        var doc = new HtmlParser().ParseDocument(html);
        var result = new List<LogigramDefinition>();
        foreach (var section in doc.QuerySelectorAll("section.puzzle"))
        {
            var tables = section.QuerySelectorAll("table.grid").ToArray();
            if (tables.Length != 2 || !section.QuerySelectorAll("details summary").Any(x => Text(x) == "Show the final answer"))
                throw new InvalidDataException("Missing setup or final answer.");
            var rows = tables[1].QuerySelectorAll("tr").ToArray();
            var locations = rows[0].QuerySelectorAll("th").Skip(1).Select(c =>
                string.Concat(c.ChildNodes.Where(n => n.NodeType == NodeType.Text).Select(n => n.TextContent)).Trim()).ToArray();
            var labels = new[] { "Location" }.Concat(rows.Skip(1).Select(r => Text(r.QuerySelector("th")))).ToArray();
            var answer = new[] { locations }.Concat(rows.Skip(1).Select(r => Cells(r, "td"))).ToArray();
            var categories = labels.Select((l, i) => new LogigramCategory(l, i == 0 ? locations : Sorted(answer[i]))).ToArray();
            var hints = section.QuerySelectorAll("ol.clues li").Select(Text).ToList();
            var setup = tables[0].QuerySelectorAll("tr").Skip(1).ToArray();
            for (var c = 0; c < setup.Length; c++)
            {
                var givens = Cells(setup[c], "td");
                if (givens.Length != locations.Length || c + 1 >= answer.Length) throw new InvalidDataException("Invalid given cells.");
                for (var r = 0; r < givens.Length; r++)
                    if (givens[r].Length > 0)
                    {
                        if (givens[r] != answer[c + 1][r]) throw new InvalidDataException("Given contradicts publisher answer.");
                        hints.Insert(0, $"{labels[c + 1]}: {givens[r]} is at {locations[r]}.");
                    }
            }
            var title = Text(section.QuerySelector("h2"));
            var story = "Each location has one value from every category. Locations in order: " +
                string.Join(", ", locations) + ".";
            // Publisher's directional/grid-shape clues use locations left to right
            // and categories as the rows of the source setup grid.
            story += " Locations run left to right. Category rows from top to bottom: " + string.Join(", ", labels.Skip(1)) + ".";
            result.Add(LogigramDefinition.Create(title, story, hints.ToArray(), categories, answer, "en",
                title.Contains("Hard", StringComparison.Ordinal) ? "hard" : "easy",
                new("logicdogs", "Logic Dogs", url + "#" + section.Id, url + "#" + section.Id, "Logic Dogs", "collection")));
        }
        return result;
    }

    internal static IReadOnlyList<LogigramDefinition> ParseMultiZebra(string json, string language, string edition)
    {
        using var doc = JsonDocument.Parse(json);
        var result = new List<LogigramDefinition>();
        foreach (var row in doc.RootElement.GetProperty("rows").EnumerateArray())
        {
            try
            {
            var puzzle = row.GetProperty("row");
            var solution = puzzle.GetProperty("solution");
            var n = solution.EnumerateObject().Count();
            var rows = Enumerable.Range(1, n).Select(i => Strings(solution.GetProperty($"object_{i}"))).ToArray();
            if (n == 0 || rows.Any(r => r.Length != rows[0].Length)) throw new InvalidDataException("Incomplete dataset solution.");
            var story = Str(puzzle, "introduction").Trim();
            var format = Str(puzzle, "format_example");
            using var example = JsonDocument.Parse(format[format.IndexOf('{')..]);
            var labels = Strings(example.RootElement.GetProperty("object_1"))
                .Select(s => Regex.Replace(s, @"_\d+$", "").Replace('_', ' ')).ToArray();
            if (labels.Length != rows[0].Length) throw new InvalidDataException("Category labels do not match answer.");
            var positions = Enumerable.Range(1, n).Select(i => i.ToString()).ToArray();
            var answer = new[] { positions }.Concat(Enumerable.Range(0, labels.Length).Select(c => rows.Select(r => r[c]).ToArray())).ToArray();
            var categories = new[] { new LogigramCategory(language == "nl" ? "Huis" : "House", positions) }
                .Concat(labels.Select((label, c) => new LogigramCategory(label, Sorted(answer[c + 1])))).ToArray();
            var number = row.GetProperty("row_idx").GetInt32();
            var hints = Strings(puzzle.GetProperty("clues")).Select(h => Regex.Replace(h, @"^\d+\.\s*", "")).ToArray();
            result.Add(LogigramDefinition.Create($"Multi-Zebra {edition} #{number + 1}", story, hints, categories, answer,
                language, "unknown", new("multi-zebra-logic", "Multi-ZebraLogic", $"{edition}/{number}",
                    "https://huggingface.co/datasets/alexandrainst/multi-zebra-logic", "Alexandra Institute", "collection")));
            }
            catch (Exception ex) when (ex is InvalidDataException or JsonException or KeyNotFoundException or ArgumentException or InvalidOperationException)
            {
                // Reject incomplete/unsupported source rows; report the count in feed telemetry.
            }
        }
        return result;
    }
    internal static IReadOnlyList<LogigramDefinition> ParseMysteryZebra(string json)
    {
        using var doc = JsonDocument.Parse(json);
        var result = new List<LogigramDefinition>();
        foreach (var row in doc.RootElement.GetProperty("rows").EnumerateArray())
        {
            try
            {
            var puzzle = row.GetProperty("row");
            var literal = Str(puzzle, "SolutionGrid");
            // Publisher exports Python dictionaries of strings/lists. Decode only
            // quoted strings, never evaluate code.
            var converted = Regex.Replace(literal, """'(?:\\.|[^'\\])*'|"(?:\\.|[^"\\])*" """.Trim(), m =>
                JsonSerializer.Serialize(Regex.Unescape(m.Value[1..^1])));
            using var solution = JsonDocument.Parse(converted);
            var fields = solution.RootElement.EnumerateObject().ToArray();
            if (fields.Length == 0) throw new InvalidDataException("Missing dataset answer.");
            var n = fields[0].Value.GetArrayLength();
            var positions = Enumerable.Range(1, n).Select(i => i.ToString()).ToArray();
            var answer = new[] { positions }.Concat(fields.Select(f => Strings(f.Value))).ToArray();
            var categories = new[] { new LogigramCategory("Position", positions) }.Concat(fields.Select((f, c) =>
                new LogigramCategory(f.Name, Sorted(answer[c + 1])))).ToArray();
            var lines = Str(puzzle, "Clues").Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
            var hints = lines.Where(l => Regex.IsMatch(l, @"^\d+\.")).Select(l => Regex.Replace(l, @"^\d+\.\s*", "")).ToArray();
            var story = "Positions run from left to right. " + string.Join("\n", lines.Where(l => !Regex.IsMatch(l, @"^\d+\.")));
            var id = Str(puzzle, "ID");
            result.Add(LogigramDefinition.Create("MysteryZebra " + id, story, hints, categories, answer,
                "en", "unknown", new("mysteryzebra", "MysteryZebra", id, "https://huggingface.co/datasets/arg-tech/MysteryZebra", "MysteryZebra", "collection")));
            }
            catch (Exception ex) when (ex is InvalidDataException or JsonException or KeyNotFoundException or ArgumentException or InvalidOperationException)
            {
                // Reject incomplete/unsupported source rows; report the count in feed telemetry.
            }
        }
        return result;
    }
}
