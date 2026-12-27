const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { pathToFileURL } = require("node:url");
const { spawnSync } = require("node:child_process");

// Exercise the actual HTML, stylesheet and renderer in Chromium, using only
// the browser already installed on the CI runner and Node's standard library.
const webroot = path.join(__dirname, "../../apps/server/wwwroot");
const rows = [
    { game: "akari", source: "tatham", sourceName: "Simon Tatham's Light Up", total: 54, solved: 0, sourceKind: "generated" },
    { game: "akari", source: "puzzle-team", sourceName: "Puzzle Team", total: 17, solved: 0, sourceKind: "collection" },
    { game: "battleships", source: "local", sourceName: "KoboLogicPuzzles", total: 18, solved: 0, sourceKind: "generated" },
    { game: "battleships", source: "grandgames", sourceName: "GrandGames", total: 3150, solved: 2, sourceKind: "collection" },
    { game: "fill-a-pix", source: "fill-a-pix", sourceName: "Fill-a-Pix.net", total: 14, solved: 9, sourceKind: "collection" },
    { game: "galaxies", source: "pictures", sourceName: "Kobo Logic Puzzles Pictures", total: 4, solved: 4, sourceKind: "collection" },
    { game: "hashi", source: "grandgames", sourceName: "GrandGames", total: 5571, solved: 86, sourceKind: "collection" },
    { game: "nonogram", source: "long-name", sourceName: "LongUnbrokenPublisherNameForWrapping", total: 12345678, solved: 123456, sourceKind: "collection" },
];
const widths = [320, 390, 576, 768, 1024, 1280, 1600, 1920];

