using KoboLogicPuzzles.Server.Galaxies;
using Microsoft.Data.Sqlite;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class StorageInitializationTests
{
    [Fact]
    public async Task ConcurrentStartupCreatesCurrentSchema()
    {
        using var database = new TestDatabase(initialize: false);

        await Task.WhenAll(Task.Run(database.Store.Initialize), Task.Run(new PuzzleStore(database.Path).Initialize));

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Empty(database.Store.RestoreProgress());
        Assert.Empty(database.Store.RestoreHashiProgress());
    }

    [Fact]
    public void SchemaOneIsUpgradedWithoutLosingExistingPuzzles()
    {
        using var database = new TestDatabase();
        database.Store.CachePuzzle(TestData.Puzzle(12));
        Downgrade(database.Path, RemoveProgressSync + """
            DROP TABLE fill_a_pix_progress;
            DROP TABLE fill_a_pix_puzzles;
            DROP TABLE fill_a_pix_refresh;
            DROP TABLE slitherlink_progress;
            DROP TABLE slitherlink_puzzles;
            DROP TABLE slitherlink_collection_refresh;
            DROP TABLE nurikabe_progress;
            DROP TABLE nurikabe_puzzles;
            DROP TABLE nurikabe_collection_refresh;
            DROP TABLE nonogram_collection_progress;
            DROP TABLE nonogram_collection_puzzles;
            DROP TABLE extra_collection_refresh;
            """ + RemoveRecentSchemas + "PRAGMA user_version = 1;");

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(12, database.Store.FindPuzzle(12)!.Id);
        Assert.Empty(database.Store.RestoreGameProgress(PuzzleGame.FillAPix));
    }

    [Fact]
    public void SchemaTwoMigrationKeepsFillAPixData()
    {
        using var database = new TestDatabase();
        Downgrade(database.Path, RemoveProgressSync + RemoveContentKeys + """
            UPDATE fill_a_pix_refresh SET revision = 7 WHERE source = 'grandgames';
            DROP TABLE slitherlink_progress;
            DROP TABLE slitherlink_puzzles;
            DROP TABLE slitherlink_collection_refresh;
            DROP TABLE nurikabe_progress;
            DROP TABLE nurikabe_puzzles;
            DROP TABLE nurikabe_collection_refresh;
            DROP TABLE nonogram_collection_progress;
            DROP TABLE nonogram_collection_puzzles;
            DROP TABLE extra_collection_refresh;
            """ + RemoveRecentSchemas + "PRAGMA user_version = 2;");
        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(7L, Execute(database.Path, "SELECT revision FROM fill_a_pix_refresh WHERE source = 'grandgames'"));
        Assert.Empty(database.Store.RestoreGameProgress(PuzzleGame.Slitherlink));
    }

    [Fact]
    public void SchemaThreeMigrationKeepsSlitherlinkPuzzles()
    {
        using var database = new TestDatabase();
        var puzzle = NativeLoopBoard.Square([[4]]).ToDefinition(1, 1, new("square", "example", "Example", 0))
            with { Solution = "####" };
        Assert.True(database.Store.SaveSlitherlink(puzzle));
        Downgrade(database.Path, RemoveProgressSync + RemoveContentKeys + """
            DROP TABLE slitherlink_collection_refresh;
            DROP TABLE nurikabe_progress;
            DROP TABLE nurikabe_puzzles;
            DROP TABLE nurikabe_collection_refresh;
            DROP TABLE nonogram_collection_progress;
            DROP TABLE nonogram_collection_puzzles;
            DROP TABLE extra_collection_refresh;
            """ + RemoveRecentSchemas + "PRAGMA user_version = 3;");

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal("####", database.Store.FindSlitherlink(puzzle.Id)!.Solution);
        Assert.Null(database.Store.GetSlitherlinkCollectionRefreshState(SlitherlinkCollectionRefresh.PuzzleKit));
    }

    [Fact]
    public void SchemaSixMigrationKeepsCollectionData()
    {
        using var database = new TestDatabase();
        Downgrade(database.Path, RemoveProgressSync + RemoveContentKeys + """
            INSERT INTO extra_collection_refresh VALUES ('fixture', 17, 42);
            """ + RemoveRecentSchemas + "PRAGMA user_version = 6;");

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(17L, Execute(database.Path, "SELECT cursor FROM extra_collection_refresh WHERE resource = 'fixture'"));
        Assert.Empty(database.Store.RestoreGameProgress(PuzzleGame.Galaxies));
    }

    [Fact]
    public void SchemaSevenMigrationKeepsGalaxiesAndAddsPlacementStorage()
    {
        using var database = new TestDatabase();
        var board = new GalaxiesBoard(2, 1, [new(2, 1, false)]);
        var hash = board.ContentHash();
        var id = PuzzleId.FromGalaxies(hash).Value;
        var metadata = new GalaxiesMetadata("fixture", "Fixture", "collection", "1", "https://example.test/",
            "CC0", "https://creativecommons.org/publicdomain/zero/1.0/", "1", hash, "easy", "basic_logic", false);
        Assert.True(database.Store.SaveGalaxies(new(id, 2, 1, board.Centers, "Fixture", "Author", metadata, "x")));
        Downgrade(database.Path, RemoveProgressSync + RemoveContentKeys + """
            DROP TABLE placement_progress;
            DROP TABLE placement_puzzles;
            DROP TABLE placement_collection_refresh;
            DROP TABLE link_a_pix_progress;
            DROP TABLE link_a_pix_puzzles;
            DROP TABLE link_a_pix_refresh;
            PRAGMA user_version = 7;
            """);

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal("x", database.Store.FindGalaxies(id)!.Solution);
        Assert.Empty(database.Store.RestoreGameProgress(PuzzleGame.Tents));
    }

    [Fact]
    public void SchemaNineMigrationGroupsExistingBoardsAndRetainsTheirPublisherIds()
    {
        using var database = new TestDatabase();
        var (loopId, loopAlias, _, _) = CatalogDeduplicationTests.SaveSlitherlinks(database.Store);
        var (fillId, fillAlias, _, _) = CatalogDeduplicationTests.SaveMosaics(database.Store);
        Downgrade(database.Path, RemoveProgressSync + RemoveContentKeys + $"""
            INSERT INTO slitherlink_progress VALUES ('{loopId}', '####', 1, '2026-01-01T00:00:00Z');
            INSERT INTO fill_a_pix_progress VALUES ('{fillId}', '#xxx', 1, '2026-01-01T00:00:00Z');
            PRAGMA user_version = 9;
            """);
        Assert.Equal(0L, Execute(database.Path, "SELECT count(*) FROM pragma_table_info('slitherlink_puzzles') WHERE name = 'content_key'"));
        using var beforeUpgrade = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = database.Path, ForeignKeys = true }.ToString());
        SqliteConnection.ClearPool(beforeUpgrade);

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        var loop = PuzzleFilter.Parse("slitherlink", null, null, null, null, source: "graycell")!;
        var fill = PuzzleFilter.Parse("fill-a-pix", null, null, null, null, source: "graycell")!;
        Assert.Contains(database.Store.ListSlitherlinkCatalog(loop, null, 10, false), puzzle => puzzle.Id == loopAlias && puzzle.Status == "solved");
        Assert.Contains(database.Store.ListFillAPixCatalog(fill, null, 10, false), puzzle => puzzle.Id == fillAlias && puzzle.Status == "solved");
        Assert.Equal(loopId, Assert.Single(database.Store.RestoreGameProgress(PuzzleGame.Slitherlink)).Puzzle.Id);
        Assert.Equal(fillId, Assert.Single(database.Store.RestoreGameProgress(PuzzleGame.FillAPix)).Puzzle.Id);
    }

    [Fact]
    public void SchemaTenMigrationUsesNewestAliasAndRetainsBothOriginalBackups()
    {
        using var database = new TestDatabase();
        var (original, alias, _, marks) = CatalogDeduplicationTests.SaveMosaics(database.Store);
        Downgrade(database.Path, RemoveProgressSync + $"""
            INSERT INTO fill_a_pix_progress VALUES ('{original}', '{marks}', 1, '2026-01-01T10:00:00+00:00');
            INSERT INTO fill_a_pix_progress VALUES ('{alias}', '....', 0, '2026-01-01T11:00:00+00:00');
            PRAGMA user_version = 10;
            """);
        using var beforeUpgrade = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = database.Path, ForeignKeys = true }.ToString());
        SqliteConnection.ClearPool(beforeUpgrade);

        database.Store.Initialize();

        var index = Assert.Single(database.Store.ReadProgressIndex());
        Assert.Equal(alias, index.PuzzleId);
        Assert.Equal(2, database.Store.RestoreGameProgress(PuzzleGame.FillAPix).Count);
        Assert.True(PuzzleId.TryParse(original, out var originalId));
        var progress = Assert.Single(database.Store.ReadSyncProgress([originalId])).Progress!;
        Assert.Equal(index.Revision, progress.Revision);
        Assert.Equal("....", progress.Marks.GetString());
    }

    [Fact]
    public void SchemaElevenMigrationKeepsProgressRevisions()
    {
        using var database = new TestDatabase();
        var puzzle = TestData.Puzzle(12);
        database.Store.CachePuzzle(puzzle);
        var id = PuzzleId.FromWebPbn(12);
        database.Store.CommitProgressSync([new(id, "#x....", false, null)], DateTimeOffset.UtcNow, default);
        var entry = Assert.Single(database.Store.ReadProgressIndex());
        Downgrade(database.Path, RemoveImportedGrids + "PRAGMA user_version = 11");

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(entry, Assert.Single(database.Store.ReadProgressIndex()));
        Assert.Empty(database.Store.RestoreGameProgress(PuzzleGame.Shikaku));
    }

    [Theory]
    [InlineData(0, 1796123044, 0, 1796123044)]
    [InlineData(5, 0, 5, 0)]
    [InlineData(1796123044, 2, 2, 1796123044)]
    public void SchemaTwelveMigrationRestoresNurikabeRefreshAndPreservesPuzzleTeamState(
        long storedTime, int storedIndex, int index, long time)
    {
        using var database = new TestDatabase();
        Downgrade(database.Path, RemoveTitleTranslations + FormattableString.Invariant($"""
            DROP TABLE refresh_activity;
            ALTER TABLE puzzle_team_refresh DROP COLUMN checked_at;
            INSERT INTO puzzle_team_refresh VALUES ('shikaku-daily', 1796123044, 'verified');
            INSERT INTO nurikabe_collection_refresh VALUES ('janko', {storedTime}, {storedIndex});
            PRAGMA user_version = 12;
            """));

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal((index, time), database.Store.GetNurikabeRefresh());
        Assert.Equal((1796123044L, "verified", 0L), database.Store.ReadPuzzleTeamRefresh("shikaku-daily"));
    }

    [Fact]
    public void SchemaThirteenMigrationKeepsCatalogCheckpoints()
    {
        using var database = new TestDatabase();
        database.Store.SaveSlitherlinkCollectionRefreshState("krazydad/altair", DateTimeOffset.FromUnixTimeSeconds(42), "checkpoint");
        Downgrade(database.Path, RemoveTitleTranslations + "DROP TABLE refresh_activity; PRAGMA user_version = 13;");

        database.Store.Initialize();

        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal("checkpoint", database.Store.GetSlitherlinkCollectionRefreshState("krazydad/altair")!.Version);
        Assert.Null(database.Store.ReadRefreshAttempt("slitherlink/krazydad/"));
    }

    [Fact]
    public void SchemaFourteenMigrationPreservesProgressAndBackfillsTitles()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(12) with { Title = "Снег" }]);
        database.Store.CachePuzzle(TestData.Puzzle(12) with { Title = "Снег" });
        var id = PuzzleId.FromWebPbn(12);
        database.Store.CommitProgressSync([new(id, "#x....", false, null)], DateTimeOffset.UtcNow, default);
        var saved = Assert.Single(database.Store.ReadProgressIndex());
        Downgrade(database.Path, RemoveTitleTranslations + "PRAGMA user_version = 14;");

        database.Store.Initialize();
        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(saved, Assert.Single(database.Store.ReadProgressIndex()));
        database.Store.EnqueueTitleTranslations(["en", "nl"]);
        Assert.Equal(2, database.Store.PendingTitleTranslations(["en", "nl"], DateTimeOffset.UtcNow, 10).Count);
    }

    [Fact]
    public void SchemaFifteenMigrationBackfillsOldEntriesAndRetainsFirstArrivalOnRefresh()
    {
        using var database = new TestDatabase();
        database.SeedCatalog([TestData.Summary(12), TestData.Summary(13)]);
        Downgrade(database.Path, RemoveCatalogArrivals + "PRAGMA user_version = 15;");
        database.Store.Initialize();
        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(2L, Execute(database.Path, "SELECT count(*) FROM catalog_arrivals WHERE first_seen IS NULL"));
        var sequence = Execute(database.Path, "SELECT sequence FROM catalog_arrivals WHERE puzzle_id = 'nonogram-webpbn-12'");
        database.SeedCatalog([TestData.Summary(14), TestData.Summary(13), TestData.Summary(12)]);
        Assert.Equal(sequence, Execute(database.Path, "SELECT sequence FROM catalog_arrivals WHERE puzzle_id = 'nonogram-webpbn-12'"));
        Assert.Equal(1L, Execute(database.Path, "SELECT count(*) FROM catalog_arrivals WHERE first_seen IS NOT NULL"));
        database.SeedCatalog([TestData.Summary(12)]);
        database.SeedCatalog([TestData.Summary(12), TestData.Summary(14)]);
        Assert.Equal(3L, Execute(database.Path, "SELECT count(*) FROM catalog_arrivals"));
    }

    [Fact]
    public void SchemaNineteenPreservesPreviousProofResultsWhenAddingRatingProvenance()
    {
        using var database = new TestDatabase();
        database.Store.CachePuzzle(TestData.Puzzle(12));
        database.Store.SaveSolvability(PuzzleId.FromWebPbn(12), new("unique", "basic_logic", 1), DateTimeOffset.UtcNow, null);
        // Simulate reopening a database created by the previous version, not
        // reusing a native connection that has cached the newer table schema.
        using (var fixture = new SqliteConnection(new SqliteConnectionStringBuilder
               { DataSource = database.Path, Pooling = false }.ToString()))
        {
            fixture.Open();
            using var command = fixture.CreateCommand();
            command.CommandText = "ALTER TABLE solvability_analysis DROP COLUMN applied; PRAGMA user_version = 19;";
            command.ExecuteNonQuery();
            command.CommandText = "SELECT count(*) FROM pragma_table_info('solvability_analysis') WHERE name = 'applied'";
            Assert.Equal(0L, command.ExecuteScalar());
            command.CommandText = "PRAGMA user_version";
            Assert.Equal(19L, command.ExecuteScalar());
        }
        using var beforeUpgrade = new SqliteConnection(new SqliteConnectionStringBuilder
            { DataSource = database.Path, ForeignKeys = true }.ToString());
        SqliteConnection.ClearPool(beforeUpgrade);

        database.Store.Initialize();
        database.Store.Initialize(); // Reopening the upgraded schema is a no-op.
        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(1L, Execute(database.Path, "SELECT count(*) FROM pragma_table_info('solvability_analysis') WHERE name = 'applied'"));
        Assert.Equal("unique", Execute(database.Path, "SELECT status FROM solvability_analysis"));
        Assert.Equal("basic_logic", Execute(database.Path, "SELECT rating FROM solvability_analysis"));
        Assert.Equal(0L, Execute(database.Path, "SELECT applied FROM solvability_analysis"));
        Assert.Equal(1, database.Store.FindPuzzle(12)!.Metadata!.Solvability);
    }

    [Fact]
    public void SchemaTwentyAddsPdfQueueWithoutChangingExistingCatalog()
    {
        using var database = new TestDatabase();
        database.Store.CachePuzzle(TestData.Puzzle(12));
        Downgrade(database.Path, "DROP TABLE logigram_pdf_jobs; PRAGMA user_version = 20;");
        database.Store.Initialize();
        Assert.Equal(21L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(12, database.Store.FindPuzzle(12)!.Id);
        Assert.Equal((0, 0, 0), database.Store.LogigramPdfProgress("puzzlebaron", 0));
    }

    [Fact]
    public void UnversionedDatabaseWithDataIsRejected()
    {
        using var database = new TestDatabase(initialize: false);
        Execute(database.Path, "CREATE TABLE entries (value INTEGER); INSERT INTO entries VALUES (42);");

        Assert.Throws<InvalidOperationException>(database.Store.Initialize);

        Assert.Equal(0L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(42L, Execute(database.Path, "SELECT value FROM entries"));
        Assert.Equal(1L, Execute(database.Path, "SELECT count(*) FROM sqlite_schema"));
    }

    [Fact]
    public void NewerDatabaseVersionFailsBeforeCreatingTables()
    {
        using var database = new TestDatabase(initialize: false);
        Execute(database.Path, "PRAGMA user_version = 99");

        Assert.Throws<InvalidOperationException>(database.Store.Initialize);

        Assert.Equal(99L, Execute(database.Path, "PRAGMA user_version"));
        Assert.Equal(0L, Execute(database.Path, "SELECT count(*) FROM sqlite_schema"));
    }

    private const string RemoveCatalogArrivals = """
        DROP TRIGGER catalog_arrival_catalog;
        DROP TRIGGER catalog_arrival_nonogram_collection_puzzles;
        DROP TRIGGER catalog_arrival_hashi_puzzles;
        DROP TRIGGER catalog_arrival_fill_a_pix_puzzles;
        DROP TRIGGER catalog_arrival_slitherlink_puzzles;
        DROP TRIGGER catalog_arrival_nurikabe_puzzles;
        DROP TRIGGER catalog_arrival_galaxies_puzzles;
        DROP TRIGGER catalog_arrival_placement_puzzles;
        DROP TRIGGER catalog_arrival_link_a_pix_puzzles;
        DROP TRIGGER catalog_arrival_imported_grid_puzzles;
        DROP TABLE catalog_arrivals;
        """;

    private const string RemoveTitleTranslations = RemoveCatalogArrivals + """
        DROP VIEW puzzle_titles;
        DROP INDEX title_lookup_webpbn;
        DROP INDEX title_lookup_hashi;
        DROP TABLE title_translations;
        """;

    private const string RemoveImportedGrids = RemoveTitleTranslations + """
        DROP TABLE refresh_activity;
        DROP TABLE imported_grid_progress;
        DROP TABLE imported_grid_puzzles;
        DROP TABLE puzzle_team_refresh;
        """;

    private const string RemoveProgressSync = RemoveImportedGrids + """
        DROP TABLE progress_revisions;
        DROP INDEX puzzles_progress_key;
        ALTER TABLE puzzles DROP COLUMN progress_key;
        """;

    private const string RemoveRecentSchemas = """
        DROP TABLE galaxies_progress;
        DROP TABLE galaxies_puzzles;
        DROP TABLE galaxies_collection_refresh;
        DROP TABLE placement_progress;
        DROP TABLE placement_puzzles;
        DROP TABLE placement_collection_refresh;
        DROP TABLE link_a_pix_progress;
        DROP TABLE link_a_pix_puzzles;
        DROP TABLE link_a_pix_refresh;
        """;

    private const string RemoveContentKeys = """
        DROP INDEX fill_a_pix_content_key;
        DROP INDEX slitherlink_content_key;
        ALTER TABLE fill_a_pix_puzzles DROP COLUMN content_key;
        ALTER TABLE slitherlink_puzzles DROP COLUMN content_key;
        """;

    // Only migration fixtures downgrade an initialized schema. Ordinary SQL setup,
    // including the future-version rejection test, must work on an empty database.
    private static void Downgrade(string path, string sql)
    {
        using var connection = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = path }.ToString());
        connection.Open();
        using var command = connection.CreateCommand();
        command.CommandText = "SELECT name FROM sqlite_master WHERE type='trigger' AND (name LIKE 'history_%' OR name LIKE 'duplicate_%')";
        var names = new List<string>();
        using (var reader = command.ExecuteReader())
            while (reader.Read()) names.Add(reader.GetString(0));
        foreach (var name in names)
        {
            command.CommandText = $"DROP TRIGGER {name}";
            command.ExecuteNonQuery();
        }
        command.CommandText = """
            DROP TABLE solvability_analysis;
            DROP INDEX solvability_cached_webpbn;
            DROP VIEW duplicate_members;
            DROP TABLE duplicate_discoveries;
            DROP TABLE duplicate_publication_metadata;
            DROP TABLE duplicate_boards;
            DROP TABLE catalog_source_events;
            DROP TABLE catalog_source_state;
            DROP TABLE refresh_attempt_history;
            ALTER TABLE catalog DROP COLUMN active;
            ALTER TABLE catalog DROP COLUMN seen_revision;
            """;
        command.ExecuteNonQuery();
        command.CommandText = sql;
        command.ExecuteNonQuery();
    }

    private static object? Execute(string path, string sql)
    {
        using var connection = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = path }.ToString());
        connection.Open();
        using var command = connection.CreateCommand();
        command.CommandText = sql;
        return command.ExecuteScalar();
    }
}
