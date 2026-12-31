# EEGOREAD A4 client (experimental)

KoboLogicPuzzles for the ESP32-S3 EEGOREAD A4 is a reading-first extension of
CrossPoint Reader, pinned in [upstream.json](upstream.json) together with its
SDK submodules.
The existing KOReader plugin and server are unchanged; the client uses the existing API.

The reader remains the main application. **Logic Puzzles** (the grid icon
on cover-grid home) opens the offline puzzle library. Version 0.19.7 adds a configurable full-refresh cadence, manual screen refresh, and Kobo-compatible progress for all puzzle types with solved downloads last. Version 0.19.3 displays all available difficulty and solvability ratings in the catalog and offline library. Version 0.19.2 improves Slitherlink contrast and skips already-synced solved downloads during bulk sync, with optional automatic removal. Version 0.19.1 automatically crosses finished Nonogram lines, matching KOReader. Version 0.19.0 requires verified HTTPS for native reading sync, removes the web settings password on joined Wi-Fi, adds named filters and hidden game types, improves directional Hashi swipes and skips metadata for completed puzzles. Version 0.18.0 improves physical Hashi swipes and satisfied-island rendering, improves the library and sync display, and adds FTP and browser-based Logic Puzzles settings. Version 0.17.0 removes desktop simulator builds, improves grid swipe handling on physical A4 devices and automates publishing and OTA availability on version bumps. Version 0.16.2 enables the missing SHA-384/SHA-512 implementations required by modern TLS certificate chains and separates public experimental releases from OTA activation. Version 0.16.1 added rule-based Akari progress. All seventeen games use KOReader-compatible catalog filters, whole-library sync, offline queue
replenishment, and restoring started server puzzles. The original 10×10 Heart demo is
available through **Play demo: Heart** while no valid puzzle server is configured.

### Connect to a puzzle server

1. Open Logic Puzzles > Settings. Enter the server's base URL (scheme,
   host, optional port, no API path), e.g. `http://192.168.1.4:8080` for
   a trusted LAN client listener (8081 is normally the private management
   listener in Token mode), or `https://puzzles.example.net`.
2. In remote Token mode, set the device token (64 hexadecimal digits).
   Tokens are accepted only with HTTPS. Public Let's Encrypt certificates
   work without additional files on the A4: ISRG Root X1 and X2 are included
   in the firmware's [curated public CA store](certificates/README.md).
   Use the DNS hostname covered by your certificate, not a LAN IP address.
   For an internal CA or a public CA outside this store, optionally copy
   trusted PEM root certificate(s) to `/.crosspoint/klp/server-ca.pem` on
   the SD card. This explicitly replaces (not extends) the built-in server
   roots; remove the file to restore the defaults. Invalid or unreadable
   overrides fail closed. HTTPS requires a reliable clock (Wi-Fi time sync
   is attempted if needed), validates the certificate chain and hostname,
   and refuses redirects. Never configure a public HTTP server.
3. **Browse** lists five catalog puzzles at a time. Switch between Fill-a-Pix,
   Nonogram, Hashi, Slitherlink, Galaxies, Link-a-Pix, Nurikabe, Tapa, Heyawake, Tents, Battleships, Akari, Masyu, Yajilin, Shikaku, Fillomino and Shakashaka. Tap the catalog heading to select a game directly. Tapa, Heyawake, Masyu, Yajilin and Fillomino follow the server’s 2–12 dimension range; Fillomino is additionally limited to 61 cells by the server’s numeric encoding; the other games support catalog dimensions up to 50×50
   on the A4. Tap the order control for newest first, oldest first, random,
   or balanced random; Next uses the matching server cursor. Settings → Title language
   accepts en (default), nl, original or another server-supported language code.
   Cached translations are only used when matched to the original; missing translations
   fall back to the original title. Metadata sync refreshes the cached translations for unfinished puzzles.
   Catalog and offline library entries display the available ratings beneath
   the title and size/status/source line. Nonogram shows numeric difficulty
   out of 5 and the named solvability level (plus quality if available);
   other games display their named difficulty and solvability, Slitherlink
   shows difficulty and tiling, and Fill-a-Pix shows source-provided quality
   and complexity when present. Missing ratings are not inferred.
   Open **Filters** to set width, height and multiple sources. Nonograms
   additionally support difficulty (1–5, quarter-star increments) and
   solvability (the six KOReader levels). Hashi supports Easy, Medium, Hard
   and Expert difficulty and Basic logic, Advanced logic, Bounded lookahead,
   Requires search and Unknown solvability. Slitherlink supports Easy, Normal, Tricky and Hard difficulty and all 23 supported tiling filters. Link-a-Pix, Galaxies, Tapa, Heyawake, Tents, Battleships, Akari, Masyu, Yajilin, Shikaku, Fillomino and Shakashaka use the same difficulty and solvability choices as Hashi. Nurikabe uses the same named difficulty and four logic levels (without Unknown). Galaxies also has an Any / Picture only / Classic only variant filter (requires the current server variant-filter support). Dimension and numerical difficulty fields
   accept exact numbers, comma-separated lists and inclusive ranges
   (e.g. `10,20-30` or `2.5,3-4.25`). Source, tiling and solvability lists
   support multiple selections. Blank values mean any; the hardware cap
   always applies. Filters and order are saved separately for each game.
   Nonogram includes WebPBN and additional collections; Hashi includes both
   generated and collection puzzles. Use matching width and height filters
   to request square sizes.
   In Settings → Visible puzzle types, uncheck games to hide from the library, catalog and Continue. At least one stays visible. Existing hidden downloads are retained and their progress still syncs; automatic queue refill and Restore started skip hidden types. Re-enable a type to see its downloads or resolve its conflicts.
