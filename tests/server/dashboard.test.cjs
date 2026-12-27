const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

// Use small DOM doubles to exercise the actual dashboard code without a browser
// or a live backend. No network request or refresh timer is run.
class Element {
    constructor(tag, text = "") {
        Object.assign(this, { tag, children: [], dataset: {}, style: {}, attributes: {}, listeners: {}, textContent: text, options: [], value: "" });
    }
    append(...children) { this.children.push(...children); }
    replaceChildren(...children) { this.children = children; this.options = children; }
    setAttribute(name, value) { this.attributes[name] = String(value); }
    removeAttribute(name) { delete this.attributes[name]; }
    addEventListener(name, callback) { this.listeners[name] = callback; }
    dispatch(name, event = {}) { this.listeners[name]?.({ target: this, ...event }); }
    querySelectorAll(selector) {
        if (selector === "[role='tab']") return this.children;
        if (selector === "details[open]") return this.children.filter(child => child.tag === "details" && child.open);
        return [];
    }
    closest() { return this; }
    createTHead() { const head = new Element("thead"); this.append(head); return head; }
    createTBody() { const body = new Element("tbody"); this.append(body); return body; }
    insertRow() { const row = new Element("tr"); this.append(row); return row; }
}
function loadDashboard() {
    const nodes = new Map();
    const byId = id => {
        if (!nodes.has(id)) nodes.set(id, new Element(id));
        return nodes.get(id);
    };
    const context = vm.createContext({
        document: {
            getElementById: byId,
            createElement: tag => new Element(tag),
            querySelectorAll: selector => selector === ".tabs [role='tab']" ? byId("stock-tabs").children : [],
            addEventListener() {},
        },
        window: { addEventListener() {} },
        location: { hash: "" },
        Option: class { constructor(text, value) { Object.assign(this, { text, value }); } },
        AbortController, setInterval() {}, setTimeout() {}, clearTimeout() {},
        fetch: () => new Promise(() => {}),
    });
    const source = fs.readFileSync(path.join(__dirname, "../../apps/server/wwwroot/dashboard.js"), "utf8");
    vm.runInContext(source, context);
    return { byId, run: code => vm.runInContext(code, context), context };
}
const text = node => [node.textContent, ...node.children.map(text)].join(" ");

test("inventory tabs and game filter share alphabetical order", () => {
    const { byId } = loadDashboard();
    const tabs = byId("stock-tabs").children;
    assert.deepEqual(tabs.map(tab => tab.id), [
        "tab-akari", "tab-battleships", "tab-hashi", "tab-nurikabe", "tab-slitherlink", "tab-tents",
    ]);
    assert.equal(tabs[0].attributes["aria-selected"], "true");
    const gameNames = byId("refresh-game").children.map(option => option.textContent);
    assert.deepEqual(gameNames, [...gameNames].sort((a, b) => a.localeCompare(b)));
});

test("unsupported combination is visibly different from an empty target", () => {
    const { byId, context, run } = loadDashboard();
    context.snapshot = {
        akari: {
            enabled: true, stockNote: "Expert is unsupported",
            stock: [{ size: 50, difficulty: "hard", target: 3, unstarted: 0, timeoutSeconds: 120 }],
            actualStock: [],
        },
    };
    run("state.data = snapshot; renderInventory()");
    const row = byId("stock-content").children[0].children[1].children[0];
    assert.equal(row.children[3].children[0].dataset.tone, "missing");
    assert.match(row.children[3].children[0].title, /120s/);
    assert.equal(text(row.children[4]).trim(), "No target");
    assert.match(text(byId("stock-note")), /Expert is unsupported/);
    assert.match(text(byId("stock-note")), /0 of 3 target slots filled/);
});

test("disabled generation does not affect active coverage but preserves existing stock", () => {
    const { context, run } = loadDashboard();
    context.snapshot = { hashi: {
        enabled: false,
        targets: [{ size: 20, difficulty: "hard", solvability: "advanced_logic", unstarted: 1, target: 3 }],
        stock: [{ size: 20, difficulty: "hard", solvability: "advanced_logic", unstarted: 2 }],
    } };
    const rows = run("stockEntries('hashi', snapshot)");
    assert.equal(rows[0].target, 0);
    assert.equal(rows[0].ready, 0);
    assert.equal(rows[0].unstarted, 2);
});

