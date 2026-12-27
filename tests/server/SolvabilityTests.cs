using KoboLogicPuzzles.Server.ImportedGrids;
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
}
