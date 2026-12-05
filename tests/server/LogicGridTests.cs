using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.GrandGames;
using System.Text.Json;
namespace KoboLogicPuzzles.Server.Tests;

public sealed class LogicGridTests
{
    private static ProofBudget Budget() => new(TimeSpan.FromSeconds(10), default);

    [Fact]
    public void AdditionalPublisherFormats()
    {
        var (akari, lamps) = GrandGamesFormats.LogicBoard(PuzzleGame.Akari,
            new(1, "lightup", 2, 2, "1.0.", P2: "1*0."));
        Assert.Equal([1,-2,0,-2], akari);
        Assert.Equal(".#.x", lamps);
        var (fillomino, regions) = GrandGamesFormats.LogicBoard(PuzzleGame.Fillomino,
            new(2, "fillomino_classic", 2, 2, """[[3,3],[3,""]]""", P2: """[[3,3],[3,1]]"""));
        Assert.Equal([3,3,3,0], fillomino);
        Assert.Equal("3331", regions);
        Assert.Throws<InvalidDataException>(() => GrandGamesFormats.LogicBoard(PuzzleGame.Fillomino,
            new(2, "fillomino_rect", 2, 2, """[[3,3],[3,""]]""")));
        var masyu = KrazyDadFormats.Feeds.Single(f => f.Game == "masyu");
        using var data = JsonDocument.Parse("""{"width":3,"height":3,"puzz":"@O@O_O@O@"}""");
        Assert.Equal(new int?[] {2,1,2,1,0,1,2,1,2}, KrazyDadFormats.Decode(masyu, "3x3_d0", "Easy",
            KrazyDadPosition.First, masyu.Player, data.RootElement).Clues);
        Assert.False(KrazyDadFormats.Supports(masyu,"20x20_d0","Hard"));
        var light = KrazyDadFormats.Feeds.Single(f => f.Game == "akari");
        using var kd = JsonDocument.Parse("""{"width":2,"height":2,"puzz":"1.0.","solved":"0100"}""");
        Assert.Equal(".#.x", KrazyDadFormats.Decode(light, "2x2", "Easy", KrazyDadPosition.First, light.Player, kd.RootElement).Solution);
        Assert.True(MindgamesFillomino.TryRead("0505005" + "A1111A1111A1111A1111A1111", 5, out var givens, out var sizes));
        Assert.Equal(5, givens.Count(c => c == 1));
        Assert.Equal(new string('1',25), sizes);
        Assert.False(MindgamesFillomino.TryRead("0505006" + "A1111A1111A1111A1111A1111",5,out _,out _));
        var entry = new PersonalPuzzle("akari", "1", "https://logic-masters.de/", "Test", "Author",
            PuzzleUrl: "https://puzz.link/p?akari/2/2/55");
        Assert.Equal(new int?[] {0,null,0,null}, PuzzLinkCollection.Decode(entry, PuzzleGame.Akari).Clues);
    }

