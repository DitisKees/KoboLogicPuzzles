# Puzzle and progress API

## Version 2

Kobo Logic Puzzles uses `/api/v2`. In optional Token deployment mode, every client endpoint requires `Authorization: Bearer <64-character-hex-device-token>` over HTTPS through a trusted reverse proxy. Invalid or missing tokens return 401; rate limits return 429 with Retry-After. The dashboard, status and health routes are on a separate private management listener. See [secure remote access](../apps/server/SECURE-REMOTE-ACCESS.md). The default trusted LAN mode remains unauthenticated. Nonogram definitions and saves use their WebPBN IDs in SQLite. The API exposes those IDs with the `nonogram-webpbn-` prefix.

| Method and path | Purpose |
| --- | --- |
| `GET /api/v2/capabilities` | Return `apiVersion`, `schemaVersion`, the supported `games`, and `advancedFilters: true` when ranges and multiple values are available. Hashi, Slitherlink, and Nurikabe are advertised when generation is enabled or puzzles are available. Fill-a-Pix and Galaxies are advertised when their first puzzles are imported. Tents and Battleships are advertised when a generator or collection is enabled or a puzzle is available. `slitherlinkSources` maps available source IDs to display names. `puzzleSources` provides a map from game and source ID to `{ name, kind }`, where `kind` is `generated` or `collection`. `extraCollections: true` advertises support for additional Nonogram and Hashi IDs or board sizes. |
| `GET /api/v2/puzzles` | Browse one game. Supply its `game` ID from capabilities and optional filters and `limit` (1–100, default 50). Returns `{ puzzles, nextBeforeId }`. Repeat the filters and pass `nextBeforeId` as `beforeId` for the next page. |
| `GET /api/v2/puzzles/{id}` | Retrieve a puzzle definition. Set `includeSolution=true` to request its solution. |
| `GET /api/v2/puzzles/metadata` | Look up source metadata or ratings for up to 100 typed IDs supplied as repeated `id` parameters. Returns an object keyed by puzzle ID. |
| `POST /api/v2/puzzles/metadata` | When `metadataSync: true` is advertised, check up to 200 IDs and return metadata only when its fingerprint differs. |
| `POST /api/v2/offline-queue` | Top up one game’s unstarted cache. Returns `{ puzzles, remaining }`. |
| `GET /api/v2/progress` | Return `{ boards }` with one `{ puzzleId, progressKey, revision }` per saved layout. |
| `POST /api/v2/progress/read` | Read progress for up to 100 puzzle IDs. Include `includePuzzle: true` on entries that need a definition. |
| `POST /api/v2/progress` | Back up up to 100 changed boards with revision checks in one transaction. Returns `{ savedCount, backedUpAt, boards }` after commit. |
| `GET /api/v2/restore` | Return `{ puzzle, progress }` records for all games. Supply `game` to restore one game. |
| `GET /api/v2/dashboard/solvability` | Dashboard backfill counts by puzzle ID, game and source, rating provenance, outcomes and recent throughput. Management endpoint. |
| `GET /api/v2/solvability/status` | Report server backfill counts by game and proof outcome, including pending and inconclusive results. Management endpoint. |
| `GET /api/v2/hashi/status` | Show Hashi stock, unstarted counts and targets by size, difficulty, and solvability, and generation outcomes for the running server. |
| `GET /api/v2/slitherlink/status` | Show available sources, generation timeout, and unstarted counts and targets by size, tiling, and difficulty. |
| `GET /api/v2/nurikabe/status` | Show available sources, stock by size and difficulty, proof and generation outcomes, and Janko refresh progress. |
| `GET /api/v2/akari/status` | Report configured generator availability, supported stock buckets, per-bucket generation/proof timeout, generation outcomes, and the unsupported-tier explanation. |
| `GET /api/v2/tents/status`, `GET /api/v2/battleships/status` | Show generator availability, targets and unstarted stock by size and difficulty, generation activity, and Janko refresh progress. |
| `GET /api/v2/link-a-pix/status` | Show opt-in Link-a-Pix refresh state and proof outcomes for each web collection. |
| `GET /api/v2/puzzle-team/status` | Show whether Puzzle Team imports and automatic refresh are enabled, with the game, cadence, enabled state, last check, next eligible check, and last outcome for each publisher feed. |
| `GET /api/v2/dashboard` | Read puzzle counts by source, generation statuses, and the server's sampling time. `importedGrids` gives distinct counts for all imported-grid games across sources; `distinctCatalog` gives deduplicated counts for Fill-a-Pix and Slitherlink. Source breakdowns may overlap. The dashboard counts only enabled generators toward active stock targets. `refreshes` reports configured feeds, stored outcomes and scan checkpoints, and publisher pauses. The read-only web dashboard at `/` uses this endpoint. |

