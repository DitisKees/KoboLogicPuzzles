using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class TitleTranslationTests
{
    [Fact]
    public void DistinctTitlesBackfillAndRetryIndependentlyForAnyTargetLanguage()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(12) with { Title = "Снег" }, TestData.Summary(13) with { Title = "Снег" }]);
        var store = database.Store;
        var collectionId = PuzzleId.FromNonogramCollection(new string('a', 64)).Value;
        Assert.True(store.SaveCollectionNonogram(new NonogramPuzzleDefinition(collectionId, 3, 2, "Снег", "Author",
            [[1, 1], [2]], [[1], [1], [2]], "#.#.##", new PuzzleMetadata(null, null, null, Source: "nonograms-ru"))));
        var now = DateTimeOffset.UtcNow;
        store.EnqueueTitleTranslations(["en", "nl", "de"]);
        var jobs = store.PendingTitleTranslations(["en", "nl", "de"], now, 10);
        Assert.Equal(3, jobs.Count);
        store.SaveTitleTranslation(jobs.Single(job => job.Target == "en"), "Snow", null);
        store.SaveTitleTranslation(jobs.Single(job => job.Target == "nl"), null, now.AddHours(1));
        store.EnqueueTitleTranslations(["en", "nl", "de"]);
        Assert.Equal("de", Assert.Single(store.PendingTitleTranslations(["en", "nl", "de"], now, 10)).Target);
        Assert.Single(store.PendingTitleTranslations(["nl"], now.AddHours(2), 10));
        var translations = store.ReadTitleTranslations(["nonogram-webpbn-12", "nonogram-webpbn-13", collectionId]);
        Assert.Equal(3, translations.Count);
        Assert.All(translations.Values, title =>
        {
            Assert.Equal("Снег", title.Original);
            Assert.Equal("Snow", title.Values["en"]);
            Assert.False(title.Values.ContainsKey("nl"));
        });
        var counts = store.CountTitleTranslations(["en", "nl", "de"]);
        Assert.Equal(new TitleTranslationCount("en", 1, 0, 0), counts[0]);
        Assert.Equal(new TitleTranslationCount("nl", 0, 0, 1), counts[1]);
        Assert.Equal(new TitleTranslationCount("de", 0, 1, 0), counts[2]);
    }

    [Fact]
    public async Task CachedTitlesReachCatalogDefinitionOfflineQueueAndMetadataWithoutNetwork()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(12) with { Title = "Снег", Metadata = new PuzzleMetadata(4, 4, 2) }]);
        database.Store.CachePuzzle(TestData.Puzzle(12) with { Title = "Снег", Solution = "#.#.##" });
        database.Store.EnqueueTitleTranslations(["en", "nl"]);
        database.Store.SaveTitleTranslation(new("Снег", "en"), "Snow", null);
        database.Store.SaveTitleTranslation(new("Снег", "nl"), "Sneeuw", null);
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected source request"));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var http = app.GetTestClient();
        var catalog = (await http.GetFromJsonAsync<GameCatalogPage>("/api/v2/puzzles?game=nonogram"))!;
        var summary = Assert.Single(catalog.Puzzles);
        Assert.Equal("Снег", summary.Title);
        Assert.Equal("Snow", summary.TitleTranslations!.Values["en"]);
        var definition = await http.GetFromJsonAsync<GamePuzzleDefinition>("/api/v2/puzzles/nonogram-webpbn-12");
        Assert.Equal("Снег", Assert.IsType<NonogramPuzzleDefinition>(definition).Title);
        Assert.Equal("Sneeuw", definition!.TitleTranslations!.Values["nl"]);
        var metadata = await http.GetFromJsonAsync<Dictionary<string, JsonElement>>("/api/v2/puzzles/metadata?id=nonogram-webpbn-12");
        Assert.Equal(4m, metadata!["nonogram-webpbn-12"].GetProperty("difficulty").GetDecimal());
        Assert.Equal("Snow", metadata["nonogram-webpbn-12"].GetProperty("titleTranslations").GetProperty("values").GetProperty("en").GetString());
        const string metadataPath = "/api/v2/puzzles/metadata";
        const string id = "nonogram-webpbn-12";
        async Task<JsonElement> Conditional(string fingerprint)
        {
            using var reply = await http.PostAsJsonAsync(metadataPath, new { versions = new Dictionary<string, string> { [id] = fingerprint } });
            reply.EnsureSuccessStatusCode();
            return (await reply.Content.ReadFromJsonAsync<JsonElement>()).GetProperty("records").GetProperty(id);
        }
        var initial = await Conditional("");
        var token = initial.GetProperty("fingerprint").GetString()!;
        Assert.Equal("unchanged", (await Conditional(token)).GetProperty("status").GetString());
        database.Store.SaveTitleTranslation(new("Снег", "nl"), "Sneeuwvlok", null);
        var changed = await Conditional(token);
        Assert.Equal("changed", changed.GetProperty("status").GetString());
        Assert.NotEqual(token, changed.GetProperty("fingerprint").GetString());
        Assert.Equal("Sneeuwvlok", changed.GetProperty("metadata").GetProperty("titleTranslations").GetProperty("values").GetProperty("nl").GetString());
        using var response = await http.PostAsJsonAsync("/api/v2/offline-queue", new { game = "nonogram", targetCount = 1 });
        response.EnsureSuccessStatusCode();
        var queue = (await response.Content.ReadFromJsonAsync<GameOfflineQueueResponse>())!;
        var offline = Assert.Single(queue.Puzzles);
        Assert.Equal("Snow", offline.TitleTranslations!.Values["en"]);
        Assert.Equal(definition!.ProgressKey, offline.ProgressKey);
        database.Store.CommitProgressSync([new(PuzzleId.FromWebPbn(12), "#x....", false, null)], DateTimeOffset.UtcNow, default);
        var restored = await http.GetFromJsonAsync<GameSavedBoard[]>("/api/v2/restore?game=nonogram");
        Assert.Equal("Snow", Assert.Single(restored!).Puzzle.TitleTranslations!.Values["en"]);
        var capabilities = await http.GetFromJsonAsync<JsonElement>("/api/v2/capabilities");
        Assert.Equal(new[] { "en", "nl" }, capabilities.GetProperty("titleLanguages").EnumerateArray().Select(value => value.GetString()));
    }

    [Fact]
    public async Task LibreTranslateUsesAutoDetectionAndConfiguredTarget()
    {
        using var handler = new TranslationHandler();
        var translator = new LibreTitleTranslator(new TranslationClientFactory(handler), new TitleTranslationOptions());
        Assert.Equal("neige", await translator.TranslateAsync(new("Снег", "fr"), default));
    }

    private sealed class TranslationClientFactory(HttpMessageHandler handler) : IHttpClientFactory
    {
        public HttpClient CreateClient(string name) => new(handler, disposeHandler: false);
    }

    private sealed class TranslationHandler : HttpMessageHandler
    {
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
        {
            Assert.Equal(HttpMethod.Post, request.Method);
            Assert.Equal("http://libretranslate:5000/translate", request.RequestUri!.AbsoluteUri);
            var body = await request.Content!.ReadFromJsonAsync<JsonElement>(cancellationToken: token);
            Assert.Equal("Снег", body.GetProperty("q").GetString());
            Assert.Equal("auto", body.GetProperty("source").GetString());
            Assert.Equal("fr", body.GetProperty("target").GetString());
            return new(HttpStatusCode.OK) { Content = JsonContent.Create(new { translatedText = "neige" }) };
        }
    }
}