test("catalog cards use distinct counts while retaining both publisher counts", () => {
    const { byId, context, run } = loadDashboard();
    context.rows = [
        { game: "slitherlink", sourceName: "Z Publisher", total: 2, solved: 1, sourceKind: "collection" },
        { game: "slitherlink", sourceName: "A Publisher", total: 1, solved: 1, sourceKind: "collection" },
    ];
    context.distinct = { slitherlink: { total: 2, solved: 1 } };
    run("renderCatalog(rows, {total:0,solved:0}, {}, distinct)");
    const cards = byId("catalog-content").children;
    const slitherlink = cards.find(card => card.children[0].textContent === "Slitherlink");
    assert.equal(slitherlink.children[1].textContent, "2");
    assert.equal(slitherlink.children[2].textContent, "1 solved");
    assert.deepEqual(slitherlink.children[3].children.flatMap(row => row.children.map(node => node.textContent)),
        ["A Publisher", "1/1", "Z Publisher", "1/2"]);
});

test("coverage cannot show 100 percent while a target is missing", () => {
    const { byId, context, run } = loadDashboard();
    context.snapshot = {
        catalog: [], importedGrids: {}, linkAPix: { total: 0, solved: 0 },
        hashi: { enabled: false, stock: [], targets: [] },
        slitherlink: { enabled: false, stock: [] },
        nurikabe: { enabled: false, stock: [], actualStock: [] },
        tents: { enabled: false, stock: [], actualStock: [] },
        battleships: { enabled: false, stock: [], actualStock: [] },
        akari: { enabled: true, stock: [
            { size: 50, difficulty: "hard", unstarted: 999, target: 1000 }
        ], actualStock: [] },
    };
    run("renderSummary(snapshot)");
    assert.equal(byId("coverage").textContent, "99%");
});

const catalogRows = [
    { game: "slitherlink", source: "puzzle-team", sourceName: "Puzzle Team", total: 14, solved: 2, sourceKind: "collection" },
    { game: "akari", source: "puzzle-team", sourceName: "Puzzle Team", total: 10, solved: 3, sourceKind: "collection" },
    { game: "slitherlink", source: "janko", sourceName: "Janko", total: 5, solved: 2, sourceKind: "collection" },
    { game: "galaxies", source: "wikimedia-tentaisho", sourceName: "Wikimedia Commons", total: 4, solved: 0, sourceKind: "collection" },
    { game: "shikaku", source: "wikimedia-commons", sourceName: "Wikimedia Commons", total: 2, solved: 1, sourceKind: "collection" },
    { game: "nurikabe", source: "local", sourceName: "KoboLogicPuzzles", total: 5, solved: 1, sourceKind: "generated" },
    { game: "battleships", source: "kobo-logic-puzzles", sourceName: "KoboLogicPuzzles", total: 9, solved: 2, sourceKind: "generated" },
    { game: "akari", source: "tatham", sourceName: "Simon Tatham's Light Up", total: 8, solved: 1, sourceKind: "generated" },
    { game: "tents", source: "tatham", sourceName: "Simon Tatham's Tents", total: 4, solved: 1, sourceKind: "generated" },
    { game: "nonogram", source: "webpbn", sourceName: "WebPBN", total: 0, solved: 0, sourceKind: "collection" },
];

