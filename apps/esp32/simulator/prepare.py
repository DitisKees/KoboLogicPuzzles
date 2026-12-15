"""Configure the pinned CrossPoint native simulator alongside the hardware build."""
import argparse
from pathlib import Path
import re
import subprocess

PIN = "0cbacf8a59edf5a8927ff8d4792c9196c7ba635e"
URL = "https://github.com/crosspoint-reader/crosspoint-simulator"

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
    if msys2 is not None:
        config = config.replace("C:/msys64", msys2.as_posix())
    return config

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
    if dest.exists() and dest.read_text(encoding="utf-8") != config:
        raise SystemExit(f"Refusing to overwrite an unrelated local config: {dest}")
    dest.write_text(config, encoding="utf-8")
    print(f"Configured A4 simulator using {PIN} ({args.host})")

if __name__ == "__main__":
    main()
