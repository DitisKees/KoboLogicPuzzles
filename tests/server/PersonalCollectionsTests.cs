using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging.Abstractions;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class PersonalCollectionsTests
{
    [Fact]
    public async Task BundledJapaneseExamplesAreVerifiedAndRemainIdempotent()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var collections = app.Services.GetRequiredService<PersonalCollections>();
        var publisher = PersonalSource.All.Single(source => source.Slug == "puzzle-square-jp");
        var first = await collections.RefreshAsync(publisher, null, true, default);
        Assert.Equal((3, 0, 0, 0), (first.Added, first.Present, first.Skipped, first.Inconclusive));
        var second = await collections.RefreshAsync(publisher, null, true, default);
        Assert.Equal((0, 3), (second.Added, second.Present));

        await app.StartAsync();
        using var http = app.GetTestClient();
        using var reply = await http.PostAsJsonAsync("/api/v2/offline-queue",
            new { game = "battleships", source = publisher.Slug, targetCount = 1 });
        reply.EnsureSuccessStatusCode();
        var queue = await reply.Content.ReadFromJsonAsync<GameOfflineQueueResponse>();
        var puzzle = Assert.IsType<Placement.BattleshipsDefinition>(Assert.Single(queue!.Puzzles));
        Assert.Equal("もや / moyami", puzzle.Author);
        Assert.All(puzzle.RowClues, Assert.Empty);
        Assert.Equal([2], puzzle.ColumnClues[0]);
        Assert.Empty(puzzle.ColumnClues[1]);
        Assert.True(puzzle.ToBoard().IsSolved(puzzle.Solution!));
    }

    [Fact]
    public async Task LocalFrenchCluesAndGrayCellMosaicAppearInFilteredCatalogs()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var importer = app.Services.GetRequiredService<PersonalCollectionImporter>();
        var french = PersonalSource.All.Single(source => source.Slug == "hanjie-star");
        var graycell = PersonalSource.All.Single(source => source.Slug == "graycell");
        var path = Path.GetTempFileName();
        try
        {
            await File.WriteAllTextAsync(path, """
                [{"game":"nonogram","sourceId":"example","sourceUrl":"https://www.hanjie-star.com/",
                  "title":"Exemple","author":"Auteur","width":3,"height":2,"rows":[[3],[1]],"columns":[[1],[2],[1]]}]
                """);
            var result = await importer.ImportFileAsync(french, path, null, NullLogger.Instance, default);
            Assert.Equal(1, result.Added);
        }
        finally
        {
            File.Delete(path);
        }
        var mosaic = new PersonalPuzzle("fill-a-pix", "17", "https://www.graycell.ru/works/mosaic/1.html",
            "Пример", "Автор", 2, 2, Clues: [2, null, null, null], Solution: "#..#");
        Assert.True(await importer.ImportAsync(graycell, mosaic, default));
        Assert.False(await importer.ImportAsync(graycell, mosaic, default));

        await app.StartAsync();
        using var http = app.GetTestClient();
        var capabilities = await http.GetFromJsonAsync<JsonElement>("/api/v2/capabilities");
        var sources = capabilities.GetProperty("puzzleSources");
        Assert.Equal("Hanjie Star", sources.GetProperty("nonogram").GetProperty(french.Slug).GetProperty("name").GetString());
        Assert.Equal("GrayCell", sources.GetProperty("fill-a-pix").GetProperty(graycell.Slug).GetProperty("name").GetString());
        await CheckQueue("nonogram", french.Slug, "Exemple", "###.#.");
        await CheckQueue("fill-a-pix", graycell.Slug, "Пример", "#..#");

        async Task CheckQueue(string game, string publisher, string title, string solution)
        {
            var catalog = await http.GetFromJsonAsync<GameCatalogPage>($"/api/v2/puzzles?game={game}&source={publisher}");
            var summary = Assert.Single(catalog!.Puzzles);
            Assert.Equal(title, summary.Title);
            using var reply = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game, source = publisher, targetCount = 1 });
            reply.EnsureSuccessStatusCode();
            var queue = await reply.Content.ReadFromJsonAsync<JsonElement>();
            var puzzle = Assert.Single(queue.GetProperty("puzzles").EnumerateArray());
            Assert.Equal(summary.Id, puzzle.GetProperty("id").GetString());
            Assert.Equal(solution, puzzle.GetProperty("solution").GetString());
        }
    }

    [Fact]
    public async Task PuzzLinkTentsWithOmittedTotalsAreImportedAndRoundTrip()
    {
        const string editor = "https://puzz.link/p?tents/3/2/1g0g0gi4";
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var publisher = PersonalSource.All.Single(source => source.Slug == "logic-masters-de");
        var entry = new PersonalPuzzle("tents", "partial-totals", "https://logic-masters.de/Raetselportal/",
            "Partial totals", "Author", 3, 2, PuzzleUrl: editor);
        var decoded = PuzzLinkCollection.Decode(entry, PuzzleGame.Tents);
        Assert.Equal([-1, 0], decoded.RowTotals);
        Assert.Equal([1, -1, 0], decoded.ColumnTotals);
        Assert.Equal(".t....", decoded.Givens);
        Assert.True(await app.Services.GetRequiredService<PersonalCollectionImporter>().ImportAsync(publisher, entry, default));
        await app.StartAsync();
        using var http = app.GetTestClient();
        using var reply = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game = "tents", source = publisher.Slug, targetCount = 1 });
        reply.EnsureSuccessStatusCode();
        var queue = (await reply.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!;
        var puzzle = Assert.IsType<Placement.TentsDefinition>(Assert.Single(queue.Puzzles));
        Assert.Empty(puzzle.RowClues[0]);
        Assert.Equal([0], puzzle.RowClues[1]);
        Assert.Empty(puzzle.ColumnClues[1]);
        Assert.Equal("#.xxxx", puzzle.Solution);
        Assert.True(puzzle.ToBoard().IsSolved(puzzle.Solution!));
    }

    [Fact]
    public async Task GermanPageUsesPublisherBodyAndKeepsBothAuthors()
    {
        const string editor = "https://puzz.link/p?nonogram/7/2/111g1h13l";
        const string html = """
            <div class="rp_titel"><h2>Example board</h2><span class="rp_eingestellt"><a>Author One</a></span></div>
            <div class="rp_html"><p>This puzzle was created by Author One and Author Two.</p>
              <a href="https://tinyurl.com/example">Play on puzz.link</a></div>
            <p><a href="https://puzz.link/p?slither/1/1/4">Unrelated comment</a></p>
            """;
        var page = new Uri("https://logic-masters.de/Raetselportal/Raetsel/zeigen.php?id=001ABC");
        var entries = await PersonalCollectionPages.SharedPuzzlePage(html, page, "logic-masters-de", null, shortLink =>
        {
            Assert.Equal("https://tinyurl.com/example", shortLink.AbsoluteUri);
            return Task.FromResult<string?>(editor);
        });
        var entry = Assert.Single(entries);
        Assert.Equal("Author One and Author Two", entry.Author);
        Assert.Equal("Example board", entry.Title);
        Assert.Equal(page.AbsoluteUri, entry.SourceUrl);
        var decoded = PuzzLinkCollection.Decode(entry, PuzzleGame.Nonogram);
        Assert.Equal([3, 1], decoded.Rows![0]);
        Assert.Empty(decoded.Rows[1]);
        Assert.Equal([1], decoded.Columns![4]);
        Assert.Empty(decoded.Columns[5]);
    }
}