function fixture() {
    const css = fs.readFileSync(path.join(webroot, "dashboard.css"), "utf8");
    const js = fs.readFileSync(path.join(webroot, "dashboard.js"), "utf8");
    const arrivals = rows.map((row, i) => ({ ...row, day: "2026-12-15", count: i === 7 ? 123456 : i }));
    const html = fs.readFileSync(path.join(webroot, "index.html"), "utf8")
        .replace('<link rel="stylesheet" href="dashboard.css">', () => `<style>${css}</style>`)
        .replace('<script type="module" src="dashboard.js"></script>', () => `<script type="module">
            // No backend, network activity or background refreshes are needed.
            window.fetch = () => new Promise(() => {});
            window.setInterval = () => 0;
            ${js}
            window.renderFixture = view => {
                activity.loaded = true;
                activity.today = "2026-12-15";
                activity.summary = ${JSON.stringify(arrivals)};
                state.catalogView = view;
                renderCatalog(${JSON.stringify(rows)}, {total:0,solved:0}, {}, {});
                document.querySelectorAll(".catalog-source").forEach(group => group.open = true);
                document.querySelectorAll("main.dashboard > :not(#catalog)").forEach(section => section.hidden = true);
                byId("catalog").hidden = false;
            };
            window.renderSolvabilityFixture = () => {
                const base = {total:12345678,existingRatings:2345678,backfilledRatings:1000000,missingRatings:9000000,
                    pending:10000000,unique:2000000,ambiguous:100000,unsatisfiable:100000,timeout:145678,
                    unsupported:0,unavailable:0,retrying:145678,checkedLastHour:100,lastCheckedAt:"2026-12-27T13:00:00Z"};
                state.data = {catalog: ${JSON.stringify(rows)}};
                renderSolvability({enabled:true,fetchMissingDefinitions:true,sampledAt:"2026-12-27T13:01:00Z",rows:[
                    {...base,game:"nonogram",source:null},{...base,game:"nonogram",source:"long-name"}]});
                document.querySelectorAll("main.dashboard > :not(#solvability)").forEach(section => section.hidden = true);
                byId("solvability").hidden = false;
            };
        </script>`);
    // Escape '<' so the frame's embedded script cannot terminate the parent script.
    const frameSource = JSON.stringify(html).replaceAll("<", "\\u003c");
    return `<!doctype html><meta charset="utf-8"><body data-check="pending"><pre id="result"></pre><script>
    const widths = ${JSON.stringify(widths)};
    const frame = document.createElement("iframe");
    frame.style.cssText = "display:block;height:960px;border:none";
    frame.width = widths[0];
    frame.onload = () => {
        const issues = [];
        const require = (condition, message) => { if (!condition) issues.push(message); };
        const doc = frame.contentDocument;
        const win = frame.contentWindow;
        try {
            for (const width of widths) {
                frame.width = width;
                frame.getBoundingClientRect(); // Flush the new frame size before measuring.
                require(win.innerWidth === width, "Expected viewport " + width + "px, got " + win.innerWidth + "px");
                for (const view of ["game", "source"]) {
                    win.renderFixture(view);
                    const catalog = doc.querySelector("#catalog-content");
                    const entries = Array.from(catalog.querySelectorAll(".source-row"));
                    const label = width + "px " + view;
                    require(entries.length === ${rows.length}, label + " did not render each source");
                    require(catalog.scrollWidth <= catalog.clientWidth + 1, label + " catalog overflows");
                    for (const entry of entries) {
                        const name = entry.querySelector("dt");
                        const count = entry.querySelector(".source-count");
                        const arrivals = entry.querySelector(".source-arrivals");
                        require(name && count && arrivals, label + " incomplete row");
                        if (!name || !count || !arrivals) continue;
                        const bounds = entry.getBoundingClientRect();
                        const n = name.getBoundingClientRect(), c = count.getBoundingClientRect(), a = arrivals.getBoundingClientRect();
                        const info = label + " " + name.textContent;
                        require(n.width >= Math.min(96, bounds.width), info + " squeezed name to " + n.width + "px");
                        for (const cell of [name, count, arrivals, ...arrivals.querySelectorAll("button")]) {
                            const rect = cell.getBoundingClientRect();
                            require(rect.left >= bounds.left - 1 && rect.right <= bounds.right + 1
                                && cell.scrollWidth <= cell.clientWidth + 1, info + " clipped " + cell.textContent);
                        }
                        require(a.top >= Math.max(n.bottom, c.bottom) - 1 || a.left >= Math.max(n.right, c.right) - 1,
                            info + " arrival actions overlap the label/count");
                    }
                    if (view === "game") {
                        const cols = win.getComputedStyle(catalog).gridTemplateColumns.split(" ").length;
                        if (width <= 390) require(cols === 1, label + " should have one card per row");
                        if (width === 1600) require(cols >= 3 && cols <= 4, label + " should have 3–4 readable cards per row");
                    }
                }
                win.renderSolvabilityFixture();
                const analysis = doc.querySelector("#solvability");
                const scrolls = analysis.querySelectorAll(".duplicate-scroll");
                require(analysis.scrollWidth <= analysis.clientWidth + 1, width + "px solvability panel overflows");
                for (const scroll of scrolls) {
                    const rect=scroll.getBoundingClientRect(), bounds=analysis.getBoundingClientRect();
                    require(rect.left >= bounds.left - 1 && rect.right <= bounds.right + 1,
                        width + "px solvability table escapes its scroll container");
                }
                for (const card of analysis.querySelectorAll("#solvability-summary > div"))
                    require(card.scrollWidth <= card.clientWidth + 1,width + "px solvability counter clips");
            }
        } catch (error) { issues.push(String(error)); }
        document.body.dataset.check = issues.length ? "failed" : "passed";
        document.querySelector("#result").textContent = issues.length ? issues.join("\\n") : "Checked 8 responsive widths in both catalog views.";
        frame.remove();
    };
    frame.srcdoc = ${frameSource};
    document.body.append(frame);
    </script>`;
}

test("catalog source names and actions fit at desktop and mobile widths in Chromium", () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "dashboard-layout-"));
    try {
        const file = path.join(dir, "layout.html");
        fs.writeFileSync(file, fixture());
        const result = spawnSync(process.env.CHROME_BIN || "google-chrome", [
            "--headless", "--no-sandbox", "--disable-dev-shm-usage", "--disable-gpu",
            "--disable-background-networking", "--no-first-run",
            "--user-data-dir=" + path.join(dir, "profile"),
            "--virtual-time-budget=10000", "--dump-dom", pathToFileURL(file).href,
        ], { encoding: "utf8", timeout: 60000, maxBuffer: 8 * 1024 * 1024 });
        assert.ifError(result.error);
        assert.equal(result.status, 0, result.stderr);
        const diagnostic = result.stdout.match(/<pre id="result">([\s\S]*?)<\/pre>/)?.[1];
        assert.match(result.stdout, /<body data-check="passed">/, diagnostic || "Browser layout check did not finish");
    } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});
