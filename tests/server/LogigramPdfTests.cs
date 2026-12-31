using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.Extensions.Time.Testing;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Logging.Abstractions;
using System.Net;
using System.Net.Http.Headers;
using System.Text.Json;
using Run = KoboLogicPuzzles.Server.ImportedGrids.LogigramPdfParser.Run;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class LogigramPdfTests
{
    [Fact]
    public void ManagedPdfReaderPreservesTextRunsAndRotation()
    {
        // Minimal original PDF fixture: separate text operations, including a rotated value.
        const string content = "BT /F1 10 Tf 1 0 0 1 30 180 Tm (Clue) Tj 0 1 -1 0 90 60 Tm (Value) Tj ET";
        string[] objects = ["<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>",
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>", $"<< /Length {content.Length} >>\nstream\n{content}\nendstream"];
        var pdf = new System.Text.StringBuilder("%PDF-1.4\n");
        var offsets = new List<int>();
        for (var i = 0; i < objects.Length; i++)
        {
            offsets.Add(pdf.Length);
            pdf.Append($"{i + 1} 0 obj\n{objects[i]}\nendobj\n");
        }
        var xref = pdf.Length;
        pdf.Append($"xref\n0 {objects.Length + 1}\n0000000000 65535 f \n");
        foreach (var offset in offsets) pdf.Append($"{offset:D10} 00000 n \n");
        pdf.Append($"trailer\n<< /Size {objects.Length + 1} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n");
        var runs = Assert.Single(LogigramPdfParser.Read(System.Text.Encoding.ASCII.GetBytes(pdf.ToString())));
        Assert.Equal(["Clue", "Value"], runs.Select(r => r.Text));
        Assert.False(runs[0].Vertical);
        Assert.True(runs[1].Vertical);
        Assert.Equal(90, runs[1].X, 1);
    }

    [Fact]
    public void DiscoveryOnlyUsesPublicSameOriginLinksAndStableIds()
    {
        const string labs = """
            <a href="/printables/grid-puzzles/easy/pack-01.pdf">Pack</a>
            <a href="/printables/grid-puzzles/easy/pack-1.pdf">Duplicate</a>
            <a href="https://evil.example/printables/grid-puzzles/easy/pack-02.pdf">Other host</a>
            <a href="/printables/grid-puzzles/expert/pack-03.pdf">Expert</a>
            <a href="/printables/grid-puzzles/unknown/pack-04.pdf">Unknown tier</a>
            """;
        var packs = LogigramPdfCollections.Discover(LogigramPdfCollections.Labs, labs);
        Assert.Equal(["easy/1", "expert/3"], packs.Select(p => p.Id));
        Assert.All(packs, p => Assert.Equal(1, p.Phase));
        const string baron = """
            <table><tr><td>Logic Puzzle #A123BC</td><td><a href="/download.php?p=l&amp;f=abc%3D%3D">Download</a></td></tr>
            <tr><td>Logic Puzzle #B234CD</td><td><a href="https://evil.example/download.php?p=l&amp;f=abc">Download</a></td></tr>
            <tr><td>Logic Puzzle #C345DE</td><td><a href="/checkout.php">Buy</a></td></tr></table>
            """;
        var puzzle = Assert.Single(LogigramPdfCollections.Discover(LogigramPdfCollections.Baron, baron));
        Assert.Equal("A123BC", puzzle.Id);
        Assert.Equal(0, puzzle.Phase);
        Assert.Equal("https://www.printable-puzzles.com/dl.php?A123BC.pdf",
            LogigramPdfCollections.BaronDownload(puzzle.Id, "<a href='/dl.php?A123BC.pdf'>PDF</a>"));
        Assert.Throws<InvalidDataException>(() => LogigramPdfCollections.BaronDownload(puzzle.Id, "<a href='/dl.php?B234CD.pdf'>Wrong puzzle</a>"));
    }

    [Fact]
    public void QueueSurvivesRestartAndNeverRequeuesCompletedPacks()
    {
        using var db = new TestDatabase();
        const string source = LogigramPdfCollections.Baron;
        LogigramPdfJob[] jobs = [new("A123BC", "https://example.test/a", 0), new("B234CD", "https://example.test/b", 0)];
        db.Store.EnqueueLogigramPdfs(source, jobs);
        var a = db.Store.NextLogigramPdf(source, 0)!;
        db.Store.SaveLogigramPdf(source, a with { Phase = 2, Url = "https://example.test/pdf", Payload = "draft" });
        var reopened = new PuzzleStore(db.Path);
        reopened.Initialize();
        reopened.EnqueueLogigramPdfs(source, jobs);
        var resumed = reopened.NextLogigramPdf(source, 0)!;
        Assert.Equal("draft", resumed.Payload);
        Assert.Equal(2, resumed.Phase);
        reopened.SaveLogigramPdf(source, resumed, retryAt: 100);
        Assert.Equal("B234CD", reopened.NextLogigramPdf(source, 0)!.Id);
        Assert.Equal((0, 2, 1), reopened.LogigramPdfProgress(source, 0));
        reopened.SaveLogigramPdf(source, resumed with { Phase = 3, Payload = null });
        reopened.EnqueueLogigramPdfs(source, jobs);
        Assert.Equal("B234CD", reopened.NextLogigramPdf(source, 100)!.Id);
        Assert.Equal((1, 2, 0), reopened.LogigramPdfProgress(source, 100));
    }

    [Fact]
    public async Task BaronListingPdfAndSolutionSharePersistedRateLimitAndCooldown()
    {
        using var db = new TestDatabase();
        var clock = new FakeTimeProvider();
        var configuration = new ConfigurationManager();
        var interval = LogigramCollections.RequestInterval(configuration);
        Assert.Equal(TimeSpan.FromSeconds(60), interval);
        const string source = LogigramPdfCollections.Baron;
        var publisher = LogigramPdfCollections.Publishers.Single(p => p.Source == source);
        var activity = new RefreshActivity(db.Store, configuration, clock);
        var calls = new List<(HttpMethod Method, DateTimeOffset At, string Body)>();
        using var handler = new MockFeed(async (request, token) =>
        {
            calls.Add((request.Method, clock.GetUtcNow(), request.Content is null ? "" : await request.Content.ReadAsStringAsync(token)));
            if (calls.Count == 1) return TestData.Ok("<table><tr><td>#A123BC</td><td><a href='/download.php?p=l&amp;f=abc'>Download</a></td></tr></table>");
            if (calls.Count == 2) return new HttpResponseMessage(HttpStatusCode.TooManyRequests)
                { Headers = { RetryAfter = new RetryConditionHeaderValue(TimeSpan.FromMinutes(5)) } };
            if (calls.Count == 3) return TestData.Ok("<a href='/dl.php?A123BC.pdf'>PDF</a>");
            return TestData.Ok("<h2>Solution for Logic Puzzle #A123BC</h2><table>" +
                string.Concat(Enumerable.Range(0, 4).Select(n => $"<tr><td>A{n}</td><td>B{n}</td><td>C{n}</td><td>D{n}</td></tr>")) + "</table>");
        });
        var factory = new MockFactory(handler);
        using var worker = new LogigramPdfCollections(db.Store, factory, configuration, clock, activity, NullLogger<LogigramPdfCollections>.Instance);
        using var schedule = new PublisherRequestSchedule(db.Store, clock, LogigramPdfCollections.ScheduleKey(source));
        var token = TestContext.Current.CancellationToken;
        await worker.Step(publisher, schedule, interval, token);
        var next = worker.Step(publisher, schedule, interval, token);
        clock.Advance(interval - TimeSpan.FromSeconds(1));
        Assert.Single(calls);
        clock.Advance(TimeSpan.FromSeconds(1));
        await next.WaitAsync(TimeSpan.FromSeconds(5), token);
        Assert.Equal(interval, calls[1].At - calls[0].At);
        using var restartedSchedule = new PublisherRequestSchedule(new PuzzleStore(db.Path), clock, LogigramPdfCollections.ScheduleKey(source));
        Assert.Equal(clock.GetUtcNow().AddMinutes(5), restartedSchedule.BackoffUntil());
        await worker.Step(publisher, restartedSchedule, interval, token);
        Assert.Equal(2, calls.Count);
        clock.Advance(TimeSpan.FromMinutes(5));
        await worker.Step(publisher, restartedSchedule, interval, token);
        var downloaded = db.Store.NextLogigramPdf(source, clock.GetUtcNow().ToUnixTimeMilliseconds())!;
        Assert.Equal(1, downloaded.Phase);
        var categories = new[] { "A", "B", "C", "D" }.Select(c => new LogigramCategory(c,
            Enumerable.Range(0, 4).Select(n => c + n).ToArray())).ToArray();
        var draft = new LogigramPdfParser.BaronDraft(downloaded.Id, categories, ["A0 matches B0."]);
        db.Store.SaveLogigramPdf(source, downloaded with { Phase = 2, Payload = JsonSerializer.Serialize(draft) });
        clock.Advance(interval);
        await worker.Step(publisher, restartedSchedule, interval, token);
        Assert.Equal(HttpMethod.Post, calls[3].Method);
        Assert.Contains("pid=A123BC", calls[3].Body);
        Assert.Equal(interval, calls[3].At - calls[2].At);
        Assert.Equal((1, 1, 0), db.Store.LogigramPdfProgress(source, clock.GetUtcNow().ToUnixTimeMilliseconds()));
        Assert.Single(db.Store.ListImportedGrids(PuzzleFilter.Parse("logicgrid", 4, 4, "unknown", null, source: source)!, null, 10, false));
    }

    private sealed class MockFactory(HttpMessageHandler handler) : IHttpClientFactory
    {
        public HttpClient CreateClient(string name) => new(handler, disposeHandler: false);
    }
    private sealed class MockFeed(Func<HttpRequestMessage, CancellationToken, Task<HttpResponseMessage>> send) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) => send(request, cancellationToken);
    }

    [Fact]
    public void LabsUsesEveryPrintedPairAndRejectsBadCheckmarks()
    {
        var pages = SyntheticLabs();
        var parsed = LogigramPdfParser.ParseLabs(pages, "https://example.test/pack.pdf", "easy", 1);
        Assert.Equal(4, parsed.Count);
        Assert.Equal(3, parsed[0].Height);
        Assert.Equal(4, parsed[0].Width);
        Assert.Equal(12, parsed[0].Solution!.Count(c => c == '+'));
        Assert.Equal("The person at house 1. likes reading.", parsed[0].Hints[0]);
        Assert.Equal("easy/1/1", parsed[0].Metadata.Attributions[0].SourceId);
        // Missing, duplicate, or contradictory independently printed marks must not be repaired.
        var missing = pages[2].ToList();
        missing.RemoveAt(missing.FindIndex(r => r.Text == "✓"));
        Assert.Throws<InvalidDataException>(() => LogigramPdfParser.ParseLabs([pages[0], pages[1], missing.ToArray()], "url", "easy", 1));
        var wrong = pages[2].ToArray();
        var index = Array.FindIndex(wrong, r => r.Text == "✓");
        wrong[index] = wrong[index] with { X = wrong[index].X + 10, EndX = wrong[index].EndX + 10 };
        Assert.Throws<InvalidDataException>(() => LogigramPdfParser.ParseLabs([pages[0], pages[1], wrong], "url", "easy", 1));
    }

    [Fact]
    public void BaronRequiresMatchingIdAndCompleteOfficialAnswer()
    {
        LogigramCategory[] categories = [new("Person", ["A", "B", "C", "D"]), new("Fruit", ["Pear", "Plum", "Apple", "Fig"]),
            new("Color", ["Red", "Blue", "Green", "Pink"]), new("City", ["Paris", "Rome", "Lima", "Oslo"])];
        var draft = new LogigramPdfParser.BaronDraft("A123BC", categories, ["A likes pear."]);
        const string html = """
            <h2>Solution for Logic Puzzle #A123BC</h2><table>
            <tr><td>A</td><td>pear</td><td>RED</td><td>Paris</td></tr>
            <tr><td>B</td><td>Plum</td><td>Blue</td><td>Rome</td></tr>
            <tr><td>C</td><td>Apple</td><td>Green</td><td>Lima</td></tr>
            <tr><td>D</td><td>Fig</td><td>Pink</td><td>Oslo</td></tr></table>
            """;
        var puzzle = LogigramPdfParser.ParseBaronAnswer(draft, html, "pdf");
        Assert.Equal(24, puzzle.Solution!.Count(c => c == '+'));
        Assert.Equal("Pear", puzzle.Categories[1].Values[0]);
        Assert.Throws<InvalidDataException>(() => LogigramPdfParser.ParseBaronAnswer(draft, html.Replace("A123BC", "B234CD"), "pdf"));
        Assert.Throws<InvalidDataException>(() => LogigramPdfParser.ParseBaronAnswer(draft, html.Replace("<td>Fig</td>", "<td>Plum</td>"), "pdf"));
    }

    private static Run Horizontal(string text, double x, double y, double end, bool bold = false, double size = 6) =>
        new(text, x, y, end, y, size, false, bold);
    private static Run Vertical(string text, double x, double y, double end, bool bold = false) =>
        new(text, x, y, x, end, 6, true, bold);

    // Original synthetic fixture in publisher coordinate order. The real PDFs are
    // sampled separately, not distributed in the repository.
    private static Run[][] SyntheticLabs()
    {
        Run[] Grid(int number, bool answer)
        {
            var runs = new List<Run> { Horizontal(answer ? $"Puzzle {number}" : $"Puzzle {number} (3 cats × 4 items)", 10, 10, 100),
                Horizontal("CITY", 160, 35, 185, true), Horizontal("FRUIT", 120, 35, 145, true),
                Vertical("PERSON", 50, 145, 105, true), Vertical("CITY", 50, 185, 145, true) };
            for (var c = 0; c < 8; c++) runs.Add(Vertical((c < 4 ? "F" : "C") + c % 4, 120 + 10 * c, 100, 80));
            for (var r = 0; r < 8; r++) runs.Add(Horizontal((r < 4 ? "P" : "C") + r % 4, 80, 110 + 10 * r, 100 + (r % 2 == 0 ? .08 : 0)));
            if (answer)
            {
                for (var c = 0; c < 8; c++) runs.Add(Horizontal("✓", 116 + 10 * c, 110 + 10 * (c % 4), 119 + 10 * c, true));
                for (var r = 0; r < 4; r++) runs.Add(Horizontal("✓", 116 + 10 * r, 150 + 10 * r, 119 + 10 * r, true));
            }
            else runs.AddRange([Horizontal("CLUES", 20, 200, 50, true, 8), Horizontal("1.", 20, 210, 30, true, 8),
                Horizontal("The person at house", 34, 210, 100, false, 8), Horizontal("1. likes reading.", 34, 220, 100, false, 8)]);
            return runs.ToArray();
        }
        var header = Horizontal("Logic Grid — Easy — Pack 1", 10, 5, 100, true, 12);
        return [[header, .. Grid(1, false), .. Grid(2, false)], [header, .. Grid(3, false), .. Grid(4, false)],
            [Horizontal("Answer Key", 20, 5, 65, true), .. Grid(1, true), .. Grid(2, true), .. Grid(3, true), .. Grid(4, true)]];
    }
}
