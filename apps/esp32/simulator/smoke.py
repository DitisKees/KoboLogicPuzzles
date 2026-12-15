"""Drive the actual A4 simulator using touch, screenshots and saved SD state."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

HOME = r"KLP_SIM_HOME (list|grid) (\d+) (\d+) (\d+) (\d+)"
EMPTY = "00 0"
def marks(first_two):
    return first_two + "0" * 98

def visible(first_two):
    return first_two + " " + str(sum(c != "0" for c in first_two))

def run(binary, sd, out, script, name):
    env = os.environ.copy()
    # Do not let user scripts or an existing SD card affect the test.
    for key in list(env):
        if key.startswith("CROSSPOINT_SIM_"):
            del env[key]
    env.update(CROSSPOINT_SIM_SD=str(sd), CROSSPOINT_SIM_INPUT_SCRIPT=script,
               CROSSPOINT_SIM_SCREEN_TEXT="1", CROSSPOINT_SIM_WAIT_TIMEOUT_MS="20000",
               CROSSPOINT_SIM_WINDOW_SCALE="1")
    log = out / f"{name}.log"
    with log.open("wb") as stream:
        result = subprocess.run([str(binary)], cwd=out, env=env, stdout=stream,
                                stderr=subprocess.STDOUT, timeout=100)
    output = log.read_text(encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"Simulator returned {result.returncode}:\n{output[-5000:]}")
    return output

def screenshot(out, name):
    path = out / (name + ".bmp")
    if not path.is_file() or path.stat().st_size < 54 or path.read_bytes()[:2] != b"BM":
        raise RuntimeError(f"Missing/invalid screenshot: {path}")

def one_theme(binary, out, sd, theme, style):
    out.mkdir(parents=True)
    (sd / ".crosspoint").mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme": theme, "pluginsEnabled": 0}))
    log = run(binary, sd, out,
              f"0:WAIT:KLP_SIM_HOME {style};600:SHOT:home.bmp;900:QUIT", "home")
    found = re.search(HOME, log)
    if found is None or found.group(1) != style:
        raise RuntimeError(f"Home menu not rendered in {style} mode")
    hx, hy, width, height = map(int, found.groups()[1:])
    if (width, height) != (552, 768):
        raise RuntimeError(f"Expected A4 portrait, got {width}x{height}")
    if not (0 <= hx < width and 0 <= hy < height):
        raise RuntimeError(f"{style} puzzle target ({hx}, {hy}) outside {width}x{height} viewport")
    screenshot(out, "home")

    # Same geometry as BoardLayout::fit. On screen, avoid clue text/outer margins.
    cell = min(width - 64, height - 230) // 10
    x = (width - cell * 10) // 2 + cell // 2
    y = 72 + cell // 2
    tool_y = height - 80
    def tool(index):
        return 32 + (2 * index + 1) * (width - 64) // 8
    open_puzzle = f"0:WAIT:KLP_SIM_HOME {style};500:TAP:{hx},{hy}"
    # A WAIT follows real rendering, so slow machines do not race the next tap.
    script = ";".join([
        open_puzzle, f"500:WAIT:KLP_SIM_BOARD {EMPTY}", "350:SHOT:empty.bmp",
        f"650:TAP:{x},{y}", f"650:WAIT:KLP_SIM_BOARD {visible('10')}",
        f"400:TAP:{tool(1)},{tool_y}", f"800:TAP:{x+cell},{y}", f"800:WAIT:KLP_SIM_BOARD {visible('12')}",
        f"400:TAP:{tool(2)},{tool_y}", f"800:TAP:{x+cell},{y}", f"800:WAIT:KLP_SIM_BOARD {visible('10')}",
        f"400:TAP:{tool(3)},{tool_y}", f"400:WAIT:KLP_SIM_BOARD {visible('12')}",
        "350:SHOT:marked.bmp", "750:TAP:50,40", f"750:WAIT:KLP_SIM_HOME {style}", "650:QUIT",
    ])
    log = run(binary, sd, out, script, "mark")
    for name in ("empty", "marked"):
        screenshot(out, name)
    expected = "KLP-FAP-1\n" + marks("12")
    state = sd / ".crosspoint/klp/heart-v1.state"
    if not state.is_file() or state.read_text() != expected:
        raise RuntimeError("Touch/undo did not persist the expected marks")
    # Restart the executable, reopen the same puzzle, and require restored rendered state.
    run(binary, sd, out, ";".join([
        open_puzzle, f"500:WAIT:KLP_SIM_BOARD {visible('12')}", "350:SHOT:restored.bmp", "750:QUIT",
    ]), "restart")
    screenshot(out, "restored")
    if state.read_text() != expected:
        raise RuntimeError("Saved state changed across a read-only restart")
    print(f"{style}: Home, marking, erase, undo, back and restart passed")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("artifacts", type=Path)
    args = parser.parse_args()
    binary, artifacts = args.binary.resolve(), args.artifacts.resolve()
    with tempfile.TemporaryDirectory(prefix="klp-sim-sd-") as temp:
        for theme, style in ((1, "list"), (4, "grid")):
            one_theme(binary, artifacts / style, Path(temp) / style, theme, style)
if __name__ == "__main__":
    main()