When capabilities include `metadataSync: true`, POST `{ "versions": { "nonogram-webpbn-12": "" } }` to `/puzzles/metadata`. Supply an empty string for unknown metadata or the previously saved lowercase 64-character fingerprint. The response is `{ "records": { "nonogram-webpbn-12": { "status": "changed", "fingerprint": "...", "metadata": { ... } } } }`. An unchanged entry contains only `status: "unchanged"` and the matching fingerprint; an unavailable ID has `status: "missing"` and no other fields. All requested IDs receive an entry. Fingerprints cover ratings, attribution and cached title translations; persist them atomically with the corresponding metadata. Missing records preserve existing local metadata. Older servers/proxies can use the existing GET endpoint (clients fall back on 404/405, not authentication or network failures). The POST is read-only and uses the same client authentication and size limits (64 KiB request body).

When capabilities include `catalogOrdering: true`, pass `order=newest`, `order=oldest`, `order=random`, or `order=balanced` on any game catalog or an `order` JSON property for offline queues. Newest and oldest refer to first insertion in the server catalog (not publisher dates). Pre-migration entries have unknown dates and a deterministic historical order; new entries preserve their first insertion across refreshes. Random samples the entire filtered catalog; balanced random interleaves randomly shuffled source groups, with equal opportunity until smaller groups are exhausted. A shared board with multiple attributions belongs to its first matching source. Repeat the same filters and order and send the returned `nextOrderCursor` as `orderCursor` alongside `beforeId`. The opaque cursor preserves the seed and arrival cutoff; a fresh first-page request starts a new shuffle. Changes to existing rows or progress may still affect the available set. If no order is supplied, all older catalog and offline queue ordering rules below remain unchanged. Explicit ordering replaces implicit queue difficulty/size preferences, while explicit filters, progress exclusions and deduplication still apply.

Pass `unsolvedFirst=true` to list matching unstarted and started puzzles ahead of solved puzzles for any game. Each group uses the requested order, or the game's usual catalog order for legacy requests. Repeat `unsolvedFirst=true` with the filters when paging. If the response includes `nextBeforeSolved: true`, send `beforeSolved=true` alongside `beforeId` to continue through the solved puzzles.

Catalog order is descending WebPBN ID for Nonogram and descending content hash for Hashi. Summaries carry `id`, `game`, dimensions, available metadata, and a `status` of `unstarted`, `started`, or `solved`. Nonogram filters use difficulty on a 1–5 scale in quarter-star increments and numeric WebPBN solvability levels 1–6. Metadata may also include quality on the same star scale. Hashi filters use `easy`, `medium`, `hard`, or `expert` and `basic_logic`, `advanced_logic`, `bounded_lookahead`, `requires_search`, or `unknown`. Malformed filters and cursors from the other game return `400`.

### Catalog and queue filters

