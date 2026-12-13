using System.Text.Json;
using System.Net.Http.Json;
using Microsoft.AspNetCore.TestHost;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class DuplicateDashboardTests
{
    [Fact]
    public void UnknownBoardsBecomeComparableWithoutInflatingDiscoveries()
    {
        using var db = new TestDatabase();
        db.SeedCatalog([TestData.Summary(12), TestData.Summary(13), TestData.Summary(14)]);
        Assert.Empty(db.Store.ReadDuplicateGroups("nonogram",null,null,null,true,false,null,null,25));
        db.Store.CachePuzzle(TestData.Puzzle(12));
        db.Store.CachePuzzle(TestData.Puzzle(13));
        db.Store.CachePuzzle(TestData.Puzzle(13));
        var group = Assert.Single(db.Store.ReadDuplicateGroups("nonogram",null,null,null,true,false,null,null,25));
        Assert.Equal(2,group.Entries);
        Assert.Equal(1,group.Sources);
        Assert.Equal(2,db.Store.ReadDuplicateMembers(group.Game,group.Key,true,false,0,50).Count);
        var day = DateOnly.FromDateTime(DateTime.UtcNow);
        var history=Assert.Single(db.Store.ReadDuplicateDays(day,day,TimeZoneInfo.Utc,"nonogram",null));
        Assert.Equal(1,history.Unique);
        Assert.Equal(1,history.Duplicates);
        db.SeedCatalog([]);
        Assert.Empty(db.Store.ReadDuplicateGroups("nonogram",null,null,null,false,false,null,null,25));
        Assert.Single(db.Store.ReadDuplicateGroups("nonogram",null,null,null,true,false,null,null,25));
    }

    [Fact]
    public void RotationIsInformationalAndExactKeysStaySeparate()
    {
        using var db = new TestDatabase();
        db.SeedCatalog([TestData.Summary(12),TestData.Summary(13,2,3)]);
        var original=TestData.Puzzle(12);
        var rotated = original with {Id=13,Width=2,Height=3,RowClues=original.ColumnClues,ColumnClues=original.RowClues};
        db.Store.CachePuzzle(original);
        db.Store.CachePuzzle(rotated);
        Assert.Empty(db.Store.ReadDuplicateGroups("nonogram",null,null,null,true,false,null,null,25));
        var group=Assert.Single(db.Store.ReadDuplicateGroups("nonogram",null,null,null,true,true,null,null,25));
        Assert.Equal(2,group.ExactVariants);
        Assert.NotEqual(db.Store.FindPuzzle(12)!.Id,db.Store.FindPuzzle(13)!.Id);
    }

    [Fact]
    public void RejectedImportRetainsOtherPublisherOnlyOnce()
    {
        using var db=new TestDatabase();
        var board=TestData.Puzzle(12);
        var id=ProgressIdentity.Nonogram(board.Width,board.Height,board.RowClues,board.ColumnClues);
        var first=new NonogramPuzzleDefinition(id,board.Width,board.Height,"First","A",board.RowClues,board.ColumnClues,null,
            new(null,null,null,"janko","Janko","collection","123","https://example.test/1"));
        Assert.True(db.Store.SaveCollectionNonogram(first));
        var second=first with {Title="Second",Metadata=first.Metadata! with {Source="graycell",SourceId="456",SourceUrl="https://example.test/2"}};
        Assert.False(db.Store.SaveCollectionNonogram(second));
        Assert.False(db.Store.SaveCollectionNonogram(second));
        Assert.False(db.Store.SaveCollectionNonogram(first));
        var group=Assert.Single(db.Store.ReadDuplicateGroups("nonogram","janko","graycell",null,true,false,null,null,25));
        var members=db.Store.ReadDuplicateMembers(group.Game,group.Key,true,false,0,50);
        Assert.Equal(2,members.Count);
        Assert.Contains(members,m=>m.Source=="graycell" && m.SourceId=="456" && m.Title=="Second" && m.Url=="https://example.test/2");
        Assert.Contains(members,m=>m.Source=="janko" && m.SourceId=="123");
        Assert.Equal("First",db.Store.FindCollectionNonogram(id)!.Title);
    }

    [Fact]
    public async Task DashboardCountsAndSourcePairAreDeduplicated()
    {
        using var db=new TestDatabase();
        CatalogDeduplicationTests.SaveMosaics(db.Store);
        using var source=TestData.Source(_=>throw new InvalidOperationException("Unexpected upstream request"));
        await using var app=ApiTests.CreateApp(db,source);
        await app.StartAsync();
        using var http=app.GetTestClient();
        var data=await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard/duplicates?game=fill-a-pix");
        var game=Assert.Single(data.GetProperty("games").EnumerateArray());
        Assert.Equal(3,game.GetProperty("entries").GetInt32());
        Assert.Equal(2,game.GetProperty("unique").GetInt32());
        Assert.Equal(1,game.GetProperty("duplicateEntries").GetInt32());
        Assert.Equal(1,Assert.Single(data.GetProperty("overlaps").EnumerateArray()).GetProperty("shared").GetInt32());
    }
}
