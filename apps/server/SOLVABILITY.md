# Catalog solvability analysis

The server runs a low-priority, resumable catalog backfill for all 17 puzzle
types and all stored sources. It also picks up new catalog entries. It uses
the puzzle's clues/geometry, never the supplied answer or player progress,
and only adds a rating after proving exactly one solution.

The worker starts automatically when catalog refresh is enabled (or when
explicitly enabled). There is no blocking full-catalog migration: the schema
upgrade creates an analysis table/index, and work happens afterwards one
board at a time. Cached puzzles are analyzed even if their source has since
been disabled, or their puzzle is already completed. Metadata-only WebPBN
and GrandGames Fill-a-Pix entries are downloaded through the normal source
clients, respecting the existing source enable/disable and rate-limit
settings. This grows the local definition cache and can take days on large
catalogs. Disable fetching if analyzing only the local cache is preferable.

Configuration (environment variable names for Docker):

| Setting | Default | Description |
|---|---:|---|
| `Solvability__Enabled` | `CatalogRefresh__Enabled` | Run the background analyzer. |
| `Solvability__FetchMissingDefinitions` | true | Also retrieve definitions for metadata-only entries. |
| `Solvability__TimeoutSeconds` | 10 | Per-board proof time, clamped to 1–120 seconds. |
| `Solvability__DelayMilliseconds` | 250 | Pause between proofs, clamped to 50–60000 ms. |
| `Solvability__BatchSize` | 8 | Boards per storage family per pass, clamped to 1–100. |

The existing exact proof engines are reused for Hashi, Slitherlink, Nurikabe,
Galaxies, Tents, Battleships, Link-a-Pix, Shikaku, Shakashaka, Akari, Masyu,
Tapa, Yajilin, Heyawake and Fillomino. Fill-a-Pix uses neighborhood-sum
constraints and overlapping-neighborhood deductions. Nonogram uses exact
line feasibility, contradiction lookahead and, when needed, exact search
to a second solution. The proof engines have their own supported dimensions,
path/search limits and technique sets; a timeout or unsupported board is
not evidence of ambiguity or that a human must guess.

Nonograms retain their established numeric rating format: the analyzer
uses 1 for uniquely determined lines, 2 for general line deductions,
3 for bounded one-cell contradiction lookahead, and 5 if exact search
was needed after the bounded deductions. This is a conservative solver
classification, not a calibrated measure of how much human guessing a
puzzle requires. It does not invent levels 4 or 6. The other games use
basic logic, advanced logic, bounded lookahead or search used (the existing
wire value `requires_search`); the engine's technique coverage varies by
game. Existing non-unknown publisher/generator ratings and all difficulty,
quality, attribution and progress are preserved. Missing/unknown ratings
are updated in the catalog, cached definition and metadata sync, so both
clients receive them without redownloading the board.

The management endpoint `GET /api/v2/solvability/status` reports counts by
game and proof outcome, including `pending`, `unique`, `ambiguous`,
`unsatisfiable`, `timeout`, `unsupported` and `unavailable`. Timeouts
and unique proofs without a classification are retried after seven days;
unavailable definitions after one day. Definitive outcomes and completed
proofs survive restarts. A new solver version automatically requeues its
analyses. The backfill does not delete or invalidate puzzles or player
progress; a source rating, if present, is not replaced on an inconclusive
proof.


## Monitoring the backfill

Open **Solvability** in the server dashboard to see progress by puzzle type and
source, including pending, unique, multiple/no-solution, timed-out, unsupported
and unavailable boards, retry counts and the number of puzzle IDs checked in the
last hour. The tab automatically refreshes every 30 seconds while visible.
The expensive aggregation is not added to the main dashboard response.

The dashboard distinguishes ratings already present (including publisher,
importer and generator ratings) from ratings applied by this backfill. Historical
ratings do not always record who originally calculated them, so the former are
not classified as exclusively publisher-provided. A newly supplied source rating
takes precedence over a previously backfilled rating; a source refresh with no
rating does not erase the existing one. Cached index entries are not new
publisher observations. Schema 20 records provenance for subsequent writes; if
testing an earlier schema-19 build, its existing ratings are conservatively
shown as pre-existing rather than guessing their origin.

The unit is the actual puzzle ID (the unit of analysis), not deduplicated
content. A multi-source ID appears in every relevant source row but only once
in the puzzle type and global totals. Cached archived puzzles are included.
The `GET /api/v2/dashboard/solvability` management endpoint exposes the same data,
including worker configuration, current solver version and sampled time.