    [Fact]
    public void LoopsRequireCorrectPearlsAndOneConnectedCycle()
    {
        var masyu = new LogicGrid(PuzzleGame.Masyu, 3, 3, [2,1,2,1,0,1,2,1,2]);
        Assert.True(masyu.ValidMarks("6ac5.53a9", true));
        Assert.False(masyu.ValidMarks("6ac5.53a.", true));
        Assert.Equal(1, masyu.Prove(Budget()).Count);
        var yajilin = new LogicGrid(PuzzleGame.Yajilin, 3, 3, [-1,-1,-1,-1,0,-1,-1,-1,-1]);
        Assert.True(yajilin.ValidMarks("6ac5.53a9", true));
        Assert.False(yajilin.ValidMarks("6ac5#53a9", true));
        Assert.Equal(1, yajilin.Prove(Budget()).Count);
        Assert.False(new LogicGrid(PuzzleGame.Yajilin, 4, 2, [-1,-1,-1,-1,-1,-1,-1,-1]).ValidMarks("6c6c3939", true));
    }
    [Fact]
    public void TapaWraparoundAndConnectivity()
    {
        Assert.Equal(3, LogicGrid.Runs([1,1,0,0,0,0,0,1]));
        Assert.Equal(22, LogicGrid.Runs([1,1,0,1,1,0,0,0]));
        Assert.Equal(8, LogicGrid.Runs([1,1,1,1,1,1,1,1]));
        var tapa = new LogicGrid(PuzzleGame.Tapa, 2, 2, [3,-1,-1,-1]);
        Assert.True(tapa.ValidMarks(".###", true));
        Assert.False(tapa.ValidMarks("####", false));
        Assert.Equal(".###", tapa.Prove(Budget()).Solution);
        Assert.Equal(2, new LogicGrid(PuzzleGame.Tapa,2,2,[1,-1,-1,-1]).Prove(Budget()).Count);
    }
    [Fact]
    public void RoomsAndRegions()
    {
        var heya=new LogicGrid(PuzzleGame.Heyawake,2,2,[2,1001,2001,3001]);
        Assert.True(heya.ValidMarks("#xxx",true));
        Assert.False(heya.ValidMarks("xxxx",true));
        Assert.Equal(1,heya.Prove(Budget()).Count);
        Assert.False(new LogicGrid(PuzzleGame.Heyawake,3,2,[1,1001,2001,1,1001,2001]).ValidMarks("xxxxxx",true));
        var fill=new LogicGrid(PuzzleGame.Fillomino,2,2,[3,3,3,0]);
        Assert.True(fill.ValidMarks("3331",true));
        Assert.True(fill.ValidMarks("333.",false));
        Assert.False(fill.ValidMarks(".33.",false));
        Assert.False(fill.ValidMarks("3333",true));
        Assert.Equal("3331",fill.Prove(Budget()).Solution);
        Assert.Equal(2,new LogicGrid(PuzzleGame.Fillomino,2,2,[0,0,0,0]).Prove(Budget()).Count);
        Assert.Throws<TimeoutException>(() => fill.Prove(new(TimeSpan.Zero,default)));
    }
    [Fact]
    public void SharedEditorDecoders()
    {
        Assert.Equal([2,1,0,2], PuzzLinkCollection.ReadLogic(PuzzleGame.Masyu,2,2,"f9"));
        Assert.Equal([3,-1,-1,-1], PuzzLinkCollection.ReadLogic(PuzzleGame.Tapa,2,2,"3i"));
        Assert.Equal([300,-1,-1,-1], PuzzLinkCollection.ReadLogic(PuzzleGame.Yajilin,2,2,"30c"));
        Assert.Equal([3,3,3,0], PuzzLinkCollection.ReadLogic(PuzzleGame.Fillomino,2,2,"333g"));
        Assert.Equal([2,1001,2001,3001], PuzzLinkCollection.ReadLogic(PuzzleGame.Heyawake,2,2,"oo1000"));
    }
    [Fact]
    public void JankoDecodersNormalizeSymbols()
    {
        var (masyu,loop)=LogicCollection.DecodeJanko(PuzzleGame.Masyu,["b","w","-","b"],["se","sw","ne","nw"],null);
        Assert.Equal([2,1,0,2],masyu); Assert.Equal("6c39",loop);
        var (tapa,shade)=LogicCollection.DecodeJanko(PuzzleGame.Tapa,["12","-","-","-"],["-","x","-","x"],null);
        Assert.Equal([21,-1,-1,-1],tapa);Assert.Equal(".#x#",shade);
        var (yajilin,_) = LogicCollection.DecodeJanko(PuzzleGame.Yajilin,["1w","0e","-","-"],null,null);
        Assert.Equal([301,100,-1,-1],yajilin);
        var (heya,_) = LogicCollection.DecodeJanko(PuzzleGame.Heyawake,["1","-","-","-"],null,["a","a","b","b"]);
        Assert.Equal([2,2,1000,1000],heya);
        var (numbers,answer)=LogicCollection.DecodeJanko(PuzzleGame.Fillomino,["3","3","3","-"],["3","3","3","1"],null);
        Assert.Equal([3,3,3,0],numbers);Assert.Equal("3331",answer);
    }
}