test("source view aggregates across games, normalizes aliases, sorts and preserves expanded rows", () => {
    const { byId, context, run } = loadDashboard();
    context.snapshot = { catalog: catalogRows, linkAPix: { total: 0, solved: 0 }, importedGrids: {}, distinctCatalog: {}, hashi: { enabled: false, stock: [], targets: [] } };
    run("state.data = snapshot; selectCatalogView('source')");
    const content = byId("catalog-content");
    const keys = () => content.children.map(row => row.dataset.source);
    assert.deepEqual(keys(), ["collection/janko", "generated/kobo-logic-puzzles", "collection/puzzle-team",
        "generated/tatham", "collection/wikimedia-commons"]);
    const row = content.children[2];
    assert.match(text(row.children[0]), /Puzzle Team.*Collection.*2 games.*5 solved.*24 puzzles/);
    assert.deepEqual(row.children[1].children.map(entry => entry.children.map(cell => cell.textContent)),
        [["Akari (Light Up)", "3/10"], ["Slitherlink", "2/14"]]);
    assert.match(text(content.children[1]), /Generator.*2 games.*3 solved.*14 puzzles/);
    assert.match(text(content.children[3]), /Simon Tatham.*2 games.*2 solved.*12 puzzles/);
    assert.match(text(content.children[4]), /2 games.*1 solved.*6 puzzles/);
    row.open = true;
    row.dispatch("toggle");
    byId("catalog-sort").value = "total";
    byId("catalog-sort").dispatch("change");
    assert.deepEqual(keys(), ["collection/puzzle-team", "generated/kobo-logic-puzzles", "generated/tatham",
        "collection/wikimedia-commons", "collection/janko"]);
    assert.equal(content.children[0].open, true);
    run("selectCatalogView('game'); selectGame('hashi')");
    assert.equal(byId("catalog-controls").hidden, true);
    assert.equal(byId("catalog-tabs").children[0].attributes["aria-selected"], "true");
    run("selectCatalogView('source')");
    assert.equal(content.children[0].open, true);
    assert.equal(byId("catalog-controls").hidden, false);
    assert.equal(byId("catalog-tabs").children[1].attributes["aria-selected"], "true");
});

test("refresh headings count stored puzzles once per game regardless of repeated editions, respecting game filter", () => {
    const { byId, context, run } = loadDashboard();
    const feed = (source, sourceName, game, catalogTotal, edition) => ({ source, sourceName, game,
        mode: "automatic", operationalStatus: "checked", catalogTotal, edition });
    context.refreshes = { pausedUntil: {}, feeds: [
        feed("puzzle-team", "Puzzle Team", "slitherlink", 14, "daily"),
        feed("puzzle-team", "Puzzle Team", "slitherlink", 14, "weekly"),
        feed("puzzle-team", "Puzzle Team", "slitherlink", 14, "monthly"),
        feed("puzzle-team", "Puzzle Team", "akari", 10, "daily"),
        feed("wikimedia-tentaisho", "Wikimedia Commons", "galaxies", 4),
        feed("wikimedia-commons", "Wikimedia Commons", "shikaku", 2),
        feed("webpbn", "WebPBN", "nonogram", 0),
    ] };
    context.snapshot = { catalog: catalogRows, refreshes: context.refreshes };
    run("state.data = snapshot; renderRefreshes(refreshes)");
    const content = byId("refresh-content");
    const total = source => content.children.find(row => row.dataset.source === source).children[0].children[1].textContent;
    assert.equal(total("puzzle-team"), "24 puzzles");
    assert.equal(total("wikimedia-commons"), "6 puzzles");
    assert.equal(total("webpbn"), "0 puzzles");
    content.children[0].open = true;
    byId("refresh-game").value = "slitherlink";
    run("renderRefreshes(refreshes)");
    assert.deepEqual(content.children.map(row => row.dataset.source), ["puzzle-team"]);
    assert.equal(total("puzzle-team"), "14 puzzles");
    assert.equal(content.children[0].open, true);
});

