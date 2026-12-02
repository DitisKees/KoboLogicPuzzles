using Microsoft.Extensions.Configuration;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class RefreshActivityTests
{
    [Fact]
    public void FailedAttemptSurvivesRestartAndKeepsPreviousSuccess()
    {
        using var database = new TestDatabase();
        var config = new ConfigurationBuilder().Build();
        var tracker = new RefreshActivity(database.Store, config, TimeProvider.System);
        tracker.Begin("slitherlink", "krazydad");
        tracker.Finish("slitherlink", "krazydad", successful: true);
        var success = tracker.Read("slitherlink", "krazydad")!.SuccessfulAt;
        tracker.Begin("slitherlink", "krazydad");
        tracker.Plan("slitherlink", "krazydad", 10);
        tracker.Progress("slitherlink", "krazydad", added: 2, rejected: 1, position: "Altair");
        tracker.Fail("slitherlink", "krazydad", new HttpRequestException("Connection failed."), TimeSpan.FromHours(1));
        var restarted = new RefreshActivity(database.Store, config, TimeProvider.System);
        var state = restarted.Read("slitherlink", "krazydad")!;
        Assert.Equal("retry scheduled", state.State);
        Assert.Equal(success, state.SuccessfulAt);
        Assert.Equal(3, state.Processed);
        Assert.Equal(10, state.Total);
        Assert.Equal(state, restarted.Snapshot()["slitherlink/krazydad/"]);
        Assert.Equal("Altair", state.Position);
        Assert.Equal("Connection failed.", state.Error);
        Assert.NotNull(state.RetryAt);
        Assert.Null(restarted.Read("nonogram", "krazydad"));
    }

    [Fact]
    public void SourceSwitchDefaultsToEnabledAndUsesPublisherAlias()
    {
        var config = new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string, string?>
        {
            ["CatalogRefresh:Sources:krazydad"] = "false",
            ["CatalogRefresh:Sources:wikimedia-commons"] = "false",
        }).Build();
        Assert.False(RefreshActivity.Allowed(config, "krazydad"));
        Assert.False(RefreshActivity.Allowed(config, "wikimedia-tentaisho"));
        Assert.True(RefreshActivity.Allowed(config, "janko"));
    }

    [Fact]
    public void InterruptedAttemptIsNotReportedAsRunningAfterRestart()
    {
        using var database = new TestDatabase();
        var config = new ConfigurationBuilder().Build();
        var tracker = new RefreshActivity(database.Store, config, TimeProvider.System);
        tracker.Begin("slitherlink", "krazydad");
        Assert.Equal("running", tracker.Read("slitherlink", "krazydad")!.State);
        var restarted = new RefreshActivity(database.Store, config, TimeProvider.System);
        Assert.Equal("interrupted", restarted.Read("slitherlink", "krazydad")!.State);
    }
}