4. Tap a puzzle to download its definition, optional solution, and
   newest saved progress. The server must answer both requests before
   adding a new board. Equivalent layouts using the same progress key
   are stored once per server. The library holds up to 40 downloads.
5. Play offline. Choose **Sync progress** on a downloaded puzzle's
   detail page to upload pending marks or pull changed server progress.
   An upload includes the starting revision; it is cleared from the
   pending queue only after an accepted receipt is atomically saved.
   A failed request leaves the previous file intact. If both clients
   changed a board, both copies are retained, and the next detail
   screen offers **Keep local copy** or **Use server copy** with
   confirmation; if the server changes again before resolution, choose
   again. No automatic overwrite or background sync. Sync shows a start and final screen with occasional progress refreshes (at most once every 12 seconds), without changing per-board persistence or retries. A source/layout
   mismatch is reported instead of applying an incompatible response.
6. **Sync all** synchronizes unfinished or locally changed downloads belonging
   to the configured server, including hidden games. Already-synced solved
   puzzles are skipped (including on fallback), and keep their cached
   metadata. Dirty solved progress is still uploaded. The shared progress
   index is streamed only when clean downloads need revision checks; if the
   index fails, those checks fall back to individual requests. Dirty boards
   always use revision-aware uploads and conflicts require an explicit choice.
   Conditional metadata refresh updates known original titles, ratings and
   Slitherlink difficulty without changing marks on unfinished puzzles.
   Existing Nonogram and Fill-a-Pix downloads obtain the new optional
   quality/complexity fields during their next normal metadata refresh.
   Individual **Sync progress** still checks a solved download explicitly.
   Failed requests are retried on a later explicit sync.
7. In each game's Filters screen set **Queue** to 0–20 matching unstarted
   puzzles (default 0, disabled). Sync all refills after syncing pending
   changes using the exact same server filters and ordering as Browse. It
   skips hidden game types and excludes started, dirty, conflicting and other-server downloads, verifies
   each new board's progress, deduplicates by layout, and respects the
   combined 40-download limit. It does not evict existing boards unless
   automatic removal of verified solved downloads is enabled. A shortfall
   is reported when matching stock or free capacity runs out.
8. **Settings > Restore started** explicitly looks for missing in-progress
   server puzzles and restores supported boards in groups of up to ten
   candidates. Repeat while more candidates remain. Already downloaded
   layouts and solved boards are skipped. This is separate from Sync all
   so removed downloads are not silently re-created. Settings also has a
   global Show solved toggle (hiding solved boards does not hide pending
   edits or conflicts). Started downloads show the same progress percentage as
   the KOReader library, including progress awaiting sync. Solved downloads
   appear at the end, preserving download order within both groups. Tap All
   games in the offline library to filter the list by game.
   Continue opens the last played unfinished board in the current filter, or another
   started board if that one is unavailable; conflicting boards are excluded.
9. Enable **Settings > Remove solved after sync** (also available in browser
   library settings, off by default) to free download slots after sync. Only a
   clean solved board with a confirmed matching server revision is removed,
   including its local checkpoint and view. Its server backup is retained and
   it can be downloaded again from the catalog. Pending/failed uploads,
   conflicts and other-server downloads are kept. Cleanup happens before queue
   refill. You can also remove individual clean downloads manually. Changing the server URL clears the
   old token; downloaded boards remain playable, but progress will only
   sync to the original URL.

The settings are stored on the SD card (`server.json`, including the
optional token in plaintext). Treat the SD card and its backups as
credentials.
A current API v2 server is required; no server or KOReader update is
needed for this firmware release. Filters and queue targets are in
`preferences.json` beside `server.json`. Earlier records and preferences are readable without migration; the new game filters default to Any and a disabled queue. For older translated titles whose original title was
not stored, the client only changes them if the original can be verified.
HTTP requests have bounded response sizes and timeouts; Wi-Fi is used
only when requested, with the reader's existing Wi-Fi connection UI.
Catalog and queue matching use current server metadata, not stale
ratings cached on the device.

### FTP browser and web settings

**File transfer → FTP browser** is an FTP *client*: the A4 connects to an
existing FTP server, rather than exposing an FTP service.