`width`, `height`, `difficulty`, and `solvability` accept exact values. With `advancedFilters` enabled, their alternatives `widthFilter`, `heightFilter`, `difficultyFilter`, and `solvabilityFilter` accept comma-separated lists. Use a hyphen for inclusive ranges in width, height, or Nonogram difficulty. Dimensions use integers from 1 to 100. Nonogram difficulty uses quarter-star increments. For example, `widthFilter=20-35,50&difficultyFilter=3.5-4.25` matches widths from 20 through 35 or exactly 50, together with difficulty from 3.5 through 4.25.

Hashi also accepts `sizeFilter` for square sizes from 20 to 50 in steps of 5. For example, `sizeFilter=20-30&difficultyFilter=easy,medium&solvability=basic_logic` matches 20×20, 25×25, and 30×30 boards that are Easy or Medium and use Basic logic. `sizeFilter` takes the place of both width and height filters. Supply one form per field and omit fields that accept any value. A puzzle with missing rating metadata is excluded when the corresponding rating is filtered.

Fill-a-Pix accepts `width`, `height`, `widthFilter`, and `heightFilter` with any positive integer dimensions. Use `source` or `sourceFilter` to select publishers. The catalog is ordered by descending string ID. Source ratings are available as metadata when supplied upstream.

For Fill-a-Pix and Slitherlink, catalog pages and offline queues group identical clue layouts across publishers. Source filters present the matching publisher's entry, and existing publisher IDs and backups stay valid. Started or solved progress on any copy applies to catalog status and queue selection for the whole group. Fill-a-Pix entries published without clue data join a group when their definitions are first downloaded.

Slitherlink supports nominal dimensions 1–100, `sizeFilter` for equal nominal width and height, and difficulty levels `easy`, `normal`, `tricky`, and `hard`. The `tiling` and `source` filters accept a single key. `tilingFilter` and `sourceFilter` accept comma-separated keys. For example, `game=slitherlink&tilingFilter=triangular,kagome&source=loopy`. Entries are ordered by descending namespaced ID. The metadata's `faceCount` gives the actual number of cells on the board.

Nurikabe accepts dimensions from 1 to 50 and filters on source, difficulty, and solvability. The difficulty tiers are `easy`, `medium`, `hard`, and `expert`. Solvability uses `basic_logic`, `advanced_logic`, `bounded_lookahead`, or `requires_search`. For example, `game=nurikabe&widthFilter=25-50&sourceFilter=local,janko&difficultyFilter=hard,expert`. Entries are ordered by descending namespaced ID.

Galaxies accepts dimensions from 1 to 250 and supports source, difficulty, and solvability filters. When `galaxiesVariantFilter: true` is advertised in capabilities, specify `variant=picture` for boards with both black and white centers or `variant=classic` for single-color boards. The alternate `variantFilter` accepts comma-separated variants; omit both fields for any variant. The same fields are accepted in offline-queue JSON and apply to matching cached IDs. These filters are Galaxies-only. Use `sizeFilter` for square boards. Difficulty uses `easy`, `medium`, `hard`, and `expert`. The catalog and offline queue list large picture boards first, then smaller pictures, then classic boards, with descending namespaced IDs within each group.

Tents and Battleships accept dimensions from 1 to 50, including rectangular boards. They accept `sizeFilter` for square boards and filters for `source`, `difficulty`, and `solvability` with the Hashi choice names. Entries sort by descending namespaced ID. Offline queues without rating filters prefer large Hard and Expert boards with basic logic, advanced logic, or bounded lookahead proofs.

Link-a-Pix accepts dimensions from 1 to 200 and supports source, difficulty, solvability, and square size filters. Its catalog orders boards with both dimensions at least 40 ahead of those measuring at least 30, then lists smaller boards. Entries within each group use descending namespaced IDs. Each attribution can match a source filter.

Shikaku and Shakashaka accept dimensions from 1 to 50, including rectangular boards. They support source, difficulty, solvability, and square size filters. The catalog sorts by the shorter dimension, then by namespaced ID, both descending. With no rating filters, the offline queue prefers Hard and Expert boards verified without search. Both games are advertised once verified puzzles are available.

