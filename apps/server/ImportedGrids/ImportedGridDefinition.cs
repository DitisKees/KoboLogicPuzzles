using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace KoboLogicPuzzles.Server.ImportedGrids;

public sealed record GridAttribution(string Source, string SourceName, string SourceId, string SourceUrl,
    string Author, string Cadence, [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? License = null);

public sealed record GridMetadata(string Difficulty, string Solvability, IReadOnlyList<GridAttribution> Attributions,
    bool Unique, string ContentHash, [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Language = null);

public abstract record ImportedGridDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Solution)
    : GamePuzzleDefinition(Id, Width, Height)
{
    internal abstract PuzzleGame Kind { get; }
    internal abstract bool ValidMarks(string marks, bool complete);
}

public sealed record ShikakuDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Shikaku;
    internal override bool ValidMarks(string marks, bool complete) => new Shikaku(Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record ShakashakaDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Shakashaka;
    internal override bool ValidMarks(string marks, bool complete) => new Shakashaka(Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record AkariDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Akari;
    internal override bool ValidMarks(string marks, bool complete) => new Akari(Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record MasyuDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Masyu;
    internal override bool ValidMarks(string marks, bool complete) => new LogicGrid(Kind, Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record TapaDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Tapa;
    internal override bool ValidMarks(string marks, bool complete) => new LogicGrid(Kind, Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record YajilinDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Yajilin;
    internal override bool ValidMarks(string marks, bool complete) => new LogicGrid(Kind, Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record HeyawakeDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Heyawake;
    internal override bool ValidMarks(string marks, bool complete) => new LogicGrid(Kind, Width, Height, Clues).ValidMarks(marks, complete);
}

public sealed record FillominoDefinition(string Id, int Width, int Height, string Title, int[] Clues,
    GridMetadata Metadata, string? Solution) : ImportedGridDefinition(Id, Width, Height, Title, Clues, Metadata, Solution)
{
    internal override PuzzleGame Kind => PuzzleGame.Fillomino;
    internal override bool ValidMarks(string marks, bool complete) => new LogicGrid(Kind, Width, Height, Clues).ValidMarks(marks, complete);
}

internal static class ImportedGrid
{
    internal const int MaxDimension = 50;
    internal const string PuzzleTeam = "puzzle-team";
    internal static readonly PuzzleGame[] ArchiveGames = [PuzzleGame.Shikaku, PuzzleGame.Shakashaka];
    internal static readonly PuzzleGame[] Games = [.. ArchiveGames, PuzzleGame.Akari, .. LogicGrid.Games];
    internal static readonly PuzzleGame[] StoredGames = [.. Games, PuzzleGame.Logicgrid];

    internal static string Slug(PuzzleGame game) => game switch
    {
        PuzzleGame.Shikaku => "shikaku",
        PuzzleGame.Shakashaka => "shakashaka",
        PuzzleGame.Akari => "akari",
        PuzzleGame.Masyu => "masyu",
        PuzzleGame.Tapa => "tapa",
        PuzzleGame.Yajilin => "yajilin",
        PuzzleGame.Heyawake => "heyawake",
        PuzzleGame.Fillomino => "fillomino",
        PuzzleGame.Logicgrid => "logicgrid",

        _ => throw new ArgumentOutOfRangeException(nameof(game)),
    };

    internal static string Title(PuzzleGame game) => game switch { PuzzleGame.Shikaku => "Shikaku", PuzzleGame.Shakashaka => "Shakashaka", PuzzleGame.Akari => "Akari", PuzzleGame.Masyu => "Masyu", PuzzleGame.Tapa => "Tapa", PuzzleGame.Yajilin => "Yajilin", PuzzleGame.Heyawake => "Heyawake", PuzzleGame.Fillomino => "Fillomino", PuzzleGame.Logicgrid => "Logic Grid", _ => throw new ArgumentOutOfRangeException(nameof(game)) };

    internal static PuzzleId Id(PuzzleGame game, int width, int height, int[] clues) => PuzzleId.FromImportedGrid(game,
        Convert.ToHexStringLower(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes<object[]>([Slug(game), 1, width, height, clues]))));

    internal static bool Store(PuzzleStore store, PuzzleGame game, int width, int height, int[] clues, string title,
        GridAttribution attribution, CancellationToken token, string? suppliedSolution = null)
    {
        var existing = store.FindImportedGrid(Id(game, width, height, clues).Value);
        var puzzle = existing is null
            ? Verify(game, width, height, clues, title, attribution, new(TimeSpan.FromSeconds(15), token))
            : existing with { Metadata = existing.Metadata with { Attributions = [attribution] } };
        if (suppliedSolution is not null && !puzzle.ValidMarks(suppliedSolution, complete: true))
            throw new InvalidDataException("The publisher's answer violates the puzzle rules.");
        token.ThrowIfCancellationRequested();
        return store.SaveImportedGrid(puzzle);
    }

    internal static ImportedGridDefinition Verify(PuzzleGame game, int width, int height, int[] clues,
        string title, GridAttribution attribution, ProofBudget budget)
    {
        if (width is < 1 or > MaxDimension || height is < 1 or > MaxDimension)
            throw new InvalidDataException("Invalid imported grid dimensions.");
        var proof = game switch
        {
            PuzzleGame.Shikaku when new Shikaku(width, height, clues) is { } rectangles && rectangles.ValidClues() => rectangles.Prove(budget),
            PuzzleGame.Shakashaka when new Shakashaka(width, height, clues) is { } shading && shading.ValidClues() => shading.Prove(budget),
            PuzzleGame.Akari when new Akari(width, height, clues) is { } lights && lights.ValidClues() => lights.Prove(budget),
            _ when LogicGrid.Games.Contains(game) && new LogicGrid(game, width, height, clues) is { } grid && grid.ValidClues() => grid.Prove(budget),
            _ => throw new InvalidDataException("Invalid imported grid clues."),
        };
        if (proof is not { Count: 1, Solution: { } answer })
            throw new InvalidDataException(proof.Count == 0 ? "The imported puzzle has no solution." : "The imported puzzle is ambiguous.");
        var id = Id(game, width, height, clues);
        var difficulty = Math.Min(width, height) >= 25 ? proof.Branched ? "expert" : "hard"
            : proof.Branched || Math.Max(width, height) >= 15 ? "medium" : "easy";
        var metadata = new GridMetadata(difficulty, proof.Branched ? "requires_search" : "basic_logic", [attribution], true, id.ContentHash!);
        return game switch
        {
            PuzzleGame.Shikaku => new ShikakuDefinition(id.Value, width, height, title, clues, metadata, answer),
            PuzzleGame.Shakashaka => new ShakashakaDefinition(id.Value, width, height, title, clues, metadata, answer),
            PuzzleGame.Akari => new AkariDefinition(id.Value, width, height, title, clues, metadata with
            {
                // Search by the proof engine is not a calibrated human difficulty rating.
                Difficulty = "medium", Solvability = proof.Branched ? "unknown" : "basic_logic",
            }, answer),
            PuzzleGame.Masyu => new MasyuDefinition(id.Value, width, height, title, clues, metadata with { Difficulty = proof.Branched ? "medium" : "easy", Solvability = proof.Branched ? "unknown" : "basic_logic" }, answer),
            PuzzleGame.Tapa => new TapaDefinition(id.Value, width, height, title, clues, metadata with { Difficulty = proof.Branched ? "medium" : "easy", Solvability = proof.Branched ? "unknown" : "basic_logic" }, answer),
            PuzzleGame.Yajilin => new YajilinDefinition(id.Value, width, height, title, clues, metadata with { Difficulty = proof.Branched ? "medium" : "easy", Solvability = proof.Branched ? "unknown" : "basic_logic" }, answer),
            PuzzleGame.Heyawake => new HeyawakeDefinition(id.Value, width, height, title, clues, metadata with { Difficulty = proof.Branched ? "medium" : "easy", Solvability = proof.Branched ? "unknown" : "basic_logic" }, answer),
            PuzzleGame.Fillomino => new FillominoDefinition(id.Value, width, height, title, clues, metadata with { Difficulty = proof.Branched ? "medium" : "easy", Solvability = proof.Branched ? "unknown" : "basic_logic" }, answer),
            _ => throw new ArgumentOutOfRangeException(nameof(game)),
        };
    }
}
