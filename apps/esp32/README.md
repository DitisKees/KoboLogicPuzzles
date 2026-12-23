# EEGOREAD A4 client (experimental)

KoboLogicPuzzles for the ESP32-S3 EEGOREAD A4 is a reading-first extension of
CrossPoint Reader, pinned in [upstream.json](upstream.json) together with its
SDK submodules and desktop simulator.
The existing KOReader plugin and server are unchanged; the client uses the existing API.

The reader remains the main application. **Logic Puzzles** (the grid icon
on cover-grid home) opens the offline puzzle library. Version 0.16.2 enables the missing SHA-384/SHA-512 implementations required by modern TLS certificate chains and separates public experimental releases from OTA activation. Version 0.16.1 added rule-based Akari progress. All seventeen games use KOReader-compatible catalog filters, whole-library sync, offline queue
replenishment, and restoring started server puzzles. The original 10×10 Heart demo is
still available through **Play demo: Heart**, without a server or Wi-Fi.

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
   and refuses redirects. The native simulator uses host curl and its
   trust store instead. Never configure a public HTTP server.
3. **Browse** lists five catalog puzzles at a time. Switch between Fill-a-Pix,
   Nonogram, Hashi, Slitherlink, Galaxies, Link-a-Pix, Nurikabe, Tapa, Heyawake, Tents, Battleships, Akari, Masyu, Yajilin, Shikaku, Fillomino and Shakashaka. Tap the catalog heading to select a game directly. Tapa, Heyawake, Masyu, Yajilin and Fillomino follow the server’s 2–12 dimension range; Fillomino is additionally limited to 61 cells by the server’s numeric encoding; the other games support catalog dimensions up to 50×50
   on the A4. Tap the order control for newest first, oldest first, random,
   or balanced random; Next uses the matching server cursor. Settings → Title language
   accepts en (default), nl, original or another server-supported language code.
   Cached translations are only used when matched to the original; missing translations
   fall back to the original title. Metadata sync refreshes the cached translations.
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
   again. No automatic overwrite or background sync. A source/layout
   mismatch is reported instead of applying an incompatible response.
6. **Sync all** in the library synchronizes all downloads belonging to the
   configured server, including hidden solved boards. It streams the progress
   index (bounded per entry and by overall size) and skips clean unchanged
   revisions. If the index fails, it falls back to individual checks. Dirty
   boards always use revision-aware uploads. Conflicts require an explicit
   choice; no other board is overwritten. Conditional metadata refresh updates
   known original titles and Nonogram/Hashi/Galaxies/Link-a-Pix/Nurikabe/Tapa/Heyawake/Tents/Battleships/Akari ratings and Slitherlink difficulty without changing
   marks. Failed requests are retried on a later explicit sync.
7. In each game's Filters screen set **Queue** to 0–20 matching unstarted
   puzzles (default 0, disabled). Sync all refills after syncing pending
   changes using the exact same server filters and ordering as Browse. It
   excludes started, dirty, conflicting and other-server downloads, verifies
   each new board's progress, deduplicates by layout, and respects the
   combined 40-download limit. It does not evict existing boards. A shortfall
   is reported when matching stock or free capacity runs out.
8. **Settings > Restore started** explicitly looks for missing in-progress
   server puzzles and restores supported boards in groups of up to ten
   candidates. Repeat while more candidates remain. Already downloaded
   layouts and solved boards are skipped. This is separate from Sync all
   so removed downloads are not silently re-created. Settings also has a
   global Show solved toggle (hiding solved boards does not hide pending
   edits or conflicts). Tap All games in the offline library to filter the list by game.
   Continue opens the last played unfinished board in the current filter, or another
   started board if that one is unavailable; conflicting boards are excluded.
9. Remove a download only after resolving pending changes. Removal
   never deletes the server backup. Changing the server URL clears the
   old token; downloaded boards remain playable, but progress will only
   sync to the original URL.

The settings are stored on the SD card (`server.json`, including the
optional token in plaintext). Treat the SD card and its backups as
credentials. The simulator can also be preconfigured by writing
`fs_/.crosspoint/klp/server.json` with
`{"version":1,"origin":"http://192.168.1.4:8080","token":""}`.
A current API v2 server is required; no server or KOReader update is
needed for this firmware release. Filters and queue targets are in
`preferences.json` beside `server.json`. Earlier records and preferences are readable without migration; the new game filters default to Any and a disabled queue. For older translated titles whose original title was
not stored, the client only changes them if the original can be verified.
HTTP requests have bounded response sizes and timeouts; Wi-Fi is used
only when requested, with the reader's existing Wi-Fi connection UI.
Catalog and queue matching use current server metadata, not stale
ratings cached on the device.

### Playing a puzzle

The A4 uses a compact header and one row of eight gameplay buttons, leaving
536 × 627 pixels of its 552 × 768 portrait display for the board and clues
(up from 496 × 501). The **Tools** button opens secondary actions
(Redo, Check, Clue, Checkpoint, Restart and Fit grid); no gameplay action
is removed. All toolbar buttons remain at least 44 pixels high.

