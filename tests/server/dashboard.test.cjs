const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

// Use small DOM doubles to exercise the actual dashboard code without a browser
// or a live backend. No network request or refresh timer is run.
class Element {
    constructor(tag, text = "") {
        Object.assign(this, { tag, children: [], dataset: {}, style: {}, attributes: {}, textContent: text, options: [], value: "" });
    }
    append(...children) { this.children.push(...children); }
    replaceChildren(...children) { this.children = children; this.options = children; }
    setAttribute(name, value) { this.attributes[name] = String(value); }
    removeAttribute(name) { delete this.attributes[name]; }
    addEventListener() {}
    querySelectorAll(selector) { return selector === "[role='tab']" ? this.children : []; }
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
    assert.deepEqual(slitherlink.children[3].children.map(node => node.textContent),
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
