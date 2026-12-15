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
