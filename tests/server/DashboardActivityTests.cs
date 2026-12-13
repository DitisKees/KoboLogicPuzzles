using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Data.Sqlite;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class DashboardActivityTests
{
    [Fact]
    public async Task ArrivalsUseRecordedDatesAndLocalCalendarDaysWithoutRecountingRefreshes()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(1), TestData.Summary(2), TestData.Summary(3)]);
        using (var connection = new SqliteConnection("Data Source=" + database.Path))
        {
            connection.Open();
            using var command = connection.CreateCommand();
            // The first event is already tomorrow in Amsterdam; an undated
            // pre-migration entry must never get assigned a fabricated date.
            command.CommandText = """
                UPDATE catalog_arrivals SET first_seen = unixepoch('2026-12-10 23:30:00') WHERE puzzle_id = 'nonogram-webpbn-1';
                UPDATE catalog_arrivals SET first_seen = NULL WHERE puzzle_id = 'nonogram-webpbn-2';
                UPDATE catalog_arrivals SET first_seen = unixepoch('2026-12-10 20:00:00') WHERE puzzle_id = 'nonogram-webpbn-3';
                """;
            command.ExecuteNonQuery();
        }
        database.SeedCatalog([TestData.Summary(1), TestData.Summary(2), TestData.Summary(3)]);
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        await using var app = ApiTests.CreateApp(database, source);
        await app.StartAsync();
        using var http = app.GetTestClient();
        using var response = await http.GetAsync("/api/v2/dashboard/activity?from=2026-12-10&to=2026-12-11&timeZone=Europe%2FAmsterdam");
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        Assert.True(response.Headers.CacheControl?.NoStore);
        var activity = await response.Content.ReadFromJsonAsync<JsonElement>();
        var days = activity.GetProperty("days").EnumerateArray().ToArray();
        Assert.Equal(2, days.Length);
        Assert.Equal("2026-12-11", days[0].GetProperty("day").GetString());
        Assert.Equal("2026-12-10", days[1].GetProperty("day").GetString());
        Assert.All(days, row => Assert.Equal(1, row.GetProperty("count").GetInt32()));
        Assert.All(days, row => Assert.Equal("webpbn", row.GetProperty("source").GetString()));

        var detail = await http.GetFromJsonAsync<JsonElement>("/api/v2/dashboard/activity/puzzles?day=2026-12-11&timeZone=Europe%2FAmsterdam&game=nonogram&source=webpbn&kind=collection");
        var puzzle = Assert.Single(detail.GetProperty("puzzles").EnumerateArray());
        Assert.Equal("nonogram-webpbn-1", puzzle.GetProperty("id").GetString());
        Assert.False(puzzle.TryGetProperty("solution", out _));
        Assert.False(puzzle.TryGetProperty("definition", out _));
        Assert.Equal(JsonValueKind.Null, detail.GetProperty("next").ValueKind);
        Assert.Equal(HttpStatusCode.BadRequest, (await http.GetAsync("/api/v2/dashboard/activity?from=2025-01-01&to=2026-12-31")).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await http.GetAsync("/api/v2/dashboard/activity?from=2026-12-10&to=2026-12-11&timeZone=invalid")).StatusCode);
    }
}