test("refresh headings include bundled generated puzzles and mixed source kinds", () => {
    const { byId, context, run } = loadDashboard();
    const feed = (source, sourceName, game, catalogTotal) => ({
        source, sourceName, game, mode: "bundled", operationalStatus: "checked", catalogTotal,
    });
    context.snapshot = {
        catalog: [
            ...catalogRows,
            { game: "galaxies", source: "galaxies-pictures", sourceName: "Kobo Logic Puzzles Pictures", total: 4, solved: 0, sourceKind: "generated" },
            { game: "galaxies", source: "tatham-galaxies", sourceName: "Simon Tatham’s Galaxies", total: 3, solved: 0, sourceKind: "generated" },
            { game: "hashi", source: "sen-ltd", sourceName: "Sen Ltd", total: 6, solved: 0, sourceKind: "generated" },
            { game: "nonogram", source: "sen-ltd", sourceName: "Sen Ltd", total: 2, solved: 0, sourceKind: "collection" },
        ],
        refreshes: { pausedUntil: {}, feeds: [
            feed("galaxies-pictures", "Kobo Logic Puzzles Pictures", "galaxies", 4),
            feed("tatham-galaxies", "Simon Tatham’s Galaxies", "galaxies", 3),
            feed("sen-ltd", "Sen Ltd", "hashi", 6),
            feed("sen-ltd", "Sen Ltd", "nonogram", 2),
        ] },
    };
    run("state.data = snapshot; renderRefreshes(snapshot.refreshes)");
    const content = byId("refresh-content");
    const group = source => content.children.find(row => row.dataset.source === source);
    const total = source => group(source).children[0].children[1].textContent;
    assert.equal(total("galaxies-pictures"), "4 puzzles");
    assert.equal(total("tatham-galaxies"), "3 puzzles");
    assert.equal(total("sen-ltd"), "8 puzzles");
    const table = group("galaxies-pictures").children[1].children[0];
    assert.equal(table.children[1].children[0].children[3].textContent, "4");
    byId("refresh-game").value = "hashi";
    run("renderRefreshes(snapshot.refreshes)");
    assert.deepEqual(content.children.map(row => row.dataset.source), ["sen-ltd"]);
    assert.equal(total("sen-ltd"), "6 puzzles");
});

test("translation status shows distinct titles, pending work and scheduled retries per language", () => {
    const { byId, context, run } = loadDashboard();
    context.status = { enabled: true, languages: [
        {language: "en", translated: 42, pending: 7, failed: 1},
        {language: "nl", translated: 20, pending: 30, failed: 0},
    ] };
    run("renderTranslations(status)");
    const content = byId("translation-content");
    assert.match(text(content.children[0]), /English.*42.*7 pending.*1 retry scheduled/);
    assert.match(text(content.children[1]), /Dutch.*20.*30 pending/);
    run("renderTranslations({enabled:false})");
    assert.match(text(content), /disabled/);
});


test("catalog additions count local calendar periods and apply source filters", () => {
    const { byId, run, context } = loadDashboard();
    context.arrivals = [
        {day: "2026-12-13", game: "nonogram", source: "webpbn", sourceName: "WebPBN", sourceKind: "collection", count: 4},
        {day: "2026-12-12", game: "hashi", source: "bridges", sourceName: "Bridges", sourceKind: "generated", count: 2},
        {day: "2026-12-01", game: "nonogram", source: "webpbn", sourceName: "WebPBN", sourceKind: "collection", count: 8},
    ];
    run('Object.assign(activity, {loaded: true, today: "2026-12-13", summary: arrivals, days: arrivals, from: "2026-12-01", to: "2026-12-13"}); renderActivityCounters()');
    const counters = byId("activity-counters").children.map(text);
    assert.match(counters[0], /Today.*\+4/);
    assert.match(counters[1], /Yesterday.*\+2/);
    assert.match(counters[2], /Last 7 days.*\+6/);
    assert.match(counters[3], /Last 30 days.*\+14/);
    byId("activity-kind").value = "generated";
    assert.equal(run("activityTotal(filteredActivity())"), 2);
    assert.match(text(run('arrivalCounts("nonogram", "collection/webpbn")')), /\+4 today.*\+4 \/ 7d/);
});

test("backup dashboard distinguishes configured, running and verified snapshots", () => {
    const { byId, run } = loadDashboard();
    run('renderBackups({configured:false,enabled:false,files:[],running:false})');
    assert.equal(byId("backup-now").disabled,true);
    assert.match(byId("backup-schedule").textContent,/Not configured/);
    run(`renderBackups({configured:true,enabled:true,schedule:"03:00",timeZone:"Europe/Amsterdam",directory:"/backups",running:true,
        nextScheduled:"2026-12-16T02:00:00Z",files:[{name:"snapshot.db",createdAt:"2026-12-15T02:00:00Z",kind:"scheduled",sizeBytes:1048576}]})`);
    assert.equal(byId("backup-now").disabled,true);
    assert.match(text(byId("backup-summary")),/Running \/ queued/);
    assert.match(text(byId("backup-files")),/Download/);
    assert.doesNotMatch(text(byId("backup-summary")),/NaN/);
    run('renderBackups({...backupData,running:false})');
    assert.equal(byId("backup-now").disabled,false);
    run('renderBackups({...backupData,error:"Destination unavailable"})');
    assert.equal(byId("backup-now").disabled,true);
    assert.equal(byId("backup-error").hidden,false);
});

