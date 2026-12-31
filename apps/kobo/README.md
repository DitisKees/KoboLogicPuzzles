# Kobo Logic Puzzles for KOReader

## Install and open

1. Install KOReader on the Kobo Aura H2O using its installation guide. [KOReader installation on Kobo](https://github.com/koreader/koreader/wiki/Installation-on-Kobo-devices)
2. Copy the entire [kobologicpuzzles.koplugin](kobologicpuzzles.koplugin/) directory into the Kobo’s `.adds/koreader/plugins/` directory. Restart KOReader.
3. Open **Tools → Kobo Logic Puzzles → Settings → Home server URL**. Enter the server’s HTTP address on your trusted home network, for example `http://192.168.1.10:8080`, or its HTTPS DNS hostname for authenticated remote access. In Settings → API access token, enter or import your device token, then select Test connection. See the [secure deployment guide](../server/SECURE-REMOTE-ACCESS.md). Never send a token over HTTP.
4. Choose **Sync now** on the home screen. On a fresh installation, the app restores any backed-up boards and then downloads puzzles. To download a specific puzzle, open its game and choose **Browse server catalog**.

The home screen groups Nonogram, Fill-a-Pix, Nurikabe, and Shakashaka under **Cell shading** and Hashi, Slitherlink, and Link-a-Pix under **Line drawing**. Galaxies and Shikaku are under **Region partitioning**. Tents and Trees and Battleships are under **Object placement**. Tap a game to open its offline library. **Continue** opens an unfinished puzzle directly when one is available. Sync now, Settings, and Continue remain visible while you scroll through the game list. Use the back arrow in the catalog to return to the game library, and the back arrow in the library to return home.

Enable **Settings → Hide solved puzzles** to hide completed puzzles across all game libraries and server catalogs. Home counts reflect visible offline puzzles. The setting is off by default; toggling it off restores the solved entries. All puzzle data, progress and backups remain intact, and puzzles with unresolved sync conflicts remain accessible in the offline library.

Use **Settings → Visible puzzle types** to show or hide individual games on this device. At least one game stays visible. Hidden games do not appear on the home screen or Continue and are skipped for automatic downloads and restoration of missing boards. Existing local puzzle files and pending progress remain intact and continue to sync. Re-enable the game to see its library or resolve a conflict. Metadata refresh skips completed puzzles while normal revision-aware progress sync continues.

## Display profiles

**Settings → Display profile** controls the plugin's appearance on this device.

- **Automatic** (default): chooses the palette based on KOReader's e-ink and color capabilities, the Color rendering setting and the framebuffer format.
- **Black-and-white e-ink**: preserves the original grayscale appearance and memory-efficient buffers, including on a color device.
- **Color e-ink**: limited, higher-contrast colors. Colored updates use KOReader's normal UI refresh rather than low-fidelity fast/A2 refresh, with a dithering hint on physical e-ink devices.
- **Color LCD/OLED**: richer colors and normal UI updates. On LCD/OLED hardware, single-finger panning follows the drag in cell-sized steps instead of waiting for release; marking gestures are unchanged. E-ink devices retain their existing refresh behavior even when the LCD palette is selected.

The manual choices select the palette, not hardware waveforms. Color profiles safely fall back to black and white when KOReader has color rendering disabled, reports no color display, or lacks an RGB framebuffer or compatible drawing operations. Enable Color rendering in KOReader's Screen settings if appropriate; some devices require a KOReader restart. The menu shows the effective profile. The plugin never changes KOReader's global setting.

Color profiles include colored Hashi island states, Akari illumination and connection inspection for Hashi, Slitherlink, Masyu and Yajilin. On a color display, press **Groups** (Hashi, Masyu, Yajilin) or **Trace** (Slitherlink) once to inspect a selected group, again to color all connected groups, and a third time to return to editing. Tapping a group in all-groups mode emphasizes it with thicker strokes. Hashi group labels rank by connected island count; Masyu and Yajilin rank by connected segment count. The largest group is A, then B, and so on. Equal sizes are ordered top-to-bottom, then left-to-right. These labels also appear on monochrome displays, and are recalculated as groups change. Colors are reused when there are more groups than available accents; the selected-group mode, line thickness, endpoint markers and text remain useful without relying on color alone. On monochrome displays the existing two-state tool behavior is unchanged.

Link-a-Pix shows unfinished paths in blue, emphasizes the active path and leaves completed paths and the finished picture black and white. Libraries do not persist inspection overlays: their previews show normal gameplay marks, including incomplete Link-a-Pix paths on color screens. Nonogram uses color in clue gutters for selection, satisfied clues, and impossible lines; the artwork itself stays monochrome. Fill-a-Pix uses colored clue-state cues without recoloring filled cells. Shakashaka retains black triangles and uses colored numbered-square feedback. Shikaku and Fillomino use light, adjacency-aware region fills and visible boundaries; Heyawake uses room fills and clue feedback. Nurikabe highlights island regions and conflicts. The Groups tool in Nurikabe, Tapa, Heyawake and Fillomino supports selected/all/off inspection on color screens. Non-picture Galaxies uses distinct region fills; picture Galaxies retains the black/white centers and artwork, with completion accents on the playing grid. Overviews and previews use the same normal-state colors where visible at their scale.

Akari uses yellow illumination and lamps, with red conflicts and green accents on satisfied numbered walls. Tents and Trees uses green tree/grass marks and warm brown tents; Battleships uses dark blue ships and lighter blue water, with colored fleet counts. Red outlines indicate definite local placement violations (touching tents or ships, tents with no adjacent tree, bent or oversized ships, or contradictory fixed ship shapes/fleet counts); these hints use only your current marks, never the stored solution. They are not a proof of solvability. All object symbols, fixed clues and numeric totals retain their original shapes. Colored compact views retain object and conflict colors; Hashi and Slitherlink previews show normal clue state without persisting inspection overlays.

Active game controls use a colored outline and light fill. Library/catalog status labels for solved, in-progress and conflicting records have green, blue and red backgrounds, respectively; syncing has a blue highlight on the pinned home control. Status words, symbols and disabled controls remain independently legible. All monochrome controls retain their previous appearance. KOReader's existing night mode is respected: the plugin paints normal logical colors, and KOReader applies its own inversion once. On a color device, inverted hues are therefore the native KOReader night-mode equivalents rather than a separate theme. No actual multicolor puzzle content is introduced.

The profile is stored in local plugin settings, not synchronized or applied to puzzle IDs, marks, checkpoints or server data. No server update is necessary. Color e-ink has automated software rendering coverage but physical panel calibration (contrast, ghosting, dithering and update latency) remains pending because a color e-ink device is not currently available. The palette has deliberately limited, high-contrast opaque colors. It uses native UI updates, not custom device waveforms, and doesn't force color rendering or change global night-mode settings.

Catalog browsing and sync require a home server with API v2. You can open any of the game libraries offline.

Download `kobologicpuzzles.koplugin.zip` from the release and extract its `kobologicpuzzles.koplugin` folder. The workflow also publishes test ZIPs as build artifacts. [Plugin releases](https://github.com/DitisKees/KoboLogicPuzzles/releases) · [Build workflow](https://github.com/DitisKees/KoboLogicPuzzles/actions/workflows/kobo-plugin.yml)

See the [home server setup](../../README.md#running-the-home-server) for running the .NET server and the [API contract](../../contracts/README.md) for how the client exchanges puzzle and progress data.

## Update the plugin

For a manual update, exit KOReader and replace only `.adds/koreader/plugins/kobologicpuzzles.koplugin/` with the folder from the new ZIP. Restart KOReader. Your server URL, puzzle progress, and checkpoints live in the separate `.adds/koreader/kobologicpuzzles/` directory on a standard Kobo installation. You can copy that data directory to your computer for a full local backup, including checkpoints; exclude `server-credential.json*` (including its backup and staging files) and `server-token.txt` unless you deliberately make a protected credential backup.

**Settings → Low battery protection** is enabled by default on battery-powered devices. At 6–10% the plugin shows a one-time warning during each discharge; at 5% or below it immediately finishes and saves pending puzzle moves and pauses gameplay, new puzzle downloads, sync, plugin updates, and destructive puzzle actions. Existing atomic file writes and in-flight requests can finish; sync stops before its next request. You can return to the library directly from the warning when the board is visible, or dismiss the warning and use the Library button. When another game dialog is open, dismiss both dialogs before leaving. Plugin settings and normal KOReader exit remain available. Connecting a charger or recovering above 5% unlocks automatically. The plugin checks on opening, waking, charging changes, during play, before network operations and once per minute while open and awake (using KOReader’s cached battery reading). This is not a system-wide lock or a guarantee against sudden shutdown; the setting can be turned off and devices without reported battery information are not initially locked.

**Unexpected shutdown / battery drain:** the plugin keeps a fully flushed mirror of settings and the current API credential, and recovers a damaged or missing file from its mirror or a valid interrupted staging file. Puzzle progress has its own recovery files. Clearing a token or changing the server's HTTPS origin invalidates both stored copies, so recovery cannot silently restore a successfully cleared token. If neither settings copy survives, defaults are used and the plugin reports the problem. A surviving token stays bound to its original HTTPS origin: confirm the original full server URL (including any deployment path) to use it again. No settings are sent to the server. Make a private USB backup before attempting manual file recovery; never share token-containing files. Recovery cannot guarantee protection against corruption of the whole filesystem or recover data that was never saved. Use the updated plugin to clear the token, or remove **all** `server-credential.json*` files with KOReader closed when deliberately deleting a credential via USB or rolling back to a version that predates credential backups. Clearing locally does not revoke a token at the server.

Open **Kobo Logic Puzzles → Settings → Update plugin** to check for a newer release. If Wi-Fi is off, the plugin follows KOReader’s Wi-Fi activation setting and can connect without leaving the plugin. After you confirm the install, KOReader offers to restart. The installer keeps the former plugin beside the new one as `kobologicpuzzles.koplugin.previous`. With KOReader closed, you can restore it by moving the new folder aside and renaming the backup to `kobologicpuzzles.koplugin`.

For a public repository, the updater can use published releases anonymously. If a private repository denies release access, use a **fine-grained personal access token** limited to `DitisKees/KoboLogicPuzzles` with **Contents: Read-only**. Save it in `kobologicpuzzles/github-update-token.txt` under KOReader’s data directory. The plugin uses it only to call GitHub’s API. [GitHub release asset permissions](https://docs.github.com/en/rest/releases/assets#get-a-release-asset)

### Publish an update

Bump `version` in `kobologicpuzzles.koplugin/_meta.lua` and push or merge the change to `main`. After the smoke tests pass, the workflow creates the `kobo-v<VERSION>` tag on the tested commit and publishes the ZIP to its GitHub Release. Changes that keep an already published version still produce a downloadable workflow artifact. [Build KOReader plugin workflow](../../.github/workflows/kobo-plugin.yml)

The updater and HTTPS puzzle transport validate the server certificate using the bundled Mozilla CA store from curl, dated 2026-11-05, and verify the requested hostname. The bundle is licensed under MPL 2.0, included beside it. [CA bundle source](https://curl.se/docs/caextract.html)

## Play Nonogram

- Choose **Fill**, **Cross**, **Clear**, or **Cycle**. Tap a cell or drag along a row or column to apply the mark. In **Cycle** mode, single taps fill, cross, then clear the cell after a brief delay. Double-tap an empty cell to cross it in one move. A drag applies the starting cell’s next mark along the line. In **Fill** or **Cross** mode, starting on a cell with the selected mark erases the run. Hold the drag at the edge of the grid to keep marking as it scrolls. **Undo** and **Redo** apply to the whole drag.
- Drag in **Pan** mode or start a drag in a clue gutter to move the visible grid. On devices with multitouch, a two-finger drag pans in any mode. **Overview** shows the full board. Tap it to jump to an area. Use **−** and **+** to change cell size. Enable **Nonogram → Game settings → Row and column numbers** to label every fifth row and column along the grid edges on boards at least 20 cells wide or tall.
- Choose **Nonogram → Game settings → Auto fill trivial lines**: **Off** (default), **At puzzle start** (only on a new or restarted puzzle), or **After every move** (also runs at the start and after each committed tap or drag). It completes any row or column with exactly one arrangement compatible with its clues and current marks, including required crosses. Newly determined lines can trigger further unique lines. It never uses the stored solution or runs merely when reopening saved progress. Automatic deductions are separately undoable; restoring a checkpoint or undoing/redoing does not trigger a new pass. The original automatic crosses on completed lines remain unchanged. A previously enabled boolean setting migrates to After every move.
- Completed clues are struck through in the grid and the clues popup. Tap a clue gutter or hold a cell to open the full list. Set the visible clue limit in **Nonogram → Game settings → Clues to show**. Each gutter fits as many clues as its space allows, with an ellipsis when more are available. Pan all the way left or up, then continue dragging right or down to reveal earlier clues. The gutter expands while retaining playable cells and scrolls through longer lists if necessary. Reverse the pan to return to the normal clue limit; the expansion is temporary and is not saved with the puzzle. Completing a row or column crosses its remaining blank cells. **Undo** removes those automatic crosses as a separate step. A black bar beside a row or column marks a conflict between its clues and the current marks.
- Before trying a guess, choose **Checkpoint → Save checkpoint**. Each puzzle has one local checkpoint. Choose **Restore checkpoint** to return to those marks. If you restore by mistake, **Undo** brings back the marks you had before restoring.
- Tap **Check** to compare filled and crossed cells with the known solution, when available. It reports how many marks disagree without revealing their locations. For a puzzle downloaded before solution support was added, the first check needs the updated home server and network access to look for the solution. Subsequent checks work offline once the solution is cached.
- Marks and the viewport save locally as you play. The library shows the percentage of cells filled or crossed and a miniature of your marks for started and solved puzzles. It lists in-progress puzzles first. The game marks a board solved when the filled cells satisfy both sets of clues.

## Play Hashi

- Start near a numbered island and swipe up, down, left, or right. Even a short swipe cycles through one bridge, two bridges, and zero bridges to the next island in that direction. You can also select **Bridge**, tap an island, and repeat taps on its neighbor. Tap the selected island or an empty cell to deselect it. With taps, **No bridge** toggles a crossed-out candidate, and **Clear** removes either kind of mark.
- An island turns grey and its number is struck through when it has the right number of bridges. A white number on a black island means it has too many. Bridges cannot cross. To solve the puzzle, match every number and connect all islands in one network. The optional dotted guides show candidates around the selected island. Toggle them in **Hashi → Game settings → Candidate bridges**.
- Select **Pan** for safe one-finger navigation starting anywhere on the playable grid, including directly on an island. Swipes and accidental taps in Pan mode never edit bridges; choose **Bridge**, **No bridge**, or **Clear** to resume editing. A two-finger drag still pans in any mode, and a one-finger drag away from islands still pans in editing modes. Use **−** and **+** to change scale, or open **Overview** and tap an area to jump there. The game saves your view and marks as you play. **Undo**, **Redo**, **Checkpoint**, and **Restart** are available offline.
- **Check** counts decisions that disagree with the stored solution. A single bridge on an edge that ultimately needs two is accepted. The library shows bridges placed as a percentage of the total required, alongside a thumbnail of the current board.

## Play Fill-a-Pix

- Fill cells so every clue matches the number of filled cells in its surrounding 3×3 area, including the numbered cell itself. The grid is solved when all counts match. When all cells around a clue are marked and the count matches, the clue disappears on a black cell and is struck through on other cells. A border around a number marks a conflict.
- Tap or drag with **Fill**, **Cross**, **Clear**, or **Cycle**. Numbered cells turn gray when crossed. Hold a numbered cell or select it and tap **Clue** to inspect its counts. **Check** compares your marks with the source solution when available and checks clue conflicts otherwise.
- Use **Pan**, two-finger panning, **Overview**, and **−** or **+** to navigate large grids. **Undo**, **Redo**, **Checkpoint**, and **Restart** work offline. Your marks and position save as you play.
- **Fill-a-Pix → Game settings** offers three independent, off-by-default switches: **Auto cross zeros** (all cells around 0), **Auto fill full neighborhoods** (9 in the interior, 6 on an edge, 4 in a corner, or the actual clipped capacity on a narrow board), and **Auto cross matched clues** (remaining unknown cells around a positive clue that already has the required fills). Zero clues are governed only by their own switch.
- Enabled Fill-a-Pix assists run when opening or restarting a board and after a committed tap or drag. They never overwrite a marked cell or use the stored answer. Automatic deductions are undoable separately; undo/redo and checkpoint restoration do not trigger fresh deductions. Reopening or making a new move may apply enabled deductions again. Disabling a switch leaves existing marks in place.
- The catalog and library show the puzzle’s source and any author credit supplied by the server. Fill-a-Pix has its own offline queue and width and height filters, including dimensions above 100.

### Metadata synchronization

Sync checks puzzle ratings, attribution and translated titles in bounded batches. Newly downloaded definitions and records already checked during the same sync are not checked twice. When supported by the server, up to 200 IDs are checked per POST request and only changed metadata is returned. Each fingerprint is stored atomically with its puzzle record; interrupted batches can be retried safely. Older servers and reverse proxies continue using the existing GET requests. The first conditional sync establishes fingerprints; subsequent syncs avoid rewriting unchanged puzzle records. Progress backup and conflict handling are unchanged.

## Play Slitherlink

- Tap a segment in **Draw** mode to draw it. **Cross** marks an edge as excluded and **Clear** removes a mark. A numbered cell counts the drawn segments on its own boundary. Draw one closed loop with no branches or crossings. Clues turn gray when the count matches, and a black background marks a conflict.
- Use **Pan** or a two-finger drag to move the view. Use **−** or **+** to change scale. Tap a location in **Overview** to jump there. **Check** compares your marks with the saved solution. **Undo**, **Redo**, **Restart**, and **Checkpoint** work offline.
- Tap **Ends** to select Off, Circles, or Matching labels. The preference is saved across puzzles. Matching labels identify both ends of each connected wall sequence, including endpoints outside the current view. A denotes the sequence with the most marked walls, B the next longest, and so on (AA after Z). Equal lengths are ordered by the uppermost endpoint, then leftmost; closed loops use their uppermost vertex. Labels update as you edit, undo or redo, independently of group colors; very small overview scales use circles for legibility. Undecided guides around fulfilled clues fade without changing any marks.
- Long-press an existing wall, or tap **Trace** and then a wall, to highlight its connected sequence. Other walls dim, and the status bar reports the sequence label, wall count, open endpoints, closed loops, or invalid junctions. Tap another wall to select its sequence. In **Overview**, tap a wall to trace it or an empty area to jump to that location. Tap **Trace** again or select an editing mode to exit. Tracing never changes puzzle marks or uses the saved solution.
- Choose **Game settings → Catalog and queue filters** to select tilings, sources, nominal dimensions, and difficulties. **Filters** in the server catalog opens the same settings. **Source → Refresh sources** loads collections currently available on the home server. The library and catalog show the number of cells, which varies by tiling at a given nominal size.

## Play Nurikabe

- Open **Nurikabe** under **Cell shading**. Tap or drag with **Fill** to mark the sea or **White** to mark island cells. Numbered cells stay white.
- The sea must connect by sides and contain no black 2×2 block. Each white island must connect by sides and contain one clue equal to its area. A clue is struck through once the marked island matches its area. Outlined cells show conflicts.
- **Check** compares your sea and island marks with the verified solution. **Rules** shows the rules offline. Use **Pan**, zoom, and **Overview** to move across large boards. **Restart** clears your marks and keeps the clues.
- The catalog and offline library display the collection or generator beside the difficulty and solvability ratings. Use **Game settings → Catalog and queue filters** to choose a source, dimensions, difficulty or solvability.

## Play Tents and Trees or Battleships

Open either game under **Object placement**. In **Cycle**, tap an editable cell to cycle between occupied, empty, and undecided. Use **Tent** or **Ship** and **Grass** or **Water** to set a mark directly. Tap a clue gutter or hold a cell to read its totals. Shaded clues are fixed.

- In **Tents and Trees**, match every tree to its own tent through a shared side. Tents cannot touch, including diagonally.
- In **Battleships**, place the indicated fleet as straight ships. Different ships cannot touch, including diagonally. The footer and **Fleet** show miniature ships with counts by length. Mark water at both ends of a ship to count it before the puzzle is solved.

Use **Pan**, zoom, or **Overview** to move across larger grids. **Check** compares your marks with the verified solution. Both games save progress and view automatically and support undo, redo, checkpoints, restart, and server recovery.

## Play Link-a-Pix

Open **Line drawing → Link-a-Pix**. Start at a number in **Draw** mode and drag through cells to a matching number. Count both endpoints in the length. Tap a clue or open path end, then tap along a row or column to extend precisely. Turn or backtrack by moving through the preceding cells. You can start editing from either end of a completed path. Hold a path or use **Clear** to erase it. **White** marks an optional background cell.

Completed paths fill in the picture. A **1** paints itself. Use **Overview** to jump around while playing and see the finished picture after completion. **Check** compares drawn connections and white marks with the verified solution without revealing mistake locations. It works offline when the solution is saved. If a puzzle was downloaded without the solution, the first check requests and caches it from the home server. The plugin saves the grid and view, and supports whole-gesture undo and redo, checkpoints, restart, and server sync and restore.

## Picture Galaxies

Use **Game settings → Catalog and queue filters → Puzzle type** (or **Filters** in the server catalog) to choose Picture (black and white), Classic (single color), or Any. Picture puzzles have both black and white centers and reveal an image when solved. This filter applies to catalog browsing and future queue downloads; existing local puzzles remain playable. Update the server to use it.

Open **Region partitioning → Galaxies**. Tap an internal edge or drag along grid lines in **Wall** mode to draw boundaries. **Open** marks an edge you intend to leave open. **Clear** erases edge marks. Each region must contain one whole center and match itself when turned 180°. Closed regions with solid centers shade in. Use **Pan** or two fingers to move, **−** and **+** to zoom, and **Overview** to jump across large boards. Once solved, Overview displays the finished picture. **Check** reports disagreements with the saved solution without revealing where they are.

Closed white regions appear without outlines in **Overview**. Library progress shows the percentage of cells in valid closed regions, including regions with either color of center.

## Akari progress

Akari (Light Up) measures satisfied rules, not manual marks. The library percentage counts white cells illuminated by at least one lamp that sees no other lamp, plus numbered walls with exactly the required number of adjacent lamps, divided by all white cells and numbered walls. Unnumbered walls and optional No lamp marks add no credit. Zero clues can already be satisfied; a blank board still appears as Not started. Only a valid solution earns full progress. The status line shows unlit cells, unfulfilled numbered clues and conflicts (conflicting lamps and numbered walls). Undo and redo recalculate progress without consulting the solution.

## Play Shikaku or Shakashaka

The home server can import both games from Puzzle Team. Download a board from the server catalog or through **Sync now**. [Source settings](../server/ImportedGrids/README.md)

- In **Shikaku**, drag or tap opposite corners in **Draw** mode. To span the screen, tap the first corner, jump in **Overview**, then tap the other corner. A rectangle must have one clue and match its area. Invalid rectangles shade darker and overlaps are rejected. Use **Delete** and tap a rectangle to remove it.
- In **Shakashaka**, use an arrow to choose a black triangle's corner, or tap repeatedly in **Cycle**. Use **White** to mark a full white cell. White areas must form rectangles, including rectangles rotated 45°. Numbered black cells count triangles sharing a side.

Both games support zoom, pan, overview, undo, redo, checkpoints, and offline **Check**. The app saves the marks and view as you play.

## Play Logic Grid (Logigram)

Open **Deduction → Logic Grid**. The traditional triangular grid shows all
category pairs with fixed row and rotated column labels. Use **Cycle**, **Yes**,
**No**, or **Clear** to mark cells. Swipe or drag to pan, use **−** / **+** or
pinch/spread to zoom, and **Fit** to see the entire grid. On LCD/OLED the grid
follows the drag when the color LCD profile is active. Tap a label to read its
full text. **Clues** opens the separate checklist; return to **Grid** without
losing the viewport. **Check** highlights and reveals an incorrect mark, and
undo/redo, marks, clue checkmarks and the viewport work offline.

A horizontal minus denotes no relation. **Settings** in the board (or **Game settings** in the library) offers three independent, initially disabled assists:

- **Auto exclude alternatives:** a confirmed match excludes other possibilities in its row and column.
- **Auto confirm last possibility:** when only one blank remains in an unmatched row or column, mark it as a match.
- **Auto propagate known relations:** copy known matches and exclusions across category pairs when two items are confirmed to match.

The assists use only entered marks, not the clue text or answer. They fill
blank cells after a manual Yes or No entry, never overwrite existing marks,
and can be undone together with the triggering move. Clearing a cell or
toggling a clue does not trigger auto-fill.


## Backup and offline puzzles

Set **Settings → Autosave interval** to choose how often changed marks and views save locally in every game. The default is 2 minutes. Returning to the library also saves pending changes. On a device with a frontlight, tap the lightbulb next to **Library** to open KOReader’s frontlight controls.

**Sync now** pulls changes from your other devices, uploads local moves, and tops up each available game. While syncing, the button reads **Syncing…** and the home screen shows the current step. A summary reports completion or an incomplete sync. Use the same server on both Kobos and sync before switching devices. If both Kobos edited the same board offline, open the puzzle marked **Sync conflict** in its library to choose a copy.

For cross-device sync, update the home server and install plugin version **1.11.0** or later on each Kobo. Replacing an existing backup on the updated server requires a revision supplied by the updated plugin.

Hold any puzzle in its offline library and choose **Delete local puzzle** to remove its download, unsynced moves, and checkpoint from this Kobo. Its last server backup is kept. You can download the puzzle and its saved progress again from the server catalog. Sync may also download it again when it matches the active filter.

Set each game's target under **Game settings → Offline queue size** in its library. **Catalog and queue filters** apply to browsing and downloads. Sync reports open queue slots when the server has fewer matching puzzles available. Downloaded boards remain playable offline. The home screen shows the last successful progress backup.

Choose **Game settings → Catalog and queue filters → Puzzle order** to select Newest first (default), Oldest first, Random, or Balanced random independently for each game. These options require a server that supports catalog ordering. They apply to the server catalog and future offline downloads, not puzzles already on the device. Balanced random alternates available sources rather than favoring large collections. Random orders are stable while paging; **Shuffle again** starts a fresh traversal. Newest and oldest use first arrival on the server; dates for already imported puzzles were not historically recorded, so their initial relative order is approximate. Choose difficulty and size filters explicitly to constrain ordered downloads.

With an updated home server, **Browse server catalog** shows matching unsolved puzzles first in every game. Solved puzzles fill any remaining space once the unsolved matches run out. The order uses progress backed up to the server.

For Nonogram width, height, and difficulty, Hashi grid size, or Fill-a-Pix width and height, type one value, an inclusive range such as `20-30`, or comma-separated values such as `20,30,50`. You can combine ranges and values in one field, for example `20-30,50`. Hashi sizes use steps of 5 and Nonogram difficulty uses quarter-star steps. For Nonogram or Hashi solvability and Hashi difficulty, select the entries you want and tap **Save**. A puzzle must match one choice in every configured field. Use **Any** or leave a numeric field blank to clear it. Ranges and multiple selections require a home server that supports them.

On a clean KOReader installation, install the plugin, enter the same server URL, and choose **Sync now** to restore your boards. Local settings and board files live in the `kobologicpuzzles/` folder in KOReader’s data directory.


Nonogram and Hashi also offer a **Source** filter. Hashi has individual width and height filters for rectangular boards. The catalog and offline library display the publisher or generator. [Collection availability](../server/Collections/README.md)

## Rehearse the update on Kobo

Use the tested plugin ZIP and a test server with generated fixtures. To seed the three test sizes, pause the generator worker on the test server and run `hashi-generate` with the following values and the default expansion and upstream difficulty. [Generator CLI](../server/Hashi/README.md)

| Grid | Seed | Density | Library title |
| --- | --- | ---: | --- |
| 20×20 | `00000065` | 10 | Hashi 6590e7 |
| 35×35 | `00000066` | 20 | Hashi 331046 |
| 50×50 | `00000067` | 10 | Hashi 9db7d1 |

1. On the current plugin, sync pending moves. Record the last backup time and open a large saved Nonogram to note its marks, checkpoint, and position.
2. Back up the active plugin and its data directory, then install the candidate using the [manual update instructions](#update-the-plugin).
3. Eject the Kobo, open KOReader, and check that **Tools** has one **Kobo Logic Puzzles** entry. Before changing the server URL, reopen the large Nonogram with Wi-Fi off. Verify its marks, viewport, clues, and checkpoint.
4. Exit KOReader and set the original data folder aside. Restart with empty plugin data, enable Wi-Fi, and enter the test server URL. Open **Hashi** under **Line drawing**, then download **20×20**, **35×35**, and **50×50** boards. Use **Browse server catalog** and the size filter if the offline queue fills with other sizes.
5. Disable Wi-Fi. On each size, drag between neighboring islands to cycle through one, two, and zero bridges. Try a crossing, mark no bridge, undo and redo, and test zoom, Pan mode (including drags starting on islands without creating bridges), two-finger panning, and overview jumps. Note tap accuracy near screen edges and whether ordinary moves avoid a full-screen flash. Reopen the game after a KOReader restart to verify marks and viewport.
6. Finish a test puzzle offline and use **Check**. Back up that board and an unfinished one to the test server. With KOReader closed, archive the test data and reinstall the candidate from the ZIP. Start with empty plugin data, connect to the test server, and sync. Verify the restored boards offline.
7. To return to the live setup, exit KOReader. Archive the test plugin and test data separately, then put both original folders back in their original locations. Eject the Kobo and verify the original server URL, the single Tools entry, and the large Nonogram.

Record the Kobo model, KOReader version, tested server and plugin revisions, and the results for each size. Record any missed taps, slow redraws, or differences between the saved and restored boards.

## Desktop smoke test

The GitHub Actions workflow packages the plugin and runs these checks on pushes to `main` and pull requests targeting `main` that change the plugin, the smoke test, or the workflow. It also supports manual runs.

From an extracted KOReader Linux runtime directory, run the game and sync checks with its bundled LuaJIT. Replace the two absolute paths with paths from your checkout.

```sh
KO_HOME="$(mktemp -d)" SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software KO_MULTIUSER=1 \
  ./luajit /path/to/KoboLogicPuzzles/tests/kobo/smoke.lua \
  /path/to/KoboLogicPuzzles/apps/kobo/kobologicpuzzles.koplugin
```


### Display profile validation

The existing KOReader CI job runs the full original monochrome suite and a 17-game matrix using KOReader's actual BB8 and RGB32 blitbuffers. The matrix exercises both color palettes, switching back to mono, disabled-color fallback, cache invalidation, active-control RGB values, normal/inverted framebuffer pixels, edits and undo/redo, compact previews, overviews and cached/full repaint equality. Separate checks verify object/conflict pixels, group/region colors and preservation of monochrome pictures. Large 50×50 object-placement and 118×100 Fill-a-Pix fixtures report gesture/undo CPU timing and allocated buffer size, and enforce bounded buffer allocation. Sync fixtures check that progress and checkpoints survive profile changes and that the preference is never sent to the server. These are software checks, not panel timing measurements.

Use the following checklist on actual hardware after installing the candidate ZIP, without changing the server:

| Device / profile | Device validation |
| --- | --- |
| Black-and-white Kobo | Automatic and explicit mono must look identical. Verify familiar layout, marks and constraints, large board drag/pan/zoom, undo, overview, pinned home controls and night mode. Check the color profiles fall back to mono if selected. |
| Android LCD/OLED | Enable KOReader Color rendering if necessary. Test Automatic, color LCD/OLED, color e-ink and explicit mono; try all color cues, Groups/Trace, object symbols and conflict outlines. Verify previews, active controls, sync indicators and night mode. Check switching profiles does not modify progress. |
| Physical color e-ink (pending) | Verify Automatic detection, daylight and frontlight contrast, separation of neighboring colors, ghosting/refresh after repeated drag edits, dithering, night mode and update latency. Confirm fast/A2 refresh is not used for color drawing. Test mono fallback as well. |

Physical validation of this combined release is pending until the candidate is tested on the Kobo and Android devices. Color e-ink physical testing can be completed when appropriate hardware is available; software support is not conditional on that future test.

### Puzzle title language

Choose **Settings → Puzzle title language** for Original, English, Dutch or
another language configured by your server. Titles use the selected cached
translation where available and otherwise display the original. Sync now updates
the metadata for existing offline puzzles without changing their progress.
The original title remains available by choosing Original. Translation is an
optional [server feature](../server/TITLE-TRANSLATIONS.md), so no Internet
connection to a translation provider is required from the reader.

