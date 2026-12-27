using System.Diagnostics;
using System.Text.Json;
using KoboLogicPuzzles.Server.Galaxies;
using KoboLogicPuzzles.Server.Hashi;
using KoboLogicPuzzles.Server.ImportedGrids;
using KoboLogicPuzzles.Server.LinkAPix;
using KoboLogicPuzzles.Server.Nurikabe;
using KoboLogicPuzzles.Server.Placement;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server.Solvability;

internal sealed record SolvabilityResult(string Status, string? Rating = null, int? NonogramLevel = null)
{
    internal static SolvabilityResult FromCount(int count, string? rating, int? level = null) =>
        count switch
        {
            0 => new("unsatisfiable"),
            1 => new("unique", rating, level),
            _ => new("ambiguous"),
        };
}

internal static class PuzzleSolvability
{
    internal const int Version = 1;

    // Always use clues, never the published answer or a player's marks.
    internal static SolvabilityResult Analyze(GamePuzzleDefinition puzzle, TimeSpan timeout, CancellationToken token)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(token);
        deadline.CancelAfter(timeout);
        var ct = deadline.Token;
        var budget = new ProofBudget(timeout, ct);
        var clock = Stopwatch.StartNew();
        try
        {
            budget.Check();
            switch (puzzle)
            {
                case NonogramPuzzleDefinition p:
                    var nonogram = NonogramSolver.Solve(p, budget);
                    return SolvabilityResult.FromCount(nonogram.Count, nonogram.Level switch
                    {
                        1 or 2 => "basic_logic",
                        3 => "bounded_lookahead",
                        5 => "requires_search",
                        _ => null,
                    }, nonogram.Count == 1 ? nonogram.Level : null);
                case HashiPuzzleDefinition p:
                    var board = HashiPuzzle.Create(p.Width, p.Height, p.Islands);
                    var exact = new HashiExactSolver().CountSolutions(board, timeout, ct);
                    if (exact.Status == HashiValidationStatus.Timeout) return new("timeout");
                    if (exact.Status != HashiValidationStatus.Unique)
                        return SolvabilityResult.FromCount(exact.SolutionsFound, null);
                    // A unique solution reached without branching already proves basic logic.
                    var remaining = timeout - clock.Elapsed;
                    if (remaining <= TimeSpan.Zero)
                        return new("unique", exact.Nodes == 1 ? "basic_logic" : "unknown");
                    var classification = new HashiDifficultyClassifier().Classify(board, remaining, cancellationToken: ct);
                    return new("unique", JsonNamingPolicy.SnakeCaseLower.ConvertName(classification.Solvability.ToString()));
                case FillAPixPuzzleDefinition p:
                    var mosaic = MosaicProof.Analyze(p.Width, p.Height, p.Clues, budget);
                    return SolvabilityResult.FromCount(mosaic.Count, mosaic.Solvability);
                case SlitherlinkDefinition p:
                    var solver = new SlitherlinkSolver(p, ct);
                    var loop = solver.Search();
                    return SolvabilityResult.FromCount(loop.Count, solver.Branched ? "requires_search" : "basic_logic");
                case NurikabeDefinition p:
                    var nurikabe = new NurikabeSolver(new NurikabeBoard(p.Width, p.Height, p.Clues), timeout, ct).CountSolutions();
                    return SolvabilityResult.FromCount(nurikabe.Count, nurikabe.Solvability);
                case GalaxiesDefinition p:
                    var galaxies = new GalaxiesSolver(new GalaxiesBoard(p.Width, p.Height, p.Centers), timeout, ct).CountSolutions();
                    return SolvabilityResult.FromCount(galaxies.Count, galaxies.Solvability);
                case PlacementDefinition p:
                    var placement = new PlacementSolver(p.ToBoard(), timeout, ct).CountSolutions();
                    return SolvabilityResult.FromCount(placement.Count, placement.Solvability == "unknown" ? "requires_search" : placement.Solvability);
                case LinkAPixDefinition p:
                    var linkSolver = new LinkAPixSolver(new LinkAPixBoard(p.Width, p.Height, p.Clues), timeout, ct);
                    var link = linkSolver.CountSolutions();
                    return SolvabilityResult.FromCount(link.Count, link.Solvability == "unknown" ?
                        (linkSolver.Branched ? "requires_search" : "advanced_logic") : link.Solvability);
                case ImportedGridDefinition p:
                    var proof = p.Kind switch
                    {
                        PuzzleGame.Shikaku => new Shikaku(p.Width, p.Height, p.Clues).Prove(budget),
                        PuzzleGame.Shakashaka => new Shakashaka(p.Width, p.Height, p.Clues).Prove(budget),
                        PuzzleGame.Akari => new Akari(p.Width, p.Height, p.Clues).Prove(budget),
                        _ => new LogicGrid(p.Kind, p.Width, p.Height, p.Clues).Prove(budget),
                    };
                    return SolvabilityResult.FromCount(proof.Count, proof.Branched ? "requires_search" : "basic_logic");
                default:
                    throw new ArgumentOutOfRangeException(nameof(puzzle));
            }
        }
        catch (OperationCanceledException) when (!token.IsCancellationRequested)
        {
            return new("timeout");
        }
        catch (TimeoutException) { return new("timeout"); }
        catch (PlacementSearchLimitException) { return new("timeout"); }
        catch (InvalidDataException) { return new("unsupported"); }
    }
}
