using System.Security.Cryptography;
using System.Text.Json;
using KoboLogicPuzzles.Server.Slitherlink;

namespace KoboLogicPuzzles.Server;

internal static class ProgressIdentity
{
    internal static string For(GamePuzzleDefinition puzzle) => puzzle switch
    {
        NonogramPuzzleDefinition board when board.Id.StartsWith("nonogram-webpbn-", StringComparison.Ordinal) =>
            Nonogram(board.Width, board.Height, board.RowClues, board.ColumnClues),
        FillAPixPuzzleDefinition board => "fill-a-pix:" + board.ContentKey(),
        SlitherlinkDefinition board => "slitherlink:" + board.ContentKey(),
        // The remaining providers already assign the same content-based ID across publishers.
        _ => puzzle.Id,
    };

    internal static string Nonogram(int width, int height, int[][] rows, int[][] columns) =>
        PuzzleId.FromNonogramCollection(Convert.ToHexStringLower(SHA256.HashData(
            JsonSerializer.SerializeToUtf8Bytes<object[]>(["nonogram", 1, width, height, rows, columns])))).Value;
}
