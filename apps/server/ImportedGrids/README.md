# Shikaku, Shakashaka, and Puzzle Team collections

Puzzle Team refresh is enabled by default. Set `PuzzleTeamCollections__Enabled=false` to turn it off. Verified boards appear under Puzzle Team in the dashboard and are available through the Kobo catalog and offline queue.

Set `PuzzleTeamCollections__NonPictureVariantsEnabled=false` in the server environment and restart the server to skip Puzzle Team feeds for non-picture Nonograms, Fill-a-Pix, and Galaxies during automatic and manual refreshes. The switch also covers Link-a-Pix from Puzzle Team. The server currently gets Link-a-Pix from other publishers. Puzzle Team's picture Nonograms still refresh, and you can play previously imported boards. The setting defaults to `true`.

The server checks each daily, weekly, and monthly special after its edition rolls over and requests one regular board per game per week. All sites share a single request budget. A deployment makes one request at a time, about 20 seconds apart. A `429` or `503` pauses checks across the network for six hours or a longer publisher `Retry-After` delay. The dashboard’s **Refreshes** section and `/api/v2/puzzle-team/status` show the last result and next eligible check for each feed.

If `CatalogRefresh__Enabled` is false, run the manual refresh against the server's database. Omit `--game` to check all due feeds. The command shares the background worker's schedule, pacing, and backoff.

```sh
dotnet run --project apps/server -- puzzle-team-refresh --game nonogram
dotnet run --project apps/server -- puzzle-team-refresh --game fill-a-pix
```

| Kobo game | Regular board | Publisher |
| --- | --- | --- |
| Nonogram | 25×25 | [Nonograms](https://www.puzzle-nonograms.com/) |
| Hashi | 25×25 normal | [Bridges](https://www.puzzle-bridges.com/) |
| Fill-a-Pix | 20×20 easy | [Mosaic](https://www.puzzle-minesweeper.com/mosaic-20x20-easy/) |
| Slitherlink | 25×30 normal, square grid | [Loop](https://www.puzzle-loop.com/) |
| Nurikabe | 20×20 easy, classic grid | [Nurikabe](https://www.puzzle-nurikabe.com/) |
| Galaxies | 15×15 normal, white centers | [Galaxies](https://www.puzzle-galaxies.com/) |
| Tents and Trees | 15×15 easy | [Tents](https://www.puzzle-tents.com/) |
| Battleships | 15×15 easy | [Battleships](https://www.puzzle-battleships.com/) |
| Shikaku | 25×25 | [Shikaku](https://www.puzzle-shikaku.com/) |
| Shakashaka | 25×25 | [Shakashaka](https://www.puzzle-shakashaka.com/) |

Nonograms also include the separate daily, weekly, and monthly picture series. Puzzle Team's shaped Nurikabe boards contain holes, which require support for a different board layout.

## Other Shikaku and Shakashaka sources

| Source | Games | Import |
| --- | --- | --- |
| Sen Ltd | Shikaku | Six published boards bundled with the server under the MIT license. [Pinned board data](https://github.com/sen-ltd/shikaku/blob/e16e7165e5f9f0b8615351b97412a9b57b554c1d/src/puzzles.ts) · [License notice](../Collections/sen-ltd.LICENSE) |
| Wikimedia Commons | Both | One example of each game, transcribed from the published grids and bundled with the server. Each board retains its original credit and license. [Shikaku, Schlurcher, CC BY 4.0](https://commons.wikimedia.org/wiki/File:Sikaku1.png) · [Shakashaka, Mauris Van Hauwe, CC BY-SA 4.0](https://commons.wikimedia.org/wiki/File:Shakashaka_Puzzle.svg) |
| Janko | Both | The existing Janko collection worker checks both archives for boards with an eligible per-puzzle license. It checks eight pages per batch, resumes after each page, and looks for newly numbered pages after the first pass. [Sikaku archive](https://www.janko.at/Raetsel/Sikaku/index.htm) · [Shakashaka archive](https://www.janko.at/Raetsel/Shakashaka/index.htm) |
| GrandGames | Shikaku | The existing GrandGames collection worker refreshes the Shikaku catalog when `GrandGamesCollections__Enabled=true`. [Shikaku catalog](https://en.grandgames.net/shikaku) |
| PZL | Both | Import the published boards from a downloaded Python 3 ZIP for personal offline play. The importer reads the puzzle tables directly from the archive. [PZL downloads](https://pzl.org.uk/Downloads.html) |
| Puzzle Square JP and Logic Masters Deutschland | Both | Individual published boards with compatible editor links, or local packs with the original clues and credits. [Personal collections](../Collections/README.md) |

Bundled boards are verified on startup when bundled collections are enabled, so both games have puzzles available before remote imports finish. To include Janko's noncommercial archive entries, enable `ExtraCollections__JankoEnabled=true` and `ExtraCollections__AllowNonCommercial=true` on a noncommercial server. Verify source and author terms for community submissions.

```sh
dotnet run --project apps/server -- refresh-extra-collections --source wikimedia-commons
dotnet run --project apps/server -- refresh-extra-collections --source janko --game shakashaka --allow-non-commercial true
dotnet run --project apps/server -- grandgames-refresh --game shikaku
dotnet run --project apps/server -- personal-collections --source pzl --file /path/to/pzl3_35_1.zip
```

## Verification

The importer reads clues and dimensions from the public puzzle page and stores verified boards for offline play using the existing game libraries. Regular boards keep the numeric puzzle ID. Specials keep the edition date and a link to the publisher's edition page. Boards that exceed a game's size limit or fail verification are skipped. The source refresh has no puzzle generator.

Shikaku counts exact covers of the grid by valid clue rectangles. Shakashaka constrains the white angles around cell corners and the triangle counts around numbered cells. Separate white areas may touch at a point. Only boards with exactly one solution within the 15-second proof budget enter either catalog. Identical clue layouts share an ID and preserve each publisher attribution. [Shakashaka geometry reference](https://doi.org/10.4230/LIPIcs.FUN.2026.33)
