using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using System.IO.Compression;
using System.Text;
using KoboLogicPuzzles.Server.GrandGames;
using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging.Abstractions;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class ImportedGridSourceTests
{
    [Fact]
    public async Task BundledBoardsArePlayableBeforeAnyUpstreamRefresh()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source,
            builder => builder.Configuration["ExtraCollections:BundledEnabled"] = "true");
        await app.StartAsync();
        var worker = app.Services.GetServices<IHostedService>().OfType<ExtraCollectionWorker>().Single();
        await worker.ExecuteTask!.WaitAsync(TimeSpan.FromSeconds(10));
        using var http = app.GetTestClient();
        var capabilities = await http.GetFromJsonAsync<JsonElement>("/api/v2/capabilities");
        foreach (var game in ImportedGrid.ArchiveGames)
        {
            var slug = ImportedGrid.Slug(game);
            Assert.Contains(slug, capabilities.GetProperty("games").EnumerateArray().Select(item => item.GetString()));
            var catalog = await http.GetFromJsonAsync<GameCatalogPage>($"/api/v2/puzzles?game={slug}&source=wikimedia-commons");
            var summary = Assert.Single(catalog!.Puzzles);
            using var response = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game = slug, targetCount = 1, source = "wikimedia-commons" });
            response.EnsureSuccessStatusCode();
            var board = Assert.IsAssignableFrom<ImportedGridDefinition>(
                Assert.Single((await response.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!.Puzzles));
            Assert.Equal(summary.Id, board.Id);
            Assert.True(board.ValidMarks(board.Solution!, complete: true));
            Assert.StartsWith("https://creativecommons.org/", Assert.Single(board.Metadata.Attributions).License);
            database.Store.SaveImportedGrid(board with { Metadata = board.Metadata with
            { Attributions = [new("janko", "Janko", "fixture", "https://example.test/board", "Fixture", "archive")] } });
        }

        Assert.Equal(0, await app.Services.GetRequiredService<ExtraCollectionRefresh>().ImportGridExamplesAsync(null, null, default));
        var snapshot = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard");
        Assert.True(snapshot.GetProperty("puzzleTeam").GetProperty("enabled").GetBoolean());
        var counts = snapshot.GetProperty("importedGrids");
        Assert.Equal(7, counts.GetProperty("shikaku").GetProperty("total").GetInt32());
        Assert.Equal(1, counts.GetProperty("shakashaka").GetProperty("total").GetInt32());
    }

    [Theory]
    [InlineData(PuzzleGame.Shikaku, "Sikaku", "sikaku", "2 - 4\n- - -", "1 2 2\n1 2 2", 3, 2, null)]
    [InlineData(PuzzleGame.Shakashaka, "Shakashaka", "shakashaka", "1 - -\nx - -", "- nw ne\n- sw se", 3, 2, null)]
    [InlineData(PuzzleGame.Masyu, "Masyu", "masyu", "b w b\nw - w\nb w b", "se ew sw\nns - ns\nne ew nw", 3, 3, null)]
    [InlineData(PuzzleGame.Tapa, "Tapa", "tapa", "3 -\n- -", "- x\nx x", 2, 2, null)]
    [InlineData(PuzzleGame.Yajilin, "Yajilin", "yajilin", "- - -\n- 0n -\n- - -", "se ew sw\nns - ns\nne ew nw", 3, 3, null)]
    [InlineData(PuzzleGame.Heyawake, "Heyawake", "heyawake", "1 0\n0 0", "x -\n- -", 2, 2, "a b\nc d")]
    [InlineData(PuzzleGame.Fillomino, "Fillomino", "fillomino", "3 3\n3 -", "3 3\n3 1", 2, 2, null)]
    [InlineData(PuzzleGame.Akari, "Akari", "akari", "- - 0 - -", "o - 0 - o", 5, 1, null)]
    public async Task JankoImportsLicensedBoardsAndDoesNotRefetchCheckedPages(PuzzleGame game, string directory,
        string kind, string clues, string solution, int width, int height, string? areas)
    {
        using var database = new TestDatabase();
        using var handler = new JankoFeed(directory, kind, clues, solution, width, height, areas);
        using var http = new HttpClient(handler);
        var refresh = new ExtraCollectionRefresh(database.Store, http, TimeProvider.System, NullLogger<ExtraCollectionRefresh>.Instance);
        Assert.Equal((0, false), await refresh.RefreshJankoAsync(game, false, false, default));
        Assert.Equal((1, false), await refresh.RefreshJankoAsync(game, true, false, default));
        Assert.Equal((0, false), await refresh.RefreshJankoAsync(game, true, true, default));
        Assert.Equal(4, handler.BoardRequests);
        var filter = PuzzleFilter.Parse(ImportedGrid.Slug(game), null, null, null, null, source: "janko")!;
        var board = Assert.Single(database.Store.ListImportedGrids(filter, null, 2, false));
        var stored = database.Store.FindImportedGrid(board.Id)!;
        Assert.Contains("Creative-Commons", Assert.Single(stored.Metadata.Attributions).License);
    }

    [Fact]
    public async Task GrandGamesAndSharedEditorsUseTheSameBoardIdentity()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream request."));
        await using var app = ApiTests.CreateApp(database, source);
        var grandGames = app.Services.GetRequiredService<GrandGamesCollections>();
        var level = new GrandGamesLevel(1, "shikaku", 3, 2, """[[2,"",4],["","",""]]""", P2: "[[1,2,2],[1,2,2],[0]]");
        Assert.True(grandGames.Import(PuzzleGame.Shikaku, level, new(1, "https://en.grandgames.net/shikaku/id1", "Fixture", "Author", null), default));
        var shared = app.Services.GetRequiredService<PersonalCollectionImporter>();
        var publisher = PersonalSource.All.Single(source => source.Slug == "puzzle-square-jp");
        var entry = new PersonalPuzzle("shikaku", "1", "https://puzsq.logicpuzzle.app/puzzle/1", "Fixture", "Author",
            PuzzleUrl: "https://puzz.link/p?shikaku/3/2/2g4i");
        Assert.False(await shared.ImportAsync(publisher, entry, default));
        Assert.True(await shared.ImportAsync(publisher, entry with
        { Game = "shakashaka", SourceId = "2", PuzzleUrl = "https://puzz.link/p?shakashaka/3/2/b.h" }, default));
        var puzzle = database.Store.FindImportedGrid(ImportedGrid.Id(PuzzleGame.Shikaku, 3, 2, [2, 0, 4, 0, 0, 0]).Value)!;
        Assert.Equal(["grandgames", "puzzle-square-jp"], puzzle.Metadata.Attributions.Select(item => item.Source));
    }

    [Fact]
    public void PzlReadsStoredCluesAndNormalizesPublishedTriangleDirections()
    {
        using var buffer = new MemoryStream();
        using (var zip = new ZipArchive(buffer, ZipArchiveMode.Create, leaveOpen: true))
        {
            Write("akari.pyw", "2,2,20,1,7,0,5");
            Write("masyu_data.py", "100,3,3,N,A,H,D,S,D,Q,A,K");
            Write("fillomino.pyw", "56,2,2,-3,-3,-3,1");
            Write("shikaku.pyw", "30,3,2,2,0,4,0,0,0");
            Write("shakashaka_data.py", "31, 3, 2, -2,2,1,5,3,4\n");

            void Write(string file, string values)
            {
                using var data = new MemoryStream();
                using (var encoder = new ZLibStream(data, CompressionLevel.Optimal, leaveOpen: true))
                    encoder.Write(Encoding.UTF8.GetBytes(values));
                using var script = new StreamWriter(zip.CreateEntry("pzl3_download/" + file).Open());
                script.WriteLine($"self.puzzles = '{Convert.ToBase64String(data.ToArray())}'");
            }
        }
        buffer.Position = 0;
        using var input = new ZipArchive(buffer);
        var boards = PzlArchive.Read(input, null, "fixture").ToArray();
        Assert.Equal(new int?[] { 2, 0, 4, 0, 0, 0 }, boards[0].Clues);
        Assert.Equal(new int?[] { 1, null, null, -1, null, null }, boards[1].Clues);
        Assert.Equal(".12.43", boards[1].Solution);
        Assert.Equal(new int?[] { 1, -2, 0, -2 }, boards[2].Clues);
        Assert.Equal(".#.x", boards[2].Solution);
        Assert.Equal(new int?[] { 2,1,2,1,0,1,2,1,2 }, boards[3].Clues);
        Assert.Equal("6ac5.53a9", boards[3].Solution);
        Assert.Equal(new int?[] { 3,3,3,0 }, boards[4].Clues);
        Assert.Equal("3331", boards[4].Solution);
    }

    private sealed class JankoFeed(string directory, string game, string clues, string solution, int width, int height, string? areas) : HttpMessageHandler
    {
        internal int BoardRequests { get; private set; }

        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
        {
            var page = request.RequestUri!.AbsolutePath;
            Assert.StartsWith($"/Raetsel/{directory}/", page);
            var license = page.EndsWith("001.a.htm", StringComparison.Ordinal)
                ? """<tr><td>Lizenz:</td><td><a rel="license" href="../Creative-Commons.htm">CC BY-NC-SA 3.0</a></td></tr>"""
                : "";
            var isIndex = page.EndsWith("index.htm", StringComparison.Ordinal);
            if (!isIndex)
                BoardRequests++;
            var html = isIndex ? """<a href="001.a.htm">1</a><a href="002.a.htm">2</a>""" : $$"""
                <h1>Archive board</h1><footer><table><tr><td>Autor:</td><td>Otto Janko</td></tr>{{license}}</table></footer>
                <script type="application/x-janko">
                [begin]
                puzzle {{game}}
                rows {{height}}
                cols {{width}}
                [problem]
                {{clues}}
                [solution]
                {{solution}}
                {{(areas is null ? "" : "[areas]\n" + areas)}}
                [end]
                </script>
                """;
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(html) });
        }
    }
}
