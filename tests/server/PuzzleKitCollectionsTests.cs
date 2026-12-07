using System.Text.Json;
using KoboLogicPuzzles.Server.ImportedGrids;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class PuzzleKitCollectionsTests
{
    [Theory]
    [InlineData(PuzzleGame.Akari, "2 2\n0 x\nx -", "2 2\n0 x\nx o")]
    [InlineData(PuzzleGame.Masyu, "3 3\nb w b\nw - w\nb w b", "3 3\nse ew sw\nns - ns\nne ew nw")]
    [InlineData(PuzzleGame.Tapa, "2 2\n3 -\n- -", "2 2\n- x\nx x")]
    [InlineData(PuzzleGame.Yajilin, "3 3\n- - -\n- 0n -\n- - -", "3 3\nse ew sw\nns - ns\nne ew nw")]
    [InlineData(PuzzleGame.Heyawake, "2 2\n1 0\n0 0\na b\nc d", "2 2\nx -\n- -")]
    [InlineData(PuzzleGame.Fillomino, "2 2\n3 3\n3 -", "2 2\n3 3\n3 1")]
    public void DecodesAndVerifiesAllSixGames(PuzzleGame game, string problem, string solution)
    {
        using var database = new TestDatabase();
        var entry = JsonSerializer.SerializeToElement(new { problem, solution });
        var (width, height, clues, answer) = PuzzleKitCollections.Decode(game, entry);
        var attribution = new GridAttribution("puzzlekit", "PuzzleKit", "fixture", "https://example.test/puzzle", "", "archive");
        Assert.True(ImportedGrid.Store(database.Store, game, width, height, clues, "Fixture", attribution, default, answer));
        var filter = PuzzleFilter.Parse(ImportedGrid.Slug(game), null, null, null, null, source: "puzzlekit")!;
        Assert.Single(database.Store.ListImportedGrids(filter, null, 2, false));
    }

    [Fact]
    public void MissingSolutionIsAllowedButMalformedRowsAreRejected()
    {
        var entry = JsonSerializer.SerializeToElement(new { problem = "2 2\n3 3\n3 -", solution = "" });
        Assert.Null(PuzzleKitCollections.Decode(PuzzleGame.Fillomino, entry).Solution);
        var malformed = JsonSerializer.SerializeToElement(new { problem = "2 2\n3 3\n3", solution = "" });
        Assert.Throws<InvalidDataException>(() => PuzzleKitCollections.Decode(PuzzleGame.Fillomino, malformed));
    }
}
