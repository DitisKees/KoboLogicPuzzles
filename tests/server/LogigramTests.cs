using KoboLogicPuzzles.Server.ImportedGrids;
using System.Text.Json;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class LogigramTests
{
    private static GridAttribution Source(string slug = "logiquiz") =>
        new(slug, slug, "one", "https://example.test/one", "Example", "collection");

    [Fact]
    public void CompletePublisherAnswerAndClueFlagsAreRequired()
    {
        LogigramCategory[] categories = [new("Person", ["A", "B"]), new("Fruit", ["Pear", "Plum"]), new("Color", ["Blue", "Red"])];
        string[][] answer = [["A", "B"], ["Plum", "Pear"], ["Blue", "Red"]];
        var puzzle = LogigramDefinition.Create("Example", "", ["A has plum.", "B likes red."], categories, answer, "en", "easy", Source());
        Assert.Equal("x++x+xx+x++x", puzzle.Solution);
        Assert.True(puzzle.ValidMarks("............00", false));
        Assert.False(puzzle.ValidMarks("............00", true));
        Assert.True(puzzle.ValidMarks(puzzle.Solution! + "10", true));
        Assert.False(puzzle.ValidMarks(puzzle.Solution! + "1x", true));
        Assert.False(puzzle.ValidMarks("++++++++++++00", true));
        Assert.Throws<InvalidDataException>(() => LogigramDefinition.Create("Bad", "", ["A has plum."], categories,
            [["A", "B"], ["Plum", "Plum"], ["Blue", "Red"]], "en", "easy", Source()));
    }

    [Fact]
    public void IdentityIgnoresPresentationOrderingAndMergesAttributions()
    {
        var a = LogigramDefinition.Create("Title A", "Story", ["One", "Two"], [new("Person", ["A", "B"]), new("Fruit", ["Plum", "Pear"])],
            [["A", "B"], ["Plum", "Pear"]], "en", "easy", Source());
        var b = LogigramDefinition.Create("Title B", " story ", ["two", "one"], [new("Fruit", ["Pear", "Plum"]), new("Person", ["B", "A"])],
            [["Pear", "Plum"], ["B", "A"]], "en", "hard", Source("logicdogs"));
        Assert.Equal(a.Id,b.Id);
        using var db = new TestDatabase();
        Assert.True(db.Store.SaveImportedGrid(a));
        Assert.False(db.Store.SaveImportedGrid(b));
        var stored = Assert.IsType<LogigramDefinition>(db.Store.FindImportedGrid(a.Id));
        Assert.Equal(2,stored.Metadata.Attributions.Count);
        Assert.Equal(a.Solution,stored.Solution);
        Assert.Equal(a.Hints,stored.Hints);
        var filter = PuzzleFilter.Parse("logicgrid", 2, 2, "easy", null, variant: "en")!;
        Assert.Single(db.Store.ListImportedGrids(filter,null,10,false));
        Assert.Empty(db.Store.ListImportedGrids(filter with { LogigramLanguages = ["nl"] },null,10,false));
        Assert.True(PuzzleId.TryParse(a.Id,out var id));
        Assert.Equal(PuzzleGame.Logicgrid,id!.Game);
        var json = JsonSerializer.Serialize<GamePuzzleDefinition>(stored,JsonSerializerOptions.Web);
        Assert.IsType<LogigramDefinition>(JsonSerializer.Deserialize<GamePuzzleDefinition>(json,JsonSerializerOptions.Web));
    }

    [Fact]
    public void LogiquizDataIsParsedWithoutExecutingJavascript()
    {
        const string literal = """
            /* leading comment */ window.LOGIQUIZ_DATA = {
              1: {puzzles: [{title:"Example: one", story:"A story", categories:[
                {key:"person",label:"Person",values:["A","B"]},
                {key:"fruit",label:"Fruit",values:["Pear","Plum"]},
              ], clues:["A has plum."], solution:{"A":{fruit:"Plum"},"B":{fruit:"Pear"}}}]}
            };
            """;
        var puzzle = Assert.Single(LogigramCollections.ParseLogiquiz(literal));
        Assert.Equal("x++x",puzzle.Solution);
        Assert.Equal("nl",puzzle.Metadata.Language);
        Assert.ThrowsAny<JsonException>(() => LogigramCollections.ParseLogiquiz(literal.Replace("};","}; alert(1);")));
    }
}
