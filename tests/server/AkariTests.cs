using KoboLogicPuzzles.Server.ImportedGrids;
using Microsoft.Extensions.Configuration;
using System.Text.Json;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class AkariTests
{
    private const int W = Akari.Playable, B = Akari.Wall;
    private static ProofBudget Budget() => new(TimeSpan.FromSeconds(5), default);

    [Fact]
    public void WallsBlockLightAndNumberedWallsCountOnlyAdjacentLamps()
    {
        var board = new Akari(5, 1, [W, W, 0, W, W]);
        Assert.True(board.ValidClues());
        Assert.True(board.ValidMarks("#x.x#", true));
        Assert.True(board.ValidMarks("#...#", true)); // Unmarked but illuminated cells are allowed.
        Assert.False(board.ValidMarks("x#.x#", true)); // Adjacent bulb violates zero clue.
        Assert.False(board.ValidMarks("#x.xx", true)); // Right segment is unlit.
        Assert.False(board.ValidMarks("##.x#", true)); // Lamps illuminate each other.
        Assert.False(board.ValidMarks("#x#x#", false)); // Walls cannot be marked.
        Assert.True(board.ValidMarks("##.x#", false)); // Tentative conflicting moves may be saved.
        var proof = board.Prove(Budget());
        Assert.Equal(1, proof.Count);
        Assert.Equal("#x.x#", proof.Solution);
    }

    [Fact]
    public void CountsUpToTwoAndRejectsImpossibleClues()
    {
        Assert.Equal(2, new Akari(2, 1, [W, W]).Prove(Budget()).Count);
        Assert.Equal(0, new Akari(2, 1, [W, 0]).Prove(Budget()).Count);
        Assert.Equal(0, new Akari(2, 1, [W, 2]).Prove(Budget()).Count);
        Assert.Equal(1, new Akari(3, 1, [W, B, W]).Prove(Budget()).Count);
        Assert.Equal(1, new Akari(2, 1, [W, 1]).Prove(Budget()).Count);
        Assert.False(new Akari(2, 1, [W, -3]).ValidClues());
        Assert.False(new Akari(2, 1, [B, 0]).ValidClues());
        Assert.False(new Akari(2, 1, [W]).ValidClues());
    }

    [Fact]
    public void OrthogonalSegmentsAndCornerCluesAreChecked()
    {
        var board = new Akari(2, 2, [W, W, W, 2]);
        Assert.True(board.ValidMarks("x##.", true));
        Assert.False(board.ValidMarks("#xx.", true));
        var proof = board.Prove(Budget());
        Assert.Equal(1, proof.Count);
        Assert.Equal("x##.", proof.Solution);
    }

    [Fact]
    public void DecodesNativeDescription()
    {
        Assert.Equal([W, W, 0, W, W], AkariGeneration.Decode(5, 1, "b0b"));
        Assert.Equal([W, B, W], AkariGeneration.Decode(3, 1, "aBa"));
        Assert.Throws<InvalidDataException>(() => AkariGeneration.Decode(2, 1, "z"));
        Assert.Throws<InvalidDataException>(() => AkariGeneration.Decode(2, 1, "a"));
        Assert.Throws<InvalidDataException>(() => AkariGeneration.Decode(2, 1, "a5"));
    }

    [Fact]
    public void AllNativeTiersAreSupportedAtEveryGenerationSize()
    {
        foreach (var size in AkariGeneration.Sizes)
        {
            Assert.All(AkariGeneration.Difficulties, level => Assert.True(AkariGeneration.Supported(size, level)));
            Assert.False(AkariGeneration.Supported(size, "expert"));
        }
        Assert.False(AkariGeneration.Supported(20, "hard"));
        Assert.False(AkariGeneration.Supported(55, "hard"));
    }

    [Theory]
    [InlineData(50, "easy", 20)]
    [InlineData(35, "hard", 20)]
    [InlineData(40, "hard", 120)]
    [InlineData(40, "medium", 20)]
    [InlineData(45, "medium", 120)]
    [InlineData(45, "hard", 120)]
    [InlineData(50, "hard", 120)]
    public void ExpensiveBucketsGetLongerCombinedBudget(int size, string difficulty, int expected)
    {
        using var database = new TestDatabase();
        var config = new ConfigurationBuilder().Build();
        var generation = new AkariGeneration(database.Store, config, TimeProvider.System);
        Assert.Equal(expected, generation.TimeoutFor(size, difficulty));
    }

    [Fact]
    public void ConfiguredBudgetsAreBoundedAndExpensiveBudgetNeverShorter()
    {
        using var database = new TestDatabase();
        var config = new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string, string?>
        {
            ["AkariGeneration:TimeoutSeconds"] = "90",
            ["AkariGeneration:ExpensiveTimeoutSeconds"] = "15",
        }).Build();
        var generation = new AkariGeneration(database.Store, config, TimeProvider.System);
        Assert.Equal(90, generation.TimeoutFor(50, "hard"));
        config["AkariGeneration:ExpensiveTimeoutSeconds"] = "240";
        Assert.Equal(240, generation.TimeoutFor(50, "hard"));
        Assert.Equal(90, generation.TimeoutFor(25, "medium"));
        config["AkariGeneration:ExpensiveTimeoutSeconds"] = "9999";
        Assert.Equal(1800, generation.TimeoutFor(50, "hard"));
    }

    [Theory]
    [InlineData(45)]
    [InlineData(50)]
    public void LargeNativeHardFixturePassesExactIndependentVerification(int size)
    {
        using var fixtures = JsonDocument.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "AkariFixtures.json")));
        var fixture = Assert.Single(fixtures.RootElement.EnumerateArray(), row => row.GetProperty("size").GetInt32() == size);
        var clues = AkariGeneration.Decode(size, size, fixture.GetProperty("description").GetString()!);
        var attribution = new GridAttribution(AkariGeneration.Source, AkariGeneration.SourceName,
            $"{AkariGeneration.Version}/{size}/2/2", AkariGeneration.SourceUrl, "Test fixture", "generated", "MIT");
        var verified = ImportedGrid.Verify(PuzzleGame.Akari, size, size, clues, "Hard fixture", attribution,
            new(TimeSpan.FromSeconds(30), default));
        Assert.True(verified.Metadata.Unique);
        Assert.True(verified.ValidMarks(verified.Solution!, complete: true));
    }

    [Fact]
    public void ProofHonorsCancellationAndTimeout()
    {
        var board = new Akari(2, 1, [W, W]);
        Assert.Throws<TimeoutException>(() => board.Prove(new(TimeSpan.Zero, default)));
        Assert.Throws<OperationCanceledException>(() => board.Prove(new(TimeSpan.FromSeconds(1), new CancellationToken(true))));
    }

    [Fact]
    public void LargeForcedBoardIsProvenWithoutSearch()
    {
        const int size = 50;
        var clues = Enumerable.Range(0, size * size)
            .Select(i => (i / size + i % size) % 2 == 0 ? W : B).ToArray();
        var board = new Akari(size, size, clues);
        var proof = board.Prove(Budget());
        Assert.Equal(1, proof.Count);
        Assert.False(proof.Branched);
        Assert.True(board.ValidMarks(proof.Solution!, true));
    }
}
