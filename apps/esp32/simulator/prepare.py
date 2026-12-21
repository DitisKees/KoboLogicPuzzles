"""Configure the pinned CrossPoint native simulator alongside the hardware build."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from upstream_pins import load_pins

PIN = load_pins()["simulator"]["commit"]
URL = "https://github.com/crosspoint-reader/crosspoint-simulator"
BOARD_HOOK = "  pre:scripts/klp_simulator_board.py\n"

def make_config(sample, msys2=None):
    # Reuse the upstream host-specific flags; keep only the base and A4 targets.
    sections = re.split(r"(?m)^(?=\[env:)", sample)
    names = ("simulator", "simulator_eego_a4", "simulator_eego_a4_no_frontlight")
    selected = []
    for name in names:
        matches = [s for s in sections if s.startswith(f"[env:{name}]\n")]
        if len(matches) != 1:
            raise ValueError(f"Missing/ambiguous upstream simulator environment {name}")
        selected.append(matches[0].strip())
    config = "\n\n".join(selected) + "\n"
    old = f"simulator={URL}"
    if config.count(old + "\n") != 1:
        raise ValueError("Unexpected upstream simulator dependency")
    config = config.replace(old + "\n", old + "#" + PIN + "\n")
    # Keep the optional launcher target visible in PlatformIO as well as direct binary launches.
    config = config.replace(
        "; custom_run_simulator_target_owner = project",
        "custom_run_simulator_target_owner = project",
    ).replace(
        "; post:.pio/libdeps/$PIOENV/simulator/run_simulator_project.py",
        "post:.pio/libdeps/$PIOENV/simulator/run_simulator_project.py",
    )
    # PlatformIO installs the pinned host library before running pre-scripts.
    config = config.replace("extra_scripts =\n", "extra_scripts =\n" + BOARD_HOOK)
    if msys2 is not None:
        config = config.replace("C:/msys64", msys2.as_posix())
    return config

def apply_native_compatibility(firmware):
    """Adapt the pinned native HAL and Windows runtime without modifying the hardware build."""
    guard = "#if FREEINK_DEVICE_EEGO_A4"
    native_guard = guard + " && !defined(SIMULATOR)"
    replacements = {
        "src/activities/settings/SettingsActivity.h": [
            (guard + "\n  CalibrateDisplay,", native_guard + "\n  CalibrateDisplay,"),
        ],
        "src/activities/settings/SettingsActivity.cpp": [
            (guard + "\n  if (BoardConfig::isEegoA4()) {",
             native_guard + "\n  if (BoardConfig::isEegoA4()) {"),
            (guard + "\n      case SettingAction::CalibrateDisplay: {",
             native_guard + "\n      case SettingAction::CalibrateDisplay: {"),
        ],
        "src/sync/ReadingSessionLog.cpp": [
            ("  localtime_r(&at, &local);\n  gmtime_r(&at, &utc);",
             "#ifdef _WIN32\n"
             "  if (localtime_s(&local, &at) != 0 || gmtime_s(&utc, &at) != 0) return 0;\n"
             "#else\n"
             "  localtime_r(&at, &local);\n"
             "  gmtime_r(&at, &utc);\n"
             "#endif"),
        ],
        "lib/GfxRenderer/GfxRenderer.cpp": [
            # The ESP HAL takes an extra panel-power flag. The pinned host HAL
            # redraws the framebuffer and accepts only a four-coordinate window.
            ("  if (mem.valid) display.displayWindow(mem.x, mem.y, mem.w, mem.h, fadingFix);",
             "#ifdef SIMULATOR\n"
             "  if (mem.valid) display.displayWindow(mem.x, mem.y, mem.w, mem.h);\n"
             "#else\n"
             "  if (mem.valid) display.displayWindow(mem.x, mem.y, mem.w, mem.h, fadingFix);\n"
             "#endif"),
        ],
    }
    updated = {}
    for relative, changes in replacements.items():
        path = firmware / relative
        source = path.read_text(encoding="utf-8")
        for old, new in changes:
            # Be idempotent on a previously prepared checkout. Validate the
            # complete context before editing anything; don't silently patch
            # a different upstream implementation.
            if source.count(new) == 1:
                continue
            if source.count(old) != 1 or new in source:
                raise ValueError(f"Unexpected native compatibility context: {relative}")
            source = source.replace(old, new, 1)
        updated[path] = source
    for path, source in updated.items():
        path.write_text(source, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("simulator", type=Path)
    parser.add_argument("--host", choices=("linux", "windows"), required=True)
    parser.add_argument("--msys2", type=Path, help="MSYS2 installation (Windows only)")
    args = parser.parse_args()
    head = subprocess.check_output(
        ["git", "-C", str(args.simulator), "rev-parse", "HEAD"], text=True
    ).strip()
    if head != PIN:
        raise SystemExit(f"Wrong simulator revision: {head}; expected {PIN}")
    if not (args.firmware / "src/klp/Version.h").is_file():
        raise SystemExit("Apply apps/esp32/prepare.py first")
    if args.host == "windows" and args.msys2 is None:
        args.msys2 = Path("C:/msys64")
    sample_name = "windows" if args.host == "windows" else "linux-wsl"
    sample = (args.simulator / f"sample-platformio-{sample_name}.ini").read_text(encoding="utf-8")
    config = make_config(sample, args.msys2)
    dest = args.firmware / "platformio.local.ini"
    if dest.exists() and dest.read_text(encoding="utf-8") not in (config, config.replace(BOARD_HOOK, "")):
        raise SystemExit(f"Refusing to overwrite an unrelated local config: {dest}")
    apply_native_compatibility(args.firmware)
    shutil.copyfile(Path(__file__).with_name("board_compat.py"),
                    args.firmware / "scripts/klp_simulator_board.py")
    dest.write_text(config, encoding="utf-8")
    print(f"Configured A4 simulator using {PIN} ({args.host})")

if __name__ == "__main__":
    main()