1. Configure the hostname or IPv4 address, port (default 21), username and
   password. Settings are saved on the SD card. Select **Connect and browse**
   and join your trusted Wi-Fi network if needed.
2. Tap folders to browse, **Parent** to go up and **Refresh** to reload.
   Tap a file to download it into the SD card's `/books` directory. Downloads
   stream to a private temporary file and are promoted only after a successful
   FTP completion reply and SD close. Existing books are never overwritten.
   Back cancels an active transfer. Folder listings show up to 256 entries;
   split very large folders into smaller directories.
3. Passive FTP (EPSV with PASV fallback), MLSD and standard UNIX LIST
   listings are supported. Uploads, remote deletion, active-mode FTP and
   FTPS/SFTP are not supported. Use only a trusted Wi-Fi network: plain FTP
   does not encrypt credentials or book contents. Do not expose the FTP
   server to the Internet just for this client.

To configure Logic Puzzles and FTP on a larger screen, use CrossPoint
**File transfer → Join a network**, then open the displayed HTTP address
in your browser and choose **Logic Puzzles** (also linked from Reader settings).
No temporary password is required. Open the numeric device IP address (not an arbitrary hostname). The page edits server URL, write-only replacement/clear
token, FTP host/port/user/write-only password, hide-solved and remove-solved settings, title
language, visible puzzle types, every game's named catalog filters, order and queue, grid assists and
Hashi candidate guides. Save each section independently. Changes use the
same validation and SD files as the device UI. Changing a server address
or FTP account clears the old credential unless a replacement is supplied.

The token and FTP password are never returned by the settings API. Generic
CrossPoint file, WebDAV and plugin routes cannot access the private KLP store,
including credential files and staged downloads. The web settings extensions
are disabled in CrossPoint's open hotspot mode. Use only trusted Wi-Fi because
the local web interface is HTTP and anyone on that network with access can edit settings; close File transfer when done. The separate
HTTPS connection to the puzzle server and OTA TLS verification are unchanged. Native CrossPoint reading sync (reading position, bookmarks, clippings and reading sessions) now requires HTTPS with a certificate from the bundled public CA roots and a valid clock. Self-hosted servers with Let’s Encrypt certificates are supported; unencrypted HTTP and unverifiable certificates are rejected.
Existing USB, HTTP file transfer and WebDAV remain available.

### Playing a puzzle

The A4 uses a compact header and one row of eight gameplay buttons, leaving
536 × 627 pixels of its 552 × 768 portrait display for the board and clues
(up from 496 × 501). The **Tools** button opens secondary actions
(Redo, Check, Clue, Checkpoint, Restart and Fit grid); no gameplay action
is removed. All toolbar buttons remain at least 44 pixels high.

- **Fill / Cross / Clear / Cycle**: identical mark modes to the KOReader
  board; tap a cell or drag along a row or column. Repeating a fill/cross
  clears the starting mark; the whole drag is one undoable move. The grid
  refreshes when the finger is released so touch polling is not interrupted
  by an in-flight e-ink repaint.
- **Nonogram** automatically crosses the unknown cells in a row or column
  once its filled runs exactly match the clues, including empty lines at
  the start or after a restart. This is separate from the optional
  trivial-line assist and has its own undo step. Resuming progress, undo/redo
  and restoring a checkpoint do not re-run automatic crossing.
- **Tools → Game settings → Auto fill trivial lines** (Nonogram)
  offers **Off** (default), **At puzzle start** (new or restarted puzzle),
  and **After every move** (also at the start and after each committed
  move). A line is completed only when one compatible arrangement remains.
  Reopening a started board does not run the start pass. On a fresh board,
  choosing an enabled mode before the first move applies it immediately.
  The previous enabled setting migrates to After every move.
- **Tools → Game settings** (Fill-a-Pix) retains the three independent,
  off-by-default switches: **Auto cross zeros**, **Auto fill full neighborhoods**
  (including edges/corners), and **Auto cross matched clues** (positive clues
  only). They apply when enabled, when opening/restarting a board and after
  committed moves. Both games save settings in `assists.json` on the SD card.
  Deductions never overwrite existing marks or use the stored solution and
  are undoable separately. Undo/redo and checkpoint restore do not run the
  assists. Disabling an option does not erase any marks.
- **Pan / − / +**: drag in Pan mode to move the viewport at the current
  zoom. Zoom is anchored to the last selected cell if it is visible,
  otherwise the centre of the viewport. New puzzles open at the largest
  zoom up to normal that fits, or at normal zoom when the full board does
  not fit. **Tools → Fit grid** shows as much of the playable grid as possible;
  **Overview** always shows the whole board. Saved zoom and origin still
  take precedence when reopening a puzzle.
- **Undo / Redo / Restart**: up to 100 moves on the demo, including whole
  strokes, checkpoint restores and confirmed restarts.