test("catalog breakdown keeps names, totals and arrival actions in separate row cells in both views", () => {
    const { byId, context, run } = loadDashboard();
    context.rows = [
        { game: "akari", source: "tatham", sourceName: "Simon Tatham's Light Up", total: 12345, solved: 678, sourceKind: "generated" },
    ];
    run(`activity.loaded = true; activity.today = "2026-12-15"; activity.summary = [
        { game: "akari", source: "tatham", sourceKind: "generated", day: "2026-12-15", count: 12 }
    ]; renderCatalog(rows, {total:0,solved:0}, {}, {})`);
    const card = byId("catalog-content").children.find(card => card.children[0].textContent === "Akari (Light Up)");
    let row = card.children.find(node => node.className === "sources").children[0];
    assert.equal(row.className, "source-row");
    assert.equal(row.children[0].tag, "dt");
    assert.equal(row.children[0].textContent, "Generated by Simon Tatham's Light Up");
    assert.equal(row.children[1].className, "source-count");
    assert.equal(row.children[1].textContent, "678/12,345");
    assert.equal(row.children[1].children.length, 0);
    assert.equal(row.children[2].className, "source-arrivals");
    assert.deepEqual(row.children[2].children[0].children.map(button => button.textContent), ["+12 today", "+12 / 7d"]);

    run("state.catalogView = 'source'; renderCatalog(rows, {total:0,solved:0}, {}, {})");
    row = byId("catalog-content").children[0].children[1].children[0];
    assert.equal(row.children[0].textContent, "Akari (Light Up)");
    assert.equal(row.children[1].className, "source-count");
    assert.equal(row.children[2].className, "source-arrivals");
    // All arrival links stay interactive and select the correct game/publisher.
    run("drillActivity = (...args) => { globalThis.lastDrill = args; }");
    row.children[2].children[0].children[1].dispatch("click");
    assert.deepEqual(Array.from(context.lastDrill), ["akari", "generated/tatham", 7]);
    run("activity.loaded = false; renderCatalog(rows, {total:0,solved:0}, {}, {})");
    row = byId("catalog-content").children[0].children[1].children[0];
    assert.equal(row.children.length, 2);
});

test("solvability separates ratings from proof outcomes and does not add overlapping source counts", () => {
    const {byId,context,run}=loadDashboard();
    const base={total:10,existingRatings:4,backfilledRatings:2,missingRatings:4,pending:3,unique:4,
        ambiguous:1,unsatisfiable:1,timeout:1,unsupported:0,unavailable:0,retrying:1,checkedLastHour:3,lastCheckedAt:"2026-12-27T13:00:00Z"};
    context.snapshot={enabled:true,fetchMissingDefinitions:true,sampledAt:"2026-12-27T13:01:00Z",rows:[
        {...base,game:"link-a-pix",source:null},
        {...base,game:"link-a-pix",source:"janko"},
        {...base,game:"link-a-pix",source:"local"},
    ]};
    run("renderSolvability(snapshot)");
    const cards=byId("solvability-summary").children;
    assert.match(text(cards[0]),/Catalog puzzles 10/);
    assert.match(text(cards[1]),/70\.0%/);
    assert.match(text(cards[2]),/Existing ratings 4/);
    assert.match(text(cards[3]),/Backfilled ratings 2/);
    assert.match(text(cards[9]),/Checked last hour 3/);
    assert.match(text(byId("solvability-status")),/Backfill enabled/);
    const sourceTable=byId("solvability-sources").children[0];
    assert.equal(sourceTable.children[1].children.length,2);
    assert.match(text(sourceTable),/Janko/);
    const sourceSelect=byId("solvability-game");
    sourceSelect.value="nonogram";
    sourceSelect.dispatch("change");
    assert.match(text(byId("solvability-sources")),/No puzzles in this selection/);
    run("renderSolvability({...snapshot,enabled:false,fetchMissingDefinitions:false,rows:[]})");
    assert.match(text(byId("solvability-status")),/Backfill disabled · Cached definitions only/);
    assert.match(text(byId("solvability-games")),/No puzzles/);
});