- **Fill / Cross / Clear / Cycle**: identical mark modes to the KOReader
  board; tap a cell or drag along a row or column. Repeating a fill/cross
  clears the starting mark; the whole drag is one undoable move.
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
- **Checkpoint**: save or replace a local checkpoint, or restore it as an
  undoable move.
- **Library**: return to the offline library without losing progress. The reader's
  standard Home key and edge light controls remain available.

**Hashi:** use the same compact layout, with dedicated Bridge, No br. (no
bridge), Clear, Groups, Pan, Undo and zoom controls. Tap two neighboring
islands, drag from one island to the other, or tap an unambiguous segment.
Bridge cycles one, two, then no bridge; No br. toggles an explicit
exclusion. Bridges cannot cross. Fulfilled islands have a struck-through
clue and a lighter ring; overfilled islands are outlined. In Groups mode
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
undoable move. Completed clues are struck through, their unused edges are
lightened, and inconsistent clues and junctions are flagged. Trace highlights
a connected wall sequence, fading other groups. Matching endpoint labels
rank sequences by length (A for the longest); Tools can switch to circles or
turn them off. Closed disconnected loops are not accepted as solved; a
single loop must fulfill all clues. Tools also provides Check, redo, checkpoint,
restart and fit. The overview, zoom and pan use the actual vertex geometry.
The stored edge order and progress key match the existing KOReader API.
The client bounds boards to 4,000 vertices, 6,000 edges and 3,000 faces,
with bounded response and local storage sizes. Large or complex boards can
be rejected on low-memory hardware; the limits still require physical A4
validation.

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

## Test without an EEGOREAD A4

The **ESP32 A4 firmware** workflow also builds the same reader and puzzle
overlay as a native desktop application using the CrossPoint Simulator
pinned in the same upstream lock. No physical device or
firmware flashing is involved.

From PR or manually dispatched workflow runs, download one of these artifacts:

| Artifact | Target | Launch |
| --- | --- | --- |
| `a4-simulator-linux-x64` | Ubuntu 24.04-compatible 64-bit Linux | Extract the tar.gz, install `libsdl2-2.0-0 libssl3t64 curl`, run `./start-a4.sh` |
| `a4-simulator-windows-x64` | Windows 10/11 x64 | Extract the zip and open `Start-A4.cmd` (includes SDL2/SDL3 and other runtime DLLs) |
| `a4-simulator-qa-linux` / `a4-simulator-qa-windows` | QA evidence | BMP screenshots and logs from automated gameplay |

Extract the complete archive to a writable folder; on Windows, do not run the
EXE from inside the ZIP or copy it without the accompanying DLLs. No MSYS2
installation is needed to run the Windows package. Place unprotected EPUBs
in the included `fs_/books/` directory. That folder and the rest of `fs_`
act as the virtual SD card, including puzzle progress and reading settings.
Keep a backup, and copy the folder to a new simulator build to retain your
progress. Click Logic Puzzles in the list home, or the grid-shaped icon in
the cover-grid home. Use mouse clicks and drags as touch input; Up/Down,
P, H and S model the page buttons, power, screen key, and sleep.

The simulator runs on the desktop's network through CrossPoint's host HTTP
shims (host `curl`); both native and device clients use the same API.
The demo remains local; downloaded puzzles use the existing server API.
The host simulator cannot validate
ESP32 memory use, panel ghosting/waveforms, battery consumption or actual OTA
partition writes. OTA is stubbed by upstream and never flashes the host.
The native build deliberately omits the physical VCOM panel calibration
setting; the real A4 retains it. Partial refresh uses the simulator's full
framebuffer redraw, rather than a physical panel-power transition.
The native preparation also aligns the simulator's A4 display insets, tab bar
and scale with the pinned hardware SDK; the original host profile's positional
initializer placed the grid home tabs outside the display. On Windows, reading
session timestamps use the CRT's thread-safe time conversion functions.

### Build the simulator from source

Prepare the pinned firmware checkout as above, and then from the repository root:

```sh
git clone https://github.com/crosspoint-reader/crosspoint-simulator.git simulator-upstream
SIM_PIN=$(python3 -c 'import json; print(json.load(open("apps/esp32/upstream.json"))["simulator"]["commit"])')
git -C simulator-upstream checkout "$SIM_PIN"
# Linux/WSL:
sudo apt install libsdl2-dev libssl-dev curl
python apps/esp32/simulator/prepare.py crosspoint-upstream simulator-upstream --host linux
cd crosspoint-upstream
pio run -e simulator_eego_a4 -t run_simulator
```

