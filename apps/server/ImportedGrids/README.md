# Puzzle Team collections

Set `PuzzleTeamCollections__Enabled=true` on a deployment with permission to cache Puzzle Team's boards. Verified boards appear under Puzzle Team in the dashboard and are available through the Kobo catalog and offline queue.

The server checks each daily, weekly, and monthly special after its edition rolls over and requests one regular board per game per week. All sites share a single request budget. A deployment makes one request at a time, about 20 seconds apart. A `429` or `503` pauses checks across the network for six hours or a longer publisher `Retry-After` delay. The dashboard and `/api/v2/puzzle-team/status` show the last result and next check for each feed.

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

Nonograms also include the separate daily, weekly, and monthly picture series. Puzzle Team's shaped Nurikabe boards contain holes, which require support for a different board layout. Link-a-Pix uses its existing collections. Puzzle Team's shared game menu does not list a Link-a-Pix catalog.

## Verification

The importer reads clues and dimensions from the public puzzle page and stores verified boards for offline play using the existing game libraries. Regular boards keep the numeric puzzle ID. Specials keep the edition date and a link to the publisher's edition page. Boards that exceed a game's size limit or fail verification are skipped. The source refresh has no puzzle generator.

Shikaku counts exact covers of the grid by valid clue rectangles. Shakashaka constrains the white angles around cell corners and the triangle counts around numbered cells. Separate white areas may touch at a point. Only boards with exactly one solution within the 15-second proof budget enter either catalog. Identical clue layouts share an ID and preserve each publisher attribution. [Shakashaka geometry reference](https://doi.org/10.4230/LIPIcs.FUN.2026.33)