- **Overview / Grid**: see the whole picture and tap to jump to a region.
- **Clue** (or hold a cell): inspect the Fill-a-Pix 3×3 clue and its
  current counts. Nonogram clue gutters adapt to zoom and actual clue
  lengths, with consistently scaled native-font digits and a cap on gutter size.
  Like KOReader, completed lines and individual runs whose placement is
  logically fixed and fully filled have struck-through clues; a dithered
  lighter digit is used when the font is large enough. Undecided white cells
  do not prevent a matching line from being marked complete. This indication
  does not alter any puzzle marks.
  Clue gutters stay attached to the visible grid while panning and zooming. Tap a
  clue gutter, choose Clue, or
  hold a cell to inspect the full row and column clue lists, including any
  that were truncated in the compact gutter. A small black marker next to the
  grid indicates a row or column that cannot be satisfied with the current marks.
  Check can locate incorrect marks when a solution is available.
- **Device Settings → Controls → Taps and gestures**: assign each vertical
  side-edge swipe independently. Defaults: left up/down raises/lowers
  brightness; right up/down raises/lowers warmth. Each light adjustment changes
  the level by five percentage points; raising brightness turns on an unlit
  frontlight (unless a physical slide switch owns it). Lowering brightness
  stops at 1%; the separate Toggle Frontlight action turns it off. Off and
  Refresh Screen are also available; unsupported light functions are hidden.
  Start in the outer 6% of the screen and swipe vertically, away from the top
  and bottom gesture zones. Settings remain valid after rotating the display.
- **Puzzle library → Settings → Edge gestures in puzzles** defaults to Off,
  preserving the entire board for puzzle gestures. Opting in reserves the
  same 6%-wide strip on each side so light gestures cannot start a puzzle
  stroke. It also can be changed through the local puzzle web settings.
- **Refresh screen** (Tools): force a full e-ink refresh without changing any
  marks. Under puzzle library **Settings > Full refresh**, tap to cycle between
  every update, 3, 5 (default), 10, 15 or 20 updates. All puzzle types count
  display updates (including tool changes, panning and zooming), not saved
  moves. Opening a board and switching to/from Overview also force a full refresh.
- **Checkpoint**: save or replace a local checkpoint, or restore it as an
  undoable move.
- **Library**: return to the offline library without losing progress. The reader's
  standard Home key and edge light controls remain available.

**Hashi:** use the same compact layout, with dedicated Bridge, No br. (no
bridge), Clear, Groups, Pan, Undo and zoom controls. Tap two neighboring
islands, flick in one of the four directions from an island (even a short flick within the island selects the immediate visible neighbor; overshooting never skips it), or tap an unambiguous segment.
Bridge cycles one, two, then no bridge; No br. toggles an explicit
exclusion. Bridges cannot cross. Fulfilled islands have a solid black circle
with a white clue; overfilled islands are outlined. In Groups mode
tap an island to highlight its connected component with thicker dark
bridges, fading the other groups; closed components are flagged and
matching island counts alone do not declare a disconnected puzzle solved.
The Tools menu includes Island details, Check (locate a wrong mark),
checkpoint, restart, redo and fit. Overview and pan allow larger boards
to remain playable without shrinking all clues. Hashi drags commit only
on release; an interrupted drag does not change marks. Local bridge
history is bounded by both move count and board size. Hashi uses the
existing API's edge-indexed progress format, so progress can be continued
on KOReader without translation of layouts or loss of exclusions.

**Slitherlink:** Draw, Cross and Clear operate on canonical edges; taps and
edge strokes work for square and irregular tilings alike. A stroke is one
undoable move. Thick black walls stand out from still-legible undecided
grid guides on square and irregular tilings. Bold crosses interrupt only
their own thinner, lighter guide, and scale to the actual edge length.
Completed clues are rendered in lighter, dithered ink and their unused edges
are thinner and lighter; this is only a visual cue. Inconsistent clues and junctions are flagged. Trace highlights
a connected wall sequence, fading other groups. Matching endpoint labels
rank sequences by length (A for the longest); Tools can switch to circles or
turn them off. Closed disconnected loops are not accepted as solved; a
single loop must fulfill all clues. Tools also provides Check, redo, checkpoint,
restart and fit. The overview, zoom and pan use the actual vertex geometry.
The stored edge order and progress key match the existing KOReader API.
The client bounds boards to 4,000 vertices, 6,000 edges and 3,000 faces,
with bounded response and local storage sizes. Geometry-heavy downloads
(including offline queue responses and large Hashi progress replies) use
checked PSRAM allocations for the response and JSON parser on the A4. TLS
keeps its internal-RAM reserve, and Slitherlink still checks memory for its
actual decoded graph after the connection closes. Low-memory or oversized
boards can still be rejected safely; no PSRAM means the conservative
internal-heap response guard remains in effect. The limits still require
physical A4 validation.