With `extraCollections`, pass `includeCollections=true` to open the full Nonogram or Hashi catalog and restore additional saved boards. Send `includeCollections: true` in the offline-queue JSON for those games. An explicit `source` or `sourceFilter` also selects the requested collections for catalog and queue calls. Older clients get WebPBN and local Bridges boards on these endpoints by default. The Nonogram catalog orders additional boards by descending namespaced ID and then lists WebPBN boards by descending numeric ID.

Known Nonogram source IDs are `webpbn`, `world-at-play`, `sen-ltd`, `janko`, `grandgames`, and `puzzle-team`. Known Hashi source IDs are `bridges`, `sen-ltd`, `janko`, `grandgames`, and `puzzle-team`. For additional Nonograms, `nonogram-collection-` is followed by a 64-character SHA-256 of the row and column clue layout. These definitions use the same marks and clue schema and add source, authorship and license metadata. Imported Hashi definitions use the existing content-based IDs and may have smaller or rectangular dimensions up to 50×50. Their added metadata identifies the original source, including whether the publisher generated the board.

### Definitions

`GET /api/v2/puzzles/{id}` returns `game`, `schemaVersion` (currently 1), `id`, `width`, `height`, and game-specific fields. IDs are canonical and case-sensitive. A malformed ID returns `400`. An unavailable puzzle returns `404`. Pass `includeSolution=true` to request a solution.

| Game | ID format | Definition fields |
| --- | --- | --- |
| `nonogram` | `nonogram-webpbn-12` for WebPBN ID 12 | `title`, `author`, `rowClues`, `columnClues`, and optional WebPBN `metadata`. An empty clue line has an empty array. The requested `solution`, when available, is a row-major string using `#` for filled and `.` for empty cells. |
| `hashi` | `hashi-local-` followed by the 64-character lowercase SHA-256 of the canonical clue layout | `islands` contains `{ x, y, clue }` objects. `edges` contains `{ first, second }` pairs of island indices. The requested `solution` is an array of counts aligned with `edges`. |
| `fill-a-pix` | `fill-a-pix-<source>-<number>`, where the source is `janko`, `grandgames`, `fillapixnet`, `graycell`, or `puzzle-team` | `title`, optional `author`, and a flat row-major `clues` array with `null` for a cell without a clue and 0–9 for numbered cells. Metadata carries `source`, `sourceUrl`, and any available `license`, `quality`, `complexity`, or `sourceId`. The requested `solution`, when available, is a row-major string with `#` for filled and `.` for empty. |
| `slitherlink` | `slitherlink-` followed by a 64-character lowercase SHA-256 of the source and canonical board | `title`, optional `author`, `vertices` as `{ x, y }`, `edges` as `{ first, second }` vertex indices, and `faces` as `{ x, y, edges, clue }` with a clue position, edge indices, and nullable clue. Metadata carries `tiling`, `source`, `sourceName`, `faceCount`, and optional difficulty, source URL, license, and seed. The requested `solution` uses one character per edge. |
| `nurikabe` | `nurikabe-` followed by a 64-character lowercase SHA-256 of the canonical clue layout | `title`, optional `author`, and flat row-major `clues` with zero for a cell without a clue. `metadata` contains `source`, `sourceName`, `sourceKind`, `sourceId`, `unique`, difficulty and solvability. It may include a source URL, license, seed, generator version or original rating. A solution is included on request. |
| `galaxies` | `galaxies-` followed by the 64-character lowercase SHA-256 of the dimensions and colored centers | `title`, `author`, `centers`, and `metadata` with `picture`, source ID and URL, license and URL, source version, content hash, difficulty, and solvability. The requested `solution` uses one character per interior edge. |
| `tents` | `tents-<64 lowercase hex digits>` | `title`, optional `author`, `rowClues`, `columnClues`, `givens`, `metadata`, optional `solution` |
| `battleships` | `battleships-<64 lowercase hex digits>` | Same fields plus `fleet` |
| `link-a-pix` | `link-a-pix-<64 lowercase hex digits>` | `title`, `author`, `clues`, `metadata`, and optional `solution` and `picture` |
| `shikaku` | `shikaku-<64 lowercase hex digits>` | `title`, a row-major `clues` array with zero for empty cells, `metadata`, and optional `solution`. |
| `shakashaka` | `shakashaka-<64 lowercase hex digits>` | `title`, a row-major `clues` array with `-2` for playable cells, `-1` for unnumbered black cells, and `0`–`4` for numbered black cells, `metadata`, and optional `solution`. |

