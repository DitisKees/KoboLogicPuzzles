using System.Globalization;
namespace KoboLogicPuzzles.Server.ImportedGrids;

internal static class LogicCollection
{
    private static int Number(string text) => int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var value)
        ? value : throw new InvalidDataException("Invalid numeric clue.");
    private static bool Blank(string s) => s is "-" or ".";
    internal static (int[] Clues, string? Solution) DecodeJanko(PuzzleGame game, string[] grid, string[]? answer, string[]? areas)
    {
        int[] clues;
        if (game == PuzzleGame.Heyawake)
        {
            if (areas is null || areas.Length != grid.Length) throw new InvalidDataException("Missing Heyawake rooms.");
            clues = new int[grid.Length];
            int room = 0;
            foreach (var group in Enumerable.Range(0, grid.Length).GroupBy(i => areas[i]))
            {
                var values = group.Where(i => !Blank(grid[i])).Select(i => Number(grid[i])).Distinct().ToArray();
                if (values.Length > 1) throw new InvalidDataException("Conflicting room clues.");
                foreach (var i in group) clues[i] = room * 1000 + (values.Length == 0 ? 0 : values[0] + 1);
                room++;
            }
        }
        else clues = grid.Select(s => game switch
        {
            PuzzleGame.Akari => Blank(s) ? Akari.Playable : s == "x" ? Akari.Wall : Number(s),
            PuzzleGame.Masyu => s switch { "w" => 1, "b" => 2, "-" or "." => 0, _ => throw new InvalidDataException("Invalid pearl.") },
            PuzzleGame.Fillomino => Blank(s) ? 0 : Number(s),
            PuzzleGame.Tapa => Blank(s) ? -1 : Number(new string(s.OrderDescending().ToArray())),
            PuzzleGame.Yajilin => Blank(s) ? -1 : s.Length >= 2 && "nesw".Contains(s[^1]) ? "nesw".IndexOf(s[^1]) * 100 + Number(s[..^1]) : throw new InvalidDataException("Invalid Yajilin arrow."),
            _ => throw new InvalidDataException("Unsupported logic collection."),
        }).ToArray();
        string? solution = answer is null ? null : new string(answer.Select((s,i) => game switch
        {
            PuzzleGame.Masyu or PuzzleGame.Yajilin => Blank(s) ? '.' : s == "x" && game == PuzzleGame.Yajilin ? '#' :
                s.Length == 2 && s.Distinct().Count() == 2 && s.All("nesw".Contains)
                  ? "0123456789abcdef"[s.Sum(c => 1 << "nesw".IndexOf(c))] : throw new InvalidDataException("Invalid loop solution."),
            PuzzleGame.Akari => clues[i] != Akari.Playable ? '.' : s == "o" ? '#' : Blank(s) ? 'x' : throw new InvalidDataException("Invalid lamp answer."),
            PuzzleGame.Fillomino => Number(s) is var v && v > 0 && v < LogicGrid.Alphabet.Length ? LogicGrid.Alphabet[v] : throw new InvalidDataException("Invalid region size."),
            PuzzleGame.Tapa => clues[i] >= 0 && Blank(s) ? '.' : Shade(s),
            _ => Shade(s),
        }).ToArray());
        return (clues, solution);
        static char Shade(string s) => s == "x" ? '#' : Blank(s) ? 'x' : throw new InvalidDataException("Invalid shaded answer.");
    }
}
