# EEGOREAD A4 client (experimental)

KoboLogicPuzzles for the ESP32-S3 EEGOREAD A4 is a reading-first extension of
CrossPoint Reader 2.1.0, pinned to commit
`67cd59b8ee37008f0d766fd36ee4be4cebf0fb50` (including its SDK submodules).
No code is added to the existing KOReader plugin or server.

This first milestone retains the standard CrossPoint reader and adds a
**Logic Puzzles** home menu entry (grid icon on cover-grid home). It opens an
original 10×10 Fill-a-Pix demo. Select Black, White (corner dot), or Erase,
tap cells, and use Undo to revert the previous change. A second tap with
the same brush clears the cell. Progress is written via a temporary file
and CrossPoint's replacement helper to `/.crosspoint/klp/heart-v1.state`
on the SD card. The solved check uses all clues, including zero, and requires
every cell to be marked. Back returns to the reader home.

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
git -C crosspoint-upstream checkout 67cd59b8ee37008f0d766fd36ee4be4cebf0fb50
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
pinned to `0cbacf8a59edf5a8927ff8d4792c9196c7ba635e`. No physical device or
firmware flashing is involved.

From PR or manually dispatched workflow runs, download one of these artifacts:

| Artifact | Target | Launch |
| --- | --- | --- |
| `a4-simulator-linux-x64` | Ubuntu 24.04-compatible 64-bit Linux | Extract the tar.gz, install `libsdl2-2.0-0 libssl3t64 curl`, run `./start-a4.sh` |
| `a4-simulator-windows-x64` | Windows 10/11 x64 | Extract the zip and open `Start-A4.cmd` (includes needed MSYS2 DLLs) |
| `a4-simulator-qa-linux` / `a4-simulator-qa-windows` | QA evidence | BMP screenshots and logs from automated gameplay |

Extract the complete archive to a writable folder. Place unprotected EPUBs
in the included `fs_/books/` directory. That folder and the rest of `fs_`
act as the virtual SD card, including puzzle progress and reading settings.
Keep a backup, and copy the folder to a new simulator build to retain your
progress. Click Logic Puzzles in the list home, or the grid-shaped icon in
the cover-grid home. Use mouse clicks and drags as touch input; Up/Down,
P, H and S model the page buttons, power, screen key, and sleep.

The simulator runs on the desktop's network through CrossPoint's host HTTP
shims (host `curl`); the future puzzle client can use the same server API
without changing the real-device request code. The current puzzle demo is
local only, not a catalog or sync client. The host simulator cannot validate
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
git -C simulator-upstream checkout 0cbacf8a59edf5a8927ff8d4792c9196c7ba635e
# Linux/WSL:
sudo apt install libsdl2-dev libssl-dev curl
python apps/esp32/simulator/prepare.py crosspoint-upstream simulator-upstream --host linux
cd crosspoint-upstream
pio run -e simulator_eego_a4 -t run_simulator
```

On Windows use UCRT64 MSYS2 GCC, SDL2, OpenSSL and pkgconf as configured in
CI, put the UCRT64 bin directory first in PATH, set PYTHONUTF8=1 and run the
preparation command with `--host windows --msys2 C:/msys64` (adjust for the
actual MSYS2 installation). Use the same pinned PlatformIO core as the
firmware. A second target `simulator_eego_a4_no_frontlight` models the
lightless A4 variant. The simulator config is generated from the pinned host
sample; preparation refuses to replace an unrelated platformio.local.ini.

CI drives the native app through real scripted taps rather than replacing
the UI with a mock. It tests both Lyra list and cover-grid homes, marks black
and white cells, erases, undoes, returns home, restarts, and checks the
persisted SD state and restored rendered marks. Each test has its own virtual
SD card; logs and screenshots are retained even on failure. Run locally
after building (under Xvfb on headless Linux):

```sh
python apps/esp32/simulator/smoke.py crosspoint-upstream/.pio/build/simulator_eego_a4/program simulator-qa
```

Use `program.exe` on Windows. The desktop builds are Actions artifacts,
independent of the manual hardware firmware publishing gate.

## Installation and updates

**Do not install on another device.** First installation is via USB, using the
workflow's USB zip and included FLASH.txt. Back up the SD card and stock firmware
and confirm recovery access first. Flashing replaces the device firmware, not
just the puzzle application. This is a self-build, so CrossPoint's official-only
LCP DRM service is not available. Do not rely on it for LCP-protected books.

Subsequent updates use CrossPoint's Settings > Update UI, Wi-Fi, and the inactive
OTA partition. The dedicated GitHub release `esp32-ota` holds a small strict
manifest (format, version, board, byte length, SHA-256). Its version identifies a
separate `esp32-vX.Y.Z` release. The updater rejects malformed versions,
downgrades, wrong board/MCU, oversized/truncated downloads, hash mismatches,
and installation below 40% battery or without a reliable battery reading. The
existing CrossPoint ESP image validation still runs before selecting the boot
partition. HTTPS and the repository's release permissions are the trust
boundary; this is not independently signed firmware. Automatic recovery from
a boot-time crash is not guaranteed. Hardware validation and USB recovery are
required before production publication.

For maintainers, dispatch **ESP32 A4 firmware** from main with publish enabled
only after reviewing and testing the build. Increase VERSION for each new
release. This publishes versioned assets first and advances the manifest last.
No ESP32 release is marked latest, and PR builds never publish firmware.
CI checks firmware size against the A4 0x640000 OTA partition and packages the
upstream license. The pinned upstream and extension sources correspond to the
versioned release tag.

## Milestones after the hardware proof of concept

- Validate reading EPUBs, touch, sleep/wake, saving, Wi-Fi, first USB flash,
  OTA, interrupted downloads and recovery on the actual A4.
- Implement a device-oriented library and server connection using the existing
  KoboLogicPuzzles catalog API, with offline downloads and progress sync.
- Add other puzzle types with small-screen touch layouts, zoom/pan, and
  e-ink-aware rendering. Keep reading the default use case.