**Galaxies:** Wall, Open and Clear support taps and strokes on interior edges.
Black and white center markers retain their exact half-cell coordinates,
including edge and corner centers. New walls cannot touch or cross a center;
legacy conflicting marks from remote progress can still be cleared. Only
connected, single-center, rotationally symmetric regions without internal
walls are considered complete. Completed black regions are shaded, white
regions have lighter internal guides, and a solved picture appears without
grid or clues in Overview. Region mode highlights the cells connected to a
selected cell. Tools provides Check, Info, redo, checkpoints, restart and
fit; zoom, pan, overview and atomic progress saves work offline. The canonical
horizontal-then-vertical edge order and content IDs are unchanged, so both
clients can continue the same puzzle. Boards are bounded to 50×50 on the A4
(up to 4,900 interior edges) even when larger boards exist on the server.

**Nurikabe, Tapa and Heyawake:** Fill, Cross, Clear, Cycle and Pan use the shared
cell-shading board. Nurikabe keeps numbered islands white and validates island
areas, the connected sea and 2×2 pools. Tapa keeps clue cells fixed and draws
multi-run clues in compact groups; circular runs, connectivity and 2×2 blocks
are checked. Heyawake draws thick room boundaries and preserves room clues
even when the clue cell is shaded; room totals, adjacent black cells, white
connectivity and straight white runs across three rooms are checked.
Matched clues and rule violations are visible on the board. Long-press a cell
or open Tools → Clue for rules. All three support undo/redo, checkpoints,
zoom, pan, overview and server-backed progress. Nurikabe requires explicit
white marking for completion (automatic final-color filling is deferred to
the parity phase); Tapa and Heyawake match server completion semantics and
do not require marking every remaining nonblack cell.

**Tents, Battleships and Akari:** All three support up to 50×50.
Tents shows trees and triangular tents, with one-to-one tree matching and
non-touching rules. Battleships draws connected ship segments and preserves
fixed ends, middle pieces, single-cell ships and water; the status line
shows remaining closed ships by length, and Tools → Fleet shows the full
fleet in pages. Unspecified row/column totals remain blank, whereas printed
zero totals are displayed and checked. Akari shows black walls, numbered
clues and lamps; lit cells use light dithering and conflicting lamps or walls
are framed. Lamp light stops at walls. Akari's library percentage counts white
cells lit by non-conflicting lamps and satisfied numbered walls, divided by
all white cells and numbered walls; unnumbered walls and no-lamp marks
do not count. The status line shows unlit cells, clues left and conflicts.
The score is derived locally from saved marks, without checking the solution.
The shared controls, undo/redo,
checkpoints, zoom/pan, overview, catalog filters and sync are unchanged.
All three use the existing server marks ('#' for objects, 'x' for water,
grass or no-lamp, '.' for unknown), with fixed cells protected.

**Link-a-Pix:** Draw connects equal numbers through exactly the specified
number of cells, including both endpoints. Drag along rows and columns, or
tap a clue or open path tip and then tap the next cell along the same row
or column. Two unfinished matching paths can be joined if their combined
length is correct. Backtrack to shorten; Clear or hold any path cell to
remove the entire path. White toggles an unused cell; white marks are optional.
Crossings, wrong clue numbers, premature endpoints and overlong paths are
prevented. Single-cell clues and completed paths fill black; unfinished
paths are drawn as lines, with the selected path emphasized and its current
length shown. Solved Overview displays just the picture. Pan or zoom to
another part of a large board and resume from the open tip (edge
auto-scrolling while drawing is not implemented). The compact seven-button
layout keeps undo and zoom visible, with rules, check, redo, checkpoints,
restart and fit in Tools. The canonical per-cell direction mask is stored
and synced exactly as in KOReader. As there, only monochrome puzzles are
supported; the A4 limits dimensions to 50×50. The optional server answer
is used only for explicit Check, never for normal path coloring.

Every committed change is saved through the existing temporary-file/replace
mechanism. Downloaded boards save their definition, marks, revision and pending/conflict flags in a single per-ID JSON record. Viewport and checkpoint are independent local files. The original `/.crosspoint/klp/heart-v1.state` encoding is unchanged,
so 0.1.0 progress remains readable. Separate `heart-v1.view` and
`heart-v1.checkpoint` files store viewport and checkpoint; undo/redo history
is bounded in memory and resets when the board is reopened. A grid-marking drag interrupted
by going Home or sleeping commits its current marks. Slow e-ink rendering is
limited to changed drag previews with a final refresh at release, and panning
updates at release. Fill-a-Pix or Nonogram completes when every numerical clue or run matches;
explicitly crossing all white cells is optional, as in the KOReader plugin.

The reusable `GridMarks.h` and `PuzzleUi.h` components separate grid history,
stroke input, toolbar geometry, and viewport calculations from each game’s
clue rules and display/storage integration. Future grid-based games can
reuse these components; Hashi adds reusable bounded graph topology, history
and connectivity rules with a dedicated renderer. The A4 client uses single-touch input; multi-touch zoom and
auto-scrolling while drawing at the edge are not supported yet. The history budget is shared across runtime-sized boards: larger puzzles have fewer undo snapshots (up to 100 for the demo).

