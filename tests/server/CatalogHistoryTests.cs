using Microsoft.Extensions.Configuration;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class CatalogHistoryTests
{
    [Fact]
    public void CompleteSnapshotsArchiveCachedAndHideUncachedWithoutDoubleCounting()
    {
        using var db = new TestDatabase();
        var store = db.Store;
        db.SeedCatalog([TestData.Summary(12), TestData.Summary(13)]);
        store.CachePuzzle(TestData.Puzzle(12));
        store.SaveProgress([new ProgressUpdate(12, "#x....", false)], DateTimeOffset.UtcNow);
        db.SeedCatalog([TestData.Summary(12), TestData.Summary(13)]);
        Assert.Equal(2, Events(store).Count);
        db.SeedCatalog([]);
        Assert.False(store.IsInCatalog(12));
        Assert.False(store.IsInCatalog(13));
        Assert.True(store.IsArchivedNonogram(12));
        Assert.NotNull(store.FindPuzzle(12));
        Assert.Equal("#x....", Assert.Single(store.RestoreProgress()).Progress.Marks);
        var removed = Events(store).Where(e => e.Event == "removed").ToArray();
        Assert.Equal(2, removed.Length);
        Assert.Equal(0, Assert.Single(removed, e => e.PuzzleId.EndsWith("-12")).CatalogDelta);
        Assert.Equal(-1, Assert.Single(removed, e => e.PuzzleId.EndsWith("-13")).CatalogDelta);
        Assert.Equal(new CatalogAvailability("nonogram", "webpbn", 1, 1), Assert.Single(store.ReadCatalogAvailability()));
        db.SeedCatalog([TestData.Summary(12), TestData.Summary(13)]);
        Assert.Empty(store.ReadCatalogAvailability());
        Assert.Equal(2, Events(store).Count(e => e.Event == "reactivated"));
        Assert.Equal(2, Events(store).Sum(e => e.CatalogDelta));
    }

    [Fact]
    public void DuplicateContentAndReactivationDoNotInflateCatalogGrowth()
    {
        using var db = new TestDatabase();
        CatalogDeduplicationTests.SaveMosaics(db.Store);
        var rows = Events(db.Store);
        Assert.Equal(3, rows.Count);
        Assert.Equal(2, rows.Sum(r => r.CatalogDelta));
        Assert.Single(rows, r => r.Event == "attribution added");
        Assert.Equal(0, db.Store.ReplaceFillAPixCatalog(FillAPixSource.Janko, [], 1, DateTimeOffset.UtcNow, default));
        var removed = Assert.Single(Events(db.Store), r => r.Event == "removed");
        Assert.True(removed.Playable);
        Assert.Equal(0, removed.CatalogDelta);
    }

    [Fact]
    public void RefreshHistoryRetainsCompletedAndInterruptedAttempts()
    {
        using var db = new TestDatabase();
        var tracker = new RefreshActivity(db.Store, new ConfigurationBuilder().Build(), TimeProvider.System);
        tracker.Begin("nonogram", "webpbn");
        tracker.Progress("nonogram", "webpbn", added: 2);
        tracker.Finish("nonogram", "webpbn", successful: true);
        tracker.Begin("nonogram", "webpbn");
        var restarted = new RefreshActivity(db.Store, new ConfigurationBuilder().Build(), TimeProvider.System);
        var history = db.Store.ReadRefreshHistory(0, long.MaxValue, "nonogram", "webpbn", null, null, 50, restarted.Snapshot());
        Assert.Equal(2, history.Count);
        Assert.Equal("interrupted", history[0].Attempt.State);
        Assert.Null(history[0].Attempt.EndedAt);
        Assert.Equal(true, history[1].Attempt.Successful);
        Assert.Equal(2, history[1].Attempt.Added);
        Assert.NotNull(history[1].Attempt.EndedAt);
    }

    private static IReadOnlyList<CatalogHistoryEvent> Events(PuzzleStore store) =>
        store.ReadCatalogHistory(0, long.MaxValue, null, null, null, null, 100);
}
