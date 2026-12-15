"""Drive the actual A4 simulator using touch, screenshots and saved SD state."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

HOME = r"KLP_SIM_HOME (list|grid) (\d+) (\d+) (\d+) (\d+)"
def marks(first_two):
    return first_two + "0" * 98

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
                                stderr=subprocess.STDOUT, timeout=180)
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

    # Match the shared PuzzleLayout geometry, then require the actual view
    # logged by the firmware to agree. All actions hit the rendered controls.
    margin, gap, bh = 28, 5, 44
    bottom = height-margin-2*bh-gap
    area_x, area_y = margin, margin+bh+gap+30+gap
    area_w = width-2*margin
    area_h = bottom-29-(margin+bh+gap)-30-2*gap
    cell = min((area_w-2)//10,(area_h-2)//10)
    left = area_x+(area_w-10*cell)//2
    top = area_y+(area_h-10*cell)//2
    x, y = left+cell//2, top+cell//2

    def button(row, index):
        n = 3 if row == 0 else 6
        span = area_w+gap
        a, b = index*span//n, (index+1)*span//n-gap
        yy = margin if row == 0 else bottom+(row-1)*(bh+gap)
        return f"{margin+(a+b)//2},{yy+bh//2}"

    modal_w, modal_h = min(width-64,440), min(height-64,320)
    modal_y = (height-modal_h)//2
    def dialog(index):
        return f"{width//2},{modal_y+modal_h-[156,105,54][index]+22}"

    def board(first_two, count, active=0):
        return f"KLP_SIM_BOARD {first_two} {count} {active}"
    def ui(mode=0, overview=0, dialog=0, target=-1):
        return f"KLP_SIM_UI {mode} {overview} {dialog} {target}"
    def view(zoom, ox, oy, cols, rows, size):
        return f"KLP_SIM_VIEW {zoom} {ox} {oy} {cols} {rows} {size} "

    open_puzzle = f"0:WAIT:KLP_SIM_HOME {style};500:TAP:{hx},{hy}"
    script = [open_puzzle, f"500:WAIT:{view(0,0,0,10,10,cell)}", "350:SHOT:empty.bmp"]
    def action(point, expected, duration=None):
        suffix = "" if duration is None else f",{duration}"
        script.extend([f"500:TAP:{point}{suffix}", f"{max(500,(duration or 0)+200)}:WAIT:{expected}"])
    def swipe(x1,y1,x2,y2,expected):
        script.extend([f"500:SWIPE:{x1},{y1},{x2},{y2},750",f"1100:WAIT:{expected}"])

    action(f"{x},{y}",board("10",1))
    action(button(1,1),ui(1))
    action(f"{x+cell},{y}",board("12",2))
    action(button(1,2),ui(2))
    action(f"{x+cell},{y}",board("10",1))
    action(button(2,0),board("12",2)) # undo
    action(button(2,1),board("10",1)) # redo
    action(button(2,0),board("12",2))
    script.append("350:SHOT:marked.bmp")

    # Use both native home styles; the extended sequence drives real touch
    # events through the same firmware, not a simulator-only game implementation.
    if style == "list":
        action(button(1,3),ui(3))
        for count in (3,3,2):
            action(f"{x+2*cell},{y}",board("12",count))
        action(button(1,0),ui())
        swipe(x,y+cell,x+3*cell,y+cell,board("12",6))
        script.append("350:SHOT:dragged.bmp")
        action(button(2,0),board("12",2))
        action(button(2,1),board("12",6))
        action(button(2,0),board("12",2))

        action(button(2,5),ui(dialog=2)) # check
        action(dialog(1),ui(target=0))
        script.append("350:SHOT:error.bmp")
        action(f"{x},{y}",ui(dialog=1,target=0),duration=1000)
        script.append("350:SHOT:clue.bmp")
        action(dialog(2),ui(target=0))

        action(button(0,1),ui(dialog=3,target=0))
        action(dialog(0),ui(dialog=5,target=0))
        action(dialog(2),ui(target=0))
        action(button(1,5),ui(dialog=4,target=0))
        action(dialog(1),board("00",0))
        action(button(0,1),ui(dialog=3))
        action(dialog(1),board("12",2))

        zoom_cell=cell*125//100
        cols=(area_w-2)//zoom_cell
        rows=(area_h-2)//zoom_cell
        action(button(2,3),view(1,0,0,cols,rows,zoom_cell))
        action(button(2,2),view(0,0,0,10,10,cell))
        action(button(2,3),view(1,0,0,cols,rows,zoom_cell))
        script.append("350:SHOT:zoomed.bmp")
        action(button(1,4),ui(4))
        swipe(350,350,350-3*zoom_cell,350-3*zoom_cell,view(1,10-cols,10-rows,cols,rows,zoom_cell))
        script.append("350:SHOT:panned.bmp")
        action(button(0,2),ui(4,overview=1))
        script.append("350:SHOT:overview.bmp")
        action(f"{x},{y}",view(1,0,0,cols,rows,zoom_cell))
        swipe(350,350,350-3*zoom_cell,350-3*zoom_cell,view(1,10-cols,10-rows,cols,rows,zoom_cell))
        expected_view=view(1,10-cols,10-rows,cols,rows,zoom_cell)
    else:
        expected_view=view(0,0,0,10,10,cell)
    script.extend([f"750:TAP:{button(0,0)}",f"750:WAIT:KLP_SIM_HOME {style}","650:QUIT"])
    run(binary,sd,out,";".join(script),"mark")
    for name in ("empty","marked") + (("dragged","error","clue","zoomed","panned","overview") if style=="list" else ()):
        screenshot(out,name)
    expected="KLP-FAP-1\n"+marks("12")
    state=sd/".crosspoint/klp/heart-v1.state"
    if not state.is_file() or state.read_text()!=expected:
        raise RuntimeError("Touch/undo did not persist the expected marks")
    if style=="list" and (sd/".crosspoint/klp/heart-v1.checkpoint").read_text()!=expected:
        raise RuntimeError("Checkpoint state was not preserved")
    # Restart the executable, reopen the same puzzle, and require restored
    # marks and zoom/origin. A read-only reopen must not change the SD state.
    log=run(binary,sd,out,";".join([
        open_puzzle,f"500:WAIT:{expected_view}","350:SHOT:restored.bmp","750:QUIT",
    ]),"restart")
    if board("12",2) not in log:
        raise RuntimeError("Restored board was not rendered with saved marks")
    screenshot(out,"restored")
    if state.read_text()!=expected:
        raise RuntimeError("Saved state changed across a read-only restart")
    print(f"{style}: Home, marking, history, back and saved view passed")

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