Hashi coordinates and array indices start at zero. Island indices follow `(x, y)` order and edges follow `(first, second)` order. An edge joins the nearest islands in one row or column. Hashi `metadata` carries `islandCount`, `actualDensity` as a percentage, `solvability`, and `difficulty` and `difficultyScore` when rated.

Slitherlink vertices are sorted by `(x, y)` in nonnegative drawing coordinates. Edges are sorted by their ascending zero-based vertex indices. Each face's edges are sorted zero-based indices into the edge array. The face clue counts incident loop edges and may be larger than 3 on non-square tilings.

Galaxies centers are `{ x, y, black }` objects sorted by row then column. Coordinates use half-cell units from the top-left corner of the grid. Odd pairs are cell centers, one even coordinate indicates an edge, and two even coordinates indicate a corner. `metadata.picture` distinguishes pictures from classic puzzles.

### Offline queue and backup

Send `game` and `targetCount` (0–100) to `/offline-queue`. Optionally send the catalog filters as JSON properties. Send `width` and `height` as numbers and `difficulty`, `solvability`, and filter expressions as strings. Send up to 100 `cachedUnstartedPuzzleIds` and up to 1000 `excludedPuzzleIds`, both from the requested game. Exclusions let the client skip locally played boards that have yet to sync. Matching unstarted caches count toward the target. Server-side progress and exclusions take precedence. Queue results include the stored Hashi solution and any available Nonogram solution. `remaining` is the unmet portion of the target. Without rating filters, the Hashi queue prefers the configured generation tiers and solvability classes before other verified stock.

Send `schemaVersion: 1` and a `boards` array to `/progress`. Each board supplies a `puzzleId`, `marks`, and an explicit `completed` boolean. Nonogram uses a row-major marks string with `.` for blank, `#` for filled, and `x` for crossed. Every line clue must be satisfied when declaring a board complete. For an older save whose definition is absent from the cache, the server can request it from WebPBN. Hashi uses an array with one entry per decided edge. `edge` is the zero-based definition edge index. Counts 1 and 2 use `noBridge: false`. A count of 0 with `noBridge: true` explicitly rules the edge out. Omit undecided edges. The server validates every board in the batch and rejects invalid or incompatible uploads with `400`. An empty batch returns a count of zero and a null timestamp. The request body limit is 16 MiB.

```json
{
  "schemaVersion": 1,
  "boards": [{ "puzzleId": "nonogram-webpbn-12", "marks": "#x....", "completed": false }]
}
```

Fill-a-Pix queue results include the source solution when available. Fill-a-Pix progress uses the same row-major marks as Nonogram. A completed board must satisfy every numbered cell’s count of filled cells in its surrounding 3×3 neighborhood, including the numbered cell itself.

Slitherlink queue results include the verified solution. The marks string uses `.` for an undecided edge, `#` for a drawn edge, and `x` for an excluded edge in definition order. A completed board must satisfy each clue and contain one nonempty closed loop. Source and tiling filters apply to cached IDs as well as newly selected puzzles.