**Masyu and Yajilin:** Draw toggles a connection by tapping a shared cell
border or two neighboring cell centers. Drag through centers to add or remove
a sequence of connections as one undoable move; backtracking reverses the last
segment of that stroke. Branches, edges into marked cells and edges into
Yajilin arrow clues are blocked. Cross (Masyu) marks unused cells; Shade
(Yajilin) marks black cells. Clear removes the selected cell's marks and
incident edges. Fulfilled pearls or arrow counts have check marks; conflicting
cells are outlined. Trace labels open connected paths A, B, C, longest first,
and allows highlighting one component while fading the others. Completion
requires a single valid loop, not just satisfied clues. The native cell-mask
format preserves partial progress from KOReader, including conflicting marks.
Zoom, overview, checkpoints, undo/redo and error location work as in the
other loop games. Mark and Clear operate on individual taps.

**Shikaku:** Draw a rectangle by dragging or tapping opposite corners.
Tap an unused 1 clue to create its single-cell rectangle; starting inside a
rectangle replaces it, provided the new rectangle does not overlap another.
Delete removes the entire selected rectangle. Valid rectangles are lightly
shaded, with thicker outlines; invalid areas are flagged. The current area
is displayed while dragging. The six-button toolbar leaves larger targets
for the core actions. Saved progress uses the server's canonical rectangle
list, including the empty list for a new puzzle. History is bounded by the
maximum rectangle-list size, so very large boards have fewer undo steps.

**Fillomino:** Number opens a picker for all possible region sizes. Enter
places the selected number by tap or swipe; Pick copies an existing number
and returns to Enter. Clear removes only entered numbers, never givens.
Fixed numbers are bold and marked with a small corner dot. Edge-adjacent
equal numbers form a single region; matching regions are lightly shaded,
and oversized or closed undersized regions are outlined. All cells must
belong to regions matching their number to solve the puzzle. The exact
case-sensitive server alphabet is retained, including the givens in a
blank board. Both region games support overview, zoom, checkpoints,
undo/redo, rules and error location.

**Shakashaka:** Tap the orientation button to choose one of four black
triangles (NW, NE, SE, SW); White marks a full white square, Clear removes
a mark and Cycle cycles through the six cell states. Fixed black clues
cannot be edited. Tap or stroke along a row or column; each committed stroke
is one undoable move. Numbered cells check neighboring triangles and the
corner-sector rules check that white regions form rectangles, including
rotated rectangles. Clues and rule conflicts are indicated before completion,
without consulting the optional answer. Tools provides Check, Checkpoint,
Restart, Redo and Fit; Overview, Pan and zoom use the same layout as the
other grid games. The server's native `.x1234` cell encoding is preserved.

**Logic Grid (Logigram):** All category pairs are displayed in a traditional
triangular grid with sticky row and rotated column labels. Swipe or drag to
pan; tap cells in Cycle, Yes, No or Clear mode. Use − / + to zoom and Fit
to return to the whole puzzle. Clues opens the paged checklist and Grid
returns to the same viewport. Check reveals an incorrect mark. Marks, clue
checkmarks and the view are saved locally; the existing synced progress
format remains unchanged.

A horizontal minus denotes no relation. **Tools → Game settings** or the device web settings offers three independent, initially disabled assists:

- **Auto exclude alternatives:** a confirmed match excludes other possibilities in its row and column.
- **Auto confirm last possibility:** when only one blank remains in an unmatched row or column, mark it as a match.
- **Auto propagate known relations:** copy known matches and exclusions across category pairs when two items are confirmed to match.

The assists use only entered marks, not the clue text or answer. They fill
blank cells after a manual Yes or No entry, never overwrite existing marks,
and can be undone together with the triggering move. Clearing a cell or
toggling a clue does not trigger auto-fill.


### Monochrome parity and UI consistency (phase 14)

Besides direct game selection, Continue and title language selection:

- Nonogram Game settings can enable row and column numbering at five-cell
  intervals on boards with at least 20 cells on the corresponding axis.
- Hashi group labels are ordered by descending island count (ties use the
  first island in board order). Island details can toggle candidate bridge
  guides, with the choice saved locally.
- Nurikabe, Tapa and Heyawake have read-only connected-group inspection
  via Tools → Clue/Rules → Inspect groups. Fillomino has region inspection
  via Tools → Rules → Inspect groups. Tap an entered cell to inspect its
  group; switching to a marking or pan mode exits inspection.

This is a targeted monochrome parity pass, not a promise of identical KOReader
behavior. Color profiles, multitouch gestures, edge auto-scrolling, long
scrollable clue gutters, additional KOReader-specific assists, and physical
performance tuning remain different or deferred. The reader's native UI and
bounded storage/history limits are retained.

## Build and test

