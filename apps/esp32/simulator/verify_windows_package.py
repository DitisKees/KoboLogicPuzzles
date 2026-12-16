"""Smoke-test the exact redistributable Windows ZIP, without MSYS2 on PATH."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent


def clean_windows_environment():
    # Windows environment keys are case-insensitive, but a normal dict is not.
    env = {key.upper(): value for key, value in os.environ.items()}
    # Only use Windows' own runtime and curl.exe; the simulator must find
    # redistributable libraries next to its executable, not on the CI PATH.
    windows = Path(env["SYSTEMROOT"])
    env["PATH"] = os.pathsep.join(str(p) for p in (windows / "System32", windows))
    for key in list(env):
        if key.startswith(("CROSSPOINT_SIM_", "SDL_", "MSYS", "MINGW_")):
            del env[key]
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_RENDER_DRIVER"] = "software"
    return env


def verify(distribution, out):
    if os.name != "nt":
        raise RuntimeError("The packaged simulator must be tested on Windows")
    archives = list(distribution.glob("klp-a4-simulator-*-windows-x64.zip"))
    if len(archives) != 1:
        raise RuntimeError(f"Expected exactly one Windows ZIP, found {len(archives)}")
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    env = clean_windows_environment()
    # Include spaces in the location to catch launcher quoting regressions.
    with tempfile.TemporaryDirectory(prefix="KLP Windows package ") as temp:
        temp = Path(temp)
        with zipfile.ZipFile(archives[0]) as z:
            z.extractall(temp)
        root = temp / archives[0].stem
        binary = root / "KoboLogicPuzzles-A4.exe"
        for name in ("KoboLogicPuzzles-A4.exe", "SDL2.dll", "SDL3.dll", "Start-A4.cmd"):
            if not (root / name).is_file():
                raise RuntimeError(f"Windows ZIP is missing {name}")

        # Exercise the actual user-facing launcher, with its own virtual SD.
        settings = root / "fs_/.crosspoint/settings.json"
        settings.parent.mkdir(parents=True, exist_ok=True)
        settings.write_text(json.dumps({"uiTheme": 1, "pluginsEnabled": 0}))
        launch_env = dict(env, CROSSPOINT_SIM_INPUT_SCRIPT="0:WAIT:KLP_SIM_HOME list;350:QUIT",
                          CROSSPOINT_SIM_WAIT_TIMEOUT_MS="20000", CROSSPOINT_SIM_SCREEN_TEXT="1",
                          CROSSPOINT_SIM_WINDOW_SCALE="1")
        cmd = Path(env["SYSTEMROOT"]) / "System32/cmd.exe"
        log_path = out / "windows-package-launch.log"
        with log_path.open("wb") as log:
            result = subprocess.run([str(cmd), "/d", "/c", "Start-A4.cmd"],
                                    env=launch_env, cwd=root, stdout=log,
                                    stderr=subprocess.STDOUT, timeout=60)
        output = log_path.read_text(errors="replace")
        if result.returncode or "KLP_SIM_HOME list" not in output:
            raise RuntimeError(f"Packaged launcher failed ({result.returncode}); see {log_path}\n{output[-3000:]}")

        # Run the existing full touch/storage/API suite on the extracted
        # executable rather than the build-tree program. Preserve the QA logs.
        subprocess.run([sys.executable, str(HERE / "smoke.py"), str(binary), str(out)],
                       env=env, cwd=temp, check=True, timeout=600)
    print("Windows ZIP launcher and gameplay smoke tests passed with system-only PATH")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("distribution", type=Path)
    parser.add_argument("artifacts", type=Path)
    args = parser.parse_args()
    verify(args.distribution.resolve(), args.artifacts.resolve())
