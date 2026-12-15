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

    open_puzzle = f"0:WAIT:KLP_SIM_HOME {style};500:TAP:{hx},{hy};500:WAIT:KLP_SIM_LIBRARY 0 0 0 0;500:TAP:{width//2},142"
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
            play(), "500:SHOT:downloaded.bmp", "500:TAP:180,298",
            "500:WAIT:KLP_SIM_BOARD 10 1 0",
            "500:TAP:109,50", "500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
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
        sequence("conflict", select + [play(), "500:TAP:180,298", "500:WAIT:KLP_SIM_BOARD 00 0 0",
            "500:TAP:109,50", "500:WAIT:KLP_SIM_LIBRARY 0 1 0 0", "500:TAP:276,209",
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
                other = [{"puzzleId": "hashi-local-"+f"{i:064x}", "progressKey": "hashi-local-"+f"{i:064x}",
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
            "500:TAP:210,312", "500:WAIT:KLP_SIM_BOARD 10 1 0",
            "500:TAP:109,50", "500:WAIT:KLP_SIM_LIBRARY 0 1 1 0",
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
if __name__ == "__main__":
    main()