Galaxies marks contain `width * (height - 1) + height * (width - 1)` characters. Horizontal interior edges come first in row-major order, followed by vertical interior edges in row-major order. `#` is a wall, `x` is an explicitly open edge, and `.` is unmarked. Open and unmarked edges both connect cells. A completed board tiles the grid with connected rotationally symmetric regions. Each region contains all cells incident to its one center and has no internal wall. Queue and restore include the verified solution, which uses only `#` and `x`.

When capabilities include `progressSync: true`, check the progress index on each sync. Send `{ boards: [{ puzzleId, includePuzzle }] }` to `/progress/read` for changed, missing, or unresolved entries. Each result includes the requested `puzzleId`, the shared `progressKey`, and a `progress` object when saved. Progress includes `puzzleId`, `schemaVersion`, `marks`, `completed`, `backedUpAt`, and an opaque `revision`. Publisher IDs for equivalent layouts share a `progressKey`. Definitions include that key and retain their original puzzle ID and publisher metadata.

Include each local edit's starting revision as `baseRevision` when uploading. An omitted or null revision can create progress for a layout that has no backup. The server checks existing revisions in the same transaction as the write. Each result has `puzzleId`, `progressKey`, `revision`, and `status` of `saved`, `unchanged`, or `conflict`. An identical retry is acknowledged as `unchanged`. A conflict preserves the server copy and lets other valid changes in the batch commit. Keep edits pending until acknowledged and top up after sending changes.

`/restore` still provides a consistent recovery snapshot with puzzle definitions. Use the progress endpoints to resolve aliases and obtain revisions. Retriable upstream fetch failures return `502` or `504`.

Nurikabe uses a row-major marks and solution string with `.` for undecided, `#` for sea, and `x` for white. Clues always have the mark `x`. Complete boards have one connected sea, no 2×2 pool, and correctly sized islands with exactly one clue each. Queue and restore responses include the verified solution. Hashi metadata identifies `bridges` as generated, and Slitherlink metadata identifies `loopy` as generated.


### Tents and Battleships marks

`rowClues` and `columnClues` contain one-element arrays with the nonnegative occupied-cell total for each line. In either game an empty array represents a line with an omitted total; [0] is an explicit zero. Tents still requires exactly one tent per tree. `givens` has one character per cell in row-major order. A dot is editable, `x` is fixed grass or water, and `#` is fixed occupied. Tents additionally uses `t` for an immutable tree. Battleships uses `o` for a single-cell ship, `n`, `e`, `s`, and `w` for ship ends facing those directions, and `m` for an interior segment. `fleet[0]` counts one-cell ships, `fleet[1]` counts two-cell ships, and so on.

Progress uses `.` for undecided, `x` for marked empty, and `#` for occupied. Trees always have progress mark `.`. Fixed empty cells require `x`, and fixed occupied cells or ship shapes require `#`. Completion accepts undecided empty cells after the occupied layout satisfies all rules. Solutions use `#` and `x` on playable cells and `.` on trees. Queue and restore include the verified solution for offline checks.

Metadata includes the canonical `contentHash`, `unique: true`, `difficulty`, `solvability`, and source attribution with source ID, URL, and license where available. Generated boards also carry the seed and generator version. The hash includes the game, dimensions, given grid, totals, and fleet, with trailing zero fleet counts removed.


### Link-a-Pix paths

`clues` contains `{cell,length}` objects in row-major order. `cell` is zero based. `length` counts every cell of the path, including both endpoints. A clue of length one paints its own cell. The `metadata.attributions` array lists original source, source ID, URL, author, title, license and original rating if available. Canonical hashes cover dimensions, clue positions, lengths and color class equivalence.

`solution` contains zero-based ordered cell paths, oriented from the lower endpoint index to the higher. The offline queue and restore include `solution` for offline checks. A direct definition request with `includeSolution=true` returns both `solution` and `picture`, the derived row-major black `#` and white `.` image. The client derives the evolving picture from the player's moves.