On Windows use UCRT64 MSYS2 GCC, sdl2-compat, SDL3, OpenSSL and pkgconf as configured in
CI, put the UCRT64 bin directory first in PATH, set PYTHONUTF8=1 and run the
preparation command with `--host windows --msys2 C:/msys64` (adjust for the
actual MSYS2 installation). Use the same pinned PlatformIO core as the
firmware. A second target `simulator_eego_a4_no_frontlight` models the
lightless A4 variant. The simulator config is generated from the pinned host
sample; preparation refuses to replace an unrelated platformio.local.ini.

On Windows, CI extracts the final distributable ZIP into a fresh directory,
launches Start-A4.cmd and runs the same gameplay smoke tests against the
packaged executable with PATH restricted to Windows system directories. This
prevents build-machine SDL3 or other MSYS2 dependencies from masking missing
DLLs in the actual artifact.

CI drives the native app through real scripted taps, long presses and swipes
rather than replacing the UI with a mock. It tests both Lyra list and cover-grid
homes, marking, clearing, undo/redo and saved progress. The extended list-mode
sequence also checks cycle, drag-as-one-move, error location, clue inspection,
checkpoint restore, confirmed restart, zoom, panning, overview navigation, and
restored viewport. A loopback API fixture also exercises actual catalog requests, rectangular board downloads, offline saves, failed uploads, revision conflicts and explicit server-copy resolution. Phase 4 also exercises persisted filters, source selection, Nonogram gameplay, a streamed mixed-game progress index, conditional metadata refresh, queue refill, unchanged sync, and restore of missing started progress. A dense 30 × 30 offline Nonogram additionally tests automatic fitting, individual fulfilled clues and undo, clue inspection, zoom/pan, the Tools menu and saved progress. A mixed 35 × 50 Nonogram captures one- and two-digit clues at three zoom levels, including a fulfilled run and its clue dialog. A Hashi loopback scenario checks filters, bridge pulls and uploads, tap/drag, undo, exclusions, group highlighting, zoom, queue refill and restoration. A Slitherlink loopback scenario checks irregular-grid edge selection, fulfilled clues, trace, overview, filters, sync, metadata refresh, queue and restoration. A Galaxies loopback scenario covers the persisted picture variant, blocked center walls, region completion, open edges, swipe/undo, picture overview, metadata, progress upload, offline queue and restore. A Link-a-Pix loopback scenario covers two partial paths, joining and backtracking, white marking, swipe, picture overview, metadata, sync, queue and restoration. Nurikabe, Tapa and Heyawake scenarios check locked clues, completion, filters, undo/redo, progress uploads, queue refill and restoration (excluding blank progress). Tents, Battleships and Akari scenarios include fixed objects, missing totals, completion, filters, overview, undo/redo, progress uploads, queue refill and restoration. Masyu and Yajilin scenarios check cell-edge drawing, trace, locked arrows, shading, completion, filters, overview, undo/redo, native-mask uploads, queue refill and restoration. Shikaku and Fillomino scenarios verify rectangle overlap protection, drawing, locked givens, number selection, pick, completion, filters, overview, undo/redo, native progress, queue refill and restoration (including blank rectangles or given-only marks). Shakashaka tests cover direct game selection, fixed clues, triangle orientation, completion, undo/redo, translated title caching, overview, native-mark sync, queue, restoration and filtered Continue. Each test has its own virtual SD card; logs and screenshots
are retained even on failure. Run locally after building (under Xvfb on
headless Linux):

```sh
python apps/esp32/simulator/smoke.py crosspoint-upstream/.pio/build/simulator_eego_a4/program simulator-qa
```

Use `program.exe` on Windows. The desktop builds are Actions artifacts,
independent of the manual OTA activation gate.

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
a boot-time crash is not guaranteed. Hardware validation and USB recovery are
required before activating a release for OTA.

For maintainers, dispatch **ESP32 A4 firmware** from main with one of three
modes. Increase VERSION for each new firmware release:

- **build** (default): build the firmware and simulators; retain Actions
  artifacts without creating a GitHub Release.
- **publish**: require successful firmware and simulator checks, then publish
  a public experimental prerelease `esp32-vX.Y.Z` containing the standalone
  SD/OTA .bin, USB zip, versioned manifest, SHA256SUMS and licenses. This
  does not alter the OTA channel. Test the release on physical hardware.
- **activate**: after verifying that exact published .bin on a real device,
  select the version (`ota_version`, defaults to the current VERSION).
  No firmware rebuild is performed. The job downloads and verifies the
  published manifest and binary, rejects wrong board/version/length/digest
  and rollbacks, then advances the public `esp32-ota` manifest. Repeating
  activation for the same unchanged manifest is a no-op.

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
the CrossPoint and simulator revisions in `upstream.json` and bumps the
firmware patch version. SDK revisions follow CrossPoint's pinned submodules.
Only one automated upgrade PR is open at a time; it does not overwrite
manual compatibility fixes or recreate deliberately closed candidates.
The firmware workflow is dispatched with publishing disabled, building the
A4 and both desktop simulators and exercising their smoke tests.
Review the PR and fix any changed overlay contexts before merging. Physical
testing and a separate explicit OTA activation dispatch remain required.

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

