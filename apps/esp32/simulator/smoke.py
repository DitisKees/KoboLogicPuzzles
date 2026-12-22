"""Drive the actual A4 simulator using touch, screenshots and saved SD state."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
from urllib.parse import urlparse, parse_qs

HOME = r"KLP_SIM_HOME (list|grid) (\d+) (\d+) (\d+) (\d+)"
def marks(first_two):
    return first_two + "0" * 98

def validate_touch_schedule(script):
    # The upstream simulator treats times as absolute since the latest
    # matched WAIT, NOT delays relative to the preceding action. Two
    # contacts scheduled at the same time can replace one another.
    last_contact_end = -1
    for step in script.split(";"):
        time, action = step.split(":", 1)
        time = int(time)
        if action.startswith("WAIT:"):
            last_contact_end = -1
        elif action.startswith(("TAP:", "SWIPE:")):
            kind, coordinates = action.split(":", 1)
            parts = coordinates.split(",")
            duration = int(parts[-1]) if len(parts) == (3 if kind == "TAP" else 5) else (
                80 if kind == "TAP" else 750)
            if time <= last_contact_end:
                raise ValueError(f"Overlapping touch actions before next WAIT: {step}")
            last_contact_end = time + duration


def run(binary, sd, out, script, name):
    validate_touch_schedule(script)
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
    margin, gap, bh = 8, 4, 48
    bottom = height-margin-bh
    area_x, area_y = margin, margin+44+gap
    area_w = width-2*margin
    area_h = bottom-25-gap-area_y
    cell = min((area_w-2)//10,(area_h-2)//10,64)
    left = area_x+(area_w-10*cell)//2
    top = area_y+(area_h-10*cell)//2
    x, y = left+cell//2, top+cell//2

    def button(row, index):
        # Map previous test actions to the compact toolbar or the Tools menu.
        mapping = {
            (0,0): "52,30", (0,1): "tool:3", (0,2): f"{width-8-72-4-44},30",
            (1,5): "tool:4", (2,1): "tool:0", (2,4): "tool:2", (2,5): "tool:1",
        }
        if (row,index) in mapping:
            return mapping[row,index]
        slot = index if row == 1 else {0:5,2:6,3:7}[index]
        span = area_w+gap
        a, b = slot*span//8, (slot+1)*span//8-gap
        return f"{margin+(a+b)//2},{bottom+bh//2}"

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

    open_puzzle = f"0:WAIT:KLP_SIM_HOME {style};500:TAP:{hx},{hy};500:WAIT:KLP_SIM_LIBRARY 0 0 0 0;500:TAP:{width//2},142"
    script = [open_puzzle, f"500:WAIT:{view(0,0,0,10,10,cell)}", "350:SHOT:empty.bmp"]
    def action(point, expected, duration=None):
        if point.startswith("tool:"):
            index=int(point.split(":")[1])
            tool_w=min(width-24,440)
            tool_x=(width-tool_w)//2
            bw=(tool_w-32)//2
            tool_y=(height-302)//2
            script.extend([f"500:TAP:{width-8-36},30","500:WAIT:KLP_SIM_TOOLS"])
            point=f"{tool_x+12+(index%2)*(bw+8)+bw//2},{tool_y+60+(index//2)*50}"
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
        cols=min(10,(area_w-2)//zoom_cell)
        rows=min(10,(area_h-2)//zoom_cell)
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
    script.extend([f"750:TAP:{button(0,0)}",f"750:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:109,50",f"750:WAIT:KLP_SIM_HOME {style}","650:QUIT"])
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
    if style == "list":
        # Load the legacy boolean setting while toggling Fill-a-Pix assists.
        # The new mode must survive an unrelated settings write.
        (sd/".crosspoint/klp/assists.json").write_text(json.dumps({
            "version":1,"nonogramAutoTrivial":True,
            "fillAutoZeros":False,"fillAutoMax":False,"fillAutoMatched":False,
        }))
        run(binary,sd,out,";".join([
            open_puzzle,f"500:WAIT:{expected_view}",
            "500:TAP:508,30","500:WAIT:KLP_SIM_TOOLS",
            "500:TAP:276,443","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            "500:TAP:276,318","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            "500:TAP:276,368","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            "500:TAP:276,418","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            "350:SHOT:assists.bmp","500:TAP:276,478","500:WAIT:KLP_SIM_UI 0 0 0 -1",
            "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:QUIT",
        ]),"assists")
        screenshot(out,"assists")
        options=json.loads((sd/".crosspoint/klp/assists.json").read_text())
        assert all(options[key] for key in ("fillAutoZeros","fillAutoMax","fillAutoMatched"))
        assert options["nonogramAutoTrivial"]=="every_move"
        assert state.read_text()!=expected
    print(f"{style}: Home, marking, history, back and saved view passed")

def network_library(binary, out, sd):
    """Use a real loopback HTTP server, not a simulator-only client or fake SD writes."""
    out.mkdir(parents=True)
    (sd / ".crosspoint/klp").mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme": 1, "pluginsEnabled": 0}))
    ident = "fill-a-pix-janko-1"
    key = "fill-a-pix:" + "a" * 64
    definition = {"id": ident, "game": "fill-a-pix", "schemaVersion": 1, "progressKey": key,
                  "title": "Original", "titleTranslations": {"original": "Original", "values": {"en": "Small heart"}},
                  "width": 4, "height": 3, "clues": [1, 1, 0, None, 1, 1, 0, 0, 0, 0, 0, 0],
                  "solution": "#...........", "metadata": {"source": "janko", "sourceName": "Janko"}}
    state = {"progress": None, "revision": 0, "fail_upload": False}
    errors = []

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass
        def reply(self, body, status=200):
            raw = json.dumps(body).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)
        def do_GET(self):
            path = urlparse(self.path)
            if path.path == "/api/v2/puzzles":
                q = parse_qs(path.query)
                if q.get("game") != ["fill-a-pix"] or q.get("widthFilter") != ["1-50"] or q.get("order") != ["newest"]:
                    errors.append("Unexpected catalog filters")
                    return self.reply({}, 400)
                summary = {k: v for k, v in definition.items() if k not in ("clues", "solution")}
                return self.reply({"puzzles": [dict(summary, status="unstarted")], "nextBeforeId": None})
            if path.path == "/api/v2/puzzles/" + ident:
                return self.reply(definition)
            self.reply({}, 404)
        def do_POST(self):
            request = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            board = request["boards"][0]
            if board["puzzleId"] != ident:
                errors.append("Wrong puzzle ID")
                return self.reply({}, 400)
            if self.path == "/api/v2/progress/read":
                row = {"puzzleId": ident, "progressKey": key}
                if state["progress"] is not None:
                    row["progress"] = state["progress"]
                return self.reply({"boards": [row]})
            if self.path != "/api/v2/progress":
                return self.reply({}, 404)
            if state["fail_upload"]:
                return self.reply({}, 503)
            old = state["progress"]
            if old and old["marks"] == board["marks"] and old["completed"] == board["completed"]:
                status, rev = "unchanged", old["revision"]
            elif board.get("baseRevision") != (old["revision"] if old else None):
                status, rev = "conflict", old["revision"] if old else None
            else:
                state["revision"] += 1
                rev = format(state["revision"], "032x")
                state["progress"] = {"puzzleId": ident, "schemaVersion": 1, "marks": board["marks"],
                                     "completed": board["completed"], "revision": rev}
                status = "saved"
            return self.reply({"savedCount": int(status != "conflict"), "boards": [
                {"puzzleId": ident, "progressKey": key, "revision": rev, "status": status}]})

    http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = Thread(target=http.serve_forever, daemon=True)
    thread.start()
    try:
        (sd / ".crosspoint/klp/server.json").write_text(json.dumps(
            {"version": 1, "origin": f"http://127.0.0.1:{http.server_port}", "token": ""}))
        log = run(binary, sd, out, "0:WAIT:KLP_SIM_HOME list;350:QUIT", "home")
        match = re.search(HOME, log)
        if not match:
            raise RuntimeError("Missing simulator home")
        hx, hy = map(int, match.groups()[1:3])
        start = f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"
        save = sd / ".crosspoint/klp" / (ident + ".json")
        def play():
            # 4x3, fit clamped to 64px. Centre of first cell = 180, 298.
            return "500:TAP:276,261;500:WAIT:KLP_SIM_VIEW 0 0 0 4 3 64"
        def sequence(name, actions):
            run(binary, sd, out, ";".join([start] + actions + ["600:QUIT"]), name)
            if errors:
                raise RuntimeError(str(errors))
        sequence("download", [
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0", "500:TAP:276,50",
            "750:WAIT:KLP_SIM_LIBRARY 1 0 1 0", "350:SHOT:catalog.bmp",
            "500:TAP:276,209", "750:WAIT:KLP_SIM_LIBRARY 2 1 1 0",
            play(), "500:SHOT:downloaded.bmp", "500:TAP:180,305",
            "500:WAIT:KLP_SIM_BOARD 10 1 0",
            "500:TAP:52,30", "500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        board = json.loads(save.read_text())
        if board["marks"] != "#..........." or not board["dirty"] or not board["completed"] or board["title"] != "Small heart":
            raise RuntimeError(f"Incorrect offline save: {board}")
        state["fail_upload"] = True
        select = ["500:WAIT:KLP_SIM_LIBRARY 0 1 0 0", "500:TAP:276,209",
                  "500:WAIT:KLP_SIM_LIBRARY 2 1 0 0"]
        sequence("failed-sync", select + ["500:TAP:276,326", "900:WAIT:KLP_SIM_NET Request failed"])
        if not json.loads(save.read_text())["dirty"] or state["progress"] is not None:
            raise RuntimeError("Failed upload lost pending marks")
        state["fail_upload"] = False
        sequence("sync", select + ["500:TAP:276,326", "900:WAIT:KLP_SIM_DETAIL 0 0 1"])
        if json.loads(save.read_text())["dirty"] or state["progress"]["marks"] != "#...........":
            raise RuntimeError("Sync acknowledgement not persisted")
        # A second device has edited the same layout. The A4 then changes locally,
        # uploads against its old base, and must preserve both copies.
        state["revision"] += 1
        state["progress"].update(marks="....#.......", completed=False, revision=format(state["revision"], "032x"))
        sequence("conflict", select + [play(), "500:TAP:180,305", "500:WAIT:KLP_SIM_BOARD 00 0 0",
            "500:TAP:52,30", "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0", "500:TAP:276,209",
            "500:WAIT:KLP_SIM_DETAIL 1 0 0", "500:TAP:276,326", "900:WAIT:KLP_SIM_DETAIL 1 1 0",
            "350:SHOT:conflict.bmp"])
        board = json.loads(save.read_text())
        if board["marks"] != "."*12 or not board["conflict"] or state["progress"]["marks"] != "....#.......":
            raise RuntimeError("Conflict overwrote progress")
        sequence("resolve", select + ["500:TAP:276,391", "500:WAIT:KLP_SIM_LIBRARY 4 1 0 0",
            "500:TAP:276,326", "900:WAIT:KLP_SIM_DETAIL 0 0 0"])
        board = json.loads(save.read_text())
        if board["dirty"] or board["conflict"] or board["marks"] != state["progress"]["marks"]:
            raise RuntimeError("Explicit server resolution failed")
        for name in ("catalog", "downloaded", "conflict"):
            screenshot(out, name)
        print("Network download, offline save, failed upload, revision conflict and resolution passed")
    finally:
        http.shutdown()
        http.server_close()
        thread.join(timeout=5)

def phase_four(binary, out, sd):
    out.mkdir(parents=True)
    root = sd / ".crosspoint/klp"
    root.mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme": 1, "pluginsEnabled": 0}))
    ids = [f"nonogram-webpbn-{n}" for n in range(12, 17)]
    definitions = {}
    for i, ident in enumerate(ids):
        definitions[ident] = {
            "id": ident, "progressKey": "nonogram-collection-" + f"{i+1:064x}",
            "game": "nonogram", "schemaVersion": 1, "title": f"Grid {i+1}",
            "width": 4, "height": 3, "rowClues": [[1], [1, 1], []],
            "columnClues": [[2], [], [1], []], "solution": "#...#.#.....",
            "metadata": {"source": "webpbn", "difficulty": 2.5, "solvability": 3},
        }

    def progress(ident, marks, revision, completed=False):
        return {"puzzleId": ident, "schemaVersion": 1, "marks": marks,
                "completed": completed, "revision": f"{revision:032x}"}

    remote = {ids[3]: progress(ids[3], "#...........", 1),
              ids[4]: progress(ids[4], "#...#.#.....", 2, True)}
    counts = {"read": 0, "queue": 0, "upload": 0, "metadata": 0}
    errors = []

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def respond(self, obj, status=200):
            raw = json.dumps(obj).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            path = urlparse(self.path)
            if path.path == "/api/v2/capabilities":
                return self.respond({"puzzleSources": {"nonogram": {
                    "janko": {"name": "Janko"}, "webpbn": {"name": "WebPBN"}}}})
            if path.path == "/api/v2/progress":
                # Large mixed-game index must not be allocated as a single string.
                other = [{"puzzleId": "slitherlink-local-"+f"{i:064x}", "progressKey": "slitherlink-local-"+f"{i:064x}",
                          "revision": "a"*32} for i in range(220)]
                return self.respond({"boards": other + [
                    {"puzzleId": ident, "progressKey": definitions[ident]["progressKey"],
                     "revision": value["revision"]} for ident, value in remote.items()]})
            if path.path == "/api/v2/puzzles":
                q = parse_qs(path.query)
                if q.get("game") == ["fill-a-pix"]:
                    if q.get("widthFilter") != ["4"] or q.get("heightFilter") != ["3"]:
                        errors.append("Fill-a-Pix preferences not applied")
                    return self.respond({"puzzles": [], "nextBeforeId": None})
                expected = {"game": ["nonogram"], "widthFilter": ["3,4-5"], "heightFilter": ["2-4"],
                            "difficultyFilter": ["2.5-3.25"], "solvabilityFilter": ["1,3"],
                            "order": ["balanced"], "includeCollections": ["true"], "unsolvedFirst": ["true"]}
                if any(q.get(k) != v for k, v in expected.items()) or q.get("sourceFilter") not in (["webpbn,janko"], ["webpbn"]):
                    errors.append(f"Unexpected Nonogram filters: {q}")
                return self.respond({"puzzles": [
                    dict(definitions[ids[0]], status="started" if ids[0] in remote else "unstarted"),
                    dict(definitions[ids[4]], status="solved")], "nextBeforeId": None})
            if path.path.startswith("/api/v2/puzzles/"):
                return self.respond(definitions[path.path.rsplit("/", 1)[1]])
            return self.respond({}, 404)

        def do_POST(self):
            data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if self.path == "/api/v2/puzzles/metadata":
                counts["metadata"] += 1
                entries = {}
                for ident, known in data["versions"].items():
                    fingerprint = "b"*64
                    entries[ident] = {"status": "unchanged", "fingerprint": fingerprint} if known == fingerprint else {
                        "status": "changed", "fingerprint": fingerprint,
                        "metadata": {"difficulty": 3.25, "solvability": 3,
                                     "titleTranslations": {"original": definitions[ident]["title"], "values": {"en": "Translated grid"}}}}
                return self.respond({"records": entries})
            if self.path == "/api/v2/offline-queue":
                counts["queue"] += 1
                expected = {"game": "nonogram", "widthFilter": "3,4-5", "heightFilter": "2-4",
                            "difficultyFilter": "2.5-3.25", "solvabilityFilter": "1,3",
                            "sourceFilter": "webpbn", "order": "balanced", "includeCollections": True}
                if any(data.get(k) != v for k, v in expected.items()):
                    errors.append(f"Unexpected queue filters: {data}")
                cached = set(data["cachedUnstartedPuzzleIds"])
                excluded = set(data["excludedPuzzleIds"])
                if ids[0] not in excluded:
                    errors.append("Started puzzle not excluded from top-up")
                needed = data["targetCount"] - len(cached)
                choices = [definitions[i] for i in ids[1:3] if i not in cached | excluded]
                puzzles = choices[:max(needed, 0)]
                return self.respond({"puzzles": puzzles, "remaining": max(0, needed-len(puzzles))})
            board = data["boards"][0]
            ident = board["puzzleId"]
            key = definitions[ident]["progressKey"]
            if self.path == "/api/v2/progress/read":
                counts["read"] += 1
                row = {"puzzleId": ident, "progressKey": key}
                if ident in remote:
                    row["progress"] = remote[ident]
                return self.respond({"boards": [row]})
            if self.path == "/api/v2/progress":
                counts["upload"] += 1
                if ident in remote and board.get("baseRevision") != remote[ident]["revision"]:
                    errors.append("Wrong upload revision")
                remote[ident] = progress(ident, board["marks"], 3, board["completed"])
                return self.respond({"boards": [{"puzzleId": ident, "progressKey": key,
                                                 "revision": remote[ident]["revision"], "status": "saved"}]})
            return self.respond({}, 404)

    http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = Thread(target=http.serve_forever, daemon=True)
    thread.start()
    try:
        (root / "server.json").write_text(json.dumps({"version": 1, "origin": f"http://127.0.0.1:{http.server_port}", "token": ""}))
        (root / "preferences.json").write_text(json.dumps({"version": 1, "hideSolved": True,
            "fill-a-pix": {"widthFilter": "4", "heightFilter": "3", "order": "oldest", "queue": 0},
            "nonogram": {"widthFilter": "3,4-5", "heightFilter": "2-4", "difficultyFilter": "2.5-3.25",
                         "solvabilityFilter": "1,3", "sourceFilter": "webpbn,janko", "order": "balanced", "queue": 2}}))
        log = run(binary, sd, out, "0:WAIT:KLP_SIM_HOME list;350:QUIT", "home")
        match = re.search(HOME, log)
        hx, hy = map(int, match.groups()[1:3])
        start = f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"
        def sequence(name, actions):
            run(binary, sd, out, ";".join([start] + actions + ["600:QUIT"]), name)
            if errors:
                raise RuntimeError(str(errors))

        sequence("nonogram", [
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0", "500:TAP:276,50",
            "750:WAIT:KLP_SIM_LIBRARY 1 0 0 0", "500:TAP:150,142",
            "750:WAIT:KLP_SIM_LIBRARY 1 0 1 0", "500:TAP:400,142",
            "500:WAIT:KLP_SIM_LIBRARY 5 0 1 0", "350:SHOT:filters.bmp",
            "500:TAP:276,591", "750:WAIT:KLP_SIM_LIBRARY 6 0 1 0",
            "500:TAP:276,209", "500:WAIT:KLP_SIM_LIBRARY 6 0 0 0",
            "350:SHOT:sources.bmp", "500:TAP:109,50",
            "500:WAIT:KLP_SIM_LIBRARY 5 0 0 0", "500:TAP:443,718",
            "750:WAIT:KLP_SIM_LIBRARY 1 0 1 0", "500:TAP:276,209",
            "750:WAIT:KLP_SIM_LIBRARY 2 1 1 0", "500:TAP:276,261",
            "500:WAIT:KLP_SIM_VIEW 0 0 0 4 3 64", "350:SHOT:nonogram.bmp",
            "500:TAP:197,315", "500:WAIT:KLP_SIM_BOARD 10 1 0",
            "500:WAIT:KLP_SIM_CLUES 0 1 1 0 0 0 0 0",
            "500:TAP:52,30", "500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        prefs = json.loads((root / "preferences.json").read_text())
        assert prefs["nonogram"]["sourceFilter"] == "webpbn" and prefs["fill-a-pix"]["widthFilter"] == "4"
        save = root / (ids[0]+".json")
        b = json.loads(save.read_text())
        assert b["marks"] == "#..........." and b["dirty"] and not b["completed"] and b["game"] == "nonogram"

        sequence("sync-all", ["500:WAIT:KLP_SIM_LIBRARY 0 1 0 0", "500:TAP:276,718",
            "900:WAIT:KLP_SIM_LIBRARY 0 3 0 0", "350:SHOT:queue.bmp"])
        b = json.loads(save.read_text())
        assert not b["dirty"] and remote[ids[0]]["marks"] == b["marks"]
        assert b["title"] == "Translated grid" and b["difficultyQuarter"] == 13
        assert counts["upload"] == 1 and counts["queue"] == 2
        old_reads = counts["read"]
        sequence("repeat-sync-all", ["500:WAIT:KLP_SIM_LIBRARY 0 3 0 0", "500:TAP:276,718",
            "900:WAIT:KLP_SIM_NET Synced 3 | Added 0 | Conflicts 0 | Failed 0"])
        assert counts["read"] == old_reads and counts["upload"] == 1
        sequence("restore", ["500:WAIT:KLP_SIM_LIBRARY 0 3 0 0", "500:TAP:443,50",
            "500:WAIT:KLP_SIM_LIBRARY 3 3 0 0", "500:TAP:276,391",
            "900:WAIT:KLP_SIM_LIBRARY 3 4 0 0"])
        assert json.loads((root / (ids[3]+".json")).read_text())["marks"] == remote[ids[3]]["marks"]
        assert not (root / (ids[4]+".json")).exists()
        for name in ("filters", "sources", "nonogram", "queue"):
            screenshot(out, name)
        print("Phase 4: persisted filters, source selection, Nonogram, large index, conditional metadata, queue and restore passed")
    finally:
        http.shutdown()
        http.server_close()
        thread.join(timeout=5)

def dense_nonogram(binary, out, sd):
    """Cover the small-screen layout with a dense 30x30 offline puzzle."""
    out.mkdir(parents=True)
    root=sd / ".crosspoint/klp"
    root.mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
    ident="nonogram-webpbn-999"
    solution="".join("#" if (x+y)%4==0 else "." for y in range(30) for x in range(30))
    def runs(line):
        return [len(group) for group in line.split(".") if group]
    saved=root / (ident+".json")
    # Match the firmware's on-disk format byte for byte. Text-mode writes
    # translate LF to CRLF on Windows and make this strict index unreadable.
    (root / "library-index.txt").write_bytes(("KLP-INDEX-1\n"+ident+"\n").encode("ascii"))
    saved.write_text(json.dumps({
        "version":1,"id":ident,"key":"nonogram-collection-"+("f"*64),"title":"Dense 30 x 30",
        "game":"nonogram","source":"WebPBN","origin":"http://localhost","width":30,"height":30,
        "clues":"","solution":solution,"marks":"."*900,"revision":"","conflictRevision":"",
        "dirty":False,"conflict":False,"completed":False,
        "rowClues":[runs(solution[y*30:(y+1)*30]) for y in range(30)],
        "columnClues":[runs(solution[x::30]) for x in range(30)],
    }))
    log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
    hx,hy=map(int,re.search(HOME,log).groups()[1:3])
    start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}",
           "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209",
           "500:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:276,261"]
    full="KLP_SIM_VIEW -2 0 0 30 30 12 145 239"
    run(binary,sd,out,";".join(start+[
        f"500:WAIT:{full}","350:SHOT:fit.bmp",
        "500:TAP:151,245","500:WAIT:KLP_SIM_BOARD 10 1 0",
        "500:WAIT:KLP_SIM_CLUES 0 1 0 0 0 1 0 0","350:SHOT:fulfilled-clues.bmp",
        # Undo and re-mark: these are partial lines, not fully crossed.
        "500:TAP:377,736","500:WAIT:KLP_SIM_BOARD 00 0 0",
        "500:WAIT:KLP_SIM_CLUES 0 0 0 0 0 0 0 0",
        "500:TAP:151,245","500:WAIT:KLP_SIM_BOARD 10 1 0",
        "500:WAIT:KLP_SIM_CLUES 0 1 0 0 0 1 0 0",
        "500:TAP:130,245","500:WAIT:KLP_SIM_UI 0 0 1 -1",
        "350:SHOT:dense-clues.bmp","500:TAP:276,512","500:WAIT:KLP_SIM_UI 0 0 0 -1",
        "500:TAP:512,736","500:WAIT:KLP_SIM_VIEW -1 0 0 27 30 15",
        "350:SHOT:dense-zoom.bmp","500:TAP:309,736","500:WAIT:KLP_SIM_UI 4 0 0 -1",
        "500:SWIPE:350,350,275,350,750","1100:WAIT:KLP_SIM_VIEW -1 3 0 27 30 15",
        "500:TAP:508,30","500:WAIT:KLP_SIM_TOOLS","350:SHOT:tools.bmp",
        "500:TAP:382,393",f"500:WAIT:{full}",
        "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","600:QUIT"
    ]),"dense")
    for name in ("fit","fulfilled-clues","dense-clues","dense-zoom","tools"):
        screenshot(out,name)
    assert json.loads(saved.read_text())["marks"]=="#"+"."*899
    run(binary,sd,out,";".join(start+[f"500:WAIT:{full}","500:QUIT"]),"reopen")
    run(binary,sd,out,";".join(start+[
        f"500:WAIT:{full}","500:TAP:508,30","500:WAIT:KLP_SIM_TOOLS",
        "500:TAP:276,443","500:WAIT:KLP_SIM_UI 0 0 7 -1",
        "500:TAP:276,343","500:WAIT:KLP_SIM_UI 0 0 7 -1",
        "350:SHOT:nonogram-assist.bmp","500:TAP:276,510","500:WAIT:KLP_SIM_UI 0 0 0 -1",
        "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:QUIT",
    ]),"nonogram-assist")
    screenshot(out,"nonogram-assist")
    options=json.loads((root/"assists.json").read_text())
    assert options["nonogramAutoTrivial"]=="start" and not any(options[key] for key in ("fillAutoZeros","fillAutoMax","fillAutoMatched"))
    assert json.loads(saved.read_text())["marks"]=="#"+"."*899
    # Reopen the already-started puzzle and choose each of the other modes.
    for y,mode in ((393,"every_move"),(293,"off")):
        run(binary,sd,out,";".join(start+[
            f"500:WAIT:{full}","500:TAP:508,30","500:WAIT:KLP_SIM_TOOLS",
            "500:TAP:276,443","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            f"500:TAP:276,{y}","500:WAIT:KLP_SIM_UI 0 0 7 -1",
            "500:TAP:276,510","500:WAIT:KLP_SIM_UI 0 0 0 -1",
            "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:QUIT",
        ]),"nonogram-assist-"+mode)
        assert json.loads((root/"assists.json").read_text())["nonogramAutoTrivial"]==mode
        assert json.loads(saved.read_text())["marks"]=="#"+"."*899
    run(binary,sd,out,";".join(start+[
        f"500:WAIT:{full}","500:TAP:508,30","500:WAIT:KLP_SIM_TOOLS",
        "500:TAP:276,443","500:WAIT:KLP_SIM_UI 0 0 7 -1",
        "500:TAP:276,443","500:WAIT:KLP_SIM_UI 0 0 7 -1",
        "500:TAP:276,510","500:WAIT:KLP_SIM_UI 0 0 0 -1",
        "350:SHOT:numbered.bmp","500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:QUIT",
    ]),"nonogram-numbered")
    assert json.loads((root/"assists.json").read_text())["nonogramNumbers"]
    print("Dense Nonogram: automatic fit, individual fulfilled clues, undo, clue inspection, zoom/pan, Tools Fit and persistence passed")

def mixed_nonogram(binary, out, sd):
    """Screenshot a panned 35x50 puzzle with both single and double digits."""
    out.mkdir(parents=True)
    root=sd / ".crosspoint/klp"
    root.mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
    ident="nonogram-webpbn-1000"
    w,h=35,50
    def black(x,y):
        if y<12 or 13<=y<=26 or 28<=y<=42:
            return x<12 or 13<=x<=25 or x>=27
        return (x+y)%5==0
    solution="".join("#" if black(x,y) else "." for y in range(h) for x in range(w))
    # Finish a complete run near the right edge on a few visible rows; leave
    # the other runs unknown. The right edge fixes which clue is fulfilled.
    marks="".join("#" if 24<=y<=26 and x>=27 else "." for y in range(h) for x in range(w))
    def runs(line):
        return [len(group) for group in line.split(".") if group]
    (root / "library-index.txt").write_bytes(("KLP-INDEX-1\n"+ident+"\n").encode("ascii"))
    (root / (ident+".json")).write_text(json.dumps({
        "version":1,"id":ident,"key":"nonogram-collection-"+("e"*64),"title":"Mixed clues 35 x 50",
        "game":"nonogram","source":"WebPBN","origin":"http://localhost","width":w,"height":h,
        "clues":"","solution":solution,"marks":marks,"revision":"","conflictRevision":"",
        "dirty":True,"conflict":False,"completed":False,
        "rowClues":[runs(solution[y*w:(y+1)*w]) for y in range(h)],
        "columnClues":[runs(solution[x::w]) for x in range(w)],
    }))
    (root / (ident+".view")).write_bytes(b"KLP-VIEW-1\n0 15 23\n")
    log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
    hx,hy=map(int,re.search(HOME,log).groups()[1:3])
    start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}",
           "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209",
           "500:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:276,261"]
    run(binary,sd,out,";".join(start+[
        "500:WAIT:KLP_SIM_VIEW 0 15 23 20 27 20 133 141","350:SHOT:mixed-clues.bmp",
        "500:TAP:120,171","500:WAIT:KLP_SIM_UI 0 0 1 -1",
        "500:WAIT:KLP_SIM_CLUES 24 4 0 0 15 0 0 0","350:SHOT:mixed-clue-inspect.bmp",
        "500:TAP:276,512","500:WAIT:KLP_SIM_UI 0 0 0 -1",
        "500:TAP:445,736","500:WAIT:KLP_SIM_VIEW -1 ","350:SHOT:mixed-clues-small.bmp",
        "500:TAP:445,736","500:WAIT:KLP_SIM_VIEW -2 ","350:SHOT:mixed-clues-minimum.bmp",
        "600:QUIT"
    ]),"mixed")
    for name in ("mixed-clues","mixed-clue-inspect","mixed-clues-small","mixed-clues-minimum"):
        screenshot(out,name)
    print("Mixed Nonogram: 35x50 one/two-digit clues at three zoom levels passed")


def phase_five(binary, out, sd):
    """Hashi catalog, touch gameplay, cross-device progress and queue."""
    out.mkdir(parents=True)
    root = sd / ".crosspoint/klp"
    root.mkdir(parents=True)
    (sd / ".crosspoint/settings.json").write_text(json.dumps({"uiTheme": 1, "pluginsEnabled": 0}))
    ids = ["hashi-local-"+f"{i:064x}" for i in range(1,4)]
    def definition(ident):
        return {"id":ident,"progressKey":ident,"game":"hashi","schemaVersion":1,"title":"Bridges",
                "width":5,"height":5,"islands":[{"x":x,"y":y,"clue":2} for x in (0,4) for y in (0,4)],
                "edges":[{"first":a,"second":b} for a,b in ((0,1),(0,2),(1,3),(2,3))],
                "solution":[1,1,1,1],"metadata":{"source":"bridges","difficulty":"hard","solvability":"basic_logic"}}
    def progress(ident, marks, revision, completed=False):
        return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
    remote = {ids[0]:progress(ids[0],[{"edge":0,"count":1,"noBridge":False}],1),
              ids[2]:progress(ids[2],[{"edge":0,"count":0,"noBridge":True}],2)}
    counts={"upload":0,"queue":0}
    errors=[]
    filters={"widthFilter":"5","heightFilter":"5","difficultyFilter":"hard","solvabilityFilter":"basic_logic",
             "sourceFilter":"bridges","order":"oldest"}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def respond(self,obj,status=200):
            raw=json.dumps(obj).encode()
            self.send_response(status);self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            path=urlparse(self.path)
            if path.path=="/api/v2/puzzles":
                q=parse_qs(path.query)
                if q.get("game")!=["hashi"]: return self.respond({"puzzles":[],"nextBeforeId":None})
                expected={k:[v] for k,v in filters.items()}
                expected["includeCollections"]=["true"]
                if any(q.get(k)!=v for k,v in expected.items()): errors.append(f"Hashi browse filters: {q}")
                return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
            if path.path=="/api/v2/progress":
                return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
            if path.path.startswith("/api/v2/puzzles/"):
                return self.respond(definition(path.path.rsplit("/",1)[1]))
            return self.respond({},404)
        def do_POST(self):
            data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if self.path=="/api/v2/puzzles/metadata":
                return self.respond({"records":{i:{"status":"changed","fingerprint":"b"*64,
                    "metadata":{"difficulty":"expert","solvability":"advanced_logic"}} for i in data["versions"]}})
            if self.path=="/api/v2/offline-queue":
                counts["queue"]+=1
                if any(data.get(k)!=v for k,v in dict(filters,includeCollections=True,game="hashi").items()):
                    errors.append(f"Hashi queue filters: {data}")
                if ids[0] not in data["excludedPuzzleIds"]: errors.append("Started Hashi not excluded")
                return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
            b=data["boards"][0];ident=b["puzzleId"]
            if self.path=="/api/v2/progress/read":
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
            if self.path=="/api/v2/progress":
                counts["upload"]+=1
                expected=[{"edge":0,"count":1,"noBridge":False},{"edge":1,"count":1,"noBridge":False},
                          {"edge":2,"count":0,"noBridge":True}]
                if b["marks"]!=expected or b["baseRevision"]!=remote[ident]["revision"] or b["completed"]:
                    errors.append(f"Incorrect Hashi progress upload: {b}")
                remote[ident]=progress(ident,b["marks"],3)
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
            return self.respond({},404)
    http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
    Thread(target=http.serve_forever,daemon=True).start()
    try:
        (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
        (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
            "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},
            "hashi":dict(filters,queue=1)}))
        log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
        hx,hy=map(int,re.search(HOME,log).groups()[1:3])
        start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
        def sequence(name,actions):
            run(binary,sd,out,";".join(start+actions+["600:QUIT"]),name)
            assert not errors, errors
        sequence("play",[
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142",
            "750:WAIT:KLP_SIM_LIBRARY 1 0 1 0","500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0",
            "500:TAP:276,261",r"500:WAIT:KLP_SIM_HASHI 1\.\.\. 3 0 0","350:SHOT:restored.bmp",
            # Wait for the first island selection before the second tap.
            "500:TAP:148,241","500:WAIT:KLP_SIM_HASHI_UI 0 0 0",
            "500:TAP:404,241",r"500:WAIT:KLP_SIM_HASHI 11\.\. 2 0 0",
            "500:TAP:377,736",r"500:WAIT:KLP_SIM_HASHI 1\.\.\. 3 0 0",
            "500:SWIPE:148,241,404,241,750",r"1400:WAIT:KLP_SIM_HASHI 11\.\. 2 0 0",
            "500:TAP:108,736","500:WAIT:KLP_SIM_HASHI_UI 1 -1 0",
            "500:TAP:148,497","500:WAIT:KLP_SIM_HASHI_UI 1 1 0",
            "500:TAP:404,497",r"500:WAIT:KLP_SIM_HASHI 11x\.",
            "500:TAP:242,736","500:WAIT:KLP_SIM_HASHI_UI 3 -1 0",
            "500:TAP:148,241","500:WAIT:KLP_SIM_HASHI_UI 3 0 0","350:SHOT:groups.bmp",
            "500:TAP:512,736","500:WAIT:KLP_SIM_VIEW 1 ","500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        for name in ("restored","groups"): screenshot(out,name)
        saved=root/(ids[0]+".json")
        assert json.loads(saved.read_text())["marks"]=="11x."
        sequence("sync",[
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
            "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
        ])
        assert counts=={"upload":1,"queue":1},counts
        record=json.loads(saved.read_text())
        assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["hashiDifficulty"]=="expert"
        assert json.loads((root/(ids[1]+".json")).read_text())["marks"]=="...."
        sequence("restore",[
            "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
            "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
        ])
        assert json.loads((root/(ids[2]+".json")).read_text())["marks"]=="x..."
    finally:
        http.shutdown();http.server_close()
    print("Hashi: catalog filters, server pull, tap/drag, undo, no-bridge, groups, zoom, sync, queue and restore passed")

def phase_six(binary, out, sd):
    """Native Slitherlink graph, edge input, sync, queues and restoration."""
    out.mkdir(parents=True)
    root=sd/".crosspoint/klp";root.mkdir(parents=True)
    (sd/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
    ids=["slitherlink-"+f"{i:064x}" for i in range(1,4)]
    keys={ident:"slitherlink:"+f"{i+100:064x}" for i,ident in enumerate(ids)}
    def definition(ident):
        return {"id":ident,"progressKey":keys[ident],"game":"slitherlink","schemaVersion":1,"title":"Triangles",
                "width":1,"height":1,"vertices":[{"x":x,"y":y} for x,y in ((0,0),(0,10),(10,0),(10,10))],
                "edges":[{"first":a,"second":b} for a,b in ((0,1),(0,2),(1,2),(1,3),(2,3))],
                "faces":[{"x":3,"y":3,"clue":2,"edges":[0,1,2]},{"x":7,"y":7,"clue":2,"edges":[2,3,4]}],
                "solution":"##.##","metadata":{"tiling":"triangular","source":"loopy","sourceName":"Loopy","faceCount":2,"difficulty":"tricky"}}
    def progress(ident,marks,revision,completed=False):
        return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
    remote={ids[0]:progress(ids[0],"#....",1),ids[2]:progress(ids[2],"..x..",2)}
    counts={"upload":0,"queue":0};errors=[]
    filters={"widthFilter":"1","heightFilter":"1","difficultyFilter":"tricky","tilingFilter":"triangular,altair","sourceFilter":"loopy","order":"oldest"}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def respond(self,obj,status=200):
            raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            path=urlparse(self.path)
            if path.path=="/api/v2/puzzles":
                q=parse_qs(path.query)
                if q.get("game")!=["slitherlink"]:return self.respond({"puzzles":[],"nextBeforeId":None})
                expected={k:[v] for k,v in filters.items()}
                if any(q.get(k)!=v for k,v in expected.items()) or "solvabilityFilter" in q:errors.append(f"Loop filters: {q}")
                return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
            if path.path=="/api/v2/progress":
                return self.respond({"boards":[{"puzzleId":i,"progressKey":keys[i],"revision":p["revision"]} for i,p in remote.items()]})
            if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
            return self.respond({},404)
        def do_POST(self):
            data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if self.path=="/api/v2/puzzles/metadata":
                return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"hard"}} for i in data["versions"]}})
            if self.path=="/api/v2/offline-queue":
                counts["queue"]+=1
                if any(data.get(k)!=v for k,v in dict(filters,game="slitherlink").items()):errors.append(f"Loop queue filters: {data}")
                if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started loop not excluded")
                return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
            b=data["boards"][0];ident=b["puzzleId"]
            if self.path=="/api/v2/progress/read":
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"progress":remote.get(ident)}]})
            if self.path=="/api/v2/progress":
                counts["upload"]+=1
                if b["marks"]!="##x.." or b["baseRevision"]!=remote[ident]["revision"] or b["completed"]:errors.append(f"Loop upload: {b}")
                remote[ident]=progress(ident,b["marks"],3)
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"revision":remote[ident]["revision"],"status":"saved"}]})
            return self.respond({},404)
    http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
    Thread(target=http.serve_forever,daemon=True).start()
    try:
        (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
        (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
            "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},"hashi":{"order":"newest","queue":0},
            "slitherlink":dict(filters,queue=1)}))
        log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
        hx,hy=map(int,re.search(HOME,log).groups()[1:3])
        start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
        def sequence(name,actions):
            run(binary,sd,out,";".join(start+actions+["600:QUIT"]),name)
            assert not errors,errors
        sequence("play",[
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 1 0","500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0",
            "500:TAP:276,261",r"500:WAIT:KLP_SIM_LOOP #\.\.\.\. 1 0","350:SHOT:triangles.bmp",
            "500:TAP:276,107",r"500:WAIT:KLP_SIM_LOOP ##\.\.\. 1 0","350:SHOT:fulfilled.bmp",
            "500:TAP:377,736",r"500:WAIT:KLP_SIM_LOOP #\.\.\.\. 1 0",
            "500:SWIPE:140,107,410,107,750",r"1400:WAIT:KLP_SIM_LOOP ##\.\.\. 1 0",
            "500:TAP:108,736","500:WAIT:KLP_SIM_LOOP_UI 1 -1 0 0",
            "500:TAP:276,369",r"500:WAIT:KLP_SIM_LOOP ##x\.\. 1 0",
            "500:TAP:242,736","500:WAIT:KLP_SIM_LOOP_UI 3 -1 0 0",
            "500:TAP:276,107","500:WAIT:KLP_SIM_LOOP_UI 3 1 0 0","350:SHOT:traced.bmp",
            "500:TAP:512,736","500:WAIT:KLP_SIM_LOOP_UI 3 1 1 0",
            "500:TAP:400,30","500:WAIT:KLP_SIM_LOOP_UI 3 1 1 1","350:SHOT:overview.bmp",
            "500:TAP:276,369","500:WAIT:KLP_SIM_LOOP_UI 3 1 1 0",
            "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        for name in ("triangles","fulfilled","traced","overview"):screenshot(out,name)
        saved=root/(ids[0]+".json")
        assert json.loads(saved.read_text())["marks"]=="##x.."
        sequence("sync",[
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
            "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
        ])
        assert counts=={"upload":1,"queue":1},counts
        record=json.loads(saved.read_text())
        assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["loopDifficulty"]=="hard"
        assert json.loads((root/(ids[1]+".json")).read_text())["marks"]=="....."
        sequence("restore",[
            "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
            "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
        ])
        assert json.loads((root/(ids[2]+".json")).read_text())["marks"]=="..x.."
    finally:
        http.shutdown();http.server_close()
    print("Slitherlink: triangular geometry, touch/drag/undo, exclusions, trace, overview, sync, queue and restore passed")

def phase_seven(binary, out, sd):
    """Galaxies picture filter, center safety, region shading and cross-device sync."""
    out.mkdir(parents=True)
    root=sd/".crosspoint/klp";root.mkdir(parents=True)
    (sd/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
    ids=["galaxies-"+f"{i:064x}" for i in range(1,4)]
    keys={ident:ident for ident in ids}
    def definition(ident):
        return {"id":ident,"progressKey":keys[ident],"game":"galaxies","schemaVersion":1,"title":"Galaxy picture",
                "width":3,"height":2,"centers":[{"x":2,"y":1,"black":True},{"x":5,"y":2,"black":False},{"x":2,"y":3,"black":False}],
                "solution":"##xx#x#","metadata":{"picture":True,"source":"pictures","sourceName":"Pictures","difficulty":"hard","solvability":"basic_logic"}}
    def progress(ident,marks,revision,completed=False):
        return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
    remote={ids[0]:progress(ids[0],"#......",1),ids[2]:progress(ids[2],"..x....",2)}
    counts={"upload":0,"queue":0};errors=[];variants=[]
    filters={"widthFilter":"3","heightFilter":"2","difficultyFilter":"hard","solvabilityFilter":"basic_logic","sourceFilter":"pictures","order":"oldest"}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def respond(self,obj,status=200):
            raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            path=urlparse(self.path)
            if path.path=="/api/v2/puzzles":
                q=parse_qs(path.query)
                if q.get("game")!=["galaxies"]:return self.respond({"puzzles":[],"nextBeforeId":None})
                expected={k:[v] for k,v in filters.items()}
                variants.append(q.get("variant",[""])[0])
                if any(q.get(k)!=v for k,v in expected.items()) or "tilingFilter" in q:errors.append(f"Galaxy filters: {q}")
                return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
            if path.path=="/api/v2/progress":
                return self.respond({"boards":[{"puzzleId":i,"progressKey":keys[i],"revision":p["revision"]} for i,p in remote.items()]})
            if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
            return self.respond({},404)
        def do_POST(self):
            data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if self.path=="/api/v2/puzzles/metadata":
                return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"expert","solvability":"advanced_logic"}} for i in data["versions"]}})
            if self.path=="/api/v2/offline-queue":
                counts["queue"]+=1
                if any(data.get(k)!=v for k,v in dict(filters,game="galaxies",variant="picture").items()):errors.append(f"Galaxy queue filters: {data}")
                if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started galaxy not excluded")
                return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
            b=data["boards"][0];ident=b["puzzleId"]
            if self.path=="/api/v2/progress/read":
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"progress":remote.get(ident)}]})
            if self.path=="/api/v2/progress":
                counts["upload"]+=1
                if b["marks"]!="##xx#.#" or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"Galaxy upload: {b}")
                remote[ident]=progress(ident,b["marks"],3,True)
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"revision":remote[ident]["revision"],"status":"saved"}]})
            return self.respond({},404)
    http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
    Thread(target=http.serve_forever,daemon=True).start()
    try:
        (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
        (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
            "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},"hashi":{"order":"newest","queue":0},
            "slitherlink":{"order":"newest","queue":0},"galaxies":dict(filters,queue=1)}))
        log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
        hx,hy=map(int,re.search(HOME,log).groups()[1:3])
        start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
        def sequence(name,actions):
            run(binary,sd,out,";".join(start+actions+["600:QUIT"]),name)
            assert not errors,errors
        sequence("play",[
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 1 0",
            "500:TAP:400,142","500:WAIT:KLP_SIM_LIBRARY 5 0 1 0",
            "500:TAP:276,142","500:WAIT:KLP_SIM_LIBRARY 5 0 0 0","350:SHOT:picture-filter.bmp",
            "500:TAP:445,718","750:WAIT:KLP_SIM_LIBRARY 1 0 1 0",
            "500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0",
            "500:TAP:276,261",r"500:WAIT:KLP_SIM_GALAXY #\.\.\.\.\.\. 0 0","350:SHOT:started.bmp",
            "500:TAP:276,369",r"500:WAIT:KLP_SIM_GALAXY ##\.\.\.\.\. 0 0",
            "500:TAP:189,282",r"500:WAIT:KLP_SIM_GALAXY ##\.\.\.\.\. 0 0","350:SHOT:blocked-center.bmp",
            "500:TAP:108,736","500:WAIT:KLP_SIM_GALAXY_UI 1 -1 0 0",
            "500:TAP:451,369",r"500:WAIT:KLP_SIM_GALAXY ##x\.\.\.\. 0 0",
            "500:TAP:189,282",r"500:WAIT:KLP_SIM_GALAXY ##xx\.\.\. 0 0",
            "500:TAP:377,736",r"500:WAIT:KLP_SIM_GALAXY ##x\.\.\.\. 0 0",
            "500:TAP:189,282",r"500:WAIT:KLP_SIM_GALAXY ##xx\.\.\. 0 0",
            "500:TAP:41,736","500:WAIT:KLP_SIM_GALAXY_UI 0 -1 0 0",
            "500:SWIPE:363,282,363,456,750",r"1400:WAIT:KLP_SIM_GALAXY ##xx#\.# 6 1","350:SHOT:completed.bmp",
            "500:TAP:242,736","500:WAIT:KLP_SIM_GALAXY_UI 3 -1 0 0",
            "500:TAP:101,282","500:WAIT:KLP_SIM_GALAXY_UI 3 0 0 0","350:SHOT:region.bmp",
            "500:TAP:512,736","500:WAIT:KLP_SIM_GALAXY_UI 3 0 1 0",
            "500:TAP:400,30","500:WAIT:KLP_SIM_GALAXY_UI 3 0 1 1","350:SHOT:picture.bmp",
            "500:TAP:276,369","500:WAIT:KLP_SIM_GALAXY_UI 3 0 1 0",
            "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        for name in ("picture-filter","started","blocked-center","completed","region","picture"):screenshot(out,name)
        assert variants==["","picture"],variants
        saved=root/(ids[0]+".json")
        assert json.loads(saved.read_text())["marks"]=="##xx#.#"
        assert json.loads(saved.read_text())["completed"]
        assert json.loads((root/"preferences.json").read_text())["galaxies"]["variant"]=="picture"
        sequence("sync",[
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
            "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
        ])
        assert counts=={"upload":1,"queue":1},counts
        record=json.loads(saved.read_text())
        assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="expert"
        assert json.loads((root/(ids[1]+".json")).read_text())["marks"]=="......."
        sequence("restore",[
            "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
            "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
        ])
        assert json.loads((root/(ids[2]+".json")).read_text())["marks"]=="..x...."
    finally:
        http.shutdown();http.server_close()
    print("Galaxies: picture filter, center wall prevention, region completion, touch, picture overview, sync, queue and restore passed")

def phase_eight(binary, out, sd):
    """Link-a-Pix mask codec, path joining, touch, completed picture and cross-device sync."""
    out.mkdir(parents=True)
    root=sd/".crosspoint/klp";root.mkdir(parents=True)
    (sd/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
    ids=["link-a-pix-"+f"{i:064x}" for i in range(1,4)]
    keys={ident:ident for ident in ids}
    def definition(ident):
        return {"id":ident,"progressKey":keys[ident],"game":"link-a-pix","schemaVersion":1,"title":"Links picture",
                "width":5,"height":3,"clues":[{"cell":i,"length":n} for i,n in ((0,4),(3,4),(7,1),(10,5),(14,5))],
                "solution":[[0,1,2,3],[10,11,12,13,14]],"picture":"####...#..#####",
                "metadata":{"source":"pictures","sourceName":"Pictures","difficulty":"hard","solvability":"basic_logic"}}
    def progress(ident,marks,revision,completed=False):
        return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
    remote={ids[0]:progress(ids[0],"28.............",1),ids[2]:progress(ids[2],"....x.....2a8..",2)}
    counts={"upload":0,"queue":0};errors=[]
    filters={"widthFilter":"5","heightFilter":"3","difficultyFilter":"hard","solvabilityFilter":"basic_logic","sourceFilter":"pictures","order":"oldest"}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def respond(self,obj,status=200):
            raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            path=urlparse(self.path)
            if path.path=="/api/v2/puzzles":
                q=parse_qs(path.query)
                if q.get("game")!=["link-a-pix"]:return self.respond({"puzzles":[],"nextBeforeId":None})
                expected={k:[v] for k,v in filters.items()}
                if any(q.get(k)!=v for k,v in expected.items()) or "tilingFilter" in q or "variant" in q:errors.append(f"Link filters: {q}")
                return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
            if path.path=="/api/v2/progress":
                return self.respond({"boards":[{"puzzleId":i,"progressKey":keys[i],"revision":p["revision"]} for i,p in remote.items()]})
            if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
            return self.respond({},404)
        def do_POST(self):
            data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if self.path=="/api/v2/puzzles/metadata":
                return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"expert","solvability":"advanced_logic"}} for i in data["versions"]}})
            if self.path=="/api/v2/offline-queue":
                counts["queue"]+=1
                if any(data.get(k)!=v for k,v in dict(filters,game="link-a-pix").items()):errors.append(f"Link queue filters: {data}")
                if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started link not excluded")
                return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
            b=data["boards"][0];ident=b["puzzleId"]
            if self.path=="/api/v2/progress/read":
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"progress":remote.get(ident)}]})
            if self.path=="/api/v2/progress":
                counts["upload"]+=1
                if b["marks"]!="2aa8.x....2aaa8" or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"Link upload: {b}")
                remote[ident]=progress(ident,b["marks"],3,True)
                return self.respond({"boards":[{"puzzleId":ident,"progressKey":keys[ident],"revision":remote[ident]["revision"],"status":"saved"}]})
            return self.respond({},404)
    http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
    Thread(target=http.serve_forever,daemon=True).start()
    try:
        (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
        (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
            "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},"hashi":{"order":"newest","queue":0},
            "slitherlink":{"order":"newest","queue":0},"galaxies":{"order":"newest","queue":0},"link-a-pix":dict(filters,queue=1)}))
        log=run(binary,sd,out,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
        hx,hy=map(int,re.search(HOME,log).groups()[1:3])
        start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
        def sequence(name,actions):
            run(binary,sd,out,";".join(start+actions+["600:QUIT"]),name)
            assert not errors,errors
        def marks_wait(m,count,completed,delay=500):
            return f"{delay}:WAIT:KLP_SIM_LINK {re.escape(m)} {count} {completed}"
        sequence("play",[
            "500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0","500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0",
            "500:TAP:150,142","750:WAIT:KLP_SIM_LIBRARY 1 0 1 0","500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0",
            "500:TAP:276,261",marks_wait("28.............",0,0),"350:SHOT:started.bmp",
            "500:TAP:340,305","500:WAIT:KLP_SIM_LINK_UI 0 3 0 0",
            "500:TAP:276,305",marks_wait("2828...........",0,0),"350:SHOT:two-partial-paths.bmp",
            "500:TAP:212,305",marks_wait("2aa8...........",1,0),"350:SHOT:joined.bmp",
            "500:SWIPE:148,305,212,305,750",marks_wait(".2a8...........",0,0,1400),
            "500:TAP:352,736",marks_wait("2aa8...........",1,0),
            "500:TAP:121,736","500:WAIT:KLP_SIM_LINK_UI 1 -1 0 0",
            "500:TAP:148,305",marks_wait("2aa8...........",1,0),"350:SHOT:blocked-white.bmp",
            "500:TAP:148,369",marks_wait("2aa8.x.........",1,0),
            "500:TAP:43,736","500:WAIT:KLP_SIM_LINK_UI 0 -1 0 0",
            "500:SWIPE:148,433,276,433,750",marks_wait("2aa8.x....2a8..",1,0,1400),
            "500:TAP:404,433",marks_wait("2aa8.x....2aaa8",2,1),"350:SHOT:completed.bmp",
            "500:TAP:507,736","500:WAIT:KLP_SIM_LINK_UI 0 -1 1 0",
            "500:TAP:400,30","500:WAIT:KLP_SIM_LINK_UI 0 -1 1 1","350:SHOT:picture.bmp",
            "500:TAP:276,369","500:WAIT:KLP_SIM_LINK_UI 0 -1 1 0",
            "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
        ])
        for name in ("started","two-partial-paths","joined","blocked-white","completed","picture"):screenshot(out,name)
        saved=root/(ids[0]+".json")
        assert json.loads(saved.read_text())["marks"]=="2aa8.x....2aaa8"
        assert json.loads(saved.read_text())["completed"]
        sequence("sync",[
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
            "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
            "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
        ])
        assert counts=={"upload":1,"queue":1},counts
        record=json.loads(saved.read_text())
        assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="expert"
        assert json.loads((root/(ids[1]+".json")).read_text())["marks"]=="..............."
        sequence("restore",[
            "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
            "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
        ])
        assert json.loads((root/(ids[2]+".json")).read_text())["marks"]=="....x.....2a8.."
    finally:
        http.shutdown();http.server_close()
    print("Link-a-Pix: path joining, backtracking, undo, white marking, swipe, picture overview, sync, queue and restore passed")

def phase_nine(binary, out, sd):
    """Server-backed shading boards: locked clues, completion, sync and restore."""
    fixtures=[
        ("nurikabe",[1,0,1,0,0,0],"x#x###","x#x...","x.x...","x#x#..",6),
        ("tapa",[-1,-1,-1,-1,3,-1],"###x.x","#.....","......","##....",7),
        ("heyawake",[2,1001,2002,2,1001,2002],"#xxxx#","#.....","......",".....#",8),
    ]
    for game,clues,solution,initial,blank,restored,clicks in fixtures:
        target=out/game;target.mkdir(parents=True)
        device=sd/game;root=device/".crosspoint/klp";root.mkdir(parents=True)
        (device/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
        ids=[game+"-"+f"{i:064x}" for i in range(1,5)]
        def definition(ident):
            return {"id":ident,"progressKey":ident,"game":game,"schemaVersion":1,"title":game.title(),
                    "width":3,"height":2,"clues":clues,"solution":solution,
                    "metadata":{"attributions":[{"source":"test-source","sourceName":"Test source"}],
                                "difficulty":"easy","solvability":"basic_logic"}}
        def progress(ident,marks,revision,completed=False):
            return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
        remote={ids[0]:progress(ids[0],initial,1),ids[2]:progress(ids[2],restored,2),ids[3]:progress(ids[3],blank,4)}
        completed={"nurikabe":"x#x###","tapa":"###...","heyawake":"#....#"}[game]
        counts={"upload":0,"queue":0};errors=[]
        filters={"widthFilter":"3","heightFilter":"2","difficultyFilter":"easy","solvabilityFilter":"basic_logic","sourceFilter":"test-source","order":"oldest"}
        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*_): pass
            def respond(self,obj,status=200):
                raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
            def do_GET(self):
                path=urlparse(self.path)
                if path.path=="/api/v2/puzzles":
                    q=parse_qs(path.query)
                    if q.get("game")!=[game]:return self.respond({"puzzles":[],"nextBeforeId":None})
                    if any(q.get(k)!=[v] for k,v in filters.items()):errors.append(f"{game} filters: {q}")
                    return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
                if path.path=="/api/v2/progress":
                    return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
                if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
                return self.respond({},404)
            def do_POST(self):
                data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                if self.path=="/api/v2/puzzles/metadata":
                    return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"medium","solvability":"basic_logic"}} for i in data["versions"]}})
                if self.path=="/api/v2/offline-queue":
                    counts["queue"]+=1
                    if any(data.get(k)!=v for k,v in dict(filters,game=game).items()):errors.append(f"{game} queue filters: {data}")
                    if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started puzzle not excluded")
                    if counts["queue"]==2:
                        if ids[1] not in data["cachedUnstartedPuzzleIds"] or ids[1] in data["excludedPuzzleIds"]:
                            errors.append("Blank queued puzzle was counted as started")
                        return self.respond({"puzzles":[],"remaining":0})
                    return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
                b=data["boards"][0];ident=b["puzzleId"]
                if self.path=="/api/v2/progress/read":
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
                if self.path=="/api/v2/progress":
                    counts["upload"]+=1
                    if b["marks"]!=completed or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"{game} upload: {b}")
                    remote[ident]=progress(ident,b["marks"],3,True)
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
                return self.respond({},404)
        http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
        Thread(target=http.serve_forever,daemon=True).start()
        try:
            (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
            (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
                "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},game:dict(filters,queue=2)}))
            log=run(binary,device,target,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
            hx,hy=map(int,re.search(HOME,log).groups()[1:3])
            start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
            def sequence(name,actions):
                run(binary,device,target,";".join(start+actions+["600:QUIT"]),name)
                assert not errors,errors
            def wait(m,done=0,delay=500):
                return f"{delay}:WAIT:KLP_SIM_SHADE {game} {re.escape(m)} {done}"
            actions=["500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0"]
            for i in range(clicks):
                actions+=["500:TAP:150,142",f"750:WAIT:KLP_SIM_LIBRARY 1 0 {int(i==clicks-1)} 0"]
            actions+=["500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0","500:TAP:276,261",wait(initial),"350:SHOT:started.bmp"]
            if game=="nurikabe":
                actions+=["500:TAP:212,337",wait(initial),"500:SWIPE:212,401,340,401,750",wait(completed,1,1400)]
            elif game=="tapa":
                actions+=["500:TAP:276,401",wait(initial),"500:TAP:276,337",wait("##...."),"500:TAP:340,337",wait(completed,1)]
            else:actions+=["500:TAP:340,401",wait(completed,1)]
            actions+=["350:SHOT:complete.bmp","500:TAP:378,736",wait("##...." if game=="tapa" else initial),
                      "500:TAP:500,30","500:WAIT:KLP_SIM_TOOLS","500:TAP:180,299",wait(completed,1),
                      "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0"]
            sequence("play",actions)
            saved=root/(ids[0]+".json")
            record=json.loads(saved.read_text())
            assert record["marks"]==completed and record["completed"] and record["source"]=="Test source"
            for name in ("started","complete"):screenshot(target,name)
            sequence("sync",[
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
                "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
            ])
            assert counts=={"upload":1,"queue":2},counts
            record=json.loads(saved.read_text())
            assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="medium"
            assert json.loads((root/(ids[1]+".json")).read_text())["marks"]==blank
            sequence("restore",[
                "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
                "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
            ])
            assert json.loads((root/(ids[2]+".json")).read_text())["marks"]==restored
            assert not (root/(ids[3]+".json")).exists()
        finally:
            http.shutdown();http.server_close()
        print(f"{game}: protected clues, completion, undo/redo, filters, sync, queue and restore passed")

def phase_ten(binary, out, sd):
    """Server-backed object boards: missing totals, fixed objects, lighting, sync and restore."""
    fixtures=[
        ("tents",{"givens":"t#.t....","rowClues":[[1],[]],"columnClues":[[0],[1],[],[1]]},".#.....#",".#......",".#......",".#..x...",9),
        ("battleships",{"givens":"w..x....","rowClues":[[2],[]],"columnClues":[[1],[1],[0],[]],"fleet":[1,1]},"##xxxxx#","#..x....","#..x....","##.x....",10),
        ("akari",{"clues":[-2,1,-1,-2,-2,-2,-2,-2]},"#..xxxx#","#.......","........","#...x...",11),
    ]
    for game,fields,solution,initial,blank,restored,clicks in fixtures:
        target=out/game;target.mkdir(parents=True)
        device=sd/game;root=device/".crosspoint/klp";root.mkdir(parents=True)
        (device/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
        ids=[game+"-"+f"{i:064x}" for i in range(1,5)]
        def definition(ident):
            return {"id":ident,"progressKey":ident,"game":game,"schemaVersion":1,"title":game.title(),
                    "width":4,"height":2,**fields,"solution":solution,
                    "metadata":{"attributions":[{"source":"test-source","sourceName":"Test source"}],
                                "difficulty":"easy","solvability":"basic_logic"}}
        def progress(ident,marks,revision,completed=False):
            return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
        remote={ids[0]:progress(ids[0],initial,1),ids[2]:progress(ids[2],restored,2),ids[3]:progress(ids[3],blank,4)}
        completed={"tents":".#.....#","battleships":"##.x...#","akari":"#......#"}[game]
        counts={"upload":0,"queue":0};errors=[]
        filters={"widthFilter":"4","heightFilter":"2","difficultyFilter":"easy","solvabilityFilter":"basic_logic","sourceFilter":"test-source","order":"oldest"}
        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*_): pass
            def respond(self,obj,status=200):
                raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
            def do_GET(self):
                path=urlparse(self.path)
                if path.path=="/api/v2/puzzles":
                    q=parse_qs(path.query)
                    if q.get("game")!=[game]:return self.respond({"puzzles":[],"nextBeforeId":None})
                    if any(q.get(k)!=[v] for k,v in filters.items()):errors.append(f"{game} filters: {q}")
                    return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
                if path.path=="/api/v2/progress":
                    return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
                if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
                return self.respond({},404)
            def do_POST(self):
                data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                if self.path=="/api/v2/puzzles/metadata":
                    return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"medium","solvability":"basic_logic"}} for i in data["versions"]}})
                if self.path=="/api/v2/offline-queue":
                    counts["queue"]+=1
                    if any(data.get(k)!=v for k,v in dict(filters,game=game).items()):errors.append(f"{game} queue filters: {data}")
                    if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started puzzle not excluded")
                    if counts["queue"]==2:
                        if ids[1] not in data["cachedUnstartedPuzzleIds"] or ids[1] in data["excludedPuzzleIds"]:
                            errors.append("Blank queued puzzle was counted as started")
                        return self.respond({"puzzles":[],"remaining":0})
                    return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
                b=data["boards"][0];ident=b["puzzleId"]
                if self.path=="/api/v2/progress/read":
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
                if self.path=="/api/v2/progress":
                    counts["upload"]+=1
                    if b["marks"]!=completed or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"{game} upload: {b}")
                    remote[ident]=progress(ident,b["marks"],3,True)
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
                return self.respond({},404)
        http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
        Thread(target=http.serve_forever,daemon=True).start()
        try:
            (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
            (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
                "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},game:dict(filters,queue=2)}))
            log=run(binary,device,target,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
            hx,hy=map(int,re.search(HOME,log).groups()[1:3])
            start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
            def sequence(name,actions):
                output=run(binary,device,target,";".join(start+actions+["600:QUIT"]),name)
                assert not errors,errors
                return output
            def wait(m,done=0,delay=500):
                return f"{delay}:WAIT:KLP_SIM_OBJECT {game} {re.escape(m)} {done}"
            actions=["500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0"]
            for i in range(clicks):
                actions+=["500:TAP:150,142",f"750:WAIT:KLP_SIM_LIBRARY 1 0 {int(i==clicks-1)} 0"]
            actions+=["500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0","500:TAP:276,261",wait(initial),"350:SHOT:started.bmp"]
            if game=="tents":
                actions+=["500:TAP:195,352",wait(initial),"500:TAP:387,416",wait(completed,1)]
            elif game=="battleships":
                actions+=["500:TAP:195,352",wait(initial),"500:TAP:259,352",wait("##.x...."),"500:TAP:387,416",wait(completed,1)]
            else:actions+=["500:TAP:244,337",wait(initial),"500:TAP:372,401",wait(completed,1)]
            actions+=["350:SHOT:complete.bmp","500:TAP:378,736",wait("##.x...." if game=="battleships" else initial),
                      "500:TAP:500,30","500:WAIT:KLP_SIM_TOOLS","500:TAP:180,299",wait(completed,1),
                      "500:TAP:400,30","500:WAIT:KLP_SIM_UI 0 1 0 -1","350:SHOT:overview.bmp",
                      "500:TAP:400,30","500:WAIT:KLP_SIM_UI 0 0 0 -1",
                      "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0"]
            log=sequence("play",actions)
            if game=="akari":
                assert "KLP_SIM_AKARI_LIBRARY 42%" in log, log[-5000:]
                assert "KLP_SIM_AKARI_STATUS 4 unlit | 0 clues left | 0 conflicts" in log, log[-5000:]
                assert "KLP_SIM_AKARI_STATUS Solved!" in log, log[-5000:]
            saved=root/(ids[0]+".json")
            record=json.loads(saved.read_text())
            assert record["marks"]==completed and record["completed"] and record["source"]=="Test source"
            for name in ("started","complete","overview"):screenshot(target,name)
            sequence("sync",[
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
                "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
            ])
            assert counts=={"upload":1,"queue":2},counts
            record=json.loads(saved.read_text())
            assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="medium"
            assert json.loads((root/(ids[1]+".json")).read_text())["marks"]==blank
            sequence("restore",[
                "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
                "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
            ])
            assert json.loads((root/(ids[2]+".json")).read_text())["marks"]==restored
            assert not (root/(ids[3]+".json")).exists()
        finally:
            http.shutdown();http.server_close()
        print(f"{game}: fixed cells, completion, undo/redo, filters, overview, sync, queue and restore passed")

def phase_eleven(binary, out, sd):
    """Server-backed cell loops: drawing, trace, shade, native masks, sync and restore."""
    fixtures=[
        ("masyu",3,3,{"clues":[2,1,2,1,0,1,2,1,2]},"6ac5.53a9","28.......",".........","2a8......",12),
        ("yajilin",4,3,{"clues":[-1,-1,-1,-1,-1,101,-1,-1,-1,-1,-1,-1]},"6aac5.#53aa9","28..........","............","2a8.........",13),
    ]
    for game,width,height,fields,solution,initial,blank,restored,clicks in fixtures:
        target=out/game;target.mkdir(parents=True)
        device=sd/game;root=device/".crosspoint/klp";root.mkdir(parents=True)
        (device/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
        ids=[game+"-"+f"{i:064x}" for i in range(1,5)]
        def definition(ident):
            return {"id":ident,"progressKey":ident,"game":game,"schemaVersion":1,"title":game.title(),
                    "width":width,"height":height,**fields,"solution":solution,
                    "metadata":{"attributions":[{"source":"test-source","sourceName":"Test source"}],
                                "difficulty":"easy","solvability":"basic_logic"}}
        def progress(ident,marks,revision,completed=False):
            return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
        remote={ids[0]:progress(ids[0],initial,1),ids[2]:progress(ids[2],restored,2),ids[3]:progress(ids[3],blank,4)}
        completed=solution
        counts={"upload":0,"queue":0};errors=[]
        filters={"widthFilter":str(width),"heightFilter":str(height),"difficultyFilter":"easy","solvabilityFilter":"basic_logic","sourceFilter":"test-source","order":"oldest"}
        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*_): pass
            def respond(self,obj,status=200):
                raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
            def do_GET(self):
                path=urlparse(self.path)
                if path.path=="/api/v2/puzzles":
                    q=parse_qs(path.query)
                    if q.get("game")!=[game]:return self.respond({"puzzles":[],"nextBeforeId":None})
                    if any(q.get(k)!=[v] for k,v in filters.items()):errors.append(f"{game} filters: {q}")
                    return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
                if path.path=="/api/v2/progress":
                    return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
                if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
                return self.respond({},404)
            def do_POST(self):
                data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                if self.path=="/api/v2/puzzles/metadata":
                    return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"medium","solvability":"basic_logic"}} for i in data["versions"]}})
                if self.path=="/api/v2/offline-queue":
                    counts["queue"]+=1
                    if any(data.get(k)!=v for k,v in dict(filters,game=game).items()):errors.append(f"{game} queue filters: {data}")
                    if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started puzzle not excluded")
                    if counts["queue"]==2:
                        if ids[1] not in data["cachedUnstartedPuzzleIds"] or ids[1] in data["excludedPuzzleIds"]:
                            errors.append("Blank queued puzzle was counted as started")
                        return self.respond({"puzzles":[],"remaining":0})
                    return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
                b=data["boards"][0];ident=b["puzzleId"]
                if self.path=="/api/v2/progress/read":
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
                if self.path=="/api/v2/progress":
                    counts["upload"]+=1
                    if b["marks"]!=completed or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"{game} upload: {b}")
                    remote[ident]=progress(ident,b["marks"],3,True)
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
                return self.respond({},404)
        http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
        Thread(target=http.serve_forever,daemon=True).start()
        try:
            (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
            (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
                "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},game:dict(filters,queue=2)}))
            log=run(binary,device,target,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
            hx,hy=map(int,re.search(HOME,log).groups()[1:3])
            start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
            def sequence(name,actions):
                run(binary,device,target,";".join(start+actions+["600:QUIT"]),name)
                assert not errors,errors
            def wait(m,done=0,delay=500):
                return f"{delay}:WAIT:KLP_SIM_CELL_LOOP {game} {re.escape(m)} {done}"
            actions=["500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0"]
            for i in range(clicks):
                actions+=["500:TAP:150,142",f"750:WAIT:KLP_SIM_LIBRARY 1 0 {int(i==clicks-1)} 0"]
            actions+=["500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0","500:TAP:276,261",wait(initial),"350:SHOT:started.bmp"]
            if game=="masyu":
                actions+=["500:SWIPE:212,433,340,433",wait("28....2a8",delay=1400),
                          "500:TAP:243,736","500:WAIT:KLP_SIM_CELL_LOOP_UI 3 -1 -1 0 0",
                          "500:TAP:276,433","500:WAIT:KLP_SIM_CELL_LOOP_UI 3 -1 7 0 0","350:SHOT:trace.bmp",
                          "500:TAP:41,736","500:WAIT:KLP_SIM_CELL_LOOP_UI 0 -1 -1 0 0",
                          "500:TAP:308,305",wait("2a8...2a8"),
                          "500:SWIPE:340,305,340,433",wait("2ac..52a9",delay=1400),
                          "500:SWIPE:212,433,212,305",wait(completed,1,1400)]
                before="2ac..52a9";mode=0
            else:
                actions+=["500:SWIPE:180,433,372,433",wait("28......2aa8",delay=1400),
                          "500:SWIPE:244,305,372,305",wait("2aa8....2aa8",delay=1400),
                          "500:SWIPE:372,305,372,433",wait("2aac...52aa9",delay=1400),
                          "500:SWIPE:180,433,180,305",wait("6aac5..53aa9",delay=1400),
                          "500:TAP:108,736","500:WAIT:KLP_SIM_CELL_LOOP_UI 1 -1 -1 0 0",
                          "500:TAP:244,369",wait("6aac5..53aa9"),
                          "500:TAP:308,369",wait(completed,1)]
                before="6aac5..53aa9";mode=1
            actions+=["350:SHOT:complete.bmp","500:TAP:378,736",wait(before),
                      "500:TAP:500,30","500:WAIT:KLP_SIM_TOOLS","500:TAP:180,299",wait(completed,1),
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_CELL_LOOP_UI {mode} -1 -1 0 1","350:SHOT:overview.bmp",
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_CELL_LOOP_UI {mode} -1 -1 0 0",
                      "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0"]
            sequence("play",actions)
            saved=root/(ids[0]+".json")
            record=json.loads(saved.read_text())
            assert record["marks"]==completed and record["completed"] and record["source"]=="Test source"
            for name in ("started","complete","overview"):screenshot(target,name)
            if game=="masyu":screenshot(target,"trace")
            sequence("sync",[
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
                "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
            ])
            assert counts=={"upload":1,"queue":2},counts
            record=json.loads(saved.read_text())
            assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="medium"
            assert json.loads((root/(ids[1]+".json")).read_text())["marks"]==blank
            sequence("restore",[
                "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
                "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
            ])
            assert json.loads((root/(ids[2]+".json")).read_text())["marks"]==restored
            assert not (root/(ids[3]+".json")).exists()
        finally:
            http.shutdown();http.server_close()
        print(f"{game}: cell loops, completion, undo/redo, filters, overview, sync, queue and restore passed")

def phase_twelve(binary, out, sd):
    """Server-backed regions: rectangle lists and numeric marks, sync and restore."""
    fixtures=[
        ("shikaku",4,2,{"clues":[2,0,4,0,2,0,0,0]},"0,0,0,1;0,2,1,3;1,0,1,1","0,0,0,1","","0,0,1,1",14),
        ("fillomino",3,2,{"clues":[2,0,4,0,0,0]},"244244","244...","2.4...","2.4.4.",15),
    ]
    for game,width,height,fields,solution,initial,blank,restored,clicks in fixtures:
        target=out/game;target.mkdir(parents=True)
        device=sd/game;root=device/".crosspoint/klp";root.mkdir(parents=True)
        (device/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
        ids=[game+"-"+f"{i:064x}" for i in range(1,5)]
        def definition(ident):
            return {"id":ident,"progressKey":ident,"game":game,"schemaVersion":1,"title":game.title(),
                    "width":width,"height":height,**fields,"solution":solution,
                    "metadata":{"attributions":[{"source":"test-source","sourceName":"Test source"}],
                                "difficulty":"easy","solvability":"basic_logic"}}
        def progress(ident,marks,revision,completed=False):
            return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
        remote={ids[0]:progress(ids[0],initial,1),ids[2]:progress(ids[2],restored,2),ids[3]:progress(ids[3],blank,4)}
        completed=solution
        counts={"upload":0,"queue":0};errors=[]
        filters={"widthFilter":str(width),"heightFilter":str(height),"difficultyFilter":"easy","solvabilityFilter":"basic_logic","sourceFilter":"test-source","order":"oldest"}
        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*_): pass
            def respond(self,obj,status=200):
                raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
            def do_GET(self):
                path=urlparse(self.path)
                if path.path=="/api/v2/puzzles":
                    q=parse_qs(path.query)
                    if q.get("game")!=[game]:return self.respond({"puzzles":[],"nextBeforeId":None})
                    if any(q.get(k)!=[v] for k,v in filters.items()):errors.append(f"{game} filters: {q}")
                    return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
                if path.path=="/api/v2/progress":
                    return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
                if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
                return self.respond({},404)
            def do_POST(self):
                data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                if self.path=="/api/v2/puzzles/metadata":
                    return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"medium","solvability":"basic_logic"}} for i in data["versions"]}})
                if self.path=="/api/v2/offline-queue":
                    counts["queue"]+=1
                    if any(data.get(k)!=v for k,v in dict(filters,game=game).items()):errors.append(f"{game} queue filters: {data}")
                    if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started puzzle not excluded")
                    if counts["queue"]==2:
                        if ids[1] not in data["cachedUnstartedPuzzleIds"] or ids[1] in data["excludedPuzzleIds"]:
                            errors.append("Blank queued puzzle was counted as started")
                        return self.respond({"puzzles":[],"remaining":0})
                    return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
                b=data["boards"][0];ident=b["puzzleId"]
                if self.path=="/api/v2/progress/read":
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
                if self.path=="/api/v2/progress":
                    counts["upload"]+=1
                    if b["marks"]!=completed or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"{game} upload: {b}")
                    remote[ident]=progress(ident,b["marks"],3,True)
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
                return self.respond({},404)
        http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
        Thread(target=http.serve_forever,daemon=True).start()
        try:
            (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
            (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,
                "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},game:dict(filters,queue=2)}))
            log=run(binary,device,target,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
            hx,hy=map(int,re.search(HOME,log).groups()[1:3])
            start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
            def sequence(name,actions):
                run(binary,device,target,";".join(start+actions+["600:QUIT"]),name)
                assert not errors,errors
            def wait(m,done=0,delay=500):
                pattern=re.escape(m).replace(";",r"\x3b")
                return f"{delay}:WAIT:KLP_SIM_REGION {game} {pattern} {done}"
            actions=["500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0"]
            for i in range(clicks):
                actions+=["500:TAP:150,142",f"750:WAIT:KLP_SIM_LIBRARY 1 0 {int(i==clicks-1)} 0"]
            actions+=["500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0","500:TAP:276,261",wait(initial),"350:SHOT:started.bmp"]
            if game=="shikaku":
                # Opposite corners, then a drag. A rectangle crossing the
                # existing rectangle must not replace it.
                actions+=["500:TAP:308,337","500:WAIT:KLP_SIM_REGION_UI 0 2 1 0 0",
                          "500:TAP:180,401",wait(initial),
                          "500:TAP:308,337","500:WAIT:KLP_SIM_REGION_UI 0 2 1 0 0",
                          "500:TAP:372,401",wait("0,0,0,1;0,2,1,3"),
                          "500:SWIPE:180,401,244,401",wait(completed,1,1400)]
                before="0,0,0,1;0,2,1,3";undo="320,736";number=1
            else:
                actions+=["500:TAP:108,736","500:WAIT:KLP_SIM_NUMBER",
                          "500:TAP:245,368","500:WAIT:KLP_SIM_REGION_UI 0 -1 4 0 0",
                          "500:TAP:212,337",wait(initial),
                          "500:SWIPE:276,401,340,401",wait("244.44",delay=1400),
                          "500:TAP:243,736","500:WAIT:KLP_SIM_REGION_UI 2 -1 4 0 0",
                          "500:TAP:212,337","500:WAIT:KLP_SIM_REGION_UI 0 -1 2 0 0",
                          "500:TAP:212,401",wait(completed,1)]
                before="244.44";undo="378,736";number=2
            actions+=["350:SHOT:complete.bmp",f"500:TAP:{undo}",wait(before),
                      "500:TAP:500,30","500:WAIT:KLP_SIM_TOOLS","500:TAP:180,299",wait(completed,1),
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_REGION_UI 0 -1 {number} 0 1","350:SHOT:overview.bmp",
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_REGION_UI 0 -1 {number} 0 0",
                      "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0"]
            sequence("play",actions)
            saved=root/(ids[0]+".json")
            record=json.loads(saved.read_text())
            assert record["marks"]==completed and record["completed"] and record["source"]=="Test source"
            for name in ("started","complete","overview"):screenshot(target,name)
            sequence("sync",[
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
                "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
            ])
            assert counts=={"upload":1,"queue":2},counts
            record=json.loads(saved.read_text())
            assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="medium"
            assert json.loads((root/(ids[1]+".json")).read_text())["marks"]==blank
            sequence("restore",[
                "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
                "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
            ])
            assert json.loads((root/(ids[2]+".json")).read_text())["marks"]==restored
            assert not (root/(ids[3]+".json")).exists()
        finally:
            http.shutdown();http.server_close()
        print(f"{game}: regions, completion, undo/redo, filters, overview, sync, queue and restore passed")

def phase_thirteen(binary, out, sd):
    """Shakashaka native marks, direction picker, translations and library navigation."""
    fixtures=[("shakashaka",3,2,{"clues":[-2,-2,1,-2,-2,1]},"12.43.","1.....","......","12....",16)]
    for game,width,height,fields,solution,initial,blank,restored,clicks in fixtures:
        target=out/game;target.mkdir(parents=True)
        device=sd/game;root=device/".crosspoint/klp";root.mkdir(parents=True)
        (device/".crosspoint/settings.json").write_text(json.dumps({"uiTheme":1,"pluginsEnabled":0}))
        ids=[game+"-"+f"{i:064x}" for i in range(1,5)]
        def definition(ident):
            return {"id":ident,"progressKey":ident,"game":game,"schemaVersion":1,"title":game.title(),
                    "width":width,"height":height,**fields,"solution":solution,
                    "titleTranslations":{"original":game.title(),"values":{"en":"English triangle","nl":"Nederlandse driehoeken"}},
                    "metadata":{"attributions":[{"source":"test-source","sourceName":"Test source"}],
                                "difficulty":"easy","solvability":"basic_logic"}}
        def progress(ident,marks,revision,completed=False):
            return {"puzzleId":ident,"schemaVersion":1,"marks":marks,"completed":completed,"revision":f"{revision:032x}"}
        remote={ids[0]:progress(ids[0],initial,1),ids[2]:progress(ids[2],restored,2),ids[3]:progress(ids[3],blank,4)}
        completed=solution
        counts={"upload":0,"queue":0};errors=[]
        filters={"widthFilter":str(width),"heightFilter":str(height),"difficultyFilter":"easy","solvabilityFilter":"basic_logic","sourceFilter":"test-source","order":"oldest"}
        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*_): pass
            def respond(self,obj,status=200):
                raw=json.dumps(obj).encode();self.send_response(status);self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(raw)));self.end_headers();self.wfile.write(raw)
            def do_GET(self):
                path=urlparse(self.path)
                if path.path=="/api/v2/puzzles":
                    q=parse_qs(path.query)
                    if q.get("game")!=[game]:return self.respond({"puzzles":[],"nextBeforeId":None})
                    if any(q.get(k)!=[v] for k,v in filters.items()):errors.append(f"{game} filters: {q}")
                    return self.respond({"puzzles":[dict(definition(ids[0]),status="started")],"nextBeforeId":None})
                if path.path=="/api/v2/progress":
                    return self.respond({"boards":[{"puzzleId":i,"progressKey":i,"revision":p["revision"]} for i,p in remote.items()]})
                if path.path.startswith("/api/v2/puzzles/"):return self.respond(definition(path.path.rsplit("/",1)[1]))
                return self.respond({},404)
            def do_POST(self):
                data=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                if self.path=="/api/v2/puzzles/metadata":
                    return self.respond({"records":{i:{"status":"changed","fingerprint":"c"*64,"metadata":{"difficulty":"medium","solvability":"basic_logic"}} for i in data["versions"]}})
                if self.path=="/api/v2/offline-queue":
                    counts["queue"]+=1
                    if any(data.get(k)!=v for k,v in dict(filters,game=game).items()):errors.append(f"{game} queue filters: {data}")
                    if ids[0] not in data["excludedPuzzleIds"]:errors.append("Started puzzle not excluded")
                    if counts["queue"]==2:
                        if ids[1] not in data["cachedUnstartedPuzzleIds"] or ids[1] in data["excludedPuzzleIds"]:
                            errors.append("Blank queued puzzle was counted as started")
                        return self.respond({"puzzles":[],"remaining":0})
                    return self.respond({"puzzles":[definition(ids[1])],"remaining":0})
                b=data["boards"][0];ident=b["puzzleId"]
                if self.path=="/api/v2/progress/read":
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"progress":remote.get(ident)}]})
                if self.path=="/api/v2/progress":
                    counts["upload"]+=1
                    if b["marks"]!=completed or b["baseRevision"]!=remote[ident]["revision"] or not b["completed"]:errors.append(f"{game} upload: {b}")
                    remote[ident]=progress(ident,b["marks"],3,True)
                    return self.respond({"boards":[{"puzzleId":ident,"progressKey":ident,"revision":remote[ident]["revision"],"status":"saved"}]})
                return self.respond({},404)
        http=ThreadingHTTPServer(("127.0.0.1",0),Handler)
        Thread(target=http.serve_forever,daemon=True).start()
        try:
            (root/"server.json").write_text(json.dumps({"version":1,"origin":f"http://127.0.0.1:{http.server_port}","token":""}))
            (root/"preferences.json").write_text(json.dumps({"version":1,"hideSolved":False,"titleLanguage":"nl",
                "fill-a-pix":{"order":"newest","queue":0},"nonogram":{"order":"newest","queue":0},game:dict(filters,queue=2)}))
            log=run(binary,device,target,"0:WAIT:KLP_SIM_HOME list;350:QUIT","home")
            hx,hy=map(int,re.search(HOME,log).groups()[1:3])
            start=[f"0:WAIT:KLP_SIM_HOME list;500:TAP:{hx},{hy}"]
            def sequence(name,actions):
                run(binary,device,target,";".join(start+actions+["600:QUIT"]),name)
                assert not errors,errors
            def wait(m,done=0,delay=500):
                pattern=re.escape(m).replace(";",r"\x3b")
                return f"{delay}:WAIT:KLP_SIM_TRIANGLE {game} {pattern} {done}"
            actions=["500:WAIT:KLP_SIM_LIBRARY 0 0 0 0","500:TAP:276,50","750:WAIT:KLP_SIM_LIBRARY 1 0 0 0"]
            actions+=["500:TAP:276,99","500:WAIT:KLP_SIM_LIBRARY 9 0 0 0",
                      "500:TAP:150,315","750:WAIT:KLP_SIM_LIBRARY 1 0 1 0",
                      "500:TAP:276,209","750:WAIT:KLP_SIM_LIBRARY 2 1 1 0","500:TAP:276,261",wait(initial),"350:SHOT:started.bmp"]
            actions+=["500:TAP:108,736","500:WAIT:KLP_SIM_TRIANGLE_UI 1 -?[0-9]+ 1 0 0",
                      "500:TAP:340,337",wait(initial),
                      "500:TAP:212,401",wait("1..x.."),
                      "500:TAP:175,736","500:WAIT:KLP_SIM_TRIANGLE_UI 2 -?[0-9]+ 1 0 0","500:TAP:212,401",wait(initial),
                      "500:TAP:41,736","500:WAIT:KLP_SIM_DIRECTION","500:TAP:350,324",
                      "500:WAIT:KLP_SIM_TRIANGLE_UI 0 -?[0-9]+ 2 0 0",
                      "500:TAP:276,337",wait("12...."),
                      "500:TAP:41,736","500:WAIT:KLP_SIM_DIRECTION","500:TAP:198,412",
                      "500:WAIT:KLP_SIM_TRIANGLE_UI 0 -?[0-9]+ 4 0 0",
                      "500:TAP:212,401",wait("12.4.."),
                      "500:TAP:41,736","500:WAIT:KLP_SIM_DIRECTION","500:TAP:350,412",
                      "500:WAIT:KLP_SIM_TRIANGLE_UI 0 -?[0-9]+ 3 0 0",
                      "500:TAP:276,401",wait(completed,1)]
            before="12.4..";undo="378,736";number=3
            actions+=["350:SHOT:complete.bmp",f"500:TAP:{undo}",wait(before),
                      "500:TAP:500,30","500:WAIT:KLP_SIM_TOOLS","500:TAP:180,299",wait(completed,1),
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_TRIANGLE_UI 0 -?[0-9]+ {number} 0 1","350:SHOT:overview.bmp",
                      "500:TAP:400,30",f"500:WAIT:KLP_SIM_TRIANGLE_UI 0 -?[0-9]+ {number} 0 0",
                      "500:TAP:52,30","500:WAIT:KLP_SIM_LIBRARY 0 1 1 0"]
            sequence("play",actions)
            saved=root/(ids[0]+".json")
            record=json.loads(saved.read_text())
            assert record["marks"]==completed and record["completed"] and record["source"]=="Test source"
            assert record["titleTranslations"]["nl"]=="Nederlandse driehoeken"
            assert json.loads((root/"preferences.json").read_text())["lastPlayed"]==ids[0]
            for name in ("started","complete","overview"):screenshot(target,name)
            sequence("sync",[
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,209","500:WAIT:KLP_SIM_LIBRARY 2 1 0 0",
                "500:TAP:276,326","750:WAIT:KLP_SIM_LIBRARY 2 1 0 0","500:TAP:85,50",
                "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0","500:TAP:276,718","750:WAIT:KLP_SIM_LIBRARY 0 2 0 0",
            ])
            assert counts=={"upload":1,"queue":2},counts
            record=json.loads(saved.read_text())
            assert not record["dirty"] and record["revision"]==f"{3:032x}" and record["namedDifficulty"]=="medium"
            assert json.loads((root/(ids[1]+".json")).read_text())["marks"]==blank
            sequence("restore",[
                "500:WAIT:KLP_SIM_LIBRARY 0 2 0 0","500:TAP:445,50","500:WAIT:KLP_SIM_LIBRARY 3 2 0 0",
                "500:TAP:276,391","750:WAIT:KLP_SIM_LIBRARY 3 3 0 0",
            ])
            assert json.loads((root/(ids[2]+".json")).read_text())["marks"]==restored
            assert not (root/(ids[3]+".json")).exists()
            sequence("continue",[
                "500:WAIT:KLP_SIM_LIBRARY 0 3 0 0","500:TAP:150,100","500:WAIT:KLP_SIM_LIBRARY 9 3 0 0",
                "500:TAP:150,315","500:WAIT:KLP_SIM_LIBRARY 0 3 0 0",
                "500:TAP:400,100",wait(restored),"350:SHOT:continue.bmp",
            ])
        finally:
            http.shutdown();http.server_close()
        print(f"{game}: triangles, direct game picker, translated titles, Continue, completion, undo/redo, filters, overview, sync, queue and restore passed")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("artifacts", type=Path)
    args = parser.parse_args()
    binary, artifacts = args.binary.resolve(), args.artifacts.resolve()
    with tempfile.TemporaryDirectory(prefix="klp-sim-sd-") as temp:
        for theme, style in ((1, "list"), (4, "grid")):
            one_theme(binary, artifacts / style, Path(temp) / style, theme, style)
        network_library(binary, artifacts / "network", Path(temp) / "network")
        phase_four(binary, artifacts / "phase4", Path(temp) / "phase4")
        dense_nonogram(binary, artifacts / "dense", Path(temp) / "dense")
        mixed_nonogram(binary, artifacts / "mixed", Path(temp) / "mixed")
        phase_five(binary, artifacts / "phase5", Path(temp) / "phase5")
        phase_six(binary, artifacts / "phase6", Path(temp) / "phase6")
        phase_seven(binary, artifacts / "phase7", Path(temp) / "phase7")
        phase_eight(binary, artifacts / "phase8", Path(temp) / "phase8")
        phase_nine(binary, artifacts / "phase9", Path(temp) / "phase9")
        phase_ten(binary, artifacts / "phase10", Path(temp) / "phase10")
        phase_eleven(binary, artifacts / "phase11", Path(temp) / "phase11")
        phase_twelve(binary, artifacts / "phase12", Path(temp) / "phase12")
        phase_thirteen(binary, artifacts / "phase13", Path(temp) / "phase13")
if __name__ == "__main__":
    main()
