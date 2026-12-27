using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.LinkAPix;
using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;
using KoboLogicPuzzles.Server.Solvability;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class SolvabilityTests
{
    private static readonly TimeSpan Budget = TimeSpan.FromSeconds(10);

    private static NonogramPuzzleDefinition Make(int[][] rows, int[][] columns) =>
        new("nonogram-webpbn-12", columns.Length, rows.Length, "Puzzle", "Tester", rows, columns, null, null);

    [Fact]
    public void NonogramProofDistinguishesUniqueAmbiguousAndImpossibleAndIgnoresSuppliedAnswer()
    {
        var unique = Make([[1, 1], [2]], [[1], [1], [2]]) with { Solution = "......" };
        Assert.Equal("unique", PuzzleSolvability.Analyze(unique, Budget, default).Status);
        Assert.Equal(1, PuzzleSolvability.Analyze(unique, Budget, default).NonogramLevel);
        Assert.Equal(2, PuzzleSolvability.Analyze(Make([[], [], [2], [3]], [[1], [1], [2], [1]]), Budget, default).NonogramLevel);
        Assert.Equal("ambiguous", PuzzleSolvability.Analyze(Make([[1], [1]], [[1], [1]]), Budget, default).Status);
        Assert.Equal("unsatisfiable", PuzzleSolvability.Analyze(Make([[2], [2]], [[], []]), Budget, default).Status);
        using var cts = new CancellationTokenSource();
        cts.Cancel();
        Assert.ThrowsAny<OperationCanceledException>(() => PuzzleSolvability.Analyze(unique, Budget, cts.Token));
    }

    [Fact]
    public void LineReachabilityMatchesExhaustivePatternsIncludingPartialMarks()
    {
        const int length = 5;
        var patterns = Enumerable.Range(0, 1 << length)
            .Select(mask => Enumerable.Range(0, length).Select(p => (byte)(((mask >> p) & 1) + 1)).ToArray())
            .GroupBy(pattern => string.Join(",", Runs(pattern)));
        foreach (var group in patterns)
        {
            var clues = Runs(group.First());
            for (int encoded = 0; encoded < 243; encoded++)
            {
                var marks = new byte[length];
                int value = encoded;
                for (int p = 0; p < length; p++) { marks[p] = (byte)(value % 3); value /= 3; }
                var matches = group.Where(pattern => marks.Zip(pattern).All(pair => pair.First == 0 || pair.First == pair.Second)).ToArray();
                var actual = NonogramSolver.AnalyzeLine(marks, clues, new ProofBudget(Budget, default));
                if (matches.Length == 0)
                    Assert.Null(actual);
                else
                {
                    Assert.NotNull(actual);
                    Assert.Equal(matches.Length == 1, actual.Value.Unique);
                    Assert.Equal(Enumerable.Range(0, length).Select(p => (byte)matches.Aggregate(0, (mask, pattern) => mask | pattern[p])),
                        actual.Value.Allowed);
                }
            }
        }

        static int[] Runs(byte[] marks) => string.Join("", marks.Select(mark => mark == 2 ? '#' : '.'))
            .Split('.', StringSplitOptions.RemoveEmptyEntries).Select(run => run.Length).ToArray();
    }

    [Fact]
    public void MosaicProofHandlesZerosMaximumCluesAmbiguityAndContradiction()
    {
        var metadata = new FillAPixMetadata("janko", "https://example.test");
        FillAPixPuzzleDefinition MakeMosaic(int?[] clues) => new("fill-a-pix-janko-1", 2, 2, "Puzzle", null, clues, metadata, null);
        Assert.Equal(new SolvabilityResult("unique", "basic_logic"),
            PuzzleSolvability.Analyze(MakeMosaic([4, null, null, null]), Budget, default));
        Assert.Equal("unique", PuzzleSolvability.Analyze(MakeMosaic([0, null, null, null]), Budget, default).Status);
        Assert.Equal("ambiguous", PuzzleSolvability.Analyze(MakeMosaic([1, null, null, null]), Budget, default).Status);
        Assert.Equal("unsatisfiable", PuzzleSolvability.Analyze(MakeMosaic([0, 1, null, null]), Budget, default).Status);
    }

    [Fact]
    public void BackfillPreservesPublisherRatingsProgressAndRefreshesAndRetriesOnlyWhenDue()
    {
        using var database = new TestDatabase();
        var store = database.Store;
        var now = DateTimeOffset.UtcNow;
        database.SeedCatalog([TestData.Summary(12), TestData.Summary(13) with { Metadata = new PuzzleMetadata(3.5m, 4m, 4) }]);
        store.CachePuzzle(TestData.Puzzle(12));
        store.CachePuzzle(TestData.Puzzle(13));
        store.SaveProgress([new ProgressUpdate(12, "#.#.##", true)], now);
        var before = store.ReadProgressIndex().ToArray();
        var first = PuzzleId.FromWebPbn(12);
        var second = PuzzleId.FromWebPbn(13);
        Assert.Equal([first, second], store.PendingSolvability(0, now, 10));
        store.SaveSolvability(first, new("unique", "basic_logic", 1), now, null);
        store.SaveSolvability(second, new("unique", "basic_logic", 1), now, null);
        Assert.Empty(store.PendingSolvability(0, now, 10));
        Assert.Equal(1, store.FindPuzzle(12)!.Metadata!.Solvability);
        Assert.Equal(4, store.FindPuzzle(13)!.Metadata!.Solvability);
        database.SeedCatalog([TestData.Summary(12) with { Metadata = new PuzzleMetadata(2m, 4m, null) }, TestData.Summary(13)]);
        Assert.Equal(1, store.FindPuzzle(12)!.Metadata!.Solvability);
        Assert.Equal(2m, store.FindPuzzle(12)!.Metadata!.Difficulty);
        Assert.Equal(before, store.ReadProgressIndex().ToArray());
        store.SaveSolvability(first, new("timeout"), now, now.AddDays(1));
        Assert.Empty(store.PendingSolvability(0, now, 10));
        Assert.Equal(first, Assert.Single(store.PendingSolvability(0, now.AddDays(2), 10)));
    }

    [Fact]
    public void FillAPixRatingIsAvailableInDefinitionAndMetadataAfterBackfill()
    {
        using var database = new TestDatabase();
        var id = PuzzleId.FromFillAPix(FillAPixSource.Janko, 1);
        var definition = new FillAPixPuzzleDefinition(id.Value, 2, 2, "Puzzle", "Tester", [4, null, null, null],
            new FillAPixMetadata("janko", "https://example.test", Quality: 4.5m), "####");
        Assert.True(database.Store.SaveCollectionFillAPix(definition));
        database.Store.SaveSolvability(id, PuzzleSolvability.Analyze(definition, Budget, default), DateTimeOffset.UtcNow, null);
        var stored = database.Store.FindFillAPix(id)!.Value.Entry;
        Assert.Equal("basic_logic", stored.Metadata.Solvability);
        Assert.Equal(4.5m, stored.Metadata.Quality);
        Assert.Equal("basic_logic", stored.Definition!.Metadata.Solvability);
        Assert.Equal("####", stored.Definition.Solution);
    }
    [Fact]
    public void PublisherRatingsTakePrecedenceAndCachedRefreshDoesNotChangeProvenance()
    {
        using var database = new TestDatabase();
        var store = database.Store;
        var now = DateTimeOffset.UtcNow;
        var id = PuzzleId.FromFillAPix(FillAPixSource.Janko, 1);
        var metadata = new FillAPixMetadata("janko", "https://example.test/1", Quality: 4.5m);
        var definition = new FillAPixPuzzleDefinition(id.Value, 2, 2, "Puzzle", null,
            [4, null, null, null], metadata, "####");
        var entry = FillAPixCatalogEntry.FromDefinition(id, definition);
        void Refresh(FillAPixCatalogEntry updated) =>
            Assert.Equal(1, store.ReplaceFillAPixCatalog(FillAPixSource.Janko, [updated],
                store.GetFillAPixRefreshState(FillAPixSource.Janko).Revision, now, default));
        DashboardSolvabilityCount Count() => Assert.Single(store.ReadDashboardSolvability(now),
            row => row.Game == "fill-a-pix" && row.Source is null);
        Refresh(entry);
        Assert.Equal(1L, Count().MissingRatings);
        // Take the index snapshot before the solver writes. A concurrent cached
        // refresh must neither erase that rating nor mislabel its provenance.
        var staleCache = store.ListCachedFillAPix(FillAPixSource.Janko)[id];
        store.SaveSolvability(id, new("unique", "basic_logic"), now, null);
        Assert.Equal(1L, Count().BackfilledRatings);
        Refresh(staleCache);
        Assert.Equal("basic_logic", store.FindFillAPix(id)!.Value.Entry.Metadata.Solvability);
        Refresh(store.ListCachedFillAPix(FillAPixSource.Janko)[id]);
        Assert.Equal(1L, Count().BackfilledRatings);
        // An actual source response knows better than the background calculation.
        Refresh(entry with { Metadata = metadata with { Solvability = "advanced_logic" } });
        Assert.Equal("advanced_logic", store.FindFillAPix(id)!.Value.Entry.Metadata.Solvability);
        Assert.Equal(1L, Count().ExistingRatings);
        Assert.Equal(0L, Count().BackfilledRatings);
        Refresh(entry with { Metadata = metadata with { Solvability = "unknown", Quality = 3.5m } });
        var refreshed = store.FindFillAPix(id)!.Value.Entry;
        Assert.Equal("advanced_logic", refreshed.Metadata.Solvability);
        Assert.Equal(3.5m, refreshed.Metadata.Quality);
        store.SaveSolvability(id, new("unique", "basic_logic"), now, null);
        Assert.Equal("advanced_logic", store.FindFillAPix(id)!.Value.Entry.Metadata.Solvability);
        Assert.Equal(1L, Count().ExistingRatings);
        // Collection imports can also update a rating for the same immutable board.
        Assert.False(store.SaveCollectionFillAPix(definition with { Metadata = metadata with { Solvability = "requires_search" } }));
        Assert.Equal("requires_search", store.FindFillAPix(id)!.Value.Entry.Metadata.Solvability);
        Assert.Equal(1L, Count().ExistingRatings);

        database.SeedCatalog([TestData.Summary(12)]);
        store.CachePuzzle(TestData.Puzzle(12));
        var web = PuzzleId.FromWebPbn(12);
        store.SaveSolvability(web, new("unique", "basic_logic", 1), now, null);
        Assert.Equal(1L, Assert.Single(store.ReadDashboardSolvability(now), row => row.Game == "nonogram" && row.Source is null).BackfilledRatings);
        database.SeedCatalog([TestData.Summary(12) with { Metadata = new PuzzleMetadata(3m, 4m, 4) }]);
        Assert.Equal(4, store.FindPuzzle(12)!.Metadata!.Solvability);
        var nonogram = Assert.Single(store.ReadDashboardSolvability(now), row => row.Game == "nonogram" && row.Source is null);
        Assert.Equal(1L, nonogram.ExistingRatings);
        Assert.Equal(0L, nonogram.BackfilledRatings);
    }

    [Fact]
    public async Task DashboardCountsAllSourcesWithoutDoubleCountingSharedPuzzleIdsAndReportsRecentWork()
    {
        using var database = new TestDatabase();
        var store = database.Store;
        var now = DateTimeOffset.UtcNow;
        // Two cached definitions and one metadata-only puzzle are all in scope.
        // Include an existing publisher rating on one of them.
        database.SeedCatalog([TestData.Summary(1) with { Metadata = new PuzzleMetadata(2m, 3m, 2) },
            TestData.Summary(2), TestData.Summary(3)]);
        store.CachePuzzle(TestData.Puzzle(1));
        store.CachePuzzle(TestData.Puzzle(2));
        store.SaveSolvability(PuzzleId.FromWebPbn(1), new("unique", "basic_logic", 1), now.AddHours(-2), null);
        store.SaveSolvability(PuzzleId.FromWebPbn(2), new("timeout"), now, now.AddDays(7));

        // One Link-a-Pix board has two publications by the same source and
        // another publisher. Count once per game and once per source.
        var hash = new string('a', 64);
        var id = PuzzleId.FromLinkAPix(hash);
        LinkAttribution Publication(string source, string sourceId) =>
            new(source, sourceId, "https://example.test", "Author", "Picture", "test");
        store.SaveLinkAPix(new LinkAPixDefinition(id.Value, 2, 1, [new(0, 2), new(1, 2)], "Picture", "Author",
            new LinkMetadata(hash, "easy", "basic_logic", [Publication("janko","a"), Publication("janko","b"), Publication("local","c")]),
            [[0, 1]], null));
        store.SaveSolvability(id, new("unique", "basic_logic"), now, null);
        // A shared board is also analyzed when imported with an existing rating.
        var rows = store.ReadDashboardSolvability(now);
        var nonogram = Assert.Single(rows, row => row.Game == "nonogram" && row.Source is null);
        Assert.Equal(3L, nonogram.Total);
        Assert.Equal(1L, nonogram.ExistingRatings);
        Assert.Equal(2L, nonogram.MissingRatings);
        Assert.Equal(1L, nonogram.Pending);
        Assert.Equal(1L, nonogram.Unique);
        Assert.Equal(1L, nonogram.Timeout);
        Assert.Equal(1L, nonogram.Retrying);
        Assert.Equal(1L, nonogram.CheckedLastHour);
        Assert.Equal(nonogram with { Source = "webpbn" }, Assert.Single(rows, row => row.Game == "nonogram" && row.Source is not null));
        Assert.Equal(1L, Assert.Single(rows, row => row.Game == "link-a-pix" && row.Source is null).Total);
        Assert.Equal(2, rows.Count(row => row.Game == "link-a-pix" && row.Source is not null));
        Assert.All(rows.Where(row => row.Game == "link-a-pix"), row => Assert.Equal(1L, row.Total));

        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected source request."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var http = app.GetTestClient();
        using var response = await http.GetAsync("/api/v2/dashboard/solvability");
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.True(response.Headers.CacheControl?.NoStore);
        var data = await response.Content.ReadFromJsonAsync<JsonElement>();
        Assert.False(data.GetProperty("enabled").GetBoolean()); // tests disable background refresh
        Assert.Equal(5, data.GetProperty("rows").GetArrayLength());
        Assert.False(data.GetProperty("rows")[0].TryGetProperty("definition", out _));
    }

}