Progress is a row-major string. `.` is undecided, `x` is optional marked white, and a lowercase hexadecimal digit encodes reciprocal path directions using north=1, east=2, south=4, west=8. A partial path starts at a clue and ends in an unnumbered cell, before reaching the full length. Completed paths end at a matching clue at the exact required length. Singleton clues have no encoded path. Completion requires every pair to be connected. Marking all the white cells is optional.

### Shikaku and Shakashaka marks

Shikaku uses a semicolon-separated string of rectangles. Each rectangle is `top,left,bottom,right` with inclusive, zero-based coordinates, in row-major order by its top-left cell. The empty string represents an empty board. Rectangles cannot overlap. Completion requires full coverage and one clue per rectangle equal to its area.

Shakashaka uses one character per cell in row-major order. `.` is undecided or a fixed black cell, `x` is explicit white, and `1`–`4` mark the black corner of a half-cell triangle clockwise from northwest. Completion treats undecided playable cells as white. Every connected white area must form a rectangle and each numbered black cell must match its count of orthogonally adjacent triangles.

The solution uses the same format as marks and records explicit whites in Shakashaka. Offline queue and restore responses include the solution. Both games derive IDs from the game, dimensions, and ordered clues. Metadata carries `contentHash`, `unique`, difficulty, solvability, and source attributions with publisher IDs, source links, and available license information. Every attribution can match a source filter.

### Akari (Light Up)

Akari uses game ID `akari` and a content-derived `akari-<64 lowercase hex digits>` ID.
Definitions contain a flat row-major integer array `clues`: `-2` is a white cell,
`-1` an unnumbered black wall and 0–4 numbered walls. Dimensions are 1–50.
Progress and solutions use a row-major string: `#` bulb, `x` explicit no bulb,
`.` undecided (also required on black cells). Solutions mark every white cell
as bulb or no bulb. Completion permits undecided white cells if all cells are
illuminated, no bulbs illuminate each other, and all wall numbers match.
The existing grid metadata, API v2 catalog, offline queue, revision-based progress
and restore apply. Authored boards and generated candidates are independently checked for uniqueness before storage. Native generation supports square sizes 25–50 in five-cell steps, at Easy, Medium and Hard only.

### Masyu, Tapa, Yajilin, Heyawake and Fillomino (schema 1)

These game discriminators use the imported-grid envelope and content-derived IDs. Clues are row-major integer arrays; encoding is documented in the server collection README. Progress is a fixed-length row-major string with one character per cell:
- Masyu/Yajilin: hexadecimal `1`–`f` for the cell-center line mask (N=1, E=2, S=4, W=8), `.` unmarked, `x` crossed, and `#` shaded (Yajilin only). Clue cells in Yajilin are immutable dots. Completion requires reciprocal lines, correct degree and a single connected cycle.
- Tapa/Heyawake: `#` shaded, `x` explicitly white, `.` unmarked (Tapa clues immutable dots).
- Fillomino: `.` unmarked and a region size encoded by its index in `.123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz`. Equal-valued orthogonally connected cells form one region. Givens are immutable in the player.

Offline solutions are included only via the existing solution-enabled endpoints; server completion verifies the exact rules rather than comparing progress strings byte-for-byte.

### Optional translated puzzle titles

The v2 capabilities response may include `titleLanguages` (an array of target
language codes). Catalog summaries and puzzle definitions, including offline queue
and restored definitions, may include a `titleTranslations` object:

```json
{
  "title": "Снег",
  "titleTranslations": {
    "original": "Снег",
    "values": { "en": "Snow", "nl": "Sneeuw" }
  }
}
```

The `/puzzles/metadata` response can include the same optional
`titleTranslations` property inside each puzzle's metadata record so previously
downloaded puzzles can acquire translations on sync. Clients must use a
translation only when `original` matches the puzzle's original `title`;
otherwise retain the original. Missing translations and target languages fall
back to the original. Title translation is additive and does not affect puzzle
identity, schema version, filters, progress keys, clues or solutions.