On a Linux host with C++17:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic apps/esp32/tests/test.cpp -o /tmp/klp-esp32-tests
/tmp/klp-esp32-tests
```

The GitHub workflow builds the real A4 firmware with the upstream toolchain.
For manual preparation:

```sh
git clone --recurse-submodules https://github.com/crosspoint-reader/crosspoint-reader.git crosspoint-upstream
CP_PIN=$(python3 -c 'import json; print(json.load(open("apps/esp32/upstream.json"))["crosspoint"]["commit"])')
git -C crosspoint-upstream checkout "$CP_PIN"
git -C crosspoint-upstream submodule update --init --recursive
python apps/esp32/prepare.py crosspoint-upstream
cd crosspoint-upstream
pio run -e eego_a4-gh_release -j1
```

Install the pioarduino 6.1.19 toolchain and dependencies from the workflow first.
The preparation script is intentionally fail-closed when the upstream revision
or patch contexts differ. Upgrades to CrossPoint require a reviewed pin/overlay
update, not an automatic merge of upstream source.

## Test and validate

The firmware workflow runs host-side C++ and Python tests, builds the physical
A4 firmware and verifies its size against the OTA partition. Each build's
Actions job summary reports the exact binary size, available bytes and usage
percentage for the 6.25 MiB OTA slot. CI emits warnings at 90% and 95% usage;
exceeding the partition still fails the build. The separate `esp32-size-report`
artifact retains machine-readable byte counts, the linker map and library/source
file breakdowns for 90 days (subject to repository retention policy). Those
breakdowns include static RAM; use `size.json` for the actual OTA image size.
No size-report files are published as firmware release assets.

The A4 build packs all non-English UI string blobs and all upstream
hyphenation dictionaries losslessly into firmware (raw DEFLATE); English
and the translation offset tables remain directly accessible in flash.
No SD resource package, data migration, or network access is required.
The existing inflater checks the expected decoded length and a build-time
checksum before exposing a PSRAM-only buffer. UI languages are loaded on
selection and retained until reboot because the UI borrows string pointers;
even visiting all 35 languages retains only about 406 KiB on the current pin.
English remains the startup fallback if allocation fails; a failed picker
selection leaves the saved language unchanged. At most one hyphenation
dictionary is decoded in PSRAM, retained across chapters and freed when
closing the EPUB or changing languages. If a supported dictionary cannot
be loaded, section creation fails before modifying layout files rather than
silently caching different pagination. Existing books and layouts need no
migration. CI compares every translation, dictionary byte, and upstream
hyphenation test word against the uncompressed pinned source, including
allocation failure and lifetime checks. The measured OTA image size in CI
is authoritative; real A4 language switching and EPUB layout should also
be tested.

Desktop simulator
builds are no longer maintained. Test touch handling, screen refreshes, SD
persistence, networking, battery behavior and OTA on a real EEGOREAD A4.
PR builds supply USB and SD installation artifacts for hardware testing.

## Installation and updates

**Do not install on another device.** First installation is via USB, using the
workflow's USB zip and included FLASH.txt. Back up the SD card and stock firmware
and confirm recovery access first. Flashing replaces the device firmware, not
just the puzzle application. This is a self-build, so CrossPoint's official-only
LCP DRM service is not available. Do not rely on it for LCP-protected books.

### Offline SD-card updates (existing custom firmware)

CrossPoint's native **Settings → General → SD firmware update** already works
with the A4. No Wi-Fi, esptool, or USB bootloader mode is required. Download the
standalone `kobologicpuzzles-X.Y.Z-eego_a4.bin` from the hardware workflow
artifact or public versioned Release, not the USB installation archive.
Before copying, compare the SHA-256 with the provided `SHA256SUMS`
(`sha256sum --ignore-missing -c SHA256SUMS` from the download directory).
Back up the SD card, charge the battery (at least 40%, preferably fully),
copy the .bin to the SD card root, safely unmount/eject and open the device's
SD firmware update menu. Select the .bin and confirm; do not power off during
the update. The upstream updater checks the image, board, integrity and
partition size, and reboots into the new firmware. Your books and puzzle data
remain on SD. The firmware does not independently sign the image; obtain it
from the official project release. Keep USB/esptool available for recovery.

### Wi-Fi OTA updates

Subsequent online updates use CrossPoint's Settings > Check for updates UI,
Wi-Fi, and the inactive OTA partition. The dedicated GitHub release `esp32-ota` holds a small strict
manifest (format, version, board, byte length, SHA-256). Its version identifies a
separate `esp32-vX.Y.Z` release. The updater rejects malformed versions,
downgrades, wrong board/MCU, oversized/truncated downloads, hash mismatches,
and installation below 40% battery or without a reliable battery reading. Both the manifest and firmware are fetched via a dedicated HTTPS transport
using the embedded public roots, with certificate-chain, hostname and time
validation at every hop. Redirects are restricted to known GitHub release
hosts; the server CA override cannot affect OTA trust. Interrupted transfers
are aborted without selecting the inactive partition and can be retried from
the beginning (no partial-download resume). Other CrossPoint reader network
features retain their upstream behavior. The
existing CrossPoint ESP image validation still runs before selecting the boot
partition. HTTPS and the repository's release permissions are the trust
boundary; this is not independently signed firmware. Automatic recovery from
a boot-time crash is not guaranteed. Validate PR builds on physical hardware before merging a version bump; keep USB recovery available.

For maintainers, increase `apps/esp32/VERSION` for each firmware release.
Merging that change into main automatically runs the tests, builds and
packages the A4 firmware, publishes `esp32-vX.Y.Z` as a public experimental
prerelease, verifies the exact published binary and advances the `esp32-ota`
channel. A failed build or verification never advances OTA. The published
versioned assets are not overwritten; previously active versions cannot be
replaced or activated as downgrades. The user still confirms installation
on the device.

The **ESP32 A4 firmware** workflow also retains three manual modes:

- **build** (default): test and build the firmware; retain Actions artifacts
  without creating a GitHub Release.
- **publish** (main only): publish the verified versioned release with the
  standalone SD/OTA .bin, USB zip, manifest, SHA256SUMS and licenses, leaving
  the OTA channel unchanged.
- **activate** (main only): select a previously published version
  (`ota_version`, defaults to the current VERSION). Verify and advance its
  published manifest without rebuilding. Repeating activation for the
  same unchanged manifest is a no-op.

No ESP32 release is marked latest, and PR builds never publish firmware.
CI checks firmware size against the A4 0x640000 OTA partition and packages the
upstream license. The pinned upstream and extension sources correspond to the
versioned release tag.

On the real A4, serial logging can help diagnose TLS. Firmware 0.16.2 and
later logs the linked hash support (expected SHA-384=48 and SHA-512=64) and
the handshake error code/description with heap information. Certificate and
hostname checks remain enabled for puzzle server and OTA requests.

### Upstream updates

The **ESP32 CrossPoint upstream monitor** checks for newer stable CrossPoint
releases daily. It can also be dispatched manually with an explicit published
release tag (for example an A4 beta). It proposes forward-only changes to
the CrossPoint revision in `upstream.json` and bumps the
firmware patch version. SDK revisions follow CrossPoint's pinned submodules.
Only one automated upgrade PR is open at a time; it does not overwrite
manual compatibility fixes or recreate deliberately closed candidates.
The firmware workflow is dispatched with publishing disabled, building the
A4 and running host tests. Review the PR, fix any changed overlay contexts
and test on real hardware before merging. The reviewed version bump on main
triggers automatic publication and OTA availability.

If GitHub blocks automated PR creation, enable **Settings → Actions →
General → Allow GitHub Actions to create and approve pull requests** in the
repository (subject to organization policy). No additional PAT is needed.
The monitor does not automatically merge or approve its own PR.

The CA bundle has its own fingerprint and expiry check:
`python3 apps/esp32/check_roots.py`. Review the trusted roots
when upstream CA chains change; the bundle is intentionally curated rather
than a complete browser trust store.

## Development roadmap

| Phase | Client features | State |
| --- | --- | --- |
| 1–4 | Reading integration, OTA plumbing, server library, filters, sync, Fill-a-Pix and Nonogram | Implemented |
| 5 | Hashi | Implemented |
| 6 | Slitherlink | Implemented |
| 7 | Galaxies | Implemented |
| 8 | Link-a-Pix | Implemented |
| 9 | Nurikabe, Tapa, Heyawake (cell shading) | Implemented |
| 10 | Tents, Battleships, Akari (object placement) | Implemented |
| 11 | Masyu, Yajilin (loop drawing) | Implemented |
| 12 | Shikaku, Fillomino (regions) | Implemented |
| 13 | Shakashaka | Implemented |
| 14 | KOReader feature parity and UI consistency | Implemented (monochrome parity pass; platform differences above) |
| 14a | Public HTTPS roots and verified OTA transport | Implemented; physical validation pending |
| 14b | Automated upstream upgrade proposals | Implemented |
| 15 | Physical A4 optimization and OTA validation | Planned |

Physical validation can run in parallel as soon as the device arrives;
OTA activation remains gated by hardware verification.

## Milestones after the hardware proof of concept

- Validate reading EPUBs, touch, sleep/wake, saving, Wi-Fi, first USB flash,
  OTA, interrupted downloads and recovery on the actual A4.
- Validate the queue, sync, clue visibility and edge touch targets on physical hardware; tune the 50×50 and 40-download limits using actual free memory. Hashi additionally caps definitions at 750 islands / 1500 possible edges (covering generated 50×50 stock); especially large collections may exceed the cap. Very large payloads are refused when free heap is low; existing local progress is retained. Test the largest boards over HTTPS on physical hardware.
- Add other puzzle types with small-screen touch layouts, zoom/pan, and
  e-ink-aware rendering. Keep reading the default use case.

