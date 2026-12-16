"""Bundle the desktop A4 simulator and its source/license notices."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ENV = "simulator_eego_a4"
VERSION = (HERE.parent / "VERSION").read_text().strip()

def copy_windows_runtime(binary, dest, msys2):
    """Follow PE imports and copy only redistributable DLLs from UCRT64."""
    bin_dir = msys2 / "ucrt64/bin"
    objdump = bin_dir / "objdump.exe"
    system = Path(os.environ["SystemRoot"]) / "System32"
    available = {p.name.lower(): p for p in bin_dir.glob("*.dll")}
    pending = [binary]
    seen = set()

    def include(name, parent):
        lower = name.lower()
        if lower in seen:
            return
        seen.add(lower)
        if lower in available:
            dependency = available[lower]
            shutil.copy2(dependency, dest / dependency.name)
            pending.append(dependency)
        elif lower.startswith(("api-ms-win-", "ext-ms-win-")) or (system / name).is_file():
            return
        else:
            raise RuntimeError(f"Unresolved Windows runtime dependency {name} in {parent}")

    # MSYS2's SDL2 provider is sdl2-compat. SDL2.dll loads SDL3.dll
    # dynamically (LoadLibrary), so PE import inspection alone misses it.
    # Require both DLLs from the same UCRT64 installation, and traverse
    # their ordinary transitive imports just like those of the executable.
    for name in ("SDL2.dll", "SDL3.dll"):
        if name.lower() not in available:
            raise RuntimeError(f"Required SDL runtime missing from UCRT64: {name}")
        include(name, "SDL compatibility runtime")
    while pending:
        path = pending.pop()
        output = subprocess.check_output([str(objdump), "-p", str(path)], text=True, errors="replace")
        for name in re.findall(r"DLL Name:\s*(\S+)", output):
            include(name, path.name)
    print("Bundled MSYS2 DLLs:", ", ".join(sorted(p.name for p in dest.glob("*.dll"))))

def collect_notices(firmware, simulator, dest, msys2):
    notices = dest / "licenses"
    notices.mkdir()
    roots = [
        ("KoboLogicPuzzles", HERE.parent.parent.parent),
        ("CrossPoint", firmware),
        ("FreeInkSDK", firmware / "freeink-sdk"),
        ("CrossPointSimulator", simulator),
    ]
    for root in sorted((firmware / ".pio/libdeps" / ENV).iterdir()):
        if root.is_dir():
            roots.append(("dependency-" + root.name, root))
    for label, root in roots:
        for path in root.iterdir():
            if path.is_file() and path.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE")):
                target = notices / label / path.name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, target)
    if (firmware / "licenses").is_dir():
        shutil.copytree(firmware / "licenses", notices / "CrossPoint-third-party")
    if msys2 is not None:
        source = msys2 / "ucrt64/share/licenses"
        if source.is_dir():
            shutil.copytree(source, notices / "MSYS2-runtime")
    (notices / "SOURCES.txt").write_text(
        "KoboLogicPuzzles: https://github.com/DitisKees/KoboLogicPuzzles\n"
        "CrossPoint: https://github.com/crosspoint-reader/crosspoint-reader/tree/67cd59b8ee37008f0d766fd36ee4be4cebf0fb50\n"
        "Simulator: https://github.com/crosspoint-reader/crosspoint-simulator/tree/0cbacf8a59edf5a8927ff8d4792c9196c7ba635e\n"
        "SDK: https://github.com/Free-Ink/freeink-sdk/tree/f588436f25c226d4d9e9de53ab042d1871a885ac\n"
        "See the repository's apps/esp32/README.md and the ESP32 workflow for exact build instructions.\n"
        "MSYS2 runtime source packages: https://packages.msys2.org/\n", encoding="utf-8"
    )

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("simulator", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--host", choices=("linux", "windows"), required=True)
    parser.add_argument("--msys2", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    windows = args.host == "windows"
    if windows and args.msys2 is None:
        raise SystemExit("--msys2 is required for Windows packaging")
    binary = args.firmware / ".pio/build" / ENV / ("program.exe" if windows else "program")
    basename = f"klp-a4-simulator-{VERSION}-{args.host}-x64"
    with tempfile.TemporaryDirectory() as temp:
        dest = Path(temp) / basename
        dest.mkdir()
        executable = dest / ("KoboLogicPuzzles-A4.exe" if windows else "KoboLogicPuzzles-A4")
        shutil.copy2(binary, executable)
        (dest / "fs_/books").mkdir(parents=True)
        (dest / "fs_/books/README.txt").write_text("Copy unprotected EPUB books to this folder before launching.\n")
        if windows:
            copy_windows_runtime(binary, dest, args.msys2)
            (dest / "Start-A4.cmd").write_text(
                '@echo off\nsetlocal\ncd /d "%~dp0" || exit /b 1\nset "CROSSPOINT_SIM_SD=%~dp0fs_"\n'
                '"%~dp0KoboLogicPuzzles-A4.exe"\nexit /b %errorlevel%\n', encoding="utf-8"
            )
        else:
            executable.chmod(0o755)
            launcher = dest / "start-a4.sh"
            launcher.write_text('#!/bin/sh\ncd "$(dirname "$0")" || exit 1\n'
                                'export CROSSPOINT_SIM_SD="$PWD/fs_"\nexec ./KoboLogicPuzzles-A4\n')
            launcher.chmod(0o755)
        collect_notices(args.firmware, args.simulator, dest, args.msys2)
        (dest / "README.txt").write_text(
            "KoboLogicPuzzles EEGOREAD A4 desktop simulator (not flashable firmware).\n"
            "Extract the complete archive to a writable folder.\n"
            + ("Run Start-A4.cmd on 64-bit Windows 10/11; curl.exe must be available.\nSDL2, SDL3 and their UCRT64 runtime DLLs are bundled. Do not copy just the EXE.\n" if windows
               else "On Ubuntu 24.04 x64 install libsdl2-2.0-0, libssl3t64 and curl; run ./start-a4.sh.\n")
            + "Use the mouse for taps/swipes, Up/Down for page buttons, P for Power, H for Home and S for sleep.\n"
            "Select Logic Puzzles on Home (grid icon in cover-grid layout).\n"
            "The fs_ directory is the virtual SD card. Keep it when updating desktop builds.\n"
            "The host simulator cannot flash or validate electrical timing, memory or e-ink behaviour.\n"
            "Reading and the puzzle demo work offline. For puzzle downloads and sync, configure a KoboLogicPuzzles server.\n",
            encoding="utf-8")
        if windows:
            with zipfile.ZipFile(args.output / (basename + ".zip"), "w", zipfile.ZIP_DEFLATED) as z:
                for p in sorted(dest.rglob("*")):
                    if p.is_file():
                        z.write(p, p.relative_to(dest.parent))
        else:
            with tarfile.open(args.output / (basename + ".tar.gz"), "w:gz") as t:
                t.add(dest, arcname=basename)

if __name__ == "__main__":
    main()

