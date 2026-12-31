-- Run with KOReader's LuaJIT from its Linux runtime directory and a temporary KO_HOME.
local pluginRoot = assert(arg[1], "Supply the path to kobologicpuzzles.koplugin.")
assert(os.getenv("KO_HOME"), "Set KO_HOME to a temporary directory.")
require("setupkoenv")
local home = require("datastorage"):getDataDir()
G_defaults = require("luadefaults"):open()
G_reader_settings = require("luasettings"):open(home .. "/settings.reader.lua")
G_reader_settings:saveSetting("sdl_window", { width = 1080, height = 1429 })
G_reader_settings:saveSetting("virtual_keyboard_enabled", true)
-- Existing pixel regression tests exercise the original grayscale path.
G_reader_settings:saveSetting("color_rendering", false)
local device = require("device")
require("document/canvascontext"):init(device)
require("ui/bidi").setup()
package.path = pluginRoot .. "/?.lua;" .. package.path

local Board = require("kobologicpuzzles/board")
local FillAPix = require("kobologicpuzzles/fillapixboard")
local API = require("kobologicpuzzles/api")
local Event = require("ui/event")
local Geom = require("ui/geometry")
local Galaxies = require("kobologicpuzzles/galaxiesboard")
local Hashi = require("kobologicpuzzles/hashiboard")
local Nurikabe = require("kobologicpuzzles/nurikabeboard")
local Puzzle = require("kobologicpuzzles/puzzle")
local Store = require("kobologicpuzzles/store")
local Slitherlink = require("kobologicpuzzles/slitherlinkboard")
local Sync = require("kobologicpuzzles/sync")
local UI = require("ui/uimanager")
local Update = require("kobologicpuzzles/update")
local UpdateArchive = require("kobologicpuzzles/updatearchive")
local Viewport = require("kobologicpuzzles/viewport")

local function smallPuzzle(id)
    return { id = id, title = "Bricks & Steps", author = "Sample", width = 3, height = 2,
        rowClues = { { 1, 1 }, { 2 } }, columnClues = { { 1 }, { 1 }, { 2 } } }
end

local function wireNonogram(id)
    local puzzle = smallPuzzle(id)
    puzzle.id, puzzle.game, puzzle.schemaVersion = "nonogram-webpbn-" .. id, "nonogram", 1
    return puzzle
end

local function wireFillAPix(number, width, height)
    local id = "fill-a-pix-fillapixnet-" .. number
    local clues = { 2, 3, 1, false, 3, 1 }
    if width then
        clues = { 1 }
        for index = 2, width * height do clues[index] = false end
    end
    return { id = id, game = "fill-a-pix", schemaVersion = 1, title = "Picture " .. number, author = "Sample",
        width = width or 3, height = height or 2, clues = clues, metadata = { source = "fillapixnet" } }
end

local function hashiFixture(size, suffix, points, usesEdge)
    local puzzle = { id = "hashi-local-" .. string.rep(suffix, 64), game = "hashi", schemaVersion = 1,
        width = size, height = size, islands = {}, edges = {}, solution = {},
        metadata = { difficulty = "hard", solvability = "advanced_logic" } }
    for _, p in ipairs(points) do
        puzzle.islands[#puzzle.islands + 1] = { x = p[1], y = p[2], clue = 0 }
    end
    for first, a in ipairs(puzzle.islands) do
        local horizontal, vertical = false, false
        for second = first + 1, #puzzle.islands do
            local b = puzzle.islands[second]
            if (a.y == b.y and not horizontal) or (a.x == b.x and not vertical) then
                horizontal, vertical = horizontal or a.y == b.y, vertical or a.x == b.x
                local count = usesEdge(a, b) and 1 or 0
                puzzle.edges[#puzzle.edges + 1] = { first = first - 1, second = second - 1 }
                puzzle.solution[#puzzle.solution + 1] = count
                a.clue, b.clue = a.clue + count, b.clue + count
            end
        end
    end
    assert(Hashi.validPuzzle(puzzle))
    return puzzle
end

local function hashiSquare(suffix)
    return hashiFixture(20, suffix, {{0,0}, {0,4}, {4,0}, {4,4}}, function() return true end)
end

local function testHashiRules()
    local puzzle = hashiSquare("a")
    local board = Hashi:new(puzzle, "2..2")
    assert(board.degreesMatch and not board:isComplete())
    assert(board.groupCount == 2 and board.closedGroupCount == 2)
    assert(board.groups[1] == board.groups[2] and board.groups[1] ~= board.groups[3])
    assert(board:restart() and board.groupCount == 4 and board.closedGroupCount == 0)
    assert(board:undoStroke() and board.closedGroupCount == 2)
    assert(board:redoStroke() and board.closedGroupCount == 0)
    assert(board:undoStroke() and board.closedGroupCount == 2)
    assert(not Hashi.validMarks(puzzle, "2..2", true))
    assert(board:restart() and board:marks() == "...." and board:undoStroke() and board:marks() == "2..2")
    assert(board:restoreCheckpoint("1111") and board:isComplete() and board:checkSolution() == 0)
    assert(board.groupCount == 1 and board.closedGroupCount == 0)
    assert(board:restoreCheckpoint("1xx1") and board.groupCount == 2 and board.closedGroupCount == 2)
    assert(board:undoStroke() and board:isComplete())
    assert(board:edit(1, 2, "noBridge") and board:marks() == "x111" and board:checkSolution() == 1)
    assert(board:edit(1, 2, "clear") and board:marks() == ".111" and board:checkSolution() == 0)
    assert(not board:edit(1, 4, "bridge"))
    local bad = Hashi.encodeMarks("1x..")
    assert(Hashi.decodeMarks(puzzle, bad, false) == "1x..")
    bad[2].edge = bad[1].edge
    assert(not Hashi.decodeMarks(puzzle, bad, false))

    puzzle.solution[1] = 2
    puzzle.islands[1].clue, puzzle.islands[2].clue = 3, 3
    assert(Hashi.validPuzzle(puzzle))
    local errors, complete = Hashi:new(puzzle, "1..."):checkSolution()
    assert(errors == 0 and not complete)
    assert(Hashi:new(puzzle, "x..."):checkSolution() == 1)
    assert(Hashi:new(puzzle, ".2.."):checkSolution() == 1)

    puzzle = hashiFixture(20, "b", {{0,0}, {0,2}, {0,4}, {2,0}, {2,4}, {4,0}, {4,2}, {4,4}},
        function(a, b) return (a.x == b.x and a.x ~= 2) or (a.y == b.y and a.y ~= 2) end)
    board = Hashi:new(puzzle)
    assert(board:edit(2, 7, "bridge") and board:checkSolution() == 1)
    local unchanged = board:marks()
    local changes, err = board:edit(4, 5, "bridge")
    assert(not changes and err and board:marks() == unchanged and #board.undo == 1)
    assert(not board:edit(1, 3, "bridge"))
    assert(board:edit(2, 7, "noBridge") and board:checkSolution() == 0)
    puzzle.edges[1].second = 2
    assert(not Hashi.validPuzzle(puzzle))
end

local function testHashiSync()
    local root = home .. "/mixed-sync"
    local store = assert(Store.open(root))
    local games = assert(API.capabilities(function()
        return { apiVersion = 2, schemaVersion = 1, games = { "nonogram", "hashi" } }
    end))
    local unsupported, capabilityError = API.capabilities(function() return nil, "Not found", 404 end)
    assert(not unsupported and capabilityError:find("puzzle API v2", 1, true))
    local nonogramOnly = assert(API.capabilities(function()
        return { apiVersion = 2, schemaVersion = 1, games = { "nonogram" } }
    end))

    assert(store:updateSettings({ server = "http://example.test:8080",
        target = 1, hashiTarget = 3, lastGame = "hashi" }))
    assert(store:setFilters("hashi", { width = 20, height = 20, difficulty = "hard", solvability = "advanced_logic" }))
    assert(store:setFilters("nonogram", { width = 3 }))
    local localHashi, savedHashi, queuedHashi = hashiSquare("c"), hashiSquare("d"), hashiSquare("e")
    assert(store:download(smallPuzzle(7)) and store:download(localHashi))
    local view = { row = 3, column = 4, zoom = 3 }
    local board = Hashi:new(localHashi, "x...")
    assert(store:saveGame(board, view, true) and store:saveCheckpoint(board))
    board = Board:new(store.records[7].puzzle, "#x....")
    assert(store:saveGame(board, view, true) and store:saveCheckpoint(board))
    assert(io.open(root .. "/7.json", "rb")):close()
    local stamp = "2026-11-22T10:00:00+00:00"
    local result, err = Sync.run(store, function(_, path)
        if path == "/restore" then
            return {{ puzzle = savedHashi, progress = { schemaVersion = 1, puzzleId = savedHashi.id,
                marks = Hashi.encodeMarks("1111"), completed = true, backedUpAt = stamp } }}
        end
        assert(path == "/progress")
        return nil, "Connection interrupted"
    end, games)
    assert(err == "Connection interrupted" and result.restored == 1)
    store = assert(Store.open(root))
    assert(store.records[localHashi.id].dirty and store.records[7].dirty)
    assert(store.records[localHashi.id].checkpoint == "x..." and store.records[7].checkpoint == "#x....")
    assert(store.records[localHashi.id].column == view.column and store.records[7].row == view.row)
    assert(store.records[savedHashi.id].completed and store.settings.lastBackup == stamp)
    local uploaded, queues = {}, {}
    result, err = Sync.run(store, function(_, path, payload)
        if path == "/progress" then
            for _, upload in ipairs(payload.boards) do uploaded[upload.puzzleId] = upload end
            return { savedCount = 2, backedUpAt = stamp }
        end
        assert(path == "/offline-queue")
        queues[payload.game] = payload
        if payload.game == "hashi" then return { puzzles = { queuedHashi }, remaining = 2 } end
        return { puzzles = { wireNonogram(8) }, remaining = 0 }
    end, games)
    assert(not err and result.backedUp == 2 and result.added == 2 and result.shortfalls.hashi == 2)
    assert(uploaded["nonogram-webpbn-7"].marks == "#x....")
    assert(uploaded[localHashi.id].marks[1].noBridge and uploaded[localHashi.id].marks[1].edge == 0)
    assert(queues.nonogram.targetCount == 1 and queues.nonogram.width == 3 and not queues.nonogram.difficulty)
    assert(queues.hashi.targetCount == 3 and queues.hashi.width == 20 and queues.hashi.height == 20
        and queues.hashi.difficulty == "hard" and queues.hashi.solvability == "advanced_logic")
    assert(#queues.nonogram.excludedPuzzleIds == 1 and #queues.hashi.excludedPuzzleIds == 2)
    store = assert(Store.open(root))
    assert(store.settings.lastGame == "hashi" and #store:list("hashi") == 3 and #store:list("nonogram") == 2)
    assert(not store.records[7].dirty and not store.records[localHashi.id].dirty)
    assert(store:saveGame(Hashi:new(localHashi, "...."), view, true))
    result, err = Sync.run(store, function() error("An unsupported game was sent to the server") end, nonogramOnly)
    assert(not err and result.pending == 1 and store.records[localHashi.id].dirty)

    store = assert(Store.open(home .. "/fresh-restore"))
    local server = "http://example.test:8080"
    local fillAPix = wireFillAPix(1)
    assert(store:updateSettings({ server = server, restoredV2Server = server, restoredV2Games = "nonogram,hashi",
        target = 0, hashiTarget = 0 }))
    result, err = Sync.run(store, function(_, path)
        assert(path == "/restore")
        return {
            { puzzle = wireNonogram(7), progress = { schemaVersion = 1, puzzleId = "nonogram-webpbn-7",
                marks = "#x....", completed = false } },
            { puzzle = fillAPix, progress = { schemaVersion = 1, puzzleId = fillAPix.id, marks = "#xx#x#", completed = true } },
            { puzzle = { game = "future-game" } },
            { puzzle = localHashi, progress = { schemaVersion = 1, puzzleId = localHashi.id,
                marks = Hashi.encodeMarks("x..."), completed = false } },
        }
    end, games)
    assert(not err and result.restored == 3 and result.backedUp == 0)
    store = assert(Store.open(store.root))
    assert(store.records[7].marks == "#x...." and store.records[localHashi.id].marks == "x...")
    assert(store.records[fillAPix.id].completed and store.records[fillAPix.id].marks == "#xx#x#")
    assert(#store:list() == 3 and store.settings.restoredV2Games == table.concat(Puzzle.games, ","))
end

local function testFillAPixRulesAndSync()
    local puzzle = wireFillAPix(2)
    local board = FillAPix:new(puzzle)
    local zero = FillAPix:new({ width = 1, height = 1, clues = { 0 } })
    assert(zero:isComplete() and zero.clueStates[1] == "matched")
    zero:beginStroke(1, 1, "x")
    zero:finishStroke()
    assert(zero:isComplete() and zero.clueStates[1] == "satisfied")
    assert(Puzzle.fromWire(puzzle) and not Puzzle.localId("fill-a-pix-fillapixnet-02"))
    local mosaic = wireFillAPix(2)
    mosaic.id = "fill-a-pix-puzzle-team-100739951"
    mosaic.metadata.source = "puzzle-team"
    assert(Puzzle.fromWire(mosaic) and Puzzle.localId(mosaic.id) == mosaic.id)
    assert(FillAPix.validSolution(puzzle, "#..#.#") and not FillAPix.validSolution(puzzle, "#.#..#"))
    puzzle.clues[1] = 5
    assert(not Puzzle.fromWire(puzzle))
    puzzle.clues[1] = 2
    board:beginStroke(1, 1, "#")
    board:extendStroke(2, 1)
    board:finishStroke()
    assert(board:marks() == "#..#.." and board.clueStates[1] == "matched" and not board:isComplete())
    local checkpoint = board:marks()
    board:beginStroke(1, 3, "#")
    board:finishStroke()
    assert(board:isComplete() and board:marks() == "#.##..")
    board:beginStroke(2, 3, "#")
    board:finishStroke()
    assert(board.clueStates[3] == "conflict" and not board:isComplete())
    assert(board:undoStroke() and board:isComplete())
    assert(board:redoStroke() and board.conflicts > 0)
    assert(board:restoreCheckpoint(checkpoint) and board.conflicts == 0)
    assert(not Puzzle.decodeProgress(puzzle, { schemaVersion = 1, puzzleId = puzzle.id, marks = checkpoint, completed = true }))

    local root = home .. "/fillapix-sync"
    local store = assert(Store.open(root))
    local games = assert(API.capabilities(function()
        return { apiVersion = 2, schemaVersion = 1, advancedFilters = true, games = { "nonogram", "fill-a-pix" } }
    end))
    assert(games["fill-a-pix"] and store:target("fill-a-pix") == 5)
    assert(store:updateSettings({ server = "http://example.test:8080", target = 0, fillAPixTarget = 1 }))
    assert(store:download(puzzle) and store:hasGame("fill-a-pix") and not store:hasGame("hashi"))
    assert(store:saveGame(board, { row = 1, column = 1, zoom = 2 }, true) and store:saveCheckpoint(board))
    assert(store:setFilters("fill-a-pix", { width = "100-2147483647", height = 118, difficulty = "easy" }))
    local large = wireFillAPix(3, 100, 118)
    local result, err = Sync.run(store, function(_, path, payload)
        if path == "/restore" then return {} end
        if path == "/progress" then
            local sent = payload.boards[1]
            assert(sent.puzzleId == puzzle.id and sent.marks == checkpoint and not sent.completed)
            return { savedCount = 1, backedUpAt = "2026-11-26T12:00:00Z" }
        end
        assert(path == "/offline-queue" and payload.game == "fill-a-pix" and payload.targetCount == 1)
        assert(payload.widthFilter == "100-2147483647" and payload.height == 118 and not payload.difficulty)
        assert(payload.excludedPuzzleIds[1] == puzzle.id)
        return { puzzles = { large }, remaining = 0 }
    end, games)
    assert(not err and result.backedUp == 1 and result.added == 1)
    assert(store:saveMetadata(large.id, { source = "fillapixnet", complexity = 17 }))
    store = assert(Store.open(root))
    assert(store.records[large.id].puzzle.clues[11800] == false and store.records[large.id].puzzle.metadata.complexity == 17)
    assert(not store.records[puzzle.id].dirty and store.records[puzzle.id].checkpoint == checkpoint)

    assert(store:updateSettings({ fillAPixTarget = 12 }))
    assert(store:setFilters("fill-a-pix", {}))
    local targets = {}
    result, err = Sync.run(store, function(_, path, payload)
        if path == "/restore" then return {} end
        assert(path == "/offline-queue" and payload.game == "fill-a-pix")
        targets[#targets + 1] = payload.targetCount
        local boards = {}
        for i = #payload.cachedUnstartedPuzzleIds + 1, payload.targetCount do
            boards[#boards + 1] = wireFillAPix(i + 10)
        end
        return { puzzles = boards, remaining = 0 }
    end, games)
    assert(not err and result.added == 11 and table.concat(targets, ",") == "6,11,12")
end

local function saveFilterInput(title, value)
    for widget in UI:topdown_widgets_iter() do
        if widget.title == title and widget.setInputText then
            widget:setInputText(value)
            widget.buttons[1][2].callback()
            return
        end
    end
    error("Missing filter input: " .. title)
end

local function testQueueFilters()
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = assert(Store.open(home .. "/queue-filters")),
    }
    local function enterFilter(column, title, value)
        plugin:filterSettings("nonogram")
        UI:getTopmostVisibleWidget().buttons[1][column].callback()
        saveFilterInput(title, value)
    end
    enterFilter(1, "Width", "3-4, 6")
    enterFilter(2, "Difficulty", "3.5-4.25")
    plugin:filterSettings("nonogram")
    UI:getTopmostVisibleWidget().buttons[2][2].callback()
    local checklist = UI:getTopmostVisibleWidget()
    checklist.buttons[2][1].callback()
    checklist.buttons[4][1].callback()
    checklist.buttons[7][3].callback()

    local store = plugin.store
    assert(store:updateSettings({ server = "http://example.test:8080", target = 2, hashiTarget = 2 }))
    assert(store:setFilters("hashi", { size = "20-25", difficulty = "medium,hard", solvability = "basic_logic,advanced_logic" }))
    local cached = smallPuzzle(7)
    cached.metadata = { difficulty = 3, solvability = 2 }
    local played, nextHashi = hashiSquare("c"), hashiSquare("d")
    local nextNonogram = wireNonogram(8)
    nextNonogram.metadata = { difficulty = 4.25, solvability = 4 }
    assert(store:download(cached) and store:download(played))
    assert(store:saveGame(Hashi:new(played, "x..."), { row = 1, column = 1, zoom = 2 }, true))
    store = assert(Store.open(store.root))
    local stamp = "2026-11-22T10:00:00+00:00"

    local result, err = Sync.run(store, function(_, path, payload)
        if path == "/restore" then return {} end
        assert(path == "/progress" and payload.boards[1].puzzleId == played.id)
        return { savedCount = 1, backedUpAt = stamp }
    end, { nonogram = true, hashi = true })
    assert(result.backedUp == 1 and result.added == 0 and err == Puzzle.advancedFilterMessage)

    local nonogramFilters = store.settings.filters.nonogram
    nonogramFilters.order = "random"
    assert(store:setFilters("nonogram", nonogramFilters))
    store = assert(Store.open(store.root))
    assert(Puzzle.order(store.settings.filters.nonogram) == "random")
    assert(Puzzle.order(store.settings.filters.hashi) == "newest")
    local games = assert(API.capabilities(function()
        return { apiVersion = 2, schemaVersion = 1, games = { "nonogram", "hashi" }, advancedFilters = true, catalogOrdering = true }
    end))
    assert(games.advancedFilters and games.catalogOrdering and not games.metadataSync)
    local metadataSession = { checked = {} }
    result, err = Sync.run(store, function(method, path, payload)
        if method == "GET" then
            assert(path == "/puzzles/metadata?id=nonogram-webpbn-7")
            return { ["nonogram-webpbn-7"] = { difficulty = 3.5, solvability = 2 } }
        end
        assert(path == "/offline-queue" and payload.targetCount == 2)
        if payload.game == "nonogram" then
            assert(payload.order == "random")
            assert(payload.widthFilter == "3-4,6" and payload.difficultyFilter == "3.5-4.25" and payload.solvabilityFilter == "2,4")
            assert(payload.cachedUnstartedPuzzleIds[1] == "nonogram-webpbn-7")
            return { puzzles = { nextNonogram }, remaining = 0 }
        end
        assert(payload.order == "newest")
        assert(payload.sizeFilter == "20-25" and payload.difficultyFilter == "medium,hard"
            and payload.solvabilityFilter == "basic_logic,advanced_logic" and payload.excludedPuzzleIds[1] == played.id)
        return { puzzles = { nextHashi }, remaining = 1 }
    end, games, metadataSession)
    assert(not err and result.added == 2 and result.shortfalls.nonogram == 0 and result.shortfalls.hashi == 1)
    assert(metadataSession.checked[cached.id] and metadataSession.checked[Puzzle.localId(nextNonogram.id)]
        and metadataSession.checked[nextHashi.id])
    assert(Sync.refreshMetadata(store, function(method, path)
        assert(method == "GET" and path == "/puzzles/metadata?id=" .. Puzzle.wireId(played.id))
        return {}
    end, nil, metadataSession))

    local wrong = hashiSquare("e")
    wrong.metadata.difficulty = "expert"
    result, err = Sync.run(store, function(_, path)
        assert(path == "/offline-queue")
        return { puzzles = { wrong }, remaining = 0 }
    end, { hashi = true, advancedFilters = true })
    assert(result.added == 0 and not store.records[wrong.id] and err:find("invalid puzzle", 1, true))
end

local function testSecureApiTransport()
    local TLS = require("kobologicpuzzles/tls")
    local http = require("socket.http")
    local socket = require("socket")
    local trapper = require("ui/trapper")
    local token = string.rep("a", 64)
    local server = "https://puzzles.example.test"
    assert(API.normalize(server .. "/api/v2/") == server)
    assert(API.normalize("http://192.168.1.1:8080"))
    assert(not API.normalize("https://user@puzzles.example.test"))
    assert(not API.normalize("https://puzzles.example.test/../other"))
    assert(not API.normalize("https://127.0.0.1"))
    assert(TLS.origin("https://PUZZLES.example.test:443/foo") == server)
    assert(TLS.origin(server .. ":8443") == server .. ":8443")
    local function cert(name)
        return { extensions = function() return { ["2.5.29.17"] = { dNSName = { name } } } end }
    end
    assert(TLS.certificateMatches(cert("puzzles.example.test"), "puzzles.example.test"))
    assert(TLS.certificateMatches(cert("*.example.test"), "puzzles.example.test"))
    assert(not TLS.certificateMatches(cert("*.example.test"), "a.puzzles.example.test"))
    assert(not TLS.certificateMatches(cert("other.example.test"), "puzzles.example.test"))
    local original = http.request
    local status = 200
    http.request = function(options)
        assert(options.url == server .. "/api/v2/progress")
        assert(options.headers.authorization == "Bearer " .. token)
        assert(options.redirect == false and type(options.create) == "function")
        options.sink('{"boards":[]}')
        return 1, status
    end
    local passed, failure
    trapper:wrap(function()
        passed, failure = pcall(function()
            assert(API.request(server, "GET", "/progress", nil, nil, token, pluginRoot .. "/ca-bundle.pem"))
            local reply, errorMessage = API.request("http://puzzles.example.test", "GET", "/progress", nil, nil, token)
            assert(not reply and errorMessage:find("HTTPS", 1, true))
            status = 401
            local _, _, code = API.request(server, "GET", "/progress", nil, nil, token, pluginRoot .. "/ca-bundle.pem")
            assert(code == 401)
            status = 302
            local _, _, redirectCode = API.request(server, "GET", "/progress", nil, nil, token, pluginRoot .. "/ca-bundle.pem")
            assert(redirectCode == 302)
        end)
    end)
    for _ = 1, 160 do
        if passed ~= nil then break end
        UI:_checkTasks()
        socket.sleep(0.025)
    end
    http.request = original
    assert(passed, failure or "Secure transport subprocess did not return")

    local fixtureCA = os.getenv("PUZZLE_TLS_TEST_CA")
    if fixtureCA then
        passed, failure = nil, nil
        trapper:wrap(function()
            passed, failure = pcall(function()
                local validURL = server .. ":9443"
                assert(API.request(validURL, "GET", "/progress", nil, nil, token, fixtureCA))
                local invalid, _, code = API.request(validURL, "GET", "/progress", nil, nil, string.rep("b", 64), fixtureCA)
                assert(not invalid and code == 401)
                assert(not API.request("https://wrong.example.test:9443", "GET", "/progress", nil, nil, token, fixtureCA))
                assert(not API.request(validURL, "GET", "/progress", nil, nil, token, pluginRoot .. "/ca-bundle.pem"))
                assert(not API.request(server .. ":9444", "GET", "/progress", nil, nil, token, fixtureCA))
            end)
        end)
        for _ = 1, 400 do
            if passed ~= nil then break end
            UI:_checkTasks()
            socket.sleep(0.025)
        end
        assert(passed, failure or "TLS integration subprocess did not return")
    end

    local store = assert(Store.open(home .. "/secure-token-test"))
    assert(store:saveServerCredential(server, token))
    local reopened = assert(Store.open(store.root))
    assert(reopened:serverCredential().origin == server and reopened:serverCredential().token == token)
    assert(reopened:clearServerCredential())
    assert(not reopened:serverCredential())
end

local function testApiTransport()
    local http = require("socket.http")
    local json = require("json")
    local socket = require("socket")
    local trapper = require("ui/trapper")
    local originalRequest = http.request
    local server = "http://example.test:8080"
    local loopId = "slitherlink-" .. string.rep("a", 64)
    http.request = function(options)
        local prefix = server .. "/api/v2"
        assert(options.url:sub(1, #prefix) == prefix)
        local path = options.url:sub(#prefix + 1)
        local reply
        if path == "/puzzles?game=hashi" then
            reply = '{"puzzles":[],"nextBeforeId":null}'
        elseif path == "/restore" then
            reply = "[]"
        elseif path == "/offline-queue" then
            reply = '{"remaining":0,"puzzles":[{"schemaVersion":1,"game":"fill-a-pix","id":"fill-a-pix-janko-1",'
                .. '"title":"Blank clues","width":3,"height":2,"clues":[null,0,null,0,null,null],"solution":null}]}'
        elseif path == "/puzzles/" .. loopId then
            reply = '{"schemaVersion":1,"game":"slitherlink","id":"' .. loopId .. '","width":1,"height":1,'
                .. '"title":"Blank face","vertices":[{"x":0,"y":0},{"x":0,"y":2},{"x":2,"y":0},{"x":2,"y":2}],'
                .. '"edges":[{"first":0,"second":1},{"first":0,"second":2},{"first":1,"second":3},{"first":2,"second":3}],'
                .. '"faces":[{"x":1,"y":1,"edges":[0,1,2,3],"clue":null}],'
                .. '"metadata":{"tiling":"square","source":"loopy","sourceName":"Loopy","faceCount":1},"solution":"####"}'
        else
            assert(path == "/progress" and options.method == "POST")
            local payload = json.decode(assert(options.source()))
            assert(payload.boards[1].puzzleId == "hashi-local-" .. string.rep("a", 64))
            assert(json.util.IsArray(payload.boards[1].marks))
            reply = '{"savedCount":1,"backedUpAt":"2026-11-22T10:00:00Z"}'
        end
        options.sink(reply)
        return 1, 200
    end
    local passed, failure
    trapper:wrap(function()
        passed, failure = pcall(function()
            local page = assert(API.request(server, "GET", "/puzzles?game=hashi"))
            assert(page.nextBeforeId == nil and #page.puzzles == 0)
            assert(#assert(API.request(server, "GET", "/restore")) == 0)
            local queue = assert(API.request(server, "POST", "/offline-queue", { game = "fill-a-pix", targetCount = 1 }))
            local picture = assert(Puzzle.fromWire(queue.puzzles[1]))
            assert(picture.solution == nil and #picture.clues == 6 and picture.clues[1] == false
                and picture.clues[2] == 0 and picture.clues[3] == false and picture.clues[6] == false)
            local loop = assert(Puzzle.fromWire(assert(API.request(server, "GET", "/puzzles/" .. loopId))))
            assert(loop.faces[1].clue == nil and loop.solution == "####")
            local receipt = assert(API.request(server, "POST", "/progress", { schemaVersion = 1,
                boards = { Puzzle.encodeProgress({ puzzleId = hashiSquare("a").id, marks = "....", completed = false }) } }))
            assert(receipt.savedCount == 1)
        end)
    end)
    for _ = 1, 160 do
        if passed ~= nil then break end
        UI:_checkTasks()
        socket.sleep(0.025)
    end
    http.request = originalRequest
    assert(passed, failure or "API subprocess did not return")
end

local function testBoard()
    local puzzle = smallPuzzle(1)
    assert(Board.validPuzzle(puzzle))
    local board = Board:new(puzzle)
    board:beginStroke(1, 1, "#")
    board:finishStroke()
    assert(board:marks() == "#..x.." and not board:isComplete())
    board:beginStroke(1, 3, "#")
    board:finishStroke()
    assert(board:marks() == "#x#x..")
    board:undoStroke()
    assert(board:marks() == "#.#x.." and board.rows[1].complete)
    board:undoStroke()
    assert(board:marks() == "#..x.." and not board.rows[1].complete)
    board:redoStroke()
    assert(board:marks() == "#.#x.." and board.rows[1].complete)
    board:redoStroke()
    assert(board:marks() == "#x#x..")
    board:beginStroke(2, 2, "#")
    board:extendStroke(2, 3)
    assert(#board:finishStroke() == 2 and board:isComplete())
    assert(board:marks() == "#x#x##")
    board:undoStroke()
    assert(board:marks() == "#x#x.." and not board:isComplete())
    board:redoStroke()
    assert(board:isComplete())
    board:beginStroke(1, 1, "#")
    board:finishStroke()
    assert(not board:isComplete() and #board.redo == 0)
    assert(not Board.validMarks(puzzle, "#?!..."))

    local twoLines = { width = 2, height = 2, rowClues = { { 1 }, { 1 } }, columnClues = { { 1 }, { 1 } } }
    local intersecting = Board:new(twoLines, "...x")
    intersecting:beginStroke(1, 1, "#")
    intersecting:finishStroke()
    assert(intersecting:marks() == "#xxx" and #intersecting.undo == 2)
    assert(intersecting.rows[2].impossible and intersecting.columns[2].impossible)
    intersecting:undoStroke()
    assert(intersecting:marks() == "#..x" and intersecting.rows[1].complete and intersecting.columns[1].complete)
    assert(not intersecting.rows[2].impossible and not intersecting.columns[2].impossible)
    intersecting:beginStroke(1, 2, "x")
    intersecting:finishStroke()
    assert(intersecting:marks() == "#x.x")
    intersecting:undoStroke()
    assert(intersecting:marks() == "#..x")
    intersecting:restoreCheckpoint("...x")
    intersecting:restoreCheckpoint("#..x")
    assert(intersecting:marks() == "#..x")

    local lastMove = Board:new(twoLines, "#...")
    lastMove:beginStroke(2, 2, "#")
    lastMove:finishStroke()
    assert(lastMove:marks() == "#xx#" and lastMove:isComplete())
    lastMove:undoStroke()
    assert(lastMove:marks() == "#..#" and lastMove:isComplete())

    local emptyLines = { width = 2, height = 2, rowClues = { {}, { 1 } }, columnClues = { { 1 }, {} } }
    local blank = Board:new(emptyLines)
    assert(blank:marks() == "xx.x")
    blank:undoStroke()
    assert(blank:marks() == "...." and Board:new(emptyLines, blank:marks()):marks() == "....")

    local linePuzzle = { width = 7, height = 1, rowClues = { { 2, 1 } },
        columnClues = { {}, { 1 }, { 1 }, {}, {}, { 1 }, {} } }
    local partial = Board:new(linePuzzle, ".##x...")
    assert(partial.rows[1][1] and not partial.rows[1][2] and not partial.rows[1].complete)
    assert(not partial.rows[1].impossible)
    partial:restoreCheckpoint(".##xxxx")
    assert(partial.rows[1].impossible and partial.columns[6].impossible)
    partial:undoStroke()
    assert(partial:marks() == ".##x..." and not partial.rows[1].impossible)
    partial:redoStroke()
    assert(partial:marks() == ".##xxxx" and partial.rows[1].impossible)
    assert(Board:new(linePuzzle, ".##..#.").rows[1].complete)

    puzzle.solution = "#.#.##"
    local checked = Board:new(puzzle, "#x....")
    local errors, remaining = checked:checkSolution()
    assert(errors == 0 and remaining == 3)
    checked:restoreCheckpoint("x##.##")
    errors, remaining = checked:checkSolution()
    assert(errors == 2 and remaining == 0)
    assert(not Board.validSolution(puzzle, "######"))
end

local function testSaveRecovery()
    local root = home .. "/save-recovery"
    local store = assert(Store.open(root))
    assert(store:updateSettings({ server = "http://example.test:8080", target = 0 }))
    assert(Sync.restore(store, function() return {} end) == 0)
    local puzzle = smallPuzzle(1)
    assert(store:restore(puzzle, { marks = "#.....", completed = false }))
    assert(store:saveCheckpoint(Board:new(puzzle, "#.....")))
    local view = { row = 1, column = 1, zoom = 2 }
    assert(store:saveGame(Board:new(puzzle, "#x...."), view, true))

    local path = root .. "/1.json"
    local function corrupt(filePath)
        local file = assert(io.open(filePath, "wb"))
        assert(file:write("{"))
        assert(file:close())
    end
    -- Power loss after rotating the previous save but before publishing the new one.
    assert(os.rename(path, path .. ".tmp"))
    store = assert(Store.open(root))
    assert(store.records[1].marks == "#x...." and store.records[1].zoom == 2 and not store.skipped)

    corrupt(path)
    corrupt(path .. ".tmp")
    store = assert(Store.open(root))
    assert(store.records[1].marks == "#....." and store.records[1].checkpoint == "#....." and not store.skipped)
    assert(store:saveGame(Board:new(puzzle, "#.x..."), view, true))
    corrupt(path)
    store = assert(Store.open(root))
    assert(store.records[1].marks == "#.....", "Saving a recovered board replaced its good backup with a corrupt file")

    corrupt(path .. ".bak")
    store = assert(Store.open(root))
    assert(store.skipped == 1 and not store.records[1])
    store.skipped = nil
    local result, err = Sync.run(store, function(method, requestPath)
        assert(method == "GET" and requestPath == "/restore")
        return { { puzzle = wireNonogram(1), progress = { schemaVersion = 1,
            puzzleId = "nonogram-webpbn-1", marks = "#xx...", completed = false } } }
    end, { nonogram = true })
    assert(not err and result.restored == 1)
    store = assert(Store.open(root))
    assert(store.records[1].marks == "#xx..." and not store.records[1].dirty and not store.skipped)
end

local function testVersionedSync()
    local key = "nonogram-collection-" .. string.rep("a", 64)
    local first, alias = wireNonogram(70), wireNonogram(71)
    first.progressKey, alias.progressKey = key, key
    local definitions = { [first.id] = first, [alias.id] = alias }
    local server, revision, race = nil, 0, false
    local requests = 0
    local timestamp = "2026-12-01T10:00:00Z"
    local function save(marks, completed)
        revision = revision + 1
        server = { marks = marks, completed = completed, revision = string.format("%032x", revision) }
    end
    local function request(method, path, payload)
        requests = requests + 1
        if path == "/progress" and method == "GET" then
            return { boards = server and {{ puzzleId = first.id, progressKey = key, revision = server.revision }} or {} }
        elseif path == "/progress/read" then
            local entries = {}
            for _, item in ipairs(payload.boards) do
                local progress = server and { schemaVersion = 1, puzzleId = item.puzzleId, backedUpAt = timestamp,
                    marks = server.marks, completed = server.completed, revision = server.revision }
                entries[#entries + 1] = { puzzleId = item.puzzleId, progressKey = key, progress = progress,
                    puzzle = item.includePuzzle and definitions[item.puzzleId] or nil }
            end
            return { boards = entries }
        end
        assert(method == "POST" and path == "/progress" and #payload.boards == 1, path)
        local upload = payload.boards[1]
        if race then
            race = false
            save("#.....", false)
        end
        local status
        if server and server.marks == upload.marks and server.completed == upload.completed then
            status = "unchanged"
        elseif upload.baseRevision == (server and server.revision) then
            save(upload.marks, upload.completed)
            status = "saved"
        else
            status = "conflict"
        end
        return { savedCount = status == "conflict" and 0 or 1, backedUpAt = timestamp,
            boards = {{ puzzleId = upload.puzzleId, progressKey = key, revision = server.revision, status = status }} }
    end
    local function profile(name, puzzle)
        local store = assert(Store.open(home .. "/" .. name))
        assert(store:updateSettings({ server = "http://example.test:8080", target = 0 }))
        assert(store:download(assert(Puzzle.fromWire(puzzle))))
        return store
    end
    local function moves(store, id, marks)
        assert(store:saveGame(Board:new(store.records[id].puzzle, marks), { row = 1, column = 1, zoom = 1 }, true))
    end
    local function sync(store)
        local result, err = Sync.run(store, request, { nonogram = true, progressSync = true })
        assert(not err, err)
        return result
    end
    local a, b = profile("revision-a", first), profile("revision-b", alias)
    assert(sync(b).restored == 0)
    moves(a, 70, "#x....")
    assert(sync(a).backedUp == 1)
    assert(sync(b).restored == 1 and b.records[71].marks == "#x...." and not b.records[70])
    moves(a, 70, "#x#x##")
    local _, lostReply = Sync.run(a, function(method, path, payload)
        local reply = request(method, path, payload)
        if method == "POST" and path == "/progress" then
            assert(reply.savedCount == 1)
            return nil, "Connection lost after upload"
        end
        return reply
    end, { nonogram = true, progressSync = true })
    assert(lostReply == "Connection lost after upload" and server.completed and a.records[70].dirty)
    local completedRevision = server.revision
    a = assert(Store.open(a.root))
    assert(sync(a).backedUp == 0 and not a.records[70].dirty and a.records[70].revision == completedRevision)
    assert(server.revision == completedRevision)
    assert(sync(b).updated == 1 and b.records[71].completed and not b.records[71].dirty)

    moves(b, 71, "#xx...")
    race = true
    assert(sync(b).backedUp == 0 and b.records[71].syncConflict.marks == "#.....")
    b = assert(Store.open(b.root))
    assert(b.records[71].dirty and b.records[71].marks == "#xx...")
    assert(b:resolveProgress(71, true))
    assert(sync(b).backedUp == 1 and server.marks == "#xx..." and not b.records[71].syncConflict)

    moves(b, 71, "xx....")
    moves(a, 70, "x.....")
    assert(sync(a).backedUp == 0 and a.records[70].syncConflict)
    assert(a:resolveProgress(70, true))
    assert(sync(a).backedUp == 1)
    assert(sync(b).backedUp == 0 and b.records[71].syncConflict.marks == "x.....")
    assert(b:resolveProgress(71, false) and b.records[71].marks == "x....." and not b.records[71].dirty)

    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = b,
        online = function(_, operation) operation(request, { nonogram = true, progressSync = true }) end,
    }
    plugin:showLibrary("nonogram")
    plugin:downloadAndPlay(70, nil, true)
    assert(plugin.game.board.puzzle.id == 71 and not b.records[70])
    plugin.game:onClose()
    assert(b:setFilters("nonogram", { width = 4 }))
    moves(b, 71, "#xx...")
    local beforeDelete = requests
    local savedRevision = server.revision
    assert(plugin.library:onMenuHold(plugin.library.item_table[3]))
    local dialog = UI:getTopmostVisibleWidget()
    assert(dialog.ok_text == "Delete local puzzle")
    assert(dialog.text:find("Any server backup is kept.", 1, true))
    assert(dialog.text:find("Unsynced moves on this Kobo will be lost.", 1, true))
    UI:close(dialog)
    dialog.ok_callback()
    assert(requests == beforeDelete and server.revision == savedRevision and server.marks == "x.....")
    assert(not b.records[71] and not io.open(b.root .. "/71.json.bak", "rb"))
    plugin.library:onClose()
    plugin.home:onClose()
    b = assert(Store.open(b.root))
    local result = sync(b)
    assert(result.restored == 0 and result.backedUp == 0 and not b.records[70] and not b.records[71])
    assert(server.revision == savedRevision and server.marks == "x.....")
    assert(b:setFilters("nonogram", { width = 3 }))
    assert(sync(b).restored == 1 and b.records[70].marks == "x.....")
end

local function testSync()
    local root = home .. "/sync"
    local store = assert(Store.open(root))
    assert(store:updateSettings({ server = "http://example.test:8080", target = 3 }))
    assert(store:download(smallPuzzle(1)))
    assert(store:download(smallPuzzle(2)))
    local board = Board:new(store.records[1].puzzle, "#x....")
    assert(store:saveGame(board, { row = 1, column = 1, zoom = 2 }, true))
    local stamp = "2026-11-21T10:00:00+00:00"
    local calls = {}
    local games = { nonogram = true }
    local result, err = Sync.run(store, function(method, path, payload)
        calls[#calls + 1] = method .. " " .. path
        if path == "/restore" then
            return {
                { puzzle = wireNonogram(1), progress = { schemaVersion = 1, puzzleId = "nonogram-webpbn-1", marks = "......", completed = false } },
                { puzzle = wireNonogram(3), progress = { schemaVersion = 1, puzzleId = "nonogram-webpbn-3", marks = "x.#...", completed = false } },
            }
        elseif path == "/progress" then
            assert(payload.schemaVersion == 1 and #payload.boards == 1
                and payload.boards[1].puzzleId == "nonogram-webpbn-1" and payload.boards[1].marks == "#x....")
            return { savedCount = 1, backedUpAt = stamp }
        else
            assert(payload.targetCount == 3 and #payload.cachedUnstartedPuzzleIds == 1
                and payload.cachedUnstartedPuzzleIds[1] == "nonogram-webpbn-2")
            return nil, "Temporary queue failure"
        end
    end, games)
    assert(err == "Temporary queue failure" and result.backedUp == 1 and result.restored == 1)
    assert(table.concat(calls, ",") == "GET /restore,POST /progress,POST /offline-queue")
    store = assert(Store.open(root))
    assert(store.records[1].marks == "#x...." and not store.records[1].dirty)
    assert(store.records[3].marks == "x.#..." and store.settings.lastBackup == stamp)
    result, err = Sync.run(store, function(_, path)
        assert(path == "/offline-queue")
        return { puzzles = { wireNonogram(4), wireNonogram(5) }, remaining = 0 }
    end, games)
    assert(not err and result.added == 2 and store.records[4] and store.records[5])

    assert(store:updateSettings({ target = 30 }))
    local batches = 0
    result, err = Sync.run(store, function(_, path, payload)
        assert(path == "/offline-queue")
        batches = batches + 1
        if batches == 2 then
            assert(payload.targetCount == 30 and #payload.cachedUnstartedPuzzleIds == 18)
            return { puzzles = {}, remaining = 12 }
        end
        assert(payload.targetCount == 18 and #payload.cachedUnstartedPuzzleIds == 3)
        local puzzles = {}
        for id = 6, 20 do puzzles[#puzzles + 1] = wireNonogram(id) end
        return { puzzles = puzzles, remaining = 0 }
    end, games)
    assert(not err and batches == 2 and result.added == 15 and result.shortfalls.nonogram == 12)

    assert(Sync.refreshMetadata(store, function(method, path)
        assert(method == "GET" and path:find("^/puzzles/metadata%?") and path:match("[?&]id=nonogram%-webpbn%-1&"))
        return { ["nonogram-webpbn-1"] = { difficulty = 3.75, quality = 4.25, solvability = 3 } }
    end))
    store = assert(Store.open(root))
    assert(store.records[1].puzzle.metadata.difficulty == 3.75 and store.records[1].marks == "#x....")
    assert(store.records[1].zoom == 2 and not store.records[1].dirty)
    assert(not Sync.refreshMetadata(store, function() return nil, "Not found", 404 end))
end

local function testVisibilityAndFinishedMetadata()
    local root = home .. "/hidden-types"
    local store = assert(Store.open(root))
    assert(store:download(smallPuzzle(1)))
    assert(store:download(smallPuzzle(2)))
    local solved = Board:new(store.records[1].puzzle, "#x#x##")
    assert(store:saveGame(solved, { row = 1, column = 1, zoom = 0 }, true))
    assert(store.records[1].completed)
    assert(store:updateSettings({ hiddenGames = { nonogram = true }, target = 2 }))
    store = assert(Store.open(root))
    assert(Puzzle.gameHidden(store.settings, "nonogram") and store.records[1].completed)
    local all = {}
    for _, game in ipairs(Puzzle.games) do all[game] = true end
    assert(not store:updateSettings({ hiddenGames = all }))
    local dirtyUploaded = false
    local result, err = Sync.run(store, function(method, path, payload)
        if path:match("^/restore") then return {} end
        assert(method == "POST" and path == "/progress", "Hidden queue must not be refilled")
        dirtyUploaded = true
        assert(#payload.boards == 1 and payload.boards[1].completed)
        return { savedCount = 1, backedUpAt = "2026-12-24T12:00:00Z" }
    end, { nonogram = true })
    assert(not err and result.added == 0 and dirtyUploaded)
    assert(store.records[1].completed and not store.records[1].dirty)
    local calls = 0
    assert(Sync.refreshMetadata(store, function(method, path)
        calls = calls + 1
        assert(method == "GET" and path == "/puzzles/metadata?id=nonogram-webpbn-2")
        return {}
    end))
    assert(calls == 1)
    assert(Sync.refreshMetadata(store, function() error("Finished puzzle metadata requested") end, {store.records[1]}))
    assert(store:updateSettings({ hiddenGames = {} }))
    assert(not Puzzle.gameHidden(store.settings, "nonogram") and store.records[1].completed)
end

local function testMetadataUriLimit()
    local records, expected, saved = {}, {}, {}
    for i = 1, 230 do
        local id = i > 100 and i % 3 == 0 and i or "nonogram-collection-" .. string.format("%064x", i)
        records[i] = { puzzle = { id = id } }
        expected[Puzzle.wireId(id)] = true
    end
    local store = {
        list = function() return records end,
        saveMetadata = function(_, id, metadata)
            local wireId = Puzzle.wireId(id)
            assert(expected[wireId] and not saved[wireId] and metadata.quality == 4)
            saved[wireId] = true
            return true
        end,
    }
    local calls, rejected = 0, 0
    local function request(limit)
        return function(method, path, payload)
            calls = calls + 1
            assert(method == "GET" and not payload and #path <= 3500)
            assert(path:match("^/puzzles/metadata%?"))
            if #path > limit then
                rejected = rejected + 1
                return nil, "Server returned HTTP 414", 414
            end
            local reply, count = {}, 0
            for id in path:gmatch("[?&]id=([^&]+)") do
                assert(expected[id] and not reply[id])
                reply[id], count = { quality = 4 }, count + 1
            end
            assert(count > 0 and count <= 100)
            return reply
        end
    end
    -- Reproduce the oversized URL from the old 100-ID batching policy.
    local oldQuery = {}
    for i = 1, 100 do oldQuery[i] = "id=" .. Puzzle.wireId(records[i].puzzle.id) end
    assert(#("/puzzles/metadata?" .. table.concat(oldQuery, "&")) > 8192)
    assert(Sync.refreshMetadata(store, request(3500)))
    assert(calls > 3 and rejected == 0)
    for id in pairs(expected) do assert(saved[id]) end
    saved, calls = {}, 0
    assert(Sync.refreshMetadata(store, request(1000)))
    assert(rejected > 0 and calls > 3)
    for id in pairs(expected) do assert(saved[id]) end
    calls = 0
    local ok, err = Sync.refreshMetadata(store, function()
        calls = calls + 1
        return nil, "Unauthorized", 401
    end)
    assert(not ok and err == "Unauthorized" and calls == 1)
    calls = 0
    ok, err = Sync.refreshMetadata(store, function()
        calls = calls + 1
        return nil, "Server returned HTTP 414", 414
    end, { records[1] })
    assert(not ok and err == "Server returned HTTP 414" and calls == 1)
    assert(Sync.refreshMetadata(store, function() error("Unexpected request") end, {}))
end

local function testConditionalMetadata()
    local root = home .. "/conditional-metadata"
    local store = assert(Store.open(root))
    assert(store:download(smallPuzzle(1)) and store:download(smallPuzzle(2)))
    local a, b = string.rep("a", 64), string.rep("b", 64)
    local one, two = "nonogram-webpbn-1", "nonogram-webpbn-2"
    local function session() return { checked = {}, conditional = true } end
    local function changed(token, quality)
        return { status = "changed", fingerprint = token, metadata = { quality = quality } }
    end
    local function unchanged(token) return { status = "unchanged", fingerprint = token } end
    local board = Board:new(store.records[1].puzzle, "#x....")
    assert(store:saveGame(board, { row = 1, column = 1, zoom = 2 }, true))
    local first = session()
    assert(Sync.refreshMetadata(store, function(method, path, payload, message)
        assert(method == "POST" and path == "/puzzles/metadata" and payload.versions[one] == "" and payload.versions[two] == "")
        assert(message:find("2/2", 1, true))
        return { records = { [one] = changed(a, 4), [two] = changed(b, 3) } }
    end, nil, first))
    assert(Sync.refreshMetadata(store, function() error("duplicate metadata request") end, nil, first))
    store = assert(Store.open(root))
    assert(store.records[1].metadataFingerprint == a and store.records[1].marks == "#x...." and store.records[1].dirty)
    local previous = store.records[1]
    local calls = 0
    assert(Sync.refreshMetadata(store, function(_, _, payload)
        calls = calls + 1
        assert(payload.versions[one] == a and payload.versions[two] == b)
        return { records = { [one] = unchanged(a), [two] = unchanged(b) } }
    end, nil, session()))
    assert(calls == 1 and store.records[1] == previous)

    -- Invalid or incomplete replies cannot change either record or advance its fingerprint.
    local ok = Sync.refreshMetadata(store, function()
        return { records = { [one] = changed(b, 5), [two] = unchanged(a) } }
    end, nil, session())
    assert(not ok and store.records[1] == previous)
    ok = Sync.refreshMetadata(store, function()
        return { records = { [one] = changed(b, 5) } }
    end, nil, session())
    assert(not ok and store.records[1] == previous)

    -- Simulate a disk error after the first record was saved; retry only transfers
    -- metadata not yet committed, including after a restart.
    local save = store.saveMetadata
    store.saveMetadata = function(self, id, metadata, fingerprint)
        if id == 2 then return nil, "Disk full" end
        return save(self, id, metadata, fingerprint)
    end
    local partial = session()
    local err
    ok, err = Sync.refreshMetadata(store, function()
        return { records = { [one] = changed(b, 5), [two] = changed(a, 5) } }
    end, {store.records[1], store.records[2]}, partial)
    assert(not ok and err == "Disk full" and partial.checked[1] and not partial.checked[2])
    store = assert(Store.open(root))
    assert(store.records[1].metadataFingerprint == b and store.records[2].metadataFingerprint == b)
    assert(Sync.refreshMetadata(store, function(_, _, payload)
        assert(payload.versions[one] == b and payload.versions[two] == b)
        return { records = { [one] = unchanged(b), [two] = changed(a, 5) } }
    end, nil, session()))
    assert(store.records[2].metadataFingerprint == a and store.records[2].puzzle.metadata.quality == 5)

    local fallback = session()
    calls = 0
    assert(Sync.refreshMetadata(store, function(method, path)
        calls = calls + 1
        if method == "POST" then return nil, "Not found", 404 end
        assert(path:match("^/puzzles/metadata%?"))
        return { [one] = { quality = 4 }, [two] = { quality = 5 } }
    end, nil, fallback))
    assert(calls == 2 and not fallback.conditional and not store.records[1].metadataFingerprint)
    assert(Sync.refreshMetadata(store, function() error("duplicate fallback request") end, nil, fallback))
    calls = 0
    ok, err = Sync.refreshMetadata(store, function()
        calls = calls + 1
        return nil, "Request cancelled."
    end, nil, session())
    assert(not ok and err == "Request cancelled." and calls == 1)

    -- 230 long IDs fit in two bounded POST requests, with no URL-length issue.
    local fake = { records = {} }
    local records = {}
    for i = 1, 230 do
        local id = "nonogram-collection-" .. string.format("%064x", i)
        local record = { puzzle = { id = id }, metadataFingerprint = a }
        records[i], fake.records[id] = record, record
    end
    calls = 0
    assert(Sync.refreshMetadata(fake, function(method, path, payload)
        assert(method == "POST" and path == "/puzzles/metadata")
        calls = calls + 1
        local reply, count = {}, 0
        for id, token in pairs(payload.versions) do
            assert(token == a)
            reply[id], count = unchanged(a), count + 1
        end
        assert(count == (calls == 1 and 200 or 30))
        return { records = reply }
    end, records, session()))
    assert(calls == 2)
end

local function squarePuzzle(size)
    local rows, columns = {}, {}
    local function fill(r, c) return math.floor((r + c) / 8) % 2 == 0 end
    local function clues(cells)
        local result, run = {}, 0
        for i = 1, size do
            if cells(i) then run = run + 1
            elseif run > 0 then result[#result + 1], run = run, 0 end
        end
        if run > 0 then result[#result + 1] = run end
        return result
    end
    for i = 1, size do
        rows[i] = clues(function(c) return fill(i, c) end)
        columns[i] = clues(function(r) return fill(r, i) end)
    end
    return { id = size, title = size .. "×" .. size .. " viewport check", author = "Sample",
        width = size, height = size, rowClues = rows, columnClues = columns }
end

local function testClueLayout()
    -- A small fit-dominated graph and a large cell-dominated graph must both
    -- respond to every zoom step, including steps below the default zoom.
    for _, screenSize in ipairs({ {720, 960}, {600, 360}, {1080, 1440} }) do
        for _, fit in ipairs({ 0.1, 0.8, 10 }) do
            local previous = 0
            for zoom = Viewport.minZoom, Viewport.maxZoom do
                local graph = Viewport:new(screenSize[1], screenSize[2],
                    { game = "slitherlink", width = 10, height = 10 }, zoom)
                local scale = graph:graphScale(fit, 40)
                assert(scale > previous, "Graph zoom levels must be strictly increasing")
                if zoom == Viewport.defaultZoom then
                    assert(scale == math.max(fit, graph.cell / 40), "Preserve the default board size")
                end
                previous = scale
            end
        end
    end

    local clues = {}
    for i = 1, 50 do clues[i] = 1 end
    local puzzle = { width = 100, height = 100, rowClues = { clues }, columnClues = { clues } }
    local limited = Viewport:new(600, 360, puzzle, Viewport.maxZoom, 1)
    assert(limited.leftSlots == 2 and limited.leftEllipsis)
    assert(limited.topSlots == 2 and limited.topEllipsis)
    local dense = Viewport:new(600, 360, puzzle, Viewport.maxZoom, Viewport.maxClueLimit)
    assert(dense.leftSlots > limited.leftSlots and dense.topSlots > limited.topSlots)
    assert(dense.rows >= 4 and dense.columns >= 4)
    assert(dense.gridY + dense.rows * dense.cell < dense.footerY - dense.status)

    local Game = require("kobologicpuzzles/game")
    local seenLeft, seenTop = {}, {}
    for reveal = 0, 50 do
        local l = Viewport:new(600, 360, puzzle, Viewport.maxZoom, 1, true, reveal, reveal)
        assert(l.rows >= 4 and l.columns >= 4)
        assert(l.gridX + l.columns * l.cell + l.numberGutter < l.width)
        assert(l.gridY + l.rows * l.cell + l.numberGutter < l.footerY - l.status)
        for slot = 1, l.leftSlots do
            local _, index = Game.clueLabel(clues, slot, l.leftSlots, l.leftEllipsis, l.leftShift)
            if index then seenLeft[index] = true end
        end
        for slot = 1, l.topSlots do
            local _, index = Game.clueLabel(clues, slot, l.topSlots, l.topEllipsis, l.topShift)
            if index then seenTop[index] = true end
        end
    end
    for i = 1, #clues do
        assert(seenLeft[i] and seenTop[i], "Every clue must be reachable by extended panning")
    end
    local expanded = Viewport:new(600, 360, puzzle, Viewport.maxZoom, 1, false, 50, 50)
    assert(expanded.leftShift > 0 and expanded.topShift > 0)
    assert(expanded.leftReveal == expanded.maxLeftReveal and expanded.topReveal == expanded.maxTopReveal)
    local first = Game.clueLabel({1, 2, 3, 4}, 1, 3, false, 1)
    assert(first == "1", "Earlier clues retain their original ordering")
    local small = Viewport:new(600, 360, {width = 2, height = 2, rowClues = {{1}}, columnClues = {{1}}},
        Viewport.defaultZoom, 5, false, 20, 20)
    assert(small.leftReveal == 0 and small.topReveal == 0, "No overpan when no clues are hidden")
end

local function testNonogramClueSpacing()
    local Game = require("kobologicpuzzles/game")
    local RenderText = require("ui/rendertext")
    local store = assert(Store.open(home .. "/clue-spacing"))
    local screen = device.screen
    local rotation = screen:getRotationMode()
    for _, size in ipairs({ 99, 100 }) do
        local function pattern(i)
            return i <= 5 or i >= 7 and i <= 12 or i >= 14 and i <= 55 or i >= 57 and i <= 97
        end
        local function filled(row, column)
            -- Reproduce the reported 5 6 42 41 in both directions. The 100×100
            -- version also includes a three-digit clue on each axis.
            return row == 1 and pattern(column) or column == 1 and pattern(row)
                or size == 100 and (row == 2 or column == 2)
        end
        local function clues(index, transpose)
            local result, run = {}, 0
            for i = 1, size do
                if transpose and filled(i, index) or not transpose and filled(index, i) then
                    run = run + 1
                elseif run > 0 then
                    result[#result + 1], run = run, 0
                end
            end
            if run > 0 then result[#result + 1] = run end
            return result
        end
        local puzzle = { id = size, title = "Multi-digit clues", author = "Sample", width = size, height = size,
            rowClues = {}, columnClues = {} }
        for i = 1, size do
            puzzle.rowClues[i], puzzle.columnClues[i] = clues(i), clues(i, true)
        end
        assert(table.concat(puzzle.rowClues[1], " ") == "5 6 42 41")
        assert(store:download(puzzle))
        local game = Game:new{ board = Board:new(puzzle), record = store.records[size], store = store, onExit = function() end }
        UI:show(game)
        -- Check the rendered ink bounds, not just the numerical slot widths.
        local function checkStrip(strip, slots, step, horizontal, labels)
            local previous
            for slot = slots - #labels + 1, slots do
                local first, last
                for offset = 0, step - 1 do
                    for cross = 0, (horizontal and strip:getHeight() or strip:getWidth()) - 1 do
                        local x, y = (slot - 1) * step + offset, cross
                        if not horizontal then x, y = y, x end
                        if strip:getPixel(x, y):getColor8().a < 0xC0 then
                            first, last = first or (slot - 1) * step + offset, (slot - 1) * step + offset
                            break
                        end
                    end
                end
                assert(first and last, "Each clue must render visible ink")
                if previous then
                    assert(first - previous - 1 >= math.max(2, math.floor(step / 10)),
                        "Adjacent clues must have a visible whitespace gap")
                end
                previous = last
            end
        end
        local function checkFace(face, clues, width, height)
            for _, line in ipairs(clues) do
                for _, clue in ipairs(line) do
                    local metrics = RenderText:sizeUtf8Text(0, false, face, tostring(clue), true)
                    assert(metrics.x <= width - math.max(2, math.ceil(width / 5)))
                    assert(metrics.y_top + metrics.y_bottom <= height - math.max(2, math.ceil(height / 5)))
                end
            end
        end
        for _, mode in ipairs({ rotation, screen.DEVICE_ROTATED_CLOCKWISE }) do
            screen:setRotationMode(mode)
            for zoom = Viewport.minZoom, Viewport.maxZoom do
                game.zoom = zoom
                game:resize()
                UI:setDirty(game, "ui")
                UI:forceRePaint()
                local l, buffers = game.layout, game.buffers
                checkFace(game.rowClueFace, puzzle.rowClues, l.step, l.cell)
                checkFace(game.columnClueFace, puzzle.columnClues, l.cell, l.step)
                game:paintRowClues(buffers.screen, 1, l.gridY)
                checkStrip(buffers.rowClues, l.leftSlots, l.step, true, puzzle.rowClues[1])
                game:paintColumnClues(buffers.screen, 1, l.gridX)
                checkStrip(buffers.columnClues, l.topSlots, l.step, false, puzzle.columnClues[1])
                if size == 99 and mode == rotation and zoom == Viewport.defaultZoom then
                    screen.bb:writePNG(home .. "/nonogram-clue-spacing.png")
                end
            end
        end
        game:onClose()
    end
    screen:setRotationMode(rotation)
end

local function testPluginDiscovery()
    local lfs = require("libs/libkoreader-lfs")
    local plugins = home .. "/plugin-discovery"
    assert(lfs.mkdir(plugins))
    assert(lfs.mkdir(plugins .. "/kobologicpuzzles.koplugin.previous"))
    assert(lfs.link(pluginRoot, plugins .. "/kobologicpuzzles.koplugin", true))
    local extra = G_reader_settings:readSetting("extra_plugin_paths")
    G_reader_settings:saveSetting("extra_plugin_paths", { plugins })
    local found = {}
    for _, plugin in ipairs(require("pluginloader"):_discover()) do
        if plugin.path:sub(1, #plugins + 1) == plugins .. "/" then found[#found + 1] = plugin.name end
    end
    G_reader_settings:saveSetting("extra_plugin_paths", extra)
    assert(#found == 1 and found[1] == "kobologicpuzzles")
    local plugin = dofile(pluginRoot .. "/main.lua")
    local menu = {}
    plugin:addToMainMenu(menu)
    assert(next(menu) == "kobologicpuzzles" and next(menu, "kobologicpuzzles") == nil)
    assert(menu.kobologicpuzzles.text == "Kobo Logic Puzzles")
end

local function testUpdateConnectionUI()
    local network = require("ui/network/manager")
    local trapper = require("ui/trapper")
    local originalConnected, originalRun = network.isConnected, network.runWhenConnected
    local originalTurn, originalTick = network.turnOnWifiAndWaitForConnection, UI.nextTick
    local originalWrap, originalTask = trapper.wrap, trapper.dismissableRunInSubprocess
    local originalPolicy = G_reader_settings:readSetting("wifi_enable_action")
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = assert(Store.open(home .. "/update-connection")),
        path = pluginRoot,
    }
    local connected, calls, attempts = false, 0, 0
    local queue, connectionSucceeds, prompt = {}, false, nil
    G_reader_settings:saveSetting("wifi_enable_action", "prompt")
    network.isConnected = function() return connected end
    UI.nextTick = function(_, callback) queue[#queue + 1] = callback end
    local function tick()
        local callback = table.remove(queue, 1)
        assert(callback)
        callback()
    end
    network.turnOnWifiAndWaitForConnection = function(_, callback)
        assert(not prompt or UI:getTopmostVisibleWidget() ~= prompt,
            "Wi-Fi activation must wait until its confirmation has closed")
        attempts = attempts + 1
        if connectionSucceeds then
            connected = true
            callback()
        end
    end
    network.runWhenConnected = function(_, callback)
        if connected then callback()
        else
            assert(G_reader_settings:readSetting("wifi_enable_action") ~= "prompt")
            network:turnOnWifiAndWaitForConnection(callback)
        end
    end
    trapper.wrap = function(_, callback) callback() end
    local mode = "success"
    trapper.dismissableRunInSubprocess = function(_, task)
        assert(plugin.busy)
        if mode == "cancel" then return false end
        if mode == "error" then error("simulated subprocess failure") end
        return true, task()
    end
    local function request()
        plugin:updateRequest("Checking update", function()
            calls = calls + 1
            return nil, "simulated GitHub timeout"
        end, function(result, err)
            assert(not plugin.busy and not result and err == "simulated GitHub timeout")
        end)
    end
    local function accept()
        prompt = UI:getTopmostVisibleWidget()
        assert(prompt.text == require("gettext")("Do you want to turn on Wi-Fi?"))
        prompt.ok_callback()
        assert(#queue == 1 and not plugin.busy)
        UI:close(prompt)
        tick()
    end
    plugin:checkPluginUpdate()
    prompt = UI:getTopmostVisibleWidget()
    assert(prompt.text == require("gettext")("Do you want to turn on Wi-Fi?"))
    prompt.cancel_callback()
    UI:close(prompt)
    assert(not plugin.busy and calls == 0 and attempts == 0 and #queue == 0)
    plugin:installPluginUpdate({})
    accept()
    assert(not plugin.busy and calls == 0 and attempts == 1 and #queue == 0)
    request()
    connectionSucceeds = true
    accept()
    assert(not plugin.busy and calls == 0 and attempts == 2)
    tick()
    assert(not plugin.busy and calls == 1)
    mode = "cancel"
    request()
    assert(not plugin.busy and calls == 1)
    mode = "error"
    request()
    assert(not plugin.busy and calls == 1)
    assert(UI:getTopmostVisibleWidget().text == "The plugin update could not finish.")
    UI:close(UI:getTopmostVisibleWidget())
    mode = "success"
    request()
    assert(not plugin.busy and calls == 2)
    -- Automatic activation follows KOReader's setting without prompting.
    connected = false
    G_reader_settings:saveSetting("wifi_enable_action", "turn_on")
    request()
    assert(attempts == 3 and calls == 2)
    tick()
    assert(calls == 3 and not plugin.busy)
    -- Home-server operations use the same connection path.
    connected = false
    G_reader_settings:saveSetting("wifi_enable_action", "prompt")
    assert(plugin.store:updateSettings({ server = "http://example.test:8080" }))
    local originalRequest = API.request
    API.request = function()
        assert(plugin.busy)
        return { apiVersion = 2, schemaVersion = 1, games = { "nonogram" } }
    end
    local synced = false
    plugin:online(function() synced = true end)
    accept()
    assert(not synced)
    tick()
    assert(synced and not plugin.busy)
    API.request = originalRequest
    G_reader_settings:saveSetting("wifi_enable_action", originalPolicy)
    network.isConnected, network.runWhenConnected = originalConnected, originalRun
    network.turnOnWifiAndWaitForConnection, UI.nextTick = originalTurn, originalTick
    trapper.wrap, trapper.dismissableRunInSubprocess = originalWrap, originalTask
end

local function testPluginUpdate()
    local lfs = require("libs/libkoreader-lfs")
    local Archive = require("ffi/archiver")
    local JSON = require("json")
    local http = require("socket.http")
    local function read(path)
        local file = assert(io.open(path, "rb"))
        local contents = file:read("*all")
        file:close()
        return contents
    end
    local function write(path, contents)
        local file = assert(io.open(path, "wb"))
        assert(file:write(contents))
        assert(file:close())
    end
    local installed = home .. "/kobologicpuzzles.koplugin"
    assert(lfs.mkdir(installed))
    write(installed .. "/main.lua", "return 'old'")
    local store = assert(Store.open(home .. "/update-data"))
    assert(store:updateSettings({ server = "http://example.test:8080" }))
    assert(store:download(smallPuzzle(1)))
    local board = Board:new(store.records[1].puzzle, "#x....")
    assert(store:saveGame(board, { row = 1, column = 1, zoom = 2 }, true))
    assert(store:saveCheckpoint(board))
    write(store.root .. "/github-update-token.txt", "github_pat_test\n")

    local archivePath = home .. "/update.zip"
    local function archive(extra)
        local writer = Archive.Writer:new()
        assert(writer:open(archivePath))
        assert(writer:addFileFromMemory("kobologicpuzzles.koplugin/_meta.lua", 'return {\n    version = "1.1.0",\n}'))
        assert(writer:addFileFromMemory("kobologicpuzzles.koplugin/main.lua", "return 'new'"))
        assert(writer:addFileFromMemory("kobologicpuzzles.koplugin/ca-bundle.pem", "CA bundle fixture"))
        assert(writer:addFileFromMemory("kobologicpuzzles.koplugin/kobologicpuzzles/extra.lua", "return true"))
        if extra then assert(writer:addFileFromMemory(extra, "should not be written")) end
        writer:close()
        return read(archivePath)
    end
    local zip = archive()
    local asset = { name = "kobologicpuzzles.koplugin.zip", state = "uploaded", id = 42, size = #zip,
        digest = "sha256:" .. require("ffi/sha2").sha256(zip) }
    local releases = JSON.encode({
        { tag_name = "kobo-v1.10.0", prerelease = true, assets = { asset } },
        { tag_name = "server-v2.0.0", assets = { asset } },
        { tag_name = "kobo-v1.9.0", assets = { { name = "unrelated.koplugin.zip", state = "uploaded" } } },
        { tag_name = "kobo-v1.1.0", assets = { asset } },
    })
    local realRequest = http.request
    local content = zip
    http.request = function(options)
        if options.url:find("api.github.com", 1, true) then
            assert(options.url:find("https://api.github.com/repos/DitisKees/KoboLogicPuzzles/releases", 1, true) == 1)
            assert(options.headers.authorization == "Bearer github_pat_test")
            if options.url:match("/assets/42$") then
                return 1, 302, { location = "https://release-assets.githubusercontent.com/path?signature=test" }
            end
            assert(options.sink(releases))
        else
            assert(options.url == "https://release-assets.githubusercontent.com/path?signature=test")
            assert(not options.headers.authorization)
            assert(options.sink(content))
        end
        return 1, 200, {}
    end
    local release = assert(Update.check(installed, store.root, "1.0.0"))
    assert(release.version == "1.1.0" and Update.check(installed, store.root, "1.1.0") == false)
    assert(Update.download(installed, store.root, release) == zip)
    content = string.rep("0", #zip)
    local badDownload, downloadError = Update.download(installed, store.root, release)
    assert(not badDownload and downloadError:find("checksum"))
    http.request = realRequest

    assert(not UpdateArchive.install(installed, archive("kobologicpuzzles.koplugin/../unexpected"), "1.1.0"))
    assert(not UpdateArchive.install(installed, archive("unrelated.koplugin/extra.lua"), "1.1.0"))
    assert(not UpdateArchive.install(installed, zip, "1.2.0"))
    assert(read(installed .. "/main.lua") == "return 'old'" and not lfs.attributes(installed .. ".previous"))
    assert(UpdateArchive.install(installed, zip, release.version))
    assert(read(installed .. "/main.lua") == "return 'new'")
    assert(read(installed .. ".previous/main.lua") == "return 'old'")
    assert(read(installed .. "/kobologicpuzzles/extra.lua") == "return true")
    local rename = os.rename
    os.rename = function(from, to)
        if to == installed and from:sub(-4) == "/new" then return nil, "simulated storage error" end
        return rename(from, to)
    end
    local installedAgain = UpdateArchive.install(installed, zip, release.version)
    os.rename = rename
    assert(not installedAgain and read(installed .. "/main.lua") == "return 'new'")
    assert(read(installed .. ".previous/main.lua") == "return 'old'")
    store = assert(Store.open(store.root))
    assert(store.settings.server == "http://example.test:8080" and store.records[1].marks == "#x...."
        and store.records[1].checkpoint == "#x....")
end

local function testAutosave()
    local Game = require("kobologicpuzzles/game")
    local time = require("ui/time")
    local store = assert(Store.open(home .. "/autosave"))
    local puzzle = smallPuzzle(1)
    assert(store:download(puzzle) and store:updateSettings({ autosaveMinutes = 3 }))
    local writes = 0
    function store:save(record)
        writes = writes + 1
        return Store.save(self, record)
    end
    local actualNow, now = time.now, time.now()
    time.now = function() return now end
    local function advance(seconds)
        now = now + time.s(seconds)
        UI:_checkTasks()
    end

    local game = Game:new{ board = Board:new(puzzle), record = store.records[1], store = store, onExit = function() end }
    UI:show(game)
    advance(180)
    assert(writes == 0 and not game.autosaveTask)
    game:changed(game.board:restoreCheckpoint("#....."))
    game:onButton("undo")
    advance(180)
    assert(writes == 0 and not store.records[1].marks)

    game:changed(game.board:restoreCheckpoint("#....."))
    advance(90)
    game:changed(game.board:restoreCheckpoint("#x...."))
    advance(89)
    assert(writes == 0)
    advance(1)
    assert(writes == 1 and store.records[1].marks == "#x...." and not game.autosaveTask)

    game:onButton("plus")
    game:onButton("minus")
    advance(180)
    assert(writes == 1 and not game.autosaveTask)
    game:changed(game.board:restoreCheckpoint("#.x..."))
    local layout = game.layout
    local start = Geom:new{ x = layout.gridX + 5, y = layout.gridY + layout.cell + 5 }
    local finish = Geom:new{ x = start.x + layout.cell, y = start.y }
    game:onPan(nil, { start_pos = start, pos = finish })
    assert(game.motion and game.board.stroke)
    advance(180)
    assert(writes == 1)
    game:onPanRelease(nil, { pos = finish })
    advance(1)
    assert(writes == 2 and store.records[1].marks == game.board:marks())

    game:onButton("plus")
    assert(writes == 2)
    game:onClose()
    advance(180)
    time.now = actualNow
    assert(writes == 3 and not game.autosaveTask and not UI:isWidgetShown(game))
    assert(assert(Store.open(store.root)).records[1].zoom == game.zoom)
end

local function testSuspendResume()
    local Game = require("kobologicpuzzles/game")
    local Event = require("ui/event")
    local Screensaver = require("ui/screensaver")
    local ScreenSaverWidget = require("ui/widget/screensaverwidget")
    local Widget = require("ui/widget/widget")
    local time = require("ui/time")
    local store = assert(Store.open(home .. "/suspend"))
    local actualNow, now = time.now, time.now()
    time.now = function() return now end
    local interval = 60 * store.settings.autosaveMinutes
    local function showGame(puzzle, marks)
        assert(store:download(puzzle))
        local board = Board:new(puzzle, marks)
        assert(store:saveGame(board, { row = 1, column = 1, zoom = 2 }, marks ~= nil))
        local game = Game:new{ board = board, record = store.records[puzzle.id], store = store,
            onExit = function() end }
        UI:show(game)
        return game
    end
    local function showScreensaver()
        local saver = ScreenSaverWidget:new{ widget = Widget:new{ dimen = Geom:new{} }, modal = true,
            covers_fullscreen = true }
        Screensaver.screensaver_widget = saver
        device.screen_saver_mode = true
        UI:show(saver)
        UI:forceRePaint()
        return saver
    end
    local function advanceUI(seconds)
        now = now + time.s(seconds or 0)
        for _ = 1, 3 do
            UI:_checkTasks()
            UI:forceRePaint()
        end
    end
    local function point(x, y) return Geom:new{ x = x, y = y, w = 0, h = 0 } end
    local game = showGame(smallPuzzle(1), "#x#x..")
    local layout = game.layout
    local start = point(layout.gridX + layout.cell + 5, layout.gridY + layout.cell + 5)
    local finish = point(start.x + layout.cell, start.y)
    game:onGesture{ ges = "pan", start_pos = start, pos = finish }
    assert(game.motion and game.board.stroke)
    local saver = showScreensaver()
    device:_beforeSuspend()
    assert(UI:getTopmostVisibleWidget() == saver, "A puzzle dialog covered the screensaver during suspend")
    assert(store.records[1].marks == "#x#x..", "Suspend saved the interrupted stroke synchronously")
    assert(not game.motion and not game.board.stroke and game.board:isComplete())
    device:_afterResume()
    assert(UI:getTopmostVisibleWidget() == saver and store.records[1].marks == "#x#x..")
    local undo = { ges = "tap", pos = point(game.buttons.undo.x + 5, game.buttons.undo.y + 5) }
    game:onGesture(undo)
    assert(game.board:isComplete())
    advanceUI()
    assert(UI:getTopmostVisibleWidget() == saver and not store.records[1].completed)
    UI:sendEvent(Event:new("Gesture", undo))
    UI:forceRePaint()
    assert(UI:getTopmostVisibleWidget() == game and not device.screen_saver_mode)
    advanceUI(interval)
    assert(assert(Store.open(store.root)).records[1].marks == "#x#x##")
    UI:sendEvent(Event:new("Gesture", undo))
    assert(game.board:marks() == "#x#x.." and store.records[1].completed)
    game:onClose()
    assert(not store.records[1].completed)

    game = showGame(squarePuzzle(40))
    layout = game.layout
    start = point(layout.gridX + layout.cell + 5, layout.gridY + 5)
    finish = point(layout.gridX + layout.columns * layout.cell - 1, start.y)
    game:onGesture{ ges = "pan", start_pos = start, pos = finish }
    local edgePan = assert(game.edgePan)
    saver = showScreensaver()
    device:_beforeSuspend()
    assert(not game.motion and not game.edgePan and not UI:unschedule(edgePan))
    edgePan()
    assert(not store.records[40].marks)
    saver:onClose()
    device:_afterResume()
    advanceUI()
    assert(not store.records[40].marks)
    advanceUI(interval)
    assert(game.column == 1 and store.records[40].marks == game.board:marks())
    UI:sendEvent(Event:new("Gesture", { ges = "tap", pos = point(game.buttons.cross.x + 5, game.buttons.cross.y + 5) }))
    assert(game.mode == "cross")

    game:onGesture{ ges = "two_finger_pan", start_pos = start, pos = point(start.x - layout.cell, start.y) }
    assert(game.column == 2 and store.records[40].column == 1)
    game:onGesture{ ges = "two_finger_pan_release", pos = point(start.x - layout.cell, start.y) }
    local pending = assert(game.autosaveTask)
    now = now + time.s(interval)
    device:_beforeSuspend()
    assert(not game.autosaveTask and not UI:unschedule(pending) and store.records[40].column == 1)
    UI:forceRePaint()
    local painted
    function game:paintTo(...)
        painted = true
        Game.paintTo(self, ...)
    end
    device:_afterResume()
    UI:_checkTasks()
    assert(store.records[40].column == 1, "The pending save ran before the wake redraw")
    UI:forceRePaint()
    assert(painted and store.records[40].column == 1)
    device:_beforeSuspend()
    advanceUI()
    assert(store.records[40].column == 1)
    device:_afterResume()
    advanceUI()
    assert(store.records[40].column == 2 and UI:getTopmostVisibleWidget() == game)
    game:onClose()
    time.now = actualNow
end

local function testMoveRedraw()
    local BB = require("ffi/blitbuffer")
    local Game = require("kobologicpuzzles/game")
    local store = assert(Store.open(home .. "/redraw"))
    local puzzle = smallPuzzle(1)
    assert(store:download(puzzle))
    local game = Game:new{ board = Board:new(puzzle), record = store.records[1], store = store,
        onExit = function() end }
    UI:show(game, "full")
    UI:forceRePaint()

    local cellsPainted = 0
    function game:paintCell(...)
        cellsPainted = cellsPainted + 1
        Game.paintCell(self, ...)
    end
    local function verifyRedraw(expected, action)
        UI:forceRePaint()
        assert(cellsPainted == expected, action .. " repainted the wrong number of cells")
        local pixels = BB.tostring(device.screen.bb)
        game.frame = nil
        UI:setDirty(game, "ui")
        UI:forceRePaint()
        assert(BB.tostring(device.screen.bb) == pixels, action .. " differs from a full redraw")
        cellsPainted = 0
    end
    local function point(row, column)
        local l = game.layout
        return Geom:new{ x = l.gridX + (column - 1) * l.cell + 5, y = l.gridY + (row - 1) * l.cell + 5 }
    end
    game:onGesture{ ges = "tap", pos = point(1, 1) }
    assert(game.board:marks() == "#..x..")
    verifyRedraw(2, "Automatic cross")
    game:onGesture{ ges = "tap", pos = point(1, 3) }
    assert(game.board:marks() == "#x#x..")
    verifyRedraw(2, "Selection change and row completion")
    game:onButton("undo")
    verifyRedraw(1, "Undo")
    game:onButton("redo")
    verifyRedraw(1, "Redo")

    game:onButton("cross")
    verifyRedraw(0, "Mode change")
    local start, finish = point(2, 2), point(2, 3)
    game:onGesture{ ges = "pan", start_pos = start, pos = finish }
    verifyRedraw(2, "Drag preview")
    game:onGesture{ ges = "pan_release", pos = finish }
    verifyRedraw(0, "Drag commit after preview")

    local pixels = BB.tostring(device.screen.bb)
    game:onButton("clues")
    UI:forceRePaint()
    UI:close(UI:getTopmostVisibleWidget())
    UI:forceRePaint()
    assert(cellsPainted == 0 and BB.tostring(device.screen.bb) == pixels,
        "Dismissed dialog left pixels on the cached board")
    local canvas = game.buffers.screen
    game:onClose()
    assert(not game.buffers and canvas:getAllocated() == 0)
end

local function homeButton(plugin, id)
    for _, row in ipairs(plugin.home.layout) do
        for _, button in ipairs(row) do
            if button.id == id then return button end
        end
    end
end

local function tapWidget(parent, widget)
    UI:forceRePaint()
    local dimen = widget.dimen
    if parent.cropping_widget and require("util").arrayReferences(parent.cropping_widget, widget) then
        local scroll = parent.cropping_widget
        local crop = scroll:getCropRegion()
        if crop and crop.h then
            local top = dimen.y - crop.y
            local bottom = top + dimen.h - crop.h
            local delta = top < 0 and top or math.max(0, bottom)
            if delta ~= 0 then
                scroll:_scrollBy(0, delta)
                UI:forceRePaint()
                dimen = widget.dimen
            end
        end
    end
    assert(parent:handleEvent(Event:new("Gesture", { ges = "tap", pos = Geom:new{
        x = dimen.x + math.floor(dimen.w / 2), y = dimen.y + math.floor(dimen.h / 2),
    } })))
end

local function testConflictDialog()
    local store = assert(Store.open(home .. "/conflict-dialog"))
    assert(store:download(smallPuzzle(1)))
    local function conflict()
        assert(store:saveGame(Board:new(store.records[1].puzzle, "#x...."),
            { row = 1, column = 1, zoom = 1 }, true))
        assert(store:applyProgress(1, "conflict-test", {
            marks = "x.....", completed = false, revision = string.rep("a", 32),
        }))
        assert(store.records[1].syncConflict and store.records[1].dirty)
    end
    conflict()
    local syncs = 0
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
        sync = function() syncs = syncs + 1 end,
    }
    assert(plugin:showLibrary("nonogram"))
    local function dialog()
        local top = UI:getTopmostVisibleWidget()
        assert(top ~= plugin.library and top.modal and top.title:find("different progress", 1, true))
        assert(top.buttons[1][1].text == "Keep this Kobo’s copy" and top.buttons[2][1].text == "Use server copy")
        assert(not plugin.game)
        return top
    end
    local function tapConflict()
        assert(plugin.library.item_table[3].mandatory == "Sync conflict")
        tapWidget(plugin.library, plugin.library.item_group[3])
        return dialog()
    end
    local choose = tapConflict()
    choose.buttons[3][1].callback()
    assert(UI:getTopmostVisibleWidget() == plugin.library and store.records[1].syncConflict)
    assert(store.records[1].marks == "#x....")

    choose = tapConflict()
    choose.buttons[2][1].callback()
    assert(UI:getTopmostVisibleWidget() == plugin.library and not store.records[1].syncConflict)
    assert(store.records[1].marks == "x....." and not store.records[1].dirty and syncs == 0)

    -- Return to a conflict with a different server revision.
    assert(store:saveGame(Board:new(store.records[1].puzzle, "#x...."),
        { row = 1, column = 1, zoom = 1 }, true))
    assert(store:applyProgress(1, "conflict-test", {
        marks = "xx....", completed = false, revision = string.rep("b", 32),
    }))
    plugin:updateLibrary()
    plugin:downloadAndPlay(1, nil, true)
    choose = dialog()
    choose.buttons[1][1].callback()
    assert(UI:getTopmostVisibleWidget() == plugin.library and not store.records[1].syncConflict)
    assert(store.records[1].marks == "#x...." and store.records[1].dirty and syncs == 1)

    -- Continue uses showGame too; it must not open the board until resolved.
    assert(store:applyProgress(1, "conflict-test", nil))
    plugin.library:onClose()
    plugin:showGame(1)
    choose = UI:getTopmostVisibleWidget()
    assert(choose ~= plugin.library and choose.modal and not plugin.game)
    assert(choose.title:find("no longer a saved copy", 1, true))
    assert(choose.buttons[2][1].text == "Discard local progress")
    choose.buttons[3][1].callback()
    assert(store.records[1].marks == "#x...." and store.records[1].syncConflict)
    choose = UI:getTopmostVisibleWidget()
    assert(choose == plugin.library)
    plugin:showGame(1)
    choose = UI:getTopmostVisibleWidget()
    choose.buttons[1][1].callback()
    assert(store.records[1].marks == "#x...." and store.records[1].dirty and syncs == 2)
    assert(not store.records[1].syncConflict)
    assert(assert(Store.open(store.root)).records[1].marks == "#x....")
    plugin:showGame(1)
    assert(plugin.game and plugin.game.board:marks() == "#x....")
    plugin.game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()
end

local function testFrontlight()
    local Game = require("kobologicpuzzles/game")
    local store = assert(Store.open(home .. "/frontlight"))
    local puzzle = smallPuzzle(1)
    assert(store:download(puzzle))
    local hasFrontlight = device.hasFrontlight
    device.hasFrontlight = function() return false end
    local game = Game:new{ board = Board:new(puzzle), record = store.records[1], store = store, onExit = function() end }
    assert(not game.buttons.frontlight)
    UI:show(game)

    device.hasFrontlight = function() return true end
    game:onSetDimensions()
    local bulb = assert(game.buttons.frontlight)
    assert(bulb.x >= game.buttons.library.x + game.buttons.library.w and bulb.x + bulb.w <= game.buttons.checkpoint.x)
    tapWidget(game, { dimen = bulb })
    local dialog = UI:getTopmostVisibleWidget()
    assert(dialog.name == "FrontLightWidget" and dialog.modal and dialog.fl.max > dialog.fl.min)
    if device:isEmulator() then
        local previous = dialog.fl.cur
        local brightness = previous == 42 and 41 or 42
        dialog:setBrightness(brightness)
        assert(device:getPowerDevice():frontlightIntensity() == brightness)
        dialog:setBrightness(previous)
    end
    UI:forceRePaint()
    dialog:onClose()
    assert(UI:getTopmostVisibleWidget() == game and game.mode == "fill" and not game.autosaveTask)
    game:onClose()
    device.hasFrontlight = hasFrontlight
end

local function testCatalogRecovery()
    local store = assert(Store.open(home .. "/catalog-recovery"))
    assert(store:updateSettings({ server = "http://example.test:8080" }))
    assert(Sync.restore(store, function() return {} end, true) == 0)
    assert(store:download(smallPuzzle(3)))
    local missing, cached, older = wireNonogram(1), wireNonogram(3), wireNonogram(2)
    missing.status, cached.status = "started", "solved"
    older.status = "solved"
    local backups = {
        { puzzle = missing, progress = { schemaVersion = 1, puzzleId = missing.id, marks = "#x....", completed = false } },
        { puzzle = cached, progress = { schemaVersion = 1, puzzleId = cached.id, marks = "#x#x##", completed = true } },
    }
    local fail = true
    local catalogPath = "/puzzles?limit=25&unsolvedFirst=true&game=nonogram&includeCollections=true"
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = store,
        online = function(_, operation)
            operation(function(method, path)
                assert(method == "GET")
                if path == catalogPath then
                    return { puzzles = { missing, cached }, nextBeforeId = cached.id, nextBeforeSolved = true }
                end
                if path == catalogPath .. "&beforeId=" .. cached.id .. "&beforeSolved=true" then
                    return { puzzles = { older } }
                end
                assert(path == "/restore?game=nonogram&includeCollections=true", path)
                if fail then return nil, "Server unavailable." end
                return backups
            end, { nonogram = true, extraCollections = true })
        end,
    }
    plugin:showLibrary("nonogram")
    plugin:browse()
    assert(plugin.catalog.item_table[2].mandatory == "3×2  In progress")
    assert(plugin.catalog.item_table[3].mandatory == "3×2  Solved")
    assert(plugin.catalog.item_table[4].text == "More puzzles")
    assert(store:updateSettings({ hideSolved = true }))
    plugin:browse()
    assert(#plugin.catalog.item_table == 2 and plugin.catalog.item_table[2].mandatory == "3×2  In progress",
        "Hidden solved catalog entries must not lead into the solved-only tail")
    assert(store:updateSettings({ hideSolved = false }))
    plugin:browse()
    plugin.catalog.item_table[4].callback()
    assert(plugin.catalog.item_table[2].mandatory == "3×2  Solved")
    assert(plugin.catalog.item_table[3].text == "Back to newest puzzles")
    plugin.catalog.item_table[3].callback()
    plugin.catalog.item_table[2].callback()
    assert(not plugin.game and not store.records[1])
    assert(UI:getTopmostVisibleWidget().text == "Server unavailable.")
    UI:close(UI:getTopmostVisibleWidget())
    fail = false
    plugin.catalog.item_table[2].callback()
    assert(plugin.game.board:marks() == "#x...." and not store.records[3].marks)
    plugin.game:onClose()
    plugin:browse()
    plugin.catalog.item_table[3].callback()
    assert(plugin.game.board:isComplete() and plugin.game.board:marks() == "#x#x##")
    plugin.game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()
    store = assert(Store.open(store.root))
    assert(store.records[1].marks == "#x...." and store.records[3].completed)
end

local function testHomeUI()
    local root = home .. "/home-ui"
    local store = assert(Store.open(root))
    local nonogram = smallPuzzle(1)
    local fill = assert(Puzzle.fromWire(wireFillAPix(1)))
    local hashi = hashiSquare("c")
    assert(store:restore(nonogram, { marks = "#.....", completed = false }))
    assert(store:restore(fill, { marks = "#.....", completed = false }))
    assert(store:updateSettings({ target = 0, hashiTarget = 1, fillAPixTarget = 0 }))
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = store,
    }
    plugin:showHome()
    assert(plugin.home.resume.puzzle.id == nonogram.id)
    tapWidget(plugin.home, homeButton(plugin, "fill-a-pix"))
    plugin.library.item_table[3].callback()
    assert(plugin.game.board:marks() == "#.....")
    local library = plugin.library
    plugin.game:onClose()
    assert(plugin.library == library and UI:getTopmostVisibleWidget() == library)
    tapWidget(library, library.title_bar.left_button)
    assert(not plugin.library and plugin.home.resume.puzzle.id == fill.id)
    plugin.home:onClose()

    plugin.store = assert(Store.open(root))
    assert(plugin.store:updateSettings({ lastGame = "nonogram" }))
    plugin:showHome()
    assert(plugin.store:updateSettings({ server = "http://example.test:8080" }))
    local network = require("ui/network/manager")
    local originalOnline, originalRequest = network.runWhenConnected, API.request
    network.runWhenConnected = function(_, callback) callback() end
    local stages = {}
    API.request = function(_, method, path, payload, message)
        assert(plugin.busy and plugin.home.syncStatus == message)
        assert(homeButton(plugin, "sync").text == "Syncing…" and not homeButton(plugin, "sync").enabled)
        assert(plugin.home.titleBar.subtitle_widget.text == message)
        stages[#stages + 1] = message
        -- Another sync activation must not issue requests while the first is in progress.
        plugin:sync()
        if path == "/capabilities" then
            device.screen.bb:writePNG(home .. "/home-syncing.png")
            return { apiVersion = 2, schemaVersion = 1, games = { "nonogram", "hashi", "fill-a-pix" } }
        end
        if method == "GET" and path == "/restore" then return {} end
        if method == "GET" and path:match("^/puzzles/metadata%?") then return {} end
        assert(method == "POST" and path == "/offline-queue" and payload.game == "hashi")
        return { puzzles = { hashi }, remaining = 0 }
    end
    tapWidget(plugin.home, homeButton(plugin, "sync"))
    assert(UI:getTopmostVisibleWidget().text == "Sync complete\n0 backed up · 0 restored · 1 downloaded")
    UI:close(UI:getTopmostVisibleWidget())
    assert(#stages == 4 and stages[1] == "Checking puzzle server…" and stages[3] == "Downloading Hashi puzzles…"
        and stages[4]:find("Updating puzzle metadata… (", 1, true))
    local function assertSyncIdle()
        assert(not plugin.busy and not plugin.home.syncStatus and homeButton(plugin, "sync").enabled)
        assert(homeButton(plugin, "sync").text == "Sync now" and plugin.home.titleBar.subtitle_widget.text == plugin.home.backup)
    end
    assertSyncIdle()
    for _, failure in ipairs({ "Request cancelled.", "Could not reach the server.", "exception" }) do
        API.request = function()
            assert(plugin.home.syncStatus == "Checking puzzle server…")
            if failure == "exception" then error("Simulated sync error") end
            return nil, failure
        end
        tapWidget(plugin.home, homeButton(plugin, "sync"))
        assertSyncIdle()
        assert(UI:getTopmostVisibleWidget().text == (failure == "exception" and "The operation could not finish. Please try again." or failure))
        UI:close(UI:getTopmostVisibleWidget())
    end
    network.runWhenConnected, API.request = originalOnline, originalRequest
    assert(plugin.home.counts.hashi == 1 and plugin.home.resume.puzzle.id == fill.id)
    UI:forceRePaint()
    local nonogramButton, hashiButton = homeButton(plugin, "nonogram"), homeButton(plugin, "hashi")
    assert(nonogramButton.dimen.x == hashiButton.dimen.x and nonogramButton.dimen.y < hashiButton.dimen.y)
    local screen = device.screen
    screen.bb:writePNG(home .. "/home-portrait.png")

    local rotation = screen:getRotationMode()
    screen:setRotationMode(screen.DEVICE_ROTATED_CLOCKWISE)
    plugin.home:handleEvent(Event:new("ScreenResize", screen:getSize()))
    UI:forceRePaint()
    nonogramButton, hashiButton = homeButton(plugin, "nonogram"), homeButton(plugin, "hashi")
    assert(nonogramButton.dimen.x < hashiButton.dimen.x and nonogramButton.dimen.y == hashiButton.dimen.y)
    assert(homeButton(plugin, "logicgrid"), "Logic Grid must be available on the home screen")
    screen.bb:writePNG(home .. "/home-landscape.png")

    -- Scroll only the game list; all three actions stay in the same place and remain tappable.
    local function checkPinnedHeader()
        UI:forceRePaint()
        local scroll = plugin.home.cropping_widget
        local fixed = { "sync", "settings", "continue" }
        local positions = {}
        local crop = scroll:getCropRegion()
        for _, id in ipairs(fixed) do
            local dimen = homeButton(plugin, id).dimen
            assert(dimen.y + dimen.h <= crop.y)
            positions[id] = dimen:copy()
        end
        assert(plugin.home:handleEvent(Event:new("Gesture", { ges = "swipe", direction = "north",
            distance = crop.h, pos = Geom:new{ x = crop.x + 10, y = crop.y + 10 } })))
        UI:forceRePaint()
        local offset = scroll:getScrolledOffset().y
        assert(offset > 0)
        for _, id in ipairs(fixed) do
            local dimen = homeButton(plugin, id).dimen
            assert(dimen.x == positions[id].x and dimen.y == positions[id].y)
        end
        plugin.home:moveFocusTo(1, 1)
        plugin.home:onFocusMove({ 1, 0 })
        assert(scroll:getScrolledOffset().y == offset, "Moving focus between fixed buttons must not scroll")
        tapWidget(plugin.home, homeButton(plugin, "settings"))
        assert(UI:getTopmostVisibleWidget().title == "Settings")
        UI:close(UI:getTopmostVisibleWidget())
        plugin:updateHome()
        UI:forceRePaint()
        assert(plugin.home.cropping_widget:getScrolledOffset().y == offset)
        screen.bb:writePNG(home .. "/home-scrolled-" .. screen:getRotationMode() .. ".png")
    end
    checkPinnedHeader()
    screen:setRotationMode(rotation)
    plugin.home:handleEvent(Event:new("ScreenResize", screen:getSize()))
    checkPinnedHeader()

    plugin.online = function() error("Continue attempted a network request") end
    tapWidget(plugin.home, homeButton(plugin, "continue"))
    assert(plugin.game.board.puzzle.id == fill.id and plugin.library.title == "Fill-a-Pix library")
    plugin.game:onClose()
    assert(plugin.store:saveGame(FillAPix:new(fill, "#..#.#"), { row = 1, column = 1, zoom = 0 }, true))
    assert(plugin.store.records[fill.id].completed)
    assert(plugin.store:updateSettings({ hideSolved = true }))
    plugin:updateLibrary()
    assert(plugin.library.item_table[3].text == "No unsolved offline puzzles")
    assert(plugin.store.records[fill.id].completed and #plugin.store:list("fill-a-pix") == 1,
        "Hiding solved boards must not remove stored progress")
    plugin.library:onClose()
    assert(not plugin.home.counts["fill-a-pix"] and plugin.home.counts.nonogram == 1)
    assert(plugin.home.resume.puzzle.id == nonogram.id)
    assert(assert(Store.open(root)).settings.hideSolved)
    assert(plugin.store:updateSettings({ hideSolved = false }))
    plugin:updateHome()
    assert(plugin.home.counts["fill-a-pix"] == 1 and plugin:libraryItems("fill-a-pix")[3].mandatory == "3×2  Solved")
    plugin.home:onClose()
    screen:setRotationMode(rotation)
end

local function testGameUI()
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
    }
    local tools = {}
    plugin:addToMainMenu(tools)
    tools.kobologicpuzzles.callback()
    assert(plugin.home and plugin.store and not plugin.library)
    tapWidget(plugin.home, homeButton(plugin, "settings"))
    local settings = UI:getTopmostVisibleWidget()
    assert(settings.title == "Settings")
    local function enterValue(title, value)
        local input
        for widget in UI:topdown_widgets_iter() do
            if widget.title == title then
                input = widget
                break
            end
        end
        assert(input and input:isKeyboardVisible())
        input._input_widget:setText(value)
        input.buttons[1][2].callback()
    end
    local function settingsButton(dialog, label)
        for _, row in ipairs(dialog.buttons) do
            for _, button in ipairs(row) do
                if button.text:sub(1, #label) == label then return button end
            end
        end
        error("Settings button not found: " .. label)
    end
    settingsButton(settings, "Display profile").callback()
    local displayDialog = UI:getTopmostVisibleWidget()
    assert(displayDialog.title:find("Black-and-white e-ink", 1, true))
    settingsButton(displayDialog, "Black-and-white e-ink").callback()
    assert(plugin.store.settings.displayProfile == "mono")
    settingsButton(UI:getTopmostVisibleWidget(), "Display profile").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Automatic").callback()
    assert(plugin.store.settings.displayProfile == "auto")
    settings = UI:getTopmostVisibleWidget()
    settingsButton(settings, "Home server URL").callback()
    enterValue("Home server URL", "http://example.test:8080")
    assert(plugin.store.settings.server == "http://example.test:8080" and UI:getTopmostVisibleWidget() == plugin.home)
    assert(not plugin:saveApiToken(string.rep("a", 64)), "Do not store tokens for HTTP")
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Home server URL").callback()
    enterValue("Home server URL", "https://puzzles.example.test")
    local token = string.rep("a", 64)
    local file = assert(io.open(plugin.store.root .. "/server-token.txt", "wb"))
    file:write(token .. "\n")
    file:close()
    plugin:importApiToken()
    assert(plugin.store:serverCredential().token == token)
    assert(not io.open(plugin.store.root .. "/server-token.txt", "rb"))
    UI:close(UI:getTopmostVisibleWidget())
    -- Re-entering the same HTTPS origin after settings loss preserves
    -- its separate credential. A different origin must still clear it.
    assert(plugin.store:updateSettings({ server = "" }))
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Home server URL").callback()
    for widget in UI:topdown_widgets_iter() do
        if widget.title == "Home server URL" then
            assert(widget:getInputText() == "https://puzzles.example.test")
            break
        end
    end
    enterValue("Home server URL", "https://puzzles.example.test/subpath")
    assert(plugin.store:serverCredential().token == token)
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Home server URL").callback()
    enterValue("Home server URL", "https://other.example.test")
    assert(not plugin.store:serverCredential(), "Origin change must clear credential")
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Home server URL").callback()
    enterValue("Home server URL", "http://example.test:8080")
    assert(plugin.store.settings.clueLimit == Viewport.defaultClueLimit)
    local checked
    plugin.checkPluginUpdate = function() checked = true end
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Update plugin").callback()
    assert(checked and UI:getTopmostVisibleWidget() == plugin.home)
    homeButton(plugin, "settings").callback()
    settingsButton(UI:getTopmostVisibleWidget(), "Autosave interval").callback()
    enterValue("Autosave interval in minutes", "0")
    assert(UI:getTopmostVisibleWidget().text:find("Enter a whole number", 1, true))
    UI:close(UI:getTopmostVisibleWidget())
    enterValue("Autosave interval in minutes", "5")
    assert(assert(Store.open(plugin.store.root)).settings.autosaveMinutes == 5)
    tapWidget(plugin.home, homeButton(plugin, "nonogram"))
    local menu = assert(plugin.library)
    assert(menu.title == "Nonogram library")
    menu:onMenuSelect(menu.item_table[2])
    settings = UI:getTopmostVisibleWidget()
    assert(settings.title == "Nonogram settings")
    settings.buttons[3][1].callback()
    enterValue("Clues shown per row or column", "2")
    assert(assert(Store.open(plugin.store.root)).settings.clueLimit == 2)
    plugin:gameSettings("nonogram")
    settings = UI:getTopmostVisibleWidget()
    assert(settings.buttons[4][1].text:find("Off", 1, true))
    settings.buttons[4][1].callback()
    assert(assert(Store.open(plugin.store.root)).settings.nonogramNumbers)
    local legacyRoot = home .. "/legacy-trivial-lines"
    assert(Store.open(legacyRoot))
    for _, legacy in ipairs({ true, false }) do
        local file = assert(io.open(legacyRoot .. "/settings.json", "wb"))
        assert(file:write(require("json").encode({ format = 1, nonogramAutoTrivial = legacy })))
        assert(file:close())
        assert(assert(Store.open(legacyRoot)).settings.nonogramAutoTrivial == (legacy and "every_move" or "off"))
    end
    for _, mode in ipairs({
        {"At puzzle start", "start"}, {"After every move", "every_move"}, {"Off", "off"},
    }) do
        settingsButton(UI:getTopmostVisibleWidget(), "Auto fill trivial lines").callback()
        assert(UI:getTopmostVisibleWidget().title == "Auto fill trivial lines")
        settingsButton(UI:getTopmostVisibleWidget(), mode[1]).callback()
        assert(assert(Store.open(plugin.store.root)).settings.nonogramAutoTrivial == mode[2])
    end
    UI:close(UI:getTopmostVisibleWidget())
    plugin:gameSettings("fill-a-pix")
    for _, option in ipairs({
        {"Auto cross zeros", "fillAutoZeros"}, {"Auto fill full neighborhoods", "fillAutoMax"},
        {"Auto cross matched clues", "fillAutoMatched"},
    }) do
        settingsButton(UI:getTopmostVisibleWidget(), option[1]).callback()
        assert(assert(Store.open(plugin.store.root)).settings[option[2]])
        settingsButton(UI:getTopmostVisibleWidget(), option[1]).callback()
        assert(not assert(Store.open(plugin.store.root)).settings[option[2]])
    end
    UI:close(UI:getTopmostVisibleWidget())
    plugin:gameSettings("logicgrid")
    for _, setting in ipairs(require("kobologicpuzzles/logigramboard").assistSettings) do
        assert(not plugin.store.settings[setting[1]])
        settingsButton(UI:getTopmostVisibleWidget(), setting[2]).callback()
        assert(assert(Store.open(plugin.store.root)).settings[setting[1]])
        settingsButton(UI:getTopmostVisibleWidget(), setting[2]).callback()
        assert(not assert(Store.open(plugin.store.root)).settings[setting[1]])
    end
    UI:close(UI:getTopmostVisibleWidget())

    assert(plugin.store:download(smallPuzzle(1)))
    plugin:showGame(1)
    local game = plugin.game
    local layout = game.layout
    assert(layout.numberGutter == 0)
    local corner = { ges = "tap", pos = Geom:new{ x = layout.gridX + 12, y = layout.gridY + 12 } }
    game:changed(game.board:restoreCheckpoint("..#.##"))
    game:onButton("cycle")
    local undoCount = #game.board.undo
    assert(game:onGesture(corner) and game.board:marks() == "..#.##")
    local queued = assert(game.cycleTap).commit
    assert(game:onGesture(corner) and game.board:marks() == "x.#.##")
    assert(#game.board.undo == undoCount + 1 and not game.cycleTap and not UI:unschedule(queued))
    assert(not game.board:isComplete() and UI:getTopmostVisibleWidget() == game)
    game:onButton("undo")
    assert(game.board:marks() == "..#.##")
    assert(game:onGesture(corner) and game.board:marks() == "..#.##")
    local commit = assert(game.cycleTap).commit
    assert(UI:unschedule(commit))
    commit()
    assert(game.board:isComplete() and game.board:marks() == "#x#x##")
    assert(#game.board.undo == undoCount + 2 and UI:getTopmostVisibleWidget().text == "Puzzle solved")
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("undo")
    game:onButton("undo")
    game:onButton("undo")
    game:onButton("fill")
    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET" and path == "/puzzles/nonogram-webpbn-1?includeSolution=true")
            local puzzle = wireNonogram(1)
            puzzle.solution = "#.#.##"
            return puzzle
        end)
    end
    plugin.game:onButton("check")
    local check = UI:getTopmostVisibleWidget()
    assert(check.text == "No mistakes so far." and plugin.store.records[1].puzzle.solution == "#.#.##")
    UI:close(check)
    plugin.online = nil
    game:onGesture(corner)
    assert(game.board:marks() == "#..x.." and not plugin.store.records[1].marks)
    game:onButton("clues")
    local popup = UI:getTopmostVisibleWidget()
    local popupLines = popup._added_widgets[1].lines
    assert(popupLines[1].label == "Row 1" and popupLines[1].status[1] and not popupLines[1].status[2])
    assert(popupLines[2].label == "Column 1" and popupLines[2].status.complete)
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/clues.png")
    UI:close(popup)
    game:onButton("undo")
    assert(game.board:marks() == "#.....")
    game:onClose()
    plugin:showGame(1)
    assert(plugin.game.board:marks() == "#....." and plugin.game.board.columns[1].complete)
    plugin.game:onClose()

    local solved, unstarted = smallPuzzle(2), smallPuzzle(3)
    solved.title, unstarted.title = "Solved fixture", "Unstarted fixture"
    assert(plugin.store:download(solved))
    assert(plugin.store:download(unstarted))
    assert(plugin.store:saveGame(Board:new(solved, "#x#.##"), { row = 1, column = 1, zoom = 2 }, true))
    plugin:updateLibrary()
    UI:forceRePaint()
    local items = plugin.library.item_table
    assert(items[3].mandatory == "3×2  16%" and plugin.library.item_group[3].thumbnail.preview)
    assert(items[4].mandatory == "3×2  0%" and not plugin.library.item_group[4].thumbnail)
    assert(items[5].mandatory == "3×2  83%  Solved" and plugin.library.item_group[5].thumbnail.preview)
    plugin:settings()
    local hide = UI:getTopmostVisibleWidget()
    assert(settingsButton(hide, "Hide solved puzzles").text == "Hide solved puzzles  ·  Off")
    settingsButton(hide, "Hide solved puzzles").callback()
    assert(assert(Store.open(plugin.store.root)).settings.hideSolved)
    assert(#plugin.library.item_table == 4 and plugin.home.counts.nonogram == 2)
    assert(not plugin:showPuzzle(plugin.store.records[2], "unstarted"))
    assert(plugin:showPuzzle(plugin.store.records[1], "solved"), "Local unfinished progress takes precedence")
    assert(not plugin:showPuzzle(nil, "solved") and plugin:showPuzzle(nil, "started"))
    assert(plugin:showPuzzle({completed = true, marks = "#x#.##", syncConflict = {}}, "solved"),
        "Conflicts must remain visible")
    hide = UI:getTopmostVisibleWidget()
    assert(settingsButton(hide, "Hide solved puzzles").text == "Hide solved puzzles  ·  On")
    settingsButton(hide, "Hide solved puzzles").callback()
    UI:close(UI:getTopmostVisibleWidget())
    assert(not assert(Store.open(plugin.store.root)).settings.hideSolved)
    assert(#plugin.library.item_table == 5 and plugin.home.counts.nonogram == 3)
    assert(plugin.store.records[2].completed and plugin.store.records[2].marks == "#x#.##")
    items = plugin.library.item_table
    local metadata = { difficulty = 3.75, quality = 4.25, solvability = 3 }
    local details = "WebPBN · Difficulty 3.75/5 · Quality 4.25/5 · Moderate lookahead"
    assert(items[3].details:find("Solvability unknown", 1, true))
    assert(plugin.store:saveMetadata(1, metadata))
    plugin:updateLibrary()
    assert(plugin.library.item_table[3].details == details)
    local libraryRow = plugin.library.item_group[3]
    local libraryLines = libraryRow._underline_container[1][1][3]
    assert(libraryLines[2].text == details and not libraryLines[2]:isTruncated())
    assert(libraryLines:getSize().h <= libraryRow.dimen.h)

    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET")
            if path == "/restore" then return {} end
            assert(path == "/puzzles?limit=25&unsolvedFirst=true&game=nonogram")
            local puzzle = wireNonogram(1)
            puzzle.metadata = metadata
            return { puzzles = { puzzle } }
        end, { nonogram = true })
    end
    plugin:browse()
    UI:forceRePaint()
    local catalogRow = plugin.catalog.item_group[2]
    local catalogLines = catalogRow._underline_container[1][1]
    assert(catalogRow.entry.mandatory == "3×2  In progress")
    assert(catalogLines[2].text == details and not catalogLines[2]:isTruncated())
    assert(catalogLines:getSize().h <= catalogRow.dimen.h)
    device.screen.bb:writePNG(home .. "/catalog.png")
    tapWidget(plugin.catalog, plugin.catalog.title_bar.left_button)
    assert(not plugin.catalog and UI:getTopmostVisibleWidget() == menu)
    plugin.online = nil
    for _, size in ipairs({ 40, 80 }) do
        assert(plugin.store:download(squarePuzzle(size)))
        plugin:updateLibrary()
        for _, item in ipairs(plugin.library.item_table) do
            if item.text == size .. "×" .. size .. " viewport check" then
                plugin.library:onMenuSelect(item)
                break
            end
        end
        local game = assert(plugin.game)
        assert(game.board.width == size)
        local layout = game.layout
        assert(layout.numberGutter > 0)
        local function point(x, y) return Geom:new{ x = x, y = y, w = 0, h = 0 } end
        local function tap(x, y) assert(game:onGesture({ ges = "tap", pos = point(x, y) })) end
        local start = point(layout.gridX + 12, layout.gridY + 13)
        local finish = point(layout.gridX + 3 * layout.cell + 12, layout.gridY + 13)
        game:onGesture{ ges = "pan", start_pos = start, pos = finish }
        game:onGesture{ ges = "swipe", pos = start, end_pos = finish }
        assert(game.board:marks():sub(1, 4) == "####" and #game.board.undo == 1)
        local cross = game.buttons.cross
        tap(cross.x + 10, cross.y + 10)
        tap(layout.gridX + 12, layout.gridY + layout.cell + 13)
        assert(game.board:get(2, 1) == "x")
        if size == 40 then
            local original = game.board:marks()
            game:onButton("checkpoint")
            local checkpoint = UI:getTopmostVisibleWidget()
            assert(checkpoint.buttons[2][1].enabled == false)
            checkpoint.buttons[1][1].callback()
            UI:close(UI:getTopmostVisibleWidget())
            assert(assert(Store.open(plugin.store.root)).records[size].checkpoint == original)

            local edgeStart = point(layout.gridX + layout.cell + 12, layout.gridY + 2 * layout.cell + 12)
            local edge = point(edgeStart.x, layout.gridY + layout.cell * layout.rows - 1)
            game:onGesture{ ges = "pan", start_pos = edgeStart, pos = edge }
            for expectedRow = 2, 3 do
                local scheduled = assert(game.edgePan)
                assert(UI:unschedule(scheduled))
                scheduled()
                assert(game.row == expectedRow and game.board:get(expectedRow + layout.rows - 1, 2) == "x")
            end
            local pending = game.edgePan
            game:onGesture{ ges = "pan_release", pos = edge }
            assert(not game.edgePan and (not pending or not UI:unschedule(pending)))
            local guessed = game.board:marks()
            assert(guessed ~= original and #game.board.undo == 3)
            game:onButton("checkpoint")
            checkpoint = UI:getTopmostVisibleWidget()
            assert(checkpoint.buttons[2][1].enabled)
            checkpoint.buttons[2][1].callback()
            assert(game.board:marks() == original)
            game:onButton("undo")
            assert(game.board:marks() == guessed)
            game:onButton("redo")
            assert(game.board:marks() == original)
            game:moveViewport(1, 1)

            game:onButton("fill")
            local right = layout.gridX + layout.columns * layout.cell
            local fillStart = point(right - layout.cell + 4, layout.gridY + 12)
            local fillEdge = point(right - 1, fillStart.y)
            game:onGesture{ ges = "pan", start_pos = fillStart, pos = fillEdge }
            local scheduled = assert(game.edgePan)
            assert(UI:unschedule(scheduled))
            scheduled()
            game:onGesture{ ges = "pan_release", pos = fillEdge }
            assert(game.column == 2 and game.board:get(1, layout.columns + 1) == "#")
            game:onButton("undo")
            assert(game.board:marks() == original)
            game:moveViewport(1, 1)
            game:onButton("cross")

            local panStart = point(layout.gridX + 5 * layout.cell, layout.gridY + 2 * layout.cell)
            local panEnd = point(panStart.x - 3 * layout.cell, panStart.y)
            game:onGesture{ ges = "pan", start_pos = panStart, pos = panEnd }
            assert(game.board:marks() ~= original)
            game:onGesture{ ges = "two_finger_pan", start_pos = panStart, pos = panEnd }
            assert(game.column == 4 and game.mode == "cross" and game.board:marks() == original)
            game:onGesture{ ges = "two_finger_pan_release", pos = panEnd }
            assert(not game.motion and game.autosaveTask)
            game:moveViewport(1, 1)
            game:onGesture{ ges = "two_finger_swipe", pos = panStart, end_pos = panEnd }
            assert(game.column == 4 and game.board:marks() == original)
            game:moveViewport(1, 1)

            local cycle = game.buttons.cycle
            tap(cycle.x + 10, cycle.y + 10)
            local cycleStart = point(layout.gridX + 2 * layout.cell + 12, layout.gridY + 2 * layout.cell + 12)
            for _, mark in ipairs({ "#", "x", "." }) do
                tap(cycleStart.x, cycleStart.y)
                local commit = assert(game.cycleTap).commit
                assert(UI:unschedule(commit))
                commit()
                assert(game.board:get(3, 3) == mark)
            end
            local cycleEnd = point(cycleStart.x + 2 * layout.cell, cycleStart.y)
            game:onGesture{ ges = "pan", start_pos = cycleStart, pos = cycleEnd }
            game:onGesture{ ges = "pan_release", pos = cycleEnd }
            assert(game.board:marks():sub(83, 85) == "###")
            game:onButton("undo")
            assert(game.board:marks() == original)
        end
        UI:forceRePaint()
        local right = layout.gridX + layout.columns * layout.cell
        local bottom = layout.gridY + layout.rows * layout.cell
        local screen = device.screen.bb
        local function hasLabel(left, top, width, height)
            for y = top, top + height - 1 do
                for x = left, left + width - 1 do
                    if screen:getPixel(x, y):getColor8().a < 0xC0 then return true end
                end
            end
        end
        assert(hasLabel(right + 2, layout.gridY + 4 * layout.cell, layout.numberGutter - 1, layout.cell))
        assert(hasLabel(layout.gridX + 4 * layout.cell, bottom + 2, layout.cell, layout.numberGutter - 1))
        device.screen.bb:writePNG(home .. "/grid-" .. size .. ".png")
        local pan = game.buttons.pan
        tap(pan.x + 10, pan.y + 10)
        local panStart = point(layout.gridX + 5 * layout.cell, layout.gridY + 13)
        local panEnd = point(layout.gridX + 2 * layout.cell, layout.gridY + 13)
        game:onGesture{ ges = "pan", start_pos = panStart, pos = panEnd }
        game:onGesture{ ges = "swipe", pos = panStart, end_pos = panEnd }
        assert(game.column == 4 and game.board:marks():sub(1, 4) == "####")
        local overview = game.buttons.overview
        tap(overview.x + 10, overview.y + 10)
        assert(game.overview)
        UI:forceRePaint()
        local x, y, cell = layout:overview()
        tap(x + (size - 5) * cell, y + (size - 5) * cell)
        assert(not game.overview and game.row > 1 and game.column > 1)
        game:onClose()
        assert(not plugin.game and plugin.library)
    end
    local reopened = assert(Store.open(plugin.store.root))
    local restored = reopened.records[80]
    assert(restored.marks:sub(1, 4) == "####" and restored.marks:sub(81, 81) == "x")
    assert(restored.row > 1 and restored.column > 1 and restored.zoom == 2)
    plugin:showGame(80)
    local game = plugin.game
    assert(game.layout.cell == math.floor(29 * game.layout.scale))
    assert(game.layout.leftSlots == 3 and game.layout.leftEllipsis)
    assert(game.layout.topSlots == 3 and game.layout.topEllipsis)

    -- Reveal hidden clues with both single-finger Pan and two-finger panning.
    local original = game.board:marks()
    game:moveViewport(1, 3)
    game:onButton("pan")
    local normal = game.layout
    local function point(x, y) return Geom:new{ x = x, y = y, w = 0, h = 0 } end
    local start = point(normal.gridX + 5, normal.gridY + 5)
    local finish = point(start.x + 4 * normal.cell, start.y)
    game:onGesture{ ges = "pan", start_pos = start, pos = finish }
    game:onGesture{ ges = "pan_release", pos = finish }
    assert(game.column == 1 and game.row == 1 and game.layout.leftReveal == 2)
    assert(game.layout.gridX > normal.gridX and game.layout.topSlots == normal.topSlots)
    UI:forceRePaint()
    start = point(game.layout.gridX + 5, game.layout.gridY + 5)
    finish = point(start.x, start.y + 2 * normal.cell)
    game:onGesture{ ges = "two_finger_pan", start_pos = start, pos = finish }
    game:onGesture{ ges = "two_finger_pan_release", pos = finish }
    assert(game.layout.leftReveal == 2 and game.layout.topReveal == 2 and game.layout.gridY > normal.gridY)
    UI:forceRePaint()
    local BB = require("ffi/blitbuffer")
    local pixels = BB.tostring(device.screen.bb)
    game.frame = nil
    UI:setDirty(game, "ui")
    UI:forceRePaint()
    assert(BB.tostring(device.screen.bb) == pixels, "Expanded clues differ from a full redraw")
    start = point(game.layout.gridX + 5, game.layout.gridY + 5)
    finish = point(start.x - 3 * normal.cell, start.y - 3 * normal.cell)
    game:onGesture{ ges = "two_finger_pan", start_pos = start, pos = finish }
    game:onGesture{ ges = "two_finger_pan_release", pos = finish }
    assert(game.layout.leftReveal == 0 and game.layout.topReveal == 0 and game.row == 2 and game.column == 2)
    assert(game.layout.gridX == normal.gridX and game.layout.gridY == normal.gridY and game.board:marks() == original)
    for zoom = 1, Viewport.minZoom, -1 do
        local before = game.layout.cell
        game:onButton("minus")
        assert(game.zoom == zoom and game.layout.cell < before)
    end
    game:onButton("minus")
    assert(game.zoom == Viewport.minZoom)
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/zoomed-out.png")
    game:onClose()
    plugin:showGame(80)
    assert(plugin.game.zoom == Viewport.minZoom)
    plugin.game:onClose()
    UI:forceRePaint()
    assert(plugin.library.item_table[3].mandatory == "80×80  <1%")
    device.screen.bb:writePNG(home .. "/library.png")
    plugin.library:onClose()
    assert(UI:getTopmostVisibleWidget() == plugin.home)
    plugin.home:onClose()
end

local function testHashiGroupContrast()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/hashirender")
    local Font = require("ui/font")
    local cell = 28
    local half = math.floor(cell / 2)
    local span = 5 * cell
    local canvas = BB.new(span, span, BB.TYPE_BB8)
    local region = Geom:new{ x = 0, y = 0, w = span, h = span }
    local board = Hashi:new(hashiSquare("a"), "1xx2")
    local left, right = board.groups[1], board.groups[3]
    assert(left ~= right)
    local mid, far = half + 2 * cell, half + 4 * cell
    local spacing, width = math.floor(cell / 8), math.floor(cell / 14)
    for _, detailed in ipairs({ true, false }) do
        local face = detailed and Font:getFace("cfont", 16) or nil
        local function paint(group)
            Render.paint(canvas, board, 0, 0, cell, region, face, nil, false, group)
        end
        local function bridgeColors(single, double)
            assert(canvas:getPixel(half, mid) == single)
            assert(canvas:getPixel(far - spacing, mid) == double)
            assert(canvas:getPixel(far + spacing - width + 1, mid) == double)
        end
        paint(left)
        bridgeColors(BB.COLOR_BLACK, BB.COLOR_GRAY_D)
        -- Active single bridge spans four pixels, versus two normally.
        assert(canvas:getPixel(half - 1, mid) == BB.COLOR_BLACK)
        assert(canvas:getPixel(half + 2, mid) == BB.COLOR_BLACK)
        assert(canvas:getPixel(half - 2, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(far - spacing - 1, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(mid, half) == BB.COLOR_GRAY_D)
        paint(right)
        bridgeColors(BB.COLOR_GRAY_D, BB.COLOR_BLACK)
        assert(canvas:getPixel(half - 1, mid) == BB.COLOR_WHITE)
        -- Both parallel active strokes widen outwards; their inner gap stays white.
        assert(canvas:getPixel(far - spacing - width, mid) == BB.COLOR_BLACK)
        assert(canvas:getPixel(far + spacing + width, mid) == BB.COLOR_BLACK)
        assert(canvas:getPixel(far - 1, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(far, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(far + 1, mid) == BB.COLOR_WHITE)
        paint(nil)
        bridgeColors(BB.COLOR_BLACK, BB.COLOR_BLACK)
        assert(canvas:getPixel(half - 1, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(far - spacing - 1, mid) == BB.COLOR_WHITE)
        assert(canvas:getPixel(mid, half) == BB.COLOR_BLACK)
    end
    canvas:free()
    -- On a very small overview, even widened double bridges have a white gap.
    local tiny = BB.new(30, 30, BB.TYPE_BB8)
    Render.paint(tiny, board, 0, 0, 6, Geom:new{ x = 0, y = 0, w = 30, h = 30 }, nil, nil, false, right)
    assert(tiny:getPixel(25, 15) == BB.COLOR_BLACK)
    assert(tiny:getPixel(27, 15) == BB.COLOR_WHITE)
    assert(tiny:getPixel(29, 15) == BB.COLOR_BLACK)
    tiny:free()
end

local function testHashiUI()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/hashirender")
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = assert(Store.open(home .. "/hashi-ui")),
    }
    local small = hashiSquare("a")
    small.solution[1] = 2
    small.islands[1].clue, small.islands[2].clue = 3, 3
    local points = {}
    for x = 0, 49, 3 do
        for y = 0, 49, 3 do points[#points + 1] = { x, y } end
    end
    local large = hashiFixture(50, "f", points, function(a, b) return a.y == b.y or a.x == 0 end)
    assert(plugin.store:download(small) and plugin.store:download(smallPuzzle(1)))
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, "hashi"))
    assert(plugin.store.settings.lastGame == "hashi" and plugin.library.item_table[3].text == Puzzle.title(small))
    assert(#plugin.library.item_table == 3 and plugin.library.item_table[3].details == "Generated by Bridges · Hard · Advanced logic")
    assert(plugin.library.item_table[3].mandatory == "20×20  Not started")
    plugin:filterSettings("hashi")
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    saveFilterInput("Grid size", "40-50")
    plugin:filterSettings("hashi")
    UI:getTopmostVisibleWidget().buttons[1][2].callback()
    local checklist = UI:getTopmostVisibleWidget()
    checklist.buttons[2][1].callback()
    checklist.buttons[3][1].callback()
    checklist.buttons[5][3].callback()

    local catalogPath = "/puzzles?limit=25&unsolvedFirst=true&game=hashi&sizeFilter=40-50&difficultyFilter=medium,hard"
    local hashiSummary = { id = large.id, game = "hashi", width = 50, height = 50, metadata = large.metadata }
    local calls = {}
    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET")
            calls[#calls + 1] = path
            if path == "/restore" then return {} end
            if path == catalogPath then return { puzzles = { hashiSummary }, nextBeforeId = large.id } end
            if path == catalogPath .. "&beforeId=" .. large.id then return { puzzles = { hashiSummary } } end
            assert(path == "/puzzles/" .. large.id .. "?includeSolution=true")
            return large
        end, { nonogram = true, hashi = true, advancedFilters = true })
    end
    assert(plugin.store:updateSettings({ server = "http://example.test:8080" }))
    plugin:browse()
    plugin.catalog.item_table[3].callback()
    assert(plugin.catalog.item_table[3].text == "Back to newest puzzles")
    plugin.catalog.item_table[2].callback()
    assert(#calls == 4 and calls[1] == "/restore" and plugin.store.records[large.id])
    local game = assert(plugin.game)
    assert(game.grid.x > game.layout.pad and game.layout.width - game.grid.x - game.grid.w > game.layout.pad)
    local function point(x, y)
        local l = game.layout
        return Geom:new{ x = l.gridX + (x - game.column + 1) * l.cell + math.floor(l.cell / 2),
            y = l.gridY + (y - game.row + 1) * l.cell + math.floor(l.cell / 2) }
    end
    local function tap(x, y) assert(game:onGesture{ ges = "tap", pos = point(x, y) }) end
    UI:forceRePaint()
    local function verifyPatch(action)
        local patchArea = 0
        local paint = Render.paint
        Render.paint = function(bb, board, x, y, cell, region, ...)
            patchArea = patchArea + region.w * region.h
            return paint(bb, board, x, y, cell, region, ...)
        end
        UI:forceRePaint()
        Render.paint = paint
        assert(patchArea > 0 and patchArea < game.grid.w * game.grid.h, action .. " redrew the whole board")
        local pixels = BB.tostring(device.screen.bb)
        game.frame = nil
        UI:setDirty(game, "ui")
        UI:forceRePaint()
        assert(BB.tostring(device.screen.bb) == pixels, action .. " differs from a full redraw")
    end
    tap(0, 0)
    assert(game.selectedIsland == 1 and not plugin.store.records[large.id].marks)
    verifyPatch("Island selection")
    tap(0, 3)
    assert(game.board.states[1] == "1" and not plugin.store.records[large.id].marks)
    verifyPatch("Single bridge")
    local groupMarks = game.board:marks()
    game:onButton("groups")
    tap(0, 0)
    assert(game.mode == "groups" and game.selectedIsland == 1 and game.board.groups[1] == game.board.groups[2])
    tap(0, 3)
    assert(game.selectedIsland == 2 and game.board:marks() == groupMarks)
    UI:forceRePaint()
    game:onButton("bridge")
    tap(0, 0)
    UI:forceRePaint()

    tap(0, 3)
    assert(game.board.states[1] == "2" and game.board.degree[1] == large.islands[1].clue)
    verifyPatch("Double bridge")
    local firstIsland = point(0, 0)
    assert(game.buffers.screen:getPixel(firstIsland.x, firstIsland.y) == BB.COLOR_GRAY_6)
    tap(3, 0)
    assert(game.board.degree[1] > large.islands[1].clue)
    verifyPatch("Overfilled island")
    game:onButton("undo")
    verifyPatch("Undo")
    tap(0, 3)
    assert(game.board.states[1] == ".")
    verifyPatch("Bridge removal")
    game:onButton("noBridge")
    tap(0, 3)
    assert(game.board.states[1] == "x")
    verifyPatch("Explicit no bridge")
    game:changed(game.board:edit(1, 18, "noBridge"))
    UI:forceRePaint()
    local beforeCheck = BB.tostring(device.screen.bb)
    game:moveViewport(30, 30)
    game:onButton("check")
    local check = UI:getTopmostVisibleWidget()
    assert(check.title == "2 marked edges disagree with the solution.")
    assert(check.buttons[1][2].text == "Show error")
    check.buttons[1][2].callback()
    assert(game.checkTarget.edge == 1 and game.row == 1 and game.column == 1)
    UI:forceRePaint()
    assert(BB.tostring(device.screen.bb) ~= beforeCheck)
    game:onButton("undo")
    game:onButton("checkpoint")
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("clear")
    tap(0, 3)
    assert(game.board.states[1] == ".")
    game:onButton("checkpoint")
    UI:getTopmostVisibleWidget().buttons[2][1].callback()
    assert(game.board.states[1] == "x")
    game:onButton("undo")
    assert(game.board.states[1] == ".")
    game:onButton("redo")
    assert(game.board.states[1] == "x")
    game:onButton("restart")
    assert(game.board.states[1] == "x")
    local confirm = UI:getTopmostVisibleWidget()
    confirm.ok_callback()
    UI:close(confirm)
    assert(game.board.states[1] == ".")
    game:onButton("undo")
    assert(game.board.states[1] == "x")
    local marks = game.board:marks()
    local cell = game.layout.cell
    local function offset(pos, dx, dy) return Geom:new{ x = pos.x + dx, y = pos.y + dy } end
    local neighbor = point(0, 3)
    game:onGesture{ ges = "swipe", pos = firstIsland, end_pos = offset(firstIsland, 0, -cell) }
    assert(game.row == 1 and game.column == 1 and game.board:marks() == marks)
    local nearIsland = offset(firstIsland, -math.floor(cell * 0.75), 0)
    assert(nearIsland.x < game.grid.x)
    local shortSouth = offset(nearIsland, math.floor(cell / 3), cell)
    game:onGesture{ ges = "pan", start_pos = nearIsland, pos = shortSouth }
    assert(game.row == 1 and game.column == 1 and game.board:marks() == marks)
    game:onGesture{ ges = "pan_release", pos = shortSouth }
    assert(game.board.states[1] == "1")
    game:onGesture{ ges = "swipe", pos = neighbor, end_pos = offset(neighbor, 0, -cell) }
    assert(game.board.states[1] == "2")
    game:onGesture{ ges = "multiswipe", pos = firstIsland, end_pos = point(0, 6) }
    assert(game.board.states[1] == ".")
    for _, mark in ipairs({ "2", "1", "x" }) do
        game:onButton("undo")
        assert(game.board.states[1] == mark)
    end

    -- KOReader can classify small movements as taps or hold releases.
    local short = device.screen:scaleByDPI(12)
    game:onGesture{ ges = "touch", pos = firstIsland }
    game:onGesture{ ges = "tap", pos = offset(firstIsland, 1, 0) }
    assert(game.selectedIsland == 1 and game.board:marks() == marks)
    game:onGesture{ ges = "touch", pos = firstIsland }
    game:onGesture{ ges = "tap", pos = offset(firstIsland, short, 0) }
    assert(game.board.states[1] == "x" and game.board.states[2] == "1")
    game:moveViewport(1, 4)
    UI:forceRePaint()
    local westSource = point(3, 0)
    local westEnd = offset(westSource, -cell, 0)
    game:onGesture{ ges = "touch", pos = westSource }
    game:onGesture{ ges = "hold", pos = westSource }
    game:onGesture{ ges = "hold_pan", start_pos = westSource, pos = westEnd }
    game:onGesture{ ges = "hold_release", pos = westEnd }
    assert(game.column == 4 and game.board.states[2] == "2")
    verifyPatch("Bridge to an island outside the view")
    local westClue = assert(game.frame.bridgeClues[3])
    assert(westClue.id == 1 and westClue.status == 0)
    assert(westClue.x + game.bridgeClueRadius < game.grid.x)
    assert(westClue.y - game.bridgeClueRadius > westSource.y)
    local canvas = game.buffers.screen
    assert(canvas:getPixel(game.grid.x - 1, westClue.y) == BB.COLOR_WHITE)
    game:onButton("undo")
    verifyPatch("Off-screen clue status after undo")
    assert(game.frame.bridgeClues[3].status == -1)
    game:moveViewport(30, 30)
    game:onButton("undo")
    assert(game.board:marks() == marks and game.row == 1 and game.column == 1)

    game:changed(game.board:edit(1, 2, "bridge"))
    game:moveViewport(4, 1)
    UI:forceRePaint()
    local northClue = assert(game.frame.bridgeClues[1])
    assert(northClue.id == 1 and northClue.y + game.bridgeClueRadius < game.grid.y)
    assert(northClue.x - game.bridgeClueRadius > point(0, 3).x)
    assert(canvas:getPixel(northClue.x, game.grid.y - 1) == BB.COLOR_WHITE)
    game:onButton("undo")
    verifyPatch("Clearing an off-screen clue beside its bridge")
    assert(not game.frame.bridgeClues[1] and game.board:marks() == marks)
    assert(canvas:getPixel(northClue.x - game.bridgeClueRadius, northClue.y) == BB.COLOR_WHITE)
    game:moveViewport(1, 1)

    -- Dedicated read-only navigation on the dense 50×50 board, even when
    -- the gesture starts directly on (or just beside) a numbered island.
    local undoCount, redoCount = #game.board.undo, #game.board.redo
    game:onButton("groups")
    tap(0, 0)
    assert(game.selectedIsland)
    local pan = assert(game.buttons.pan)
    assert(game:buttonLabel("pan") == "Pan")
    game:onGesture{ ges = "tap", pos = Geom:new{ x = pan.x + math.floor(pan.w / 2), y = pan.y + math.floor(pan.h / 2) } }
    assert(game.mode == "pan" and not game.selectedIsland and not game.allGroups)
    UI:forceRePaint()
    assert(game.frame.buttons.pan == "active")
    tap(0, 0)
    tap(0, 3)
    assert(not game.selectedIsland and game.board:marks() == marks)

    -- Short touch/hold releases may otherwise create a bridge, especially on
    -- smaller cells; this path must be safe too.
    local panStart = point(12, 12)
    game:onGesture{ ges = "touch", pos = panStart }
    game:onGesture{ ges = "tap", pos = offset(panStart, -short, 0) }
    assert(not game.motion and not game.selectedIsland and game.board:marks() == marks)
    game:moveViewport(1, 1)
    panStart = point(12, 12)
    game:onGesture{ ges = "touch", pos = panStart }
    game:onGesture{ ges = "hold", pos = panStart }
    game:onGesture{ ges = "hold_release", pos = offset(panStart, -2 * cell, 0) }
    assert(game.column == 3 and game.board:marks() == marks and not game.motion)

    game:moveViewport(1, 1)
    panStart = point(12, 12)
    local panEnd = point(6, 6)
    game:onGesture{ ges = "pan", start_pos = panStart, pos = panEnd }
    game:onGesture{ ges = "pan_release", pos = panEnd }
    assert(game.row == 7 and game.column == 7 and game.board:marks() == marks)
    assert(game:save() and plugin.store.records[large.id].row == 7 and plugin.store.records[large.id].column == 7)
    game:moveViewport(1, 1)
    -- Start just outside the island's center and use the swipe event path.
    local near = offset(point(12, 12), math.floor(cell / 3), 0)
    game:onGesture{ ges = "swipe", pos = near, end_pos = offset(near, -3 * cell, -3 * cell) }
    assert(game.row == 4 and game.column == 4 and game.board:marks() == marks)
    game:moveViewport(1, 1)
    panStart = point(12, 12)
    panEnd = point(6, 6)
    game:onGesture{ ges = "pan", start_pos = panStart, pos = point(12, 9) }
    game:onGesture{ ges = "two_finger_pan", start_pos = panStart, pos = panEnd }
    game:onGesture{ ges = "two_finger_pan_release", pos = panEnd }
    assert(not game.motion and game.row == 7 and game.column == 7 and game.board:marks() == marks)
    assert(#game.board.undo == undoCount and #game.board.redo == redoCount)
    game:onButton("bridge")
    assert(game.mode == "bridge" and not game.selectedIsland)
    game:moveViewport(1, 1)

    local emptyStart, emptyEnd = point(13, 13), point(7, 7)
    game:onGesture{ ges = "pan", start_pos = emptyStart, pos = emptyEnd }
    game:onGesture{ ges = "pan_release", pos = emptyEnd }
    assert(game.row == 7 and game.column == 7 and game.board:marks() == marks)
    game:moveViewport(1, 1)

    local start, finish = point(12, 12), point(6, 6)
    game:onGesture{ ges = "pan", start_pos = start, pos = point(12, 9) }
    game:onGesture{ ges = "two_finger_pan", start_pos = start, pos = finish }
    game:onGesture{ ges = "two_finger_pan_release", pos = finish }
    assert(not game.motion and game.row == 7 and game.column == 7 and game.board:marks() == marks)
    game:onButton("plus")
    game:onButton("overview")
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/hashi-50-overview.png")
    local x, y, cell = game.layout:overview()
    game:onGesture{ ges = "tap", pos = Geom:new{ x = x + 48 * cell, y = y + 48 * cell } }
    assert(not game.overview and game.row > 7 and game.column > 7)
    local row, column, zoom = game.row, game.column, game.zoom
    game:onClose()
    plugin.store = assert(Store.open(plugin.store.root))
    plugin.online = function() error("Offline play attempted a network request") end
    plugin:showGame(large.id)
    assert(plugin.game.row == row and plugin.game.column == column and plugin.game.zoom == zoom)
    assert(plugin.game.board:marks() == marks and plugin.store.records[large.id].checkpoint == marks)
    plugin.game:onClose()
    UI:forceRePaint()
    assert(plugin.library.item_group[3].thumbnail.preview)
    plugin:showGame(small.id)
    game = assert(plugin.game)
    local function verifyLibraryProgress(expected)
        assert(game:save())
        for _, item in ipairs(plugin:libraryItems()) do
            if item.text == Puzzle.title(small) then
                assert(item.mandatory == "20×20  " .. expected)
                return
            end
        end
        error("The Hashi puzzle is missing from the library")
    end
    tap(0, 0)
    game:onButton("noBridge")
    tap(0, 4)
    verifyLibraryProgress("0%")
    game:onButton("bridge")
    tap(0, 4)
    verifyLibraryProgress("20%")
    tap(0, 4)
    verifyLibraryProgress("40%")
    game:changed(game.board:restoreCheckpoint("222."), true)
    verifyLibraryProgress("100%")
    game:onButton("undo")

    tap(4, 0); tap(4, 4); tap(4, 0); tap(0, 4); tap(4, 4)
    assert(game.board:marks() == "2111" and game.board:isComplete())
    verifyLibraryProgress("Solved")
    UI:close(UI:getTopmostVisibleWidget())
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/hashi-20-solved.png")
    game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()
end

local function testFillAPixUI()
    local BB = require("ffi/blitbuffer")
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = assert(Store.open(home .. "/fillapix-ui")),
    }
    assert(plugin.store:updateSettings({ server = "http://example.test:8080" }))
    local large, small = wireFillAPix(1, 118, 100), wireFillAPix(2)
    large.metadata.solvability = "advanced_logic"
    local onlineCalls = 0
    plugin.online = function(_, operation)
        onlineCalls = onlineCalls + 1
        local games = { nonogram = true, ["fill-a-pix"] = true, advancedFilters = true }
        operation(function(method, path)
            assert(method == "GET")
            if path == "/restore" then return {} end
            if path == "/puzzles?limit=25&unsolvedFirst=true&game=fill-a-pix&widthFilter=101-125" then return { puzzles = { large } } end
            assert(path == "/puzzles/" .. large.id .. "?includeSolution=true")
            return large
        end, games)
    end
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, "fill-a-pix"))
    assert(plugin.store.settings.lastGame == "fill-a-pix" and onlineCalls == 0)
    assert(plugin.library.item_table[3].select_enabled == false)
    plugin.library.item_table[2].callback()
    local settings = UI:getTopmostVisibleWidget()
    assert(settings.buttons[1][1].text:find("(5)", 1, true))
    UI:close(settings)
    plugin:filterSettings("fill-a-pix")
    assert(UI:getTopmostVisibleWidget().buttons[2][1].text:find("Source", 1, true))
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    saveFilterInput("Width", "101-125")
    plugin:browse()
    assert(plugin.catalog.item_table[2].details == "Sample · Fill-a-Pix.net · Advanced logic")
    plugin.catalog.item_table[2].callback()
    local game = assert(plugin.game)
    assert(game.board.width == 118 and game.layout.leftSlots == 0 and game.layout.topSlots == 0)
    game:onButton("plus")
    game:onButton("overview")
    local x, y, cell = game.layout:overview()
    game:onTap(nil, { pos = { x = x + 117 * cell, y = y + 99 * cell } })
    assert(not game.overview and game.column + game.layout.columns - 1 == 118)
    local row, column, zoom = game.row, game.column, game.zoom
    game:onClose()
    plugin.online = function() error("Offline play attempted a network request") end
    plugin:showGame(large.id)
    game = assert(plugin.game)
    assert(game.row == row and game.column == column and game.zoom == zoom)
    game:onClose()

    assert(plugin.store:download(small))
    plugin:showGame(small.id)
    game = assert(plugin.game)
    local function tap(r, c)
        local layout = game.layout
        assert(game:onGesture{ ges = "tap", pos = Geom:new{
            x = layout.gridX + (c - 0.5) * layout.cell, y = layout.gridY + (r - 0.5) * layout.cell,
        } })
    end
    UI:forceRePaint()
    tap(1, 1)
    tap(2, 1)
    UI:forceRePaint()
    assert(game.frame.clueStates[1] == "matched")
    local pixels = BB.tostring(device.screen.bb)
    game.frame = nil
    UI:setDirty(game, "ui")
    UI:forceRePaint()
    assert(BB.tostring(device.screen.bb) == pixels, "Fill-a-Pix changed clue differs from a full redraw")
    game:onHold(nil, { pos = { x = game.layout.gridX + 2, y = game.layout.gridY + 2 } })
    assert(UI:getTopmostVisibleWidget().text:find("2 filled · 2 undecided", 1, true))
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("checkpoint")
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("cross")
    tap(1, 2)
    game:onButton("check")
    assert(UI:getTopmostVisibleWidget().text:find("No conflicts", 1, true))
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("undo")
    assert(game.board:marks() == "#..#..")
    game:onButton("redo")
    assert(game.board:marks() == "#x.#..")
    local l, canvas = game.layout, game.buffers.screen
    local function crossedCluePixel(x, y)
        return canvas:getPixel(l.gridX + l.cell + x, l.gridY + y)
    end
    UI:forceRePaint()
    assert(game.frame.clueStates[2] == "open")
    assert(crossedCluePixel(3, 3) == BB.COLOR_LIGHT_GRAY and crossedCluePixel(l.cell - 3, 3) == BB.COLOR_LIGHT_GRAY)
    local hasBlackNumber = false
    for r = 2, l.cell - 2 do
        for c = 2, l.cell - 2 do
            if crossedCluePixel(c, r) == BB.COLOR_BLACK then hasBlackNumber = true end
        end
    end
    assert(hasBlackNumber, "An open crossed clue should show a black number")
    local function hasCluePixels()
        for r = 2, l.cell - 2 do
            for c = 2, l.cell - 2 do
                if canvas:getPixel(l.gridX + c, l.gridY + r) ~= BB.COLOR_BLACK then return true end
            end
        end
        return false
    end
    tap(2, 2)
    UI:forceRePaint()
    assert(game.frame.clueStates[1] == "satisfied" and not hasCluePixels(),
        "A completed clue in a filled cell should leave a solid black cell")
    game:onButton("undo")
    UI:forceRePaint()
    assert(game.frame.clueStates[1] == "matched" and hasCluePixels(),
        "Undoing an adjacent mark should reveal the clue again")
    game:onButton("checkpoint")
    UI:getTopmostVisibleWidget().buttons[2][1].callback()
    assert(game.board:marks() == "#..#..")
    game:onButton("fill")
    tap(2, 3)
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("restart")
    local confirm = UI:getTopmostVisibleWidget()
    UI:close(confirm)
    confirm.ok_callback()
    assert(game.board:marks() == "......" and not game.board:isComplete())
    game:onButton("undo")
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:changed(game.board:restoreCheckpoint("#xx#x#"))
    UI:forceRePaint()
    assert(game.frame.clueStates[2] == "satisfied")
    for r = 2, l.cell - 2 do
        for c = 2, l.cell - 2 do
            assert(crossedCluePixel(c, r) == game.buffers.cross:getPixel(c, r),
                "A satisfied crossed clue should look like a regular crossed cell")
        end
    end
    -- A conflict must be conspicuous on both filled and unfilled cells.
    local Drawing = require("kobologicpuzzles/drawing")
    local Palette = require("kobologicpuzzles/palette")
    for _,profile in ipairs({"mono","color-eink","color-lcd"}) do
        for _,background in ipairs({BB.COLOR_BLACK,BB.COLOR_WHITE,BB.COLOR_LIGHT_GRAY}) do
            local sample = Drawing.new(40,40,{bufferType=profile=="mono" and BB.TYPE_BB8 or BB.TYPE_BBRGB32})
            sample:fill(background)
            Drawing.errorFrame(sample,1,1,38,38,Palette.get(profile).conflict)
            assert(sample:getPixel(1,20):getColorRGB32():getR()==255)
            assert(sample:getPixel(4,20):getColorRGB32():getR()<200)
            assert(sample:getPixel(20,20):getColorRGB32():getR()==background:getColorRGB32():getR())
            sample:free()
        end
    end
    game:changed(game.board:restoreCheckpoint("######"))
    UI:forceRePaint()
    assert(game.board.conflicts>0 and game:statusText():find("conflicting clue",1,true))
    game:onButton("check")
    local warning=UI:getTopmostVisibleWidget()
    warning.buttons[1][2].callback()
    assert(game.checkTarget and game:statusText():find("Error at row",1,true))
    UI:forceRePaint()
    local target=game.checkTarget.index
    local rr,cc=math.floor((target-1)/game.board.width), (target-1)%game.board.width
    local tx,ty=l.gridX+cc*l.cell,l.gridY+rr*l.cell
    assert(device.screen.bb:getPixel(tx,ty+math.floor(l.cell/2))==BB.COLOR_WHITE)
    game:onButton("undo")
    assert(not game.checkTarget and game.board.conflicts==0)
    UI:close(UI:getTopmostVisibleWidget())
    UI:forceRePaint()
    game:onClose()
    UI:forceRePaint()
    local last = #plugin.library.item_table
    assert(plugin.library.item_table[last].mandatory == "3×2  Solved" and plugin.library.item_group[last].thumbnail.preview)
    plugin.library:onClose()
    plugin.home:onClose()
end

local function testSlitherlinkRendering()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/slitherlinkrender")
    local bb = BB.new(112, 100, BB.TYPE_BB8)
    local board = {
        edgeSize = 40,
        puzzle = {
            vertices = { {x = 10, y = 20}, {x = 70, y = 20},
                {x = 10, y = 40}, {x = 50, y = 80}, {x = 90, y = 10}, {x = 90, y = 70} },
            edges = { {first = 0, second = 1}, {first = 2, second = 3}, {first = 4, second = 5} },
            faces = {},
        },
        state = { ".", ".", "." },
    }
    local function paint()
        -- No clue faces in this fixture, so only a truthy face is needed.
        Render.paint(bb, board, 0, 0, 1, true)
    end
    local function pixel(x, y)
        return bb:getPixel(x, y):getColor8().a
    end
    paint()
    local guide = pixel(20, 20)
    assert(guide <= 0x66 and pixel(20, 19) == guide and pixel(20, 18) == 0xFF,
        "Undecided guides must retain their original two-pixel contrast")
    local diagonal = pixel(20, 50)
    assert(diagonal == guide and pixel(19, 50) == guide,
        "Undecided diagonal guides must retain their original two-pixel contrast")
    board.state = { "x", "x", "#" }
    paint()
    assert(pixel(20, 20) > guide and pixel(20, 20) < 0xFF and pixel(20, 19) == 0xFF,
        "Crossed guides should be lighter and one pixel wide")
    assert(pixel(44, 20) == 0xFF and pixel(44, 24) == 0,
        "Horizontal crosses should interrupt the guide and retain visible arms")
    assert(pixel(34, 60) == 0 and pixel(34, 59) == 0 and pixel(30, 64) == 0
        and pixel(33, 63) == 0xFF,
        "Diagonal crosses should rotate with the edge and have a thick stroke and a clear gap")
    assert(pixel(88, 30) == 0 and pixel(89, 30) == 0 and pixel(90, 30) == 0 and pixel(91, 30) == 0,
        "Walls should be at least four pixels wide at playing scale")
    board.state = { "#", ".", "x" }
    Render.paint(bb, board, 0, 0, 1, nil, true)
    assert(pixel(20, 20) == 0 and pixel(20, 19) == 0xFF and pixel(30, 60) == 0xFF
        and pixel(90, 40) == 0xFF, "Thumbnails should still show only thin walls")
    bb:free()
end

local function testSlitherlinkFulfilledGuides()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/slitherlinkrender")
    local face = require("ui/font"):getFace("cfont", 12)
    local bb = BB.new(112, 100, BB.TYPE_BB8)
    local puzzle = {
        vertices = { {x = 10, y = 20}, {x = 10, y = 60}, {x = 50, y = 20},
            {x = 50, y = 60}, {x = 90, y = 20}, {x = 90, y = 60} },
        edges = { {first = 0, second = 1}, {first = 0, second = 2}, {first = 1, second = 3},
            {first = 2, second = 3}, {first = 2, second = 4}, {first = 3, second = 5},
            {first = 4, second = 5} },
        faces = { {x = 30, y = 40, clue = 1, edges = {0, 1, 2, 3}},
            {x = 70, y = 40, clue = 2, edges = {3, 4, 5, 6}} },
    }
    local board = Slitherlink:new(puzzle, ".......")
    local function paint() Render.paint(bb, board, 0, 0, 1, face) end
    local function pixel(x, y) return bb:getPixel(x, y):getColor8().a end
    paint()
    local guide = pixel(30, 60)
    assert(guide <= 0x66 and pixel(30, 59) == guide)
    board:setMark(2, "#")
    paint()
    local faded = pixel(30, 60)
    assert(faded > guide and faded < 0xFF and pixel(30, 59) == 0xFF,
        "Undecided guides around fulfilled clues must be lighter and thinner")
    assert(pixel(50, 40) == faded and pixel(49, 40) == 0xFF,
        "A guide shared with an unfulfilled clue still must fade")
    assert(pixel(70, 20) == guide and pixel(70, 19) == guide,
        "Unrelated undecided guides must retain their contrast")
    assert(pixel(30, 20) == 0 and board:marks() == ".#.....",
        "Walls and underlying puzzle marks must remain unchanged")
    board:setMark(3, "x")
    paint()
    assert(pixel(30, 60) == 0, "Crosses must remain black around fulfilled clues")
    board:setMark(1, "#")
    paint()
    assert(pixel(50, 40) == guide, "Overfilled clues must not fade remaining guides")
    assert(board:undoStroke())
    paint()
    assert(pixel(50, 40) == faded, "Undo must restore the fulfilled appearance")
    assert(board:undoStroke())
    assert(board:undoStroke())
    paint()
    assert(pixel(50, 40) == guide, "Undo must restore normal guides when a clue is unfulfilled")
    puzzle.faces[2].clue = 0
    paint()
    assert(pixel(70, 20) == faded, "Zero clues also fulfill the fading rule")
    bb:free()
end

local function testRankedConnectionGroups()
    local Labels = require("kobologicpuzzles/grouplabels")
    local Connectivity = require("kobologicpuzzles/connectivity")
    assert(Labels.letter(26) == "Z" and Labels.letter(27) == "AA" and Labels.letter(53) == "BA")

    local board = Hashi:new(hashiSquare("a"), "...1")
    local labels = board:groupLabels()
    assert(labels[board.groups[3]].label == "A" and labels[board.groups[3]].size == 2)
    assert(labels[board.groups[1]].label == "B" and labels[board.groups[2]].label == "C")
    assert(board:groupLabels() == labels)
    assert(board:restoreCheckpoint("...."))
    labels = board:groupLabels()
    assert(labels[board.groups[1]].label == "A" and labels[board.groups[3]].label == "B",
        "Equal-sized islands use reading order, not column-major island IDs")
    assert(board:undoStroke())
    assert(board:groupLabels()[board.groups[3]].label == "A")

    for _, kind in ipairs({"masyu", "yajilin"}) do
        local loop = {width = 4, height = 3, puzzle = {game = kind, clues = {}},
            cells = {"2", "8", ".", ".", ".", ".", ".", ".", "2", "a", "8", "."}}
        local graph = Connectivity.analyze(loop)
        assert(graph.byCell[9].label == "A" and graph.byCell[9].size == 2)
        assert(graph.byCell[1].label == "B" and graph.byCell[1].size == 1)
        loop.cells[10], loop.cells[11] = "8", "."
        graph = Connectivity.analyze(loop)
        assert(graph.byCell[1].label == "A" and graph.byCell[9].label == "B")
    end

    local puzzle = {
        vertices = {{x=0,y=40},{x=0,y=60},{x=20,y=0},{x=20,y=20}},
        edges = {{first=0,second=1},{first=2,second=3}}, faces = {},
    }
    local graph = Slitherlink:new(puzzle, "##"):wallComponents()
    assert(graph.byEdge[2].label == "A" and graph.byEdge[1].label == "B",
        "Equal wall lengths use endpoint reading order rather than edge IDs")
end

local function testSlitherlinkWallComponents()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/slitherlinkrender")
    local puzzle = {
        vertices = { {x = 20, y = 20}, {x = 20, y = 60}, {x = 60, y = 20},
            {x = 60, y = 60}, {x = 100, y = 40} },
        edges = { {first = 0, second = 1}, {first = 0, second = 2}, {first = 1, second = 3},
            {first = 2, second = 3}, {first = 2, second = 4}, {first = 3, second = 4} },
        faces = {},
    }
    local board = Slitherlink:new(puzzle, "#....#")
    local graph = board:wallComponents()
    local a, b = graph.byEdge[1], graph.byEdge[6]
    assert(#graph.components == 2 and a.label == "A" and b.label == "B")
    assert(#a.endpoints == 2 and a.edgeCount == 1 and not a.closed)
    assert(graph == board:wallComponents(), "Unchanged marks must reuse the component cache")
    local bb = BB.new(124, 96, BB.TYPE_BB8)
    local function pixel(x, y) return bb:getPixel(x, y):getColor8().a end
    Render.paint(bb, board, 0, 0, 1, nil, false, {graph = graph, endpointMode = "circles"})
    assert(pixel(20, 20) == 0xFF and pixel(20, 40) == 0 and pixel(100, 40) == 0xFF,
        "Both components should show hollow endpoint circles")
    Render.paint(bb, board, 0, 0, 1, nil, false, {graph = graph, endpointMode = "labels"})
    assert(pixel(20, 40) == 0, "Endpoint labels should preserve wall interiors")
    Render.paint(bb, board, 0, 0, 1, nil, false, {graph = graph, endpointMode = "labels", selected = a})
    assert(pixel(20, 20) == 0xFF and pixel(20, 40) == 0 and pixel(80, 50) > 0
        and pixel(80, 50) < 0xFF, "Tracing should mark selected endpoints and dim other walls")
    Render.paint(bb, board, 0, 0, 1, nil, true, {graph = graph, endpointMode = "circles", selected = a})
    assert(pixel(20, 20) == 0 and pixel(80, 50) == 0, "Thumbnails must ignore tracing overlays")
    bb:free()

    assert(board:restoreCheckpoint("#...##"))
    graph = board:wallComponents()
    assert(graph.byEdge[5].label == "A" and graph.byEdge[1].label == "B")
    assert(graph.byEdge[5].edgeCount == 2 and graph.byEdge[5].anchor == 5)
    assert(board:undoStroke())
    assert(board:wallComponents().byEdge[1].label == "A")
    assert(board:redoStroke())
    assert(board:wallComponents().byEdge[5].label == "A")
    assert(board:undoStroke())

    board:setMark(3, "#")
    graph = board:wallComponents()
    a = graph.byEdge[1]
    assert(#graph.components == 1 and graph.byEdge[6] == a and a.edgeCount == 3 and #a.endpoints == 2)
    board:setMark(4, "#")
    a = board:wallComponents().byEdge[1]
    assert(#a.junctions == 1 and #a.endpoints == 3 and not a.closed)
    board:undoStroke()
    assert(#board:wallComponents().byEdge[1].junctions == 0)
    board:undoStroke()
    assert(#board:wallComponents().components == 2)
    board:redoStroke()
    assert(#board:wallComponents().components == 1)
    board:restoreCheckpoint("####..")
    a = board:wallComponents().byEdge[1]
    assert(a.closed and #a.endpoints == 0 and a.edgeCount == 4)
    board:restoreCheckpoint("......")
    assert(#board:wallComponents().components == 0)
end

local function testSlitherlinkUI()
    local puzzle = {
        id = "slitherlink-" .. string.rep("a", 64), game = "slitherlink", schemaVersion = 1,
        width = 1, height = 2, title = "Polygon fixture",
        metadata = { tiling = "snub-square", source = "test-library", sourceName = "Test Library", faceCount = 2,
            difficulty = "tricky", solvability = "basic_logic" },
        vertices = { {x = 0, y = 0}, {x = 0, y = 40}, {x = 40, y = 0}, {x = 40, y = 40}, {x = 75, y = 20} },
        edges = { {first = 0, second = 1}, {first = 0, second = 2}, {first = 1, second = 3},
            {first = 2, second = 3}, {first = 2, second = 4}, {first = 3, second = 4} },
        faces = { {x = 20, y = 20, clue = 1, edges = { 0, 1, 2, 3 }}, {x = 52, y = 20, clue = 3, edges = { 3, 4, 5 }} },
        solution = "...###",
    }
    assert(Slitherlink.validSolution(puzzle, puzzle.solution) and not Slitherlink.validSolution(puzzle, "####.."))
    local store = assert(Store.open(home .. "/slitherlink-ui"))
    assert(store:updateSettings({ server = "http://example.test:8080", slitherlinkTarget = 0 }))
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } },
        store = store,
    }
    plugin.slitherlinkSources = { ["test-library"] = "Test Library" }
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, "slitherlink"))
    local library = plugin.library
    library.item_table[2].callback()
    UI:getTopmostVisibleWidget().buttons[2][1].callback()
    local filter = UI:getTopmostVisibleWidget()
    assert(filter.buttons[1][2].text == "Source  ·  Any")
    filter.buttons[1][2].callback()
    local source = UI:getTopmostVisibleWidget()
    assert(source.buttons[2][1].text == "Test Library")
    source.buttons[2][1].callback()
    source.buttons[#source.buttons][3].callback()
    assert(store.settings.filters.slitherlink.source == "test-library")
    assert(store:setFilters("slitherlink", { source = "test-library", tiling = "snub-square", difficulty = "tricky", order = "random" }))
    assert(Puzzle.catalogQuery("slitherlink", store.settings.filters.slitherlink) ==
        "game=slitherlink&difficulty=tricky&tiling=snub-square&source=test-library")
    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET")
            if path == "/restore" then return {} end
            local orderedPath = "/puzzles?limit=25&unsolvedFirst=true&game=slitherlink&difficulty=tricky&tiling=snub-square&source=test-library&order=random"
            if path == orderedPath then
                return { puzzles = { puzzle }, nextBeforeId = puzzle.id, nextOrderCursor = "test_cursor" }
            end
            if path == orderedPath .. "&beforeId=" .. puzzle.id .. "&orderCursor=test_cursor" then
                return { puzzles = { puzzle } }
            end
            assert(path == "/puzzles/" .. puzzle.id .. "?includeSolution=true")
            return puzzle
        end, { nonogram = true, slitherlink = true, advancedFilters = true, catalogOrdering = true })
    end
    plugin:browse()
    assert(plugin.catalog.item_table[3].text == "More puzzles")
    assert(plugin.catalog.item_table[4].text == "Shuffle again")
    plugin.catalog.item_table[3].callback()
    assert(plugin.catalog.item_table[3].text == "Shuffle again")
    assert(plugin.catalog.item_table[2].details == "Snub-Square · Tricky · Test Library · Basic logic")
    plugin.catalog.item_table[2].callback()
    local game = assert(plugin.game)
    local function edgeAt(i)
        local edge = puzzle.edges[i]
        local a, b = puzzle.vertices[edge.first + 1], puzzle.vertices[edge.second + 1]
        local x, y, scale = game:graphOrigin(game.overview)
        return Geom:new{ x = game.grid.x + x + (a.x + b.x) * scale / 2,
            y = game.grid.y + y + (a.y + b.y) * scale / 2 }
    end
    local function tapEdge(i)
        assert(game:onGesture{ ges = "tap", pos = edgeAt(i) })
    end
    UI:forceRePaint()
    local guide = edgeAt(5)
    local function guidePixel(dx)
        return device.screen.bb:getPixel(math.floor(guide.x + 0.5) + dx, math.floor(guide.y + 0.5)):getColor8().a
    end
    assert(guidePixel(-1) <= 0x66 and guidePixel(0) <= 0x66, "Diagonal grid guides need a dark two-pixel stroke")
    tapEdge(4)
    tapEdge(5)
    assert(game.board:marks() == "...##.")
    game:onButton("undo")
    assert(game.board:marks() == "...#..")
    game:onButton("redo")
    assert(game.board:marks() == "...##.")
    game:onButton("ends")
    UI:getTopmostVisibleWidget().buttons[3][1].callback()
    assert(store.settings.slitherlinkEndpoints == "labels")
    assert(game:onGesture{ ges = "hold", pos = edgeAt(4) })
    assert(game.mode == "trace" and game:traceComponent().edgeCount == 2)
    assert(game:graphLabel():find("2 open ends", 1, true))
    tapEdge(5)
    assert(game.traceEdge == 5 and game.board:marks() == "...##.")
    UI:forceRePaint()
    game:onButton("overview")
    UI:forceRePaint()
    tapEdge(4)
    assert(game.overview and game.traceEdge == 4 and game.board:marks() == "...##.")
    game:onButton("overview")
    game:onButton("undo")
    assert(game:traceComponent().edgeCount == 1)
    game:onButton("redo")
    assert(game:traceComponent().edgeCount == 2)
    game:onButton("trace")
    assert(game.mode == "draw" and not game.traceEdge and game.board:marks() == "...##.")
    game:onButton("cross")
    tapEdge(1)
    game:onButton("check")
    assert(UI:getTopmostVisibleWidget().text == "No mistakes so far.")
    UI:close(UI:getTopmostVisibleWidget())
    assert(store:saveCheckpoint(game.board))
    game:onButton("draw")
    tapEdge(6)
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/slitherlink-solved.png")
    game:onClose()
    assert(library.item_table[3].mandatory == "2 cells  Solved")
    library:onClose()
    plugin.home:onClose()

    local renamed = assert(Store.open(home .. "/slitherlink-ui"))
    assert(renamed.records[puzzle.id].checkpoint == "x..##.")
    assert(renamed.settings.filters.slitherlink.source == "test-library")
    assert(renamed.settings.slitherlinkEndpoints == "labels")
    local fresh = assert(Store.open(home .. "/slitherlink-restore"))
    assert(Sync.restore(fresh, function(method, path)
        assert(method == "GET" and path == "/restore")
        return { { puzzle = puzzle, progress = {
            puzzleId = puzzle.id, schemaVersion = 1, marks = renamed.records[puzzle.id].marks, completed = true,
        } } }
    end) == 1)
    assert(fresh.records[puzzle.id].completed)
end

local function assertCheck(game, expected, show)
    game:onButton("check")
    local popup = UI:getTopmostVisibleWidget()
    local message = popup.title or popup.text
    assert(message == expected, tostring(message))
    if show then
        assert(popup.buttons[1][2].text == "Show error")
        popup.buttons[1][2].callback()
    else
        UI:close(popup)
    end
end

local function testNurikabe()
    local prefix = "nurikabe-"
    local puzzle = { id = prefix .. string.rep("a", 64), game = "nurikabe", schemaVersion = 1,
        title = "Island fixture", width = 2, height = 2, clues = { 2, 0, 0, 0 }, solution = "xx##",
        metadata = { source = "local", sourceName = "KoboLogicPuzzles", sourceKind = "generated",
            difficulty = "easy", solvability = "basic_logic" } }
    assert(Puzzle.fromWire(puzzle))
    assert(not Nurikabe.validMarks(puzzle, ".###", true))
    assert(not Nurikabe.validMarks(puzzle, "xxxx", true))
    assert(not Nurikabe.validMarks(puzzle, "x###", true))
    assert(Nurikabe.validMarks(puzzle, "xx##", true))
    local white = Nurikabe:new({ width = 2, height = 2, clues = puzzle.clues })
    white:beginStroke(1, 2, "x")
    assert(white:finishStroke() and white:marks() == "xx##" and white:isComplete())
    assert(white:undoStroke() and white:marks() == "x..." and not white:isComplete())
    assert(white:redoStroke() and white:marks() == "xx##" and white:isComplete())
    local island = Nurikabe:new({ width = 3, height = 1, clues = { 2, 0, 0 }, solution = "xx#" }, "x.#")
    local errors, remaining = island:checkSolution()
    assert(errors == 0 and remaining == 1)
    assert(island:restoreCheckpoint("x##") and island:checkSolution() == 1)
    assert(Puzzle.sourceLabel("slitherlink", "loopy", "Loopy") == "Generated by Loopy")
    assert(Puzzle.sourceLabel("hashi") == "Generated by Bridges")

    local large = { id = prefix .. string.rep("b", 64), game = "nurikabe", schemaVersion = 1,
        title = "Large Nurikabe", width = 50, height = 50, clues = {}, metadata = puzzle.metadata }
    local solution = {}
    for row = 1, 50 do
        for col = 1, 50 do
            local index = (row - 1) * 50 + col
            local island = row % 2 == 1 and col % 2 == 1
            large.clues[index] = island and (row == 49 and col == 49 and 2 or 1) or 0
            solution[index] = (island or row == 50 and col == 49) and "x" or "#"
        end
    end
    large.solution = table.concat(solution)
    assert(Puzzle.fromWire(large))
    local legacy = assert(Puzzle.fromWire(puzzle))
    legacy.solution = nil
    local store = assert(Store.open(home .. "/nurikabe-ui"))
    assert(store:updateSettings({ server = "http://example.test:8080", target = 0, nurikabeTarget = 2 }))
    assert(store:setFilters("nurikabe", { source = "local", width = "2-50" }))
    local result = Sync.run(store, function(method, path, payload)
        if path == "/restore" then return {} end
        assert(method == "POST" and path == "/offline-queue" and payload.game == "nurikabe")
        assert(payload.source == "local" and payload.widthFilter == "2-50")
        return { puzzles = { legacy, large }, remaining = 0 }
    end, { nurikabe = true, advancedFilters = true })
    assert(result.added == 2)
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    local function offline() error("Nurikabe offline check attempted a network request") end
    plugin.online = offline
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, "nurikabe"))
    local function tap(game, row, col)
        local l = game.layout
        game:onTap(nil, { pos = { x = l.gridX + (col - game.column + 0.5) * l.cell,
            y = l.gridY + (row - game.row + 0.5) * l.cell } })
    end
    plugin:showGame(large.id)
    local game = assert(plugin.game)
    UI:forceRePaint()
    tap(game, 1, 1)
    assert(game.board.cells[1] == "x" and not store.records[large.id].marks)
    tap(game, 1, 2)
    game:onButton("undo")
    game:onButton("redo")
    assert(game.board.cells[2] == "#")
    game:onButton("groups")
    local before=game.board:marks()
    tap(game,1,2)
    UI:forceRePaint()
    assert(game:activeGroup().kind=="black" and game.board:marks()==before)
    tap(game,1,1)
    UI:forceRePaint()
    assert(game:activeGroup().kind=="white" and game.board:marks()==before)
    game:onButton("groups")
    assert(game.mode=="fill" and not game:activeGroup())
    assertCheck(game, "No mistakes so far.")
    game:onButton("overview")
    UI:forceRePaint()
    assert(game.overview)
    game:onButton("overview")
    game:onButton("plus")
    game:moveViewport(17, 17)
    assert(game.row > 1 and game.column > 1)
    game:onButton("undo")
    assert(game.row == 1 and game.column == 1 and game.board.cells[2] == ".")
    game:onButton("redo")
    game:moveViewport(17, 17)
    game:onClose()
    local reopened = assert(Store.open(home .. "/nurikabe-ui"))
    assert(reopened.records[large.id].marks:sub(1, 2) == "x#")
    assert(reopened.records[large.id].row == 17 and reopened.records[large.id].zoom == 3)

    plugin:showGame(puzzle.id)
    game = assert(plugin.game)
    UI:forceRePaint()
    tap(game, 2, 1)
    assert(not game.board.solution)
    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET" and path == "/puzzles/" .. puzzle.id .. "?includeSolution=true")
            return puzzle
        end)
    end
    assertCheck(game, "No mistakes so far.")
    plugin.online = offline
    local cached = assert(Store.open(store.root)).records[puzzle.id]
    assert(cached.puzzle.solution == puzzle.solution and game.board:marks() == "x.#.")
    game:onButton("cross")
    tap(game, 2, 2)
    assert(game.board.conflicts == 0 and game.board:marks() == "x.#x")
    assertCheck(game, "1 marked cell disagrees with the solution.", true)
    assert(game.checkTarget.index == 4)
    game:onButton("undo")
    game:onButton("fill")
    assert(store:saveCheckpoint(game.board))
    tap(game, 2, 2)
    UI:close(UI:getTopmostVisibleWidget())
    assert(game.board:marks() == "xx##" and game.board:isComplete())
    game:onButton("undo")
    assert(game.board:marks() == "x.#." and not game.board:isComplete())
    game:onButton("redo")
    UI:close(UI:getTopmostVisibleWidget())
    assertCheck(game, "Your grid matches the solution.")
    game:onButton("restart")
    local confirm = UI:getTopmostVisibleWidget()
    UI:close(confirm)
    confirm.ok_callback()
    assert(game.board:marks() == "x..." and not game.board:isComplete())
    game:onButton("undo")
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()

    local fresh = assert(Store.open(home .. "/nurikabe-restore"))
    assert(Sync.restore(fresh, function(method, path)
        assert(method == "GET" and path == "/restore")
        return { { puzzle = puzzle, progress = {
            puzzleId = puzzle.id, schemaVersion = 1, marks = "xx##", completed = true,
        } } }
    end) == 1)
    assert(fresh.records[puzzle.id].completed)
end

local function testGalaxiesRendering()
    local BB = require("ffi/blitbuffer")
    local Render = require("kobologicpuzzles/galaxiesrender")
    local board = Galaxies:new({ width = 8, height = 8, centers = { { x = 3, y = 3, black = true } } })
    local shade = { [10] = true }
    local incremental = BB.new(208, 208, BB.TYPE_BB8)
    local full = BB.new(208, 208, BB.TYPE_BB8)
    local clip = { x = 46, y = 28, w = 54, h = 62 }
    local wall = board:vertical(2, 3)
    local function paint(buffer, dirty)
        Render.paint(buffer, board, 4.5, 5.5, 24, shade, nil, dirty)
    end

    board.state[board:horizontal(2, 2)] = "#"
    paint(full)
    assert(full:getPixel(77, 54) == BB.COLOR_BLACK, "A grid guide covered a wall endpoint")
    assert(full:getPixel(17, 30).a <= 0x88 and full:getPixel(17, 31).a <= 0x88,
        "Unmarked edges need a visible two-pixel guide at the playing scale")
    assert(full:getPixel(34, 30).a - full:getPixel(31, 33).a >= 0x50,
        "Grid guides need contrast inside shaded regions")

    local function checkClipping(inverse)
        incremental:setInverse(inverse)
        full:setInverse(inverse)
        board.state[wall] = "."
        paint(incremental)
        for _, mark in ipairs({ "#", "x", "." }) do
            board.state[wall] = mark
            paint(incremental, clip)
            paint(full)
            assert(BB.tostring(incremental) == BB.tostring(full), "Clipped Galaxies repaint differs for mark " .. mark)
        end
    end

    local useCBB = BB:getUseCBB()
    checkClipping(0)
    BB:enableCBB(false)
    checkClipping(0)
    checkClipping(1)
    BB:enableCBB(useCBB)
    full:setInverse(0)
    shade[10] = false
    board.state[board:vertical(1, 2)] = "#"
    board.state[board:horizontal(2, 1)] = "#"
    Render.paint(full, board, 4.5, 5.5, 24, shade, "overview")
    assert(full:getPixel(53, 42) == BB.COLOR_WHITE and full:getPixel(41, 54) == BB.COLOR_WHITE,
        "Overview should hide outlines on the right and bottom of a closed white region")
    incremental:free()
    full:free()
end

local function testGalaxiesVariantFilter()
    local store = assert(Store.open(home .. "/galaxies-variant"))
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    assert(store:updateSettings({ target = 0, galaxiesTarget = 1 }))
    local function fixture(symbol, picture)
        return { id = "galaxies-" .. string.rep(symbol, 64), game = "galaxies", schemaVersion = 1,
            title = picture and "Picture" or "Classic", width = 3, height = 2, solution = "xxx#x#x",
            centers = {{ x = 1, y = 2, black = picture }, { x = 4, y = 2, black = false }},
            metadata = { picture = picture, source = "janko", sourceName = "Janko", difficulty = "easy", solvability = "basic_logic" } }
    end
    local classic, picture = fixture("c", false), fixture("d", true)
    assert(store:download(classic))
    plugin:filterSettings("galaxies")
    assert(UI:getTopmostVisibleWidget().buttons[1][1].text:find("Puzzle type", 1, true))
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    local checklist = UI:getTopmostVisibleWidget()
    checklist.buttons[1][1].callback() -- Picture
    checklist.buttons[3][3].callback() -- Save
    assert(store.settings.filters.galaxies.variant == "picture")
    store = assert(Store.open(store.root))
    assert(store.settings.filters.galaxies.variant == "picture")
    assert(Puzzle.catalogQuery("galaxies", store.settings.filters.galaxies) == "game=galaxies&variant=picture")
    assert(not Puzzle.filters("tents", { variant = "picture" }).variant)
    assert(not Puzzle.filters("galaxies", { variant = "invalid" }).variant)
    local matches = Puzzle.filterMatcher("galaxies", store.settings.filters.galaxies)
    assert(matches(picture) and not matches(classic))
    assert(Puzzle.filterMatcher("galaxies", { variant = "classic" })(classic))
    assert(not Puzzle.filterMatcher("galaxies", { variant = "classic" })(picture))
    local both = Puzzle.filterMatcher("galaxies", { variant = "picture,classic" })
    assert(both(classic) and both(picture))
    local result, err = Sync.run(store, function(_, path)
        assert(path == "/restore")
        return {}
    end, { galaxies = true, advancedFilters = true })
    assert(result.added == 0 and err == Puzzle.galaxiesVariantFilterMessage)
    local games = assert(API.capabilities(function()
        return { apiVersion = 2, schemaVersion = 1, games = { "nonogram", "galaxies" }, advancedFilters = true, galaxiesVariantFilter = true }
    end))
    assert(games.galaxiesVariantFilter)
    result, err = Sync.run(store, function(_, path, payload)
        if path == "/restore" then return {} end
        assert(path == "/offline-queue" and payload.variant == "picture")
        assert(#payload.cachedUnstartedPuzzleIds == 0 and payload.excludedPuzzleIds[1] == classic.id)
        return { puzzles = { classic }, remaining = 0 }
    end, games)
    assert(result.added == 0 and err:find("invalid puzzle", 1, true))
    result, err = Sync.run(store, function(_, path, payload)
        if path == "/restore" then return {} end
        assert(path == "/offline-queue" and payload.variant == "picture" and payload.targetCount == 1)
        return { puzzles = { picture }, remaining = 0 }
    end, games)
    assert(not err and result.added == 1 and result.shortfalls.galaxies == 0)
    assert(store.records[classic.id] and store.records[picture.id], "Changing the filter must not delete existing puzzles")
end

local function testGalaxies()
    local BB = require("ffi/blitbuffer")
    local function id(symbol) return "galaxies-" .. string.rep(symbol, 64) end
    local metadata = { picture = true, source = "galaxies-pictures", sourceName = "Kobo Logic Puzzles Pictures",
        difficulty = "hard", solvability = "advanced_logic" }
    local small = { id = id("a"), game = "galaxies", schemaVersion = 1, title = "Picture fixture",
        width = 3, height = 2, metadata = metadata, solution = "xxx#x#x",
        centers = { { x = 1, y = 2, black = true }, { x = 4, y = 2, black = false } } }
    assert(Puzzle.fromWire(small))
    assert(not Galaxies.validMarks(small, "x#x#x#x", true))
    assert(not Galaxies.validMarks(small, ".......", true))
    assert(Galaxies.validMarks(small, "...#.#.", true))
    -- A center on a shared edge blocks that edge; a center on an
    -- intersection blocks all four incident segments, not the next segments.
    local blocked = Galaxies:new(small)
    local forbidden = { blocked:horizontal(1, 0), blocked:horizontal(1, 1),
        blocked:horizontal(1, 2), blocked:vertical(0, 2), blocked:vertical(1, 2) }
    for _, edge in ipairs(forbidden) do
        assert(not blocked:canMark(edge, "#") and not blocked:setMark(edge, "#"))
        assert(blocked:canMark(edge, "x") and blocked:canMark(edge, "."))
    end
    assert(blocked:marks() == "......." and #blocked.undo == 0 and #blocked.redo == 0)
    assert(blocked:setMark(forbidden[1], "x"))
    assert(blocked:undoStroke() and blocked:marks() == ".......")
    assert(blocked:setMark(blocked:vertical(0, 1), "#"))
    assert(blocked:marks() == "...#...")
    local cellCenter = Galaxies:new({ width = 2, height = 2, centers = {{ x = 1, y = 1, black = true }} })
    for edge = 1, #cellCenter.state do assert(cellCenter:canMark(edge, "#")) end
    local verticalCenter = Galaxies:new({ width = 2, height = 2, centers = {{ x = 2, y = 1, black = true }} })
    assert(not verticalCenter:canMark(verticalCenter:vertical(0, 1), "#"))
    assert(verticalCenter:canMark(verticalCenter:vertical(1, 1), "#"))
    -- Existing invalid checkpoints remain recoverable and their walls can be erased.
    local old = Galaxies:new(small, "#......")
    assert(old:setMark(old:horizontal(1, 0), ".") and old:marks() == ".......")

    local whiteRegion = "#..#.#."
    local closed, total = Galaxies.progress(small, whiteRegion)
    assert(closed == 4 and total == 6)
    assert(Galaxies.progress(small, ".#.#.#.") == 2)
    assert(Galaxies.progress(small, "xxxxxxx") == 0)
    assert(Galaxies.progress(small, "...#.#.") == 6)

    local file = assert(io.open((arg[0]:gsub("tests/kobo/smoke%.lua$", "apps/server/Galaxies/galaxies-pictures.json")), "rb"))
    local entries = require("json").decode(file:read("*all"))
    file:close()
    local entry = entries[#entries]
    local large = { id = id("b"), game = "galaxies", schemaVersion = 1, title = "Large picture",
        width = entry.width, height = entry.height, metadata = metadata, solution = entry.solution, centers = {} }
    for _, center in ipairs(entry.centers) do
        large.centers[#large.centers + 1] = { x = center[1], y = center[2], black = center[3] }
    end
    assert(large.width == 80 and Puzzle.fromWire(large))
    local shade = Galaxies:new(large, large.solution):regions()
    assert(next(shade) and not shade[1])

    local root = home .. "/galaxies-ui"
    local store = assert(Store.open(root))
    assert(store:updateSettings({ server = "http://example.test:8080", target = 0, galaxiesTarget = 2 }))
    assert(store:setFilters("galaxies", { source = "galaxies-pictures", width = "3-80" }))
    local result = Sync.run(store, function(method, path, payload)
        if path == "/restore" then return {} end
        assert(method == "POST" and path == "/offline-queue" and payload.game == "galaxies")
        assert(payload.source == "galaxies-pictures" and payload.widthFilter == "3-80")
        return { puzzles = { small, large }, remaining = 0 }
    end, { galaxies = true, advancedFilters = true })
    assert(result.added == 2)

    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    plugin.online = function() error("Offline Galaxies attempted to call the server") end
    plugin:showHome()
    UI:forceRePaint()
    plugin.home.cropping_widget:scrollToRatio(nil, 1)
    UI:setDirty(plugin.home, "ui")
    tapWidget(plugin.home, homeButton(plugin, "galaxies"))
    plugin:showGame(large.id)
    local function pos(game, x, y)
        local ox, oy, scale = game:graphOrigin(false)
        return Geom:new{ x = game.grid.x + ox + x * scale, y = game.grid.y + oy + y * scale }
    end
    local game = assert(plugin.game)
    local function verifyRedraw(action)
        UI:forceRePaint()
        local pixels = BB.tostring(device.screen.bb)
        game.frame = nil
        UI:setDirty(game, "ui")
        UI:forceRePaint()
        assert(BB.tostring(device.screen.bb) == pixels, action .. " differs from a full redraw")
    end
    UI:forceRePaint()
    game:onTap(nil, { pos = pos(game, 1, 0.5) })
    assert(game.graphClip and game.graphClip.w < game.grid.w)
    verifyRedraw("Galaxies tap")
    local initial = game.board:marks()
    assert(initial:find("#", 1, true))
    device.screen.bb:writePNG(home .. "/galaxies-large-grid.png")
    game:onButton("overview")
    UI:forceRePaint()
    assert(game.overview)
    game:onButton("overview")
    game:onButton("plus")
    game:moveViewport(19, 23)
    UI:forceRePaint()
    local dragStart, dragEnd = pos(game, 23.5, 20), pos(game, 26.5, 20)
    game:onPan(nil, { start_pos = dragStart, pos = dragEnd })
    verifyRedraw("Galaxies drag preview after panning")
    game:onPanRelease(nil, { pos = dragEnd })
    verifyRedraw("Galaxies drag commit")
    game:moveViewport(65, 65)
    game:onButton("undo")
    assert(game.row <= 21 and game.column <= 24)
    verifyRedraw("Galaxies undo")
    game:moveViewport(19, 23)
    game:onClose()
    local reopened = assert(Store.open(root))
    assert(reopened.records[large.id].marks == initial and reopened.records[large.id].zoom == 3)
    assert(reopened.records[large.id].row == 19 and reopened.records[large.id].column == 23)

    plugin:showGame(small.id)
    game = assert(plugin.game)
    UI:forceRePaint()
    local function graphPixel(col, row, overview)
        local x, y, scale = game:graphOrigin(overview)
        return game.graphBuffer:getPixel(math.floor(x + col * scale + 0.5), math.floor(y + row * scale + 0.5)).a
    end
    -- Tap and drag must both leave forbidden walls untouched.
    local pristine = game.board:marks()
    local undoCount = #game.board.undo
    game:onTap(nil, { pos = pos(game, 0.5, 1) })
    assert(game.board:marks() == pristine and #game.board.undo == undoCount)
    local badStart, badEnd = pos(game, 0.5, 1), pos(game, 2.5, 1)
    game:onPan(nil, { start_pos = badStart, pos = badEnd })
    assert(game.board:marks() == pristine, "Forbidden drag changed preview marks")
    game:onPanRelease(nil, { pos = badEnd })
    assert(game.board:marks() == pristine and #game.board.undo == undoCount)
    -- A legacy checkpoint intentionally contains a bad wall, to test rendering
    -- and recovery of progress saved before center blocking was introduced.
    game:changed(game.board:restoreCheckpoint("#..#..."), true)
    UI:forceRePaint()
    assert(graphPixel(2.65, 1, false) <= 0x88)
    game:onTap(nil, { pos = pos(game, 1, 1.5) })
    assert(game.board:marks() == whiteRegion and game.graphClip)
    verifyRedraw("Closing a white Galaxies region")
    assert(graphPixel(2.65, 1, false) == 0xFF)
    local whiteOutline = { { 1, 0.5 }, { 2.5, 0 }, { 3, 0.5 }, { 2.5, 2 } }
    for _, point in ipairs(whiteOutline) do
        assert(graphPixel(point[1], point[2], false) == 0x00, "White-region walls should stay visible in the play grid")
    end
    game:onButton("overview")
    UI:forceRePaint()
    assert(graphPixel(2.65, 1, true) == 0xFF)
    for _, point in ipairs(whiteOutline) do
        assert(graphPixel(point[1], point[2], true) == 0xFF, "White-region walls should disappear in Overview")
    end
    assert(graphPixel(0.25, 1, true) == 0x00, "Overview should still show walls between unresolved regions")
    game:onButton("overview")
    UI:forceRePaint()
    assert(not game.board:isComplete())
    assert(game:save())
    local progressLabel
    for _, item in ipairs(plugin:libraryItems("galaxies")) do
        if item.text == small.title then progressLabel = item.mandatory end
    end
    assert(progressLabel == "3×2  66%", tostring(progressLabel))
    game:onButton("undo")
    verifyRedraw("Reopening a white Galaxies region")
    assert(graphPixel(2.65, 1, false) <= 0x88)
    game:onButton("undo")
    game:onButton("check")
    assert(UI:getTopmostVisibleWidget().text:find("No mistakes", 1, true))
    UI:close(UI:getTopmostVisibleWidget())
    local start, finish = pos(game, 1, 0.5), pos(game, 1, 1.5)
    game:onPan(nil, { start_pos = start, pos = finish })
    game:onPanRelease(nil, { pos = finish })
    assert(game.board:marks() == "...#.#." and game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    assert(store:saveCheckpoint(game.board))
    local pixels = game.board:regions()
    assert(pixels[1] and pixels[4] and not pixels[2])
    game:onButton("undo")
    assert(game.board:marks() == ".......")
    game:onButton("redo")
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("restart")
    local dialog = UI:getTopmostVisibleWidget()
    UI:close(dialog)
    dialog.ok_callback()
    assert(not game.board:isComplete())
    game:changed(game.board:restoreCheckpoint(store.records[small.id].checkpoint), true)
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()

    local backups
    assert(store:updateSettings({ galaxiesTarget = 0 }))
    result = Sync.run(store, function(method, path, payload)
        assert(method == "POST" and path == "/progress")
        backups = payload.boards
        return { savedCount = #backups, backedUpAt = "2026-11-27T00:00:00Z" }
    end, { galaxies = true, advancedFilters = true })
    assert(result.backedUp == 2)
    local fresh = assert(Store.open(home .. "/galaxies-restore"))
    assert(Sync.restore(fresh, function(method, path)
        assert(method == "GET" and path == "/restore")
        local records = {}
        for _, progress in ipairs(backups) do
            progress.schemaVersion = 1
            records[#records + 1] = { puzzle = progress.puzzleId == small.id and small or large, progress = progress }
        end
        return records
    end) == 2)
    assert(fresh.records[small.id].completed and fresh.records[large.id].marks == initial)

    assert(store:saveGame(Galaxies:new(large, large.solution), { row = 19, column = 23, zoom = 3 }, true))
    plugin:showGame(large.id)
    game = assert(plugin.game)
    assert(game.board:isComplete())
    game:onButton("overview")
    UI:forceRePaint()
    device.screen.bb:writePNG(home .. "/galaxies-picture.png")
    game:onClose()
    if plugin.library then plugin.library:onClose() end
end

local function testExtraCollections()
    local nonogram = { id = "nonogram-collection-" .. string.rep("a", 64), game = "nonogram",
        schemaVersion = 1, width = 3, height = 2, title = "Small Nonogram", author = "Publisher",
        rowClues = { { 3 }, { 1 } }, columnClues = { { 1 }, { 1 }, { 2 } }, solution = "###..#",
        metadata = { source = "world-at-play", sourceName = "The World at Play", sourceKind = "collection", solvability = 2 } }
    local hashi = { id = "hashi-local-" .. string.rep("b", 64), game = "hashi",
        schemaVersion = 1, width = 5, height = 3, title = "Small Hashi", author = "Sen Ltd",
        islands = { { x = 0, y = 0, clue = 1 }, { x = 4, y = 0, clue = 1 } },
        edges = { { first = 0, second = 1 } }, solution = { 1 },
        metadata = { source = "sen-ltd", sourceName = "Sen Ltd", sourceKind = "generated", solvability = "basic_logic" } }
    assert(Puzzle.fromWire(nonogram) and Puzzle.fromWire(hashi))
    assert(Puzzle.title(hashi) == "Small Hashi")
    assert(Puzzle.sourceLabel("hashi", "sen-ltd", "Sen Ltd", "generated") == "Generated by Sen Ltd")
    assert(Puzzle.sourceLabel("hashi", "janko", "Janko", "collection") == "Janko")
    local store = assert(Store.open(home .. "/extra-collections"))
    assert(store:updateSettings({ server = "http://example.test:8080", target = 1, hashiTarget = 1 }))
    assert(store:setFilters("nonogram", { source = "world-at-play" }))
    assert(store:setFilters("hashi", { source = "sen-ltd", width = 5, height = 3 }))
    local games = { nonogram = true, hashi = true, advancedFilters = true, extraCollections = true }
    local result, err = Sync.run(store, function(method, path, payload)
        if path == "/restore?includeCollections=true" then return {} end
        assert(method == "POST" and path == "/offline-queue" and payload.includeCollections == true)
        if payload.game == "nonogram" then
            assert(payload.source == "world-at-play")
            return { puzzles = { nonogram }, remaining = 0 }
        end
        assert(payload.game == "hashi" and payload.source == "sen-ltd" and payload.width == 5 and payload.height == 3)
        return { puzzles = { hashi }, remaining = 0 }
    end, games)
    assert(not err and result.added == 2)
    assert(store:saveGame(Board:new(nonogram, "###xx#"), { row = 1, column = 1, zoom = 2 }, true))
    assert(store:saveGame(Hashi:new(hashi, "1"), { row = 1, column = 1, zoom = 2 }, true))
    store = assert(Store.open(home .. "/extra-collections"))
    assert(store.records[nonogram.id].completed and store.records[hashi.id].completed)
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, "hashi"))
    assert(plugin.library.item_table[3].details:find("Generated by Sen Ltd", 1, true))
    plugin:showGame(hashi.id)
    assert(plugin.game and plugin.game.board:isComplete())
    UI:forceRePaint()
    plugin.game:onClose()
    plugin.library:onClose()
    tapWidget(plugin.home, homeButton(plugin, "nonogram"))
    assert(plugin.library.item_table[3].details:find("The World at Play", 1, true))
    plugin:showGame(nonogram.id)
    assert(plugin.game and plugin.game.board:isComplete())
    UI:forceRePaint()
    plugin.game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()
    local fresh = assert(Store.open(home .. "/extra-restore"))
    assert(Sync.restore(fresh, function(method, path)
        assert(method == "GET" and path == "/restore?includeCollections=true")
        return {
            { puzzle = nonogram, progress = { schemaVersion = 1, puzzleId = nonogram.id, marks = "###xx#", completed = true } },
            { puzzle = hashi, progress = { schemaVersion = 1, puzzleId = hashi.id,
                marks = { { edge = 0, count = 1, noBridge = false } }, completed = true } },
        }
    end, true) == 2)
    assert(fresh.records[nonogram.id].completed and fresh.records[hashi.id].completed)
end

testBoard()
dofile(arg[0]:match("^(.*[/\\])") .. "assists.lua")
testSaveRecovery()
assert(loadfile(arg[0]:match("^(.*[/\\])") .. "settings-recovery.lua"))(home)
testSync()
testMetadataUriLimit()
testConditionalMetadata()
testVisibilityAndFinishedMetadata()
testVersionedSync()
testConflictDialog()
testHashiRules()
testHashiSync()
testFillAPixRulesAndSync()
testQueueFilters()
testApiTransport()
testSecureApiTransport()
testPluginDiscovery()
testUpdateConnectionUI()
testPluginUpdate()
testClueLayout()
testNonogramClueSpacing()
testAutosave()
testSuspendResume()
testMoveRedraw()
testFrontlight()
testCatalogRecovery()
testGameUI()
testHashiGroupContrast()
testHashiUI()
testFillAPixUI()
testSlitherlinkRendering()
testSlitherlinkFulfilledGuides()
testRankedConnectionGroups()
testSlitherlinkWallComponents()
testSlitherlinkUI()
testNurikabe()
testGalaxiesRendering()
testGalaxiesVariantFilter()
testGalaxies()
testExtraCollections()
testHomeUI()
local batteryTests = arg[0]:match("^(.*[/\\])")
dofile(batteryTests .. "battery-policy.lua")
assert(loadfile(batteryTests .. "battery-ui.lua"))(pluginRoot, home, smallPuzzle, hashiSquare)
-- Compare placement redraws on KOReader's real blitbuffer at the Aura H2O resolution.
do
    local BB = require("ffi/blitbuffer")
    local Placement = require("kobologicpuzzles/placementboard")
    local partial = { game = "battleships", title = "Fleet clues", width = 2, height = 2, givens = "o...",
        rowClues = { {}, { 0 } }, columnClues = { {}, {} }, fleet = { 1 } }
    local GridGame = require("kobologicpuzzles/game")
    local PlacementGame = require("kobologicpuzzles/placementgame")
    assert(PlacementGame.blankEmptyClues)
    for _, clues in ipairs{ partial.rowClues[1], partial.columnClues[1] } do
        assert(GridGame.clueLabel(clues, 1, 1, false, 0, PlacementGame.blankEmptyClues) == nil,
            "An absent fleet clue must be blank")
    end
    assert(GridGame.clueLabel(partial.rowClues[2], 1, 1, false, 0, PlacementGame.blankEmptyClues) == "0")
    assert(GridGame.clueLabel({}, 1, 1, false, 0) == "0", "Empty Nonogram row must still show zero")
    local tents = { game = "tents", title = "Tent clues", width = 2, height = 2, givens = ".t..",
        rowClues = {{1}, {0}}, columnClues = {{1}, {0}} }
    assert(Placement.validPuzzle(tents))
    assert(GridGame.clueLabel(tents.rowClues[2], 1, 1, false, 0, PlacementGame.blankEmptyClues) == "0")
    tents.rowClues[2] = {}
    tents.columnClues[2] = {}
    assert(Placement.validPuzzle(tents), "Tents allows missing row and column totals")
    assert(GridGame.clueLabel(tents.rowClues[2], 1, 1, false, 0, PlacementGame.blankEmptyClues) == nil)
    assert(GridGame.clueLabel(tents.columnClues[2], 1, 1, false, 0, PlacementGame.blankEmptyClues) == nil)
    assert(Placement:new(tents, "#.xx"):isComplete())
    assert(not Placement:new(tents, "x.x#"):isComplete(), "Printed positive clues still count")
    local noTotals = { game = "tents", title = "No totals", width = 5, height = 1, givens = "..t..",
        rowClues = {{}}, columnClues = {{}, {}, {}, {}, {}} }
    assert(Placement.validPuzzle(noTotals))
    assert(Placement:new(noTotals, "x#.xx"):isComplete())
    assert(not Placement:new(noTotals, "x#.#x"):isComplete(), "Two tents cannot share one tree")
    assert(not Placement:new(noTotals, "xx.xx"):isComplete(), "Every tree needs a tent")
    noTotals.columnClues[2] = {0}
    assert(not Placement:new(noTotals, "x#.xx"):isComplete(), "A printed zero is not omitted")
    noTotals.rowClues[1] = {2}
    assert(not Placement.validPuzzle(noTotals), "Known totals must fit the number of trees")
    assert(Placement.validPuzzle(partial))
    assert(Placement:new(partial, "#xxx"):isComplete())
    assert(not Placement:new(partial, "##xx"):isComplete())
    assert(Puzzle.filterSelection("fill-a-pix", "source", "graycell") == "graycell")
    local function fixture(game)
        local tents = game == "tents"
        local width, height = 50, tents and 50 or 30
        local givens = {}
        local rows, cols = {}, {}
        for row = 1, height do rows[row] = { 0 } end
        for col = 1, width do cols[col] = { 0 } end
        for i = 1, width * height do givens[i] = "." end
        if tents then
            givens[2], givens[(height - 2) * width + width] = "t", "t"
            rows[1][1], rows[height][1], cols[1][1], cols[width][1] = 1, 1, 1, 1
        else
            givens[1], givens[2], givens[3] = "w", "e", "x"
            rows[1][1], rows[height][1], cols[1][1], cols[2][1], cols[width][1] = 2, 1, 1, 1, 1
        end
        local puzzle = { id = game .. "-" .. string.rep("a", 64), game = game, schemaVersion = 1,
            width = width, height = height, title = game .. " smoke", givens = table.concat(givens),
            rowClues = rows, columnClues = cols, fleet = not tents and { 1, 1 } or nil,
            metadata = { difficulty = "hard", solvability = "advanced_logic", source = "janko",
                sourceName = "Janko", sourceKind = "collection", unique = true } }
        local answer = {}
        for i = 1, #givens do
            local clue = givens[i]
            local occupied = i == #givens or i == 1 or clue == "e"
            answer[i] = clue == "t" and "." or occupied and "#" or "x"
        end
        puzzle.solution = table.concat(answer)
        return puzzle
    end

    local root = home .. "/placement-ui"
    local store = assert(Store.open(root))
    assert(store:updateSettings({ target = 0, tentsTarget = 1, battleshipsTarget = 1 }))
    local puzzles = { tents = fixture("tents"), battleships = fixture("battleships") }
    for game, puzzle in pairs(puzzles) do
        assert(Puzzle.fromWire(puzzle), game .. " fixture")
        assert(Puzzle.isId(puzzle.id) and Puzzle.game(puzzle.id) == game)
        assert(store:setFilters(game, { width = "20-50", difficulty = "hard", source = "janko" }))
    end
    local available = { tents = true, battleships = true, advancedFilters = true }
    local results = Sync.run(store, function(method, path, payload)
        if path == "/restore" then return {} end
        assert(method == "POST" and path == "/offline-queue")
        assert(payload.widthFilter == "20-50" and payload.difficulty == "hard" and payload.source == "janko")
        return { puzzles = { assert(puzzles[payload.game]) }, remaining = 0 }
    end, available)
    assert(results.added == 2)

    for _, slug in ipairs{ "tents", "battleships" } do
        local puzzle = puzzles[slug]
        local plugin = dofile(pluginRoot .. "/main.lua"):new{
            ui = { menu = { registerToMainMenu = function() end } }, store = store,
        }
        plugin.online = function() error("Placement offline play attempted a network request") end
        plugin:showHome()
        UI:forceRePaint()
        plugin.home.cropping_widget:scrollToRatio(nil, 1)
        UI:setDirty(plugin.home, "ui")
        tapWidget(plugin.home, homeButton(plugin, slug))
        UI:forceRePaint()
        assert(plugin.library.item_table[3].preview)
        plugin:showGame(puzzle.id)
        local game = assert(plugin.game)
        local function pos(row, col)
            local l = game.layout
            return Geom:new{ x = l.gridX + l.cell * (col - game.column + 0.5),
                y = l.gridY + l.cell * (row - game.row + 0.5) }
        end
        local function compare(action)
            UI:forceRePaint()
            local before = BB.tostring(device.screen.bb)
            game.frame = nil
            UI:setDirty(game, "ui")
            UI:forceRePaint()
            assert(before == BB.tostring(device.screen.bb), slug .. " " .. action .. " differs from a full redraw")
        end
        UI:forceRePaint()
        assert(game.layout.leftSlots == 1 and game.layout.topSlots == 1)
        local initial = game.board:marks()
        game:onTap(nil, { pos = pos(1, slug == "tents" and 2 or 1) })
        assert(game.board:marks() == initial, "Fixed placement clue must be immutable")
        assertCheck(game, "No mistakes so far.")
        if slug == "battleships" then
            game:onButton("clues")
            local dialog = UI:getTopmostVisibleWidget()
            local ships = dialog._added_widgets[1].rows[1]
            assert(dialog.title == "Fleet remaining")
            assert(ships[1].label == "1/1" and ships[2].label == "0/1" and ships[2].shipWidth == 2 * ships[1].shipWidth)
            UI:forceRePaint()
            UI:close(dialog)
            assert(game.board:remainingFleet()[2] == 0 and game.frame.status == "1,0")
        end
        game:onTap(nil, { pos = pos(3, 4) })
        compare("single placement")
        device.screen.bb:writePNG(home .. "/" .. slug .. "-large-grid.png")
        assertCheck(game, "1 marked cell disagrees with the solution.")
        game:onTap(nil, { pos = pos(3, 4) })
        assertCheck(game, "No mistakes so far.")
        game:onButton("undo")
        game:onButton("undo")
        assert(game.board:marks() == initial)

        game:onButton("plus")
        game:onButton("overview")
        UI:forceRePaint()
        assert(game.overview)
        game:onButton("overview")
        game:moveViewport(18, 13)
        local viewRow, viewCol = game.layout:origin(18, 13)
        UI:forceRePaint()
        local start, finish = pos(19, 13), pos(19, 17)
        game:onPan(nil, { start_pos = start, pos = finish })
        compare("drag preview after panning")
        game:onPanRelease(nil, { pos = finish })
        compare("drag commit")
        assert(game.board:get(19, 13) == "#" and not game.board:isComplete())
        if slug == "battleships" then assert(game.board:shipShape((19 - 1) * 50 + 14) == "=") end
        assert(store:saveCheckpoint(game.board))
        local marked = game.board:marks()
        game:onButton("undo")
        compare("undo")
        assert(game.board:marks() == initial)
        game:onButton("redo")
        compare("redo")
        assert(game.board:marks() == marked)

        game:onButton("restart")
        local confirm = UI:getTopmostVisibleWidget()
        UI:close(confirm)
        confirm.ok_callback()
        assert(game.board:marks() == initial)
        game:changed(game.board:restoreCheckpoint(store.records[puzzle.id].checkpoint), true)
        assert(game.board:marks() == marked)
        game:moveViewport(puzzle.height, puzzle.width)
        UI:forceRePaint()
        game:onTap(nil, { pos = pos(puzzle.height, puzzle.width) })
        compare("last cell redraw")
        game:onButton("undo")
        compare("last cell undo")
        game:moveViewport(viewRow, viewCol)
        game:onClose()
        plugin.library:onClose()
        plugin.home:onClose()
        local saved = assert(Store.open(root)).records[puzzle.id]
        assert(saved.marks == marked and saved.row == viewRow and saved.column == viewCol and saved.zoom == 3)
        local empty = 2 * puzzle.width + 4
        local solved = Placement:new(puzzle, puzzle.solution:sub(1, empty - 1) .. "." .. puzzle.solution:sub(empty + 1))
        local errors, remaining = solved:checkSolution()
        assert(solved:isComplete() and errors == 0 and remaining == 0)
    end

    local backups
    assert(store:updateSettings({ tentsTarget = 0, battleshipsTarget = 0 }))
    results = Sync.run(store, function(method, path, payload)
        assert(method == "POST" and path == "/progress")
        backups = payload.boards
        return { savedCount = #backups, backedUpAt = "2026-11-27T00:00:00Z" }
    end, available)
    assert(results.backedUp == 2)
    local fresh = assert(Store.open(home .. "/placement-restore"))
    assert(Sync.restore(fresh, function(method, path)
        assert(method == "GET" and path == "/restore")
        local records = {}
        for _, progress in ipairs(backups) do
            progress.schemaVersion = 1
            records[#records + 1] = { puzzle = puzzles[Puzzle.game(progress.puzzleId)], progress = progress }
        end
        return records
    end) == 2)
    for id, record in pairs(fresh.records) do assert(record.marks == store.records[id].marks) end
end


do
    local BB = require("ffi/blitbuffer")
    local Link = require("kobologicpuzzles/linkapixboard")
    local slug = "link-a-pix"
    local function id(digit) return slug .. "-" .. string.rep(digit, 64) end
    local metadata = { source = "janko", sourceName = "Janko", difficulty = "hard", solvability = "unknown", unique = true,
        attributions = { { source = "janko" }, { source = "graycell" } } }
    local small = { id = id("1"), game = slug, schemaVersion = 1, title = "Link-a-Pix small", author = "Fixture",
        width = 3, height = 2, clues = { { cell = 0, length = 4 }, { cell = 1, length = 4 }, { cell = 5, length = 1 } },
        metadata = metadata }
    local smallWithSolution = assert(Puzzle.fromWire(small))
    smallWithSolution.solution = { { 0, 3, 4, 1 } }
    local width, height = 120, 93
    local startCell = 36 * width + 43
    local large = { id = id("2"), game = slug, schemaVersion = 1, title = "Link-a-Pix Mega", author = "Fixture",
        width = width, height = height, metadata = metadata, clues = {
            { cell = startCell, length = 4 }, { cell = startCell + 1, length = 4 }, { cell = width * height - 1, length = 1 },
        }, solution = { { startCell, startCell + width, startCell + width + 1, startCell + 1 } } }
    assert(Puzzle.fromWire(small) and Puzzle.fromWire(large))
    assert(Link.validSolution(small, smallWithSolution.solution))
    assert(not Link.validSolution(small, { { 0, 4, 3, 1 } }))
    assert(not Link.validMarks(small, "4..1..", true))
    assert(Link.validMarks(small, "4..1..", false))
    local board = Link:new(small)
    board:beginStroke(1, 1)
    board:extendStroke(1, 2)
    assert(board.feedback:find("exactly", 1, true) and not board:finishStroke())
    board:beginStroke(1, 1)
    board:extendStroke(2, 2)
    assert(board.feedback:find("row or column", 1, true) and not board:finishStroke())
    board:beginStroke(1, 1)
    board:extendStroke(2, 1)
    assert(board:finishStroke())
    board:beginStroke(1, 2)
    board:extendStroke(2, 2)
    assert(board:finishStroke())
    local separate = board:marks()
    board:beginStroke(2, 1)
    board:extendStroke(2, 2)
    assert(board:isComplete())
    board:cancelStroke()
    assert(board:marks() == separate and not board:isComplete())
    board:beginStroke(2, 2)
    board:extendStroke(2, 1)
    board:extendStroke(2, 1) -- Release at the joint after the paths have merged.
    assert(board:finishStroke() and board:isComplete())
    assert(Link.validMarks(small, board:marks(), true))
    assert(board:undoStroke() and board:marks() == separate and not board:isComplete())
    assert(board:redoStroke() and board:isComplete())

    local different = Link:new({ width = 3, height = 3, clues = {
        { cell = 0, length = 4 }, { cell = 1, length = 3 }, { cell = 5, length = 3 }, { cell = 7, length = 4 },
    } })
    for column = 1, 2 do
        different:beginStroke(1, column)
        different:extendStroke(2, column)
        assert(different:finishStroke())
    end
    separate = different:marks()
    different:beginStroke(2, 1)
    different:extendStroke(2, 2)
    assert(different.feedback == "That path belongs to a different clue number")
    assert(not different:finishStroke() and different:marks() == separate)

    local routes = { width = 3, height = 3, clues = { { cell = 0, length = 9 }, { cell = 8, length = 9 } },
        solution = { { 0, 1, 2, 5, 4, 3, 6, 7, 8 } } }
    local otherRoute = Link:new(routes, "46c555391")
    assert(otherRoute:isComplete() and otherRoute:checkSolution() > 0)

    local root = home .. "/link-a-pix-ui"
    local store = assert(Store.open(root))
    assert(store:updateSettings({ target = 0, linkAPixTarget = 2 }))
    assert(store:setFilters(slug, { source = "graycell", width = "3-120" }))
    local games = { [slug] = true, advancedFilters = true }
    local result = Sync.run(store, function(method, path, payload)
        if path == "/restore" then return {} end
        assert(method == "POST" and path == "/offline-queue" and payload.game == slug)
        assert(payload.widthFilter == "3-120" and payload.source == "graycell")
        return { puzzles = { large, small }, remaining = 0 }
    end, games)
    assert(result.added == 2)
    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    plugin.online = function() error("Link-a-Pix offline play attempted a network request") end
    plugin:showHome()
    tapWidget(plugin.home, homeButton(plugin, slug))
    plugin:showGame(large.id)

    local game = assert(plugin.game)
    local function pos(row, col)
        local l = game.layout
        return Geom:new{ x = l.gridX + l.cell * (col - game.column + 0.5), y = l.gridY + l.cell * (row - game.row + 0.5) }
    end
    local function compare(action)
        UI:forceRePaint()
        local pixels = BB.tostring(device.screen.bb)
        game.frame = nil
        UI:setDirty(game, "ui")
        UI:forceRePaint()
        assert(pixels == BB.tostring(device.screen.bb), "Link-a-Pix " .. action .. " differs from a full repaint")
    end
    assert(game.layout.leftSlots == 0 and game.layout.topSlots == 0)
    game:onButton("plus")
    game:moveViewport(34, 41)
    UI:forceRePaint()
    local start, down, right, up = pos(37, 44), pos(38, 44), pos(38, 45), pos(37, 45)
    game:onPan(nil, { start_pos = start, pos = down })
    compare("first segment")
    assert(game:statusText() == "2 of 4 cells")
    game:onPan(nil, { start_pos = start, pos = right })
    compare("corner")
    game:onPan(nil, { start_pos = start, pos = down })
    compare("backtrack")
    game:onPan(nil, { start_pos = start, pos = right })
    game:onPan(nil, { start_pos = start, pos = up })
    compare("completed preview")
    game:onPanRelease(nil, { pos = up })
    compare("completed gesture")
    assert(game.board:isComplete() and #game.board.undo == 1)
    if UI:getTopmostVisibleWidget() ~= game then UI:close(UI:getTopmostVisibleWidget()) end
    assert(store:saveCheckpoint(game.board))
    local solved = game.board:marks()
    game:onButton("undo")
    compare("gesture undo")
    assert(not game.board:isComplete())
    game:onButton("redo")
    if UI:getTopmostVisibleWidget() ~= game then UI:close(UI:getTopmostVisibleWidget()) end
    compare("gesture redo")
    assert(game.board:marks() == solved)

    game:onButton("undo")
    local edgeColumn = 45 - game.layout.columns
    game:moveViewport(34, edgeColumn)
    start, down = pos(37, 44), pos(38, 44)
    game:onPan(nil, { start_pos = start, pos = down })
    local edge = Geom:new{ x = game.layout.gridX + game.layout.columns * game.layout.cell - 1, y = down.y }
    game:onPan(nil, { start_pos = start, pos = edge })
    local advance = assert(game.edgePan)
    UI:unschedule(advance)
    advance()
    assert(game.column == edgeColumn + 1)
    compare("edge scroll around a corner")
    up = pos(37, 45)
    game:onPan(nil, { start_pos = start, pos = up })
    game:onPanRelease(nil, { pos = up })
    assert(game.board:marks() == solved)
    if UI:getTopmostVisibleWidget() ~= game then UI:close(UI:getTopmostVisibleWidget()) end
    game:moveViewport(34, 41)
    start, down = pos(37, 44), pos(38, 44)

    -- Start from the other endpoint and pull it back without losing the far end.
    game:onPan(nil, { start_pos = start, pos = down })
    game:onPanRelease(nil, { pos = down })
    compare("editing from the opposite endpoint")
    assert(not game.board:isComplete() and Link.validMarks(large, game.board:marks(), false))
    game:changed(game.board:restoreCheckpoint(store.records[large.id].checkpoint), true)
    if UI:getTopmostVisibleWidget() ~= game then UI:close(UI:getTopmostVisibleWidget()) end
    assertCheck(game, "Your paths match the solution.")
    game:onButton("overview")
    UI:forceRePaint()
    assert(game:statusText() == "Finished picture")
    device.screen.bb:writePNG(home .. "/link-a-pix-picture.png")
    game:onClose()
    local saved = assert(Store.open(root)).records[large.id]
    assert(saved.completed and saved.marks == solved and saved.row == 34 and saved.column == 41 and saved.zoom == 3)

    plugin:showGame(small.id)
    game = assert(plugin.game)
    game:onTap(nil, { pos = pos(1, 1) })
    game:onTap(nil, { pos = pos(2, 1) })
    compare("tap-to-extend")
    assert(game.board:marks() == "4..1..")
    local offline = plugin.online
    plugin.online = function(_, operation)
        operation(function(method, path)
            assert(method == "GET" and path == "/puzzles/" .. small.id .. "?includeSolution=true")
            return smallWithSolution
        end)
    end
    assertCheck(game, "No mistakes so far.")
    plugin.online = offline
    local cached = assert(Store.open(root)).records[small.id]
    assert(Link.validSolution(cached.puzzle, cached.puzzle.solution) and game.board:marks() == "4..1..")
    game:onClose()
    plugin:showGame(small.id)
    game = assert(plugin.game)
    game:changed(game.board:restoreCheckpoint("4.x1.."))
    assertCheck(game, "No mistakes so far.")
    game:changed(game.board:restoreCheckpoint("4..1x."))
    assertCheck(game, "1 marked cell disagrees with the solution.")
    game:changed(game.board:restoreCheckpoint(".28..."))
    assertCheck(game, "2 marked cells disagree with the solution.", true)
    assert(game.checkTarget.index == 2)
    game:changed(game.board:restoreCheckpoint("4..1.."))
    game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()

    assert(store:updateSettings({ linkAPixTarget = 0 }))
    local backups
    result = Sync.run(store, function(method, path, payload)
        assert(method == "POST" and path == "/progress")
        backups = payload.boards
        return { savedCount = #backups, backedUpAt = "2026-11-27T00:00:00Z" }
    end, games)
    assert(result.backedUp == 2)
    local fresh = assert(Store.open(home .. "/link-a-pix-restore"))
    assert(Sync.restore(fresh, function()
        local records = {}
        for _, progress in ipairs(backups) do
            progress.schemaVersion = 1
            records[#records + 1] = { puzzle = progress.puzzleId == small.id and smallWithSolution or large, progress = progress }
        end
        return records
    end) == 2)
    assert(fresh.records[large.id].completed and fresh.records[large.id].marks == solved)
    assert(fresh.records[small.id].marks == "4..1.." and not fresh.records[small.id].completed)
    local restored = fresh.records[small.id]
    assert(Link:new(restored.puzzle, restored.marks):checkSolution() == 0)
end

do
    local BB = require("ffi/blitbuffer")
    local Shikaku = require("kobologicpuzzles/shikakuboard")
    local Shakashaka = require("kobologicpuzzles/shakashakaboard")
    local metadata = { difficulty = "easy", solvability = "basic_logic",
        attributions = {{ source = "puzzle-team", sourceName = "Puzzle Team", author = "Fixture" }} }
    local shikaku = { id = "shikaku-" .. string.rep("a", 64), game = "shikaku", schemaVersion = 1,
        width = 3, height = 2, title = "Rectangles fixture", metadata = metadata,
        clues = { 2, 0, 4, 0, 0, 0 }, solution = "0,0,1,0;0,1,1,2" }
    local shakashaka = { id = "shakashaka-" .. string.rep("b", 64), game = "shakashaka", schemaVersion = 1,
        width = 3, height = 2, title = "Triangle fixture", metadata = metadata,
        clues = { 1, -2, -2, -1, -2, -2 }, solution = ".12.43" }
    local akari = { id = "akari-" .. string.rep("c", 64), game = "akari", schemaVersion = 1,
        width = 5, height = 1, title = "Light Up fixture",
        metadata = { difficulty = "easy", solvability = "basic_logic",
            attributions = {{ source = "tatham", sourceName = "Simon Tatham's Light Up", cadence = "generated" }} },
        clues = {-2, -2, 0, -2, -2}, solution = "#x.x#" }
    local puzzles = { shikaku = shikaku, shakashaka = shakashaka, akari = akari }
    assert(Puzzle.fromWire(shikaku) and Puzzle.fromWire(shakashaka) and Puzzle.fromWire(akari))
    assert(not Shikaku.validMarks(shikaku, "0,0,1,1;0,1,1,2", false))
    assert(not Shikaku.validMarks(shikaku, "0,0,1,0", true))
    assert(not Shakashaka.validMarks(shakashaka, ".21.43", true))
    assert(not Shakashaka.validMarks(shakashaka, "x12.43", false))
    assert(Shakashaka.validMarks({ width = 2, height = 2, clues = { -2, -1, -1, -2 } }, "x..x", true))
    local store = assert(Store.open(home .. "/imported-grid-ui"))
    assert(store:updateSettings({ shikakuTarget = 1, shakashakaTarget = 1, akariTarget = 1 }))
    local games = { shikaku = true, shakashaka = true, akari = true, advancedFilters = true }
    local queued = Sync.run(store, function(method, path, payload)
        if path == "/restore" then return {} end
        assert(method == "POST" and path == "/offline-queue")
        return { puzzles = { assert(puzzles[payload.game]) }, remaining = 0 }
    end, games)
    assert(queued.added == 3)

    local plugin = dofile(pluginRoot .. "/main.lua"):new{
        ui = { menu = { registerToMainMenu = function() end } }, store = store,
    }
    plugin.online = function() error("New puzzles should play offline") end
    plugin:showHome()
    local game
    local function pos(row, col)
        local l = game.layout
        return Geom:new{ x = l.gridX + (col - game.column + 0.5) * l.cell,
            y = l.gridY + (row - game.row + 0.5) * l.cell }
    end
    local function tap(row, col) assert(game:onGesture{ ges = "tap", pos = pos(row, col) }) end
    local function compareRedraw()
        UI:forceRePaint()
        local before = BB.tostring(device.screen.bb)
        game.frame = nil
        UI:setDirty(game, "ui")
        UI:forceRePaint()
        assert(before == BB.tostring(device.screen.bb), "Imported grid incremental redraw differs")
    end

    homeButton(plugin, "shikaku").callback()
    plugin:showGame(shikaku.id)
    game = assert(plugin.game)
    UI:forceRePaint()
    local function drag(firstRow, firstCol, lastRow, lastCol)
        local first, last = pos(firstRow, firstCol), pos(lastRow, lastCol)
        assert(game:onGesture{ ges = "pan", start_pos = first, pos = last })
        compareRedraw()
        assert(game:onGesture{ ges = "pan_release", pos = last })
    end
    drag(1, 1, 2, 1)
    assert(game.board:marks() == "0,0,1,0")
    drag(1, 2, 2, 1)
    assert(game.overlap and game.board:marks() == "0,0,1,0")
    game:onButton("clear")
    tap(1, 1)
    assert(game.board:marks() == "")
    game:onButton("undo")
    assert(game.board:marks() == "0,0,1,0")
    game:onButton("draw")
    tap(1, 2)
    game:onButton("overview")
    assert(game.overview)
    local ox, oy, cell = game.layout:overview()
    assert(game:onGesture{ ges = "tap", pos = Geom:new{ x = ox + cell, y = oy + cell } })
    assert(not game.overview)
    tap(2, 3)
    assert(game.board:isComplete() and game.board:marks() == shikaku.solution)
    UI:close(UI:getTopmostVisibleWidget())
    compareRedraw()
    game:onClose()
    plugin.library:onClose()

    homeButton(plugin, "shakashaka").callback()
    plugin:showGame(shakashaka.id)
    game = assert(plugin.game)
    UI:forceRePaint()
    tap(1, 1)
    assert(game.board:marks() == "......")
    tap(1, 2)
    assert(game.board:get(1, 2) == "1")
    game:onButton("ne")
    tap(1, 3)
    game:onButton("sw")
    tap(2, 2)
    game:onButton("se")
    tap(2, 3)
    assert(game.board:isComplete() and game.board:marks() == shakashaka.solution)
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("undo")
    compareRedraw()
    assert(not game.board:isComplete())
    game:onButton("redo")
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("overview")
    UI:forceRePaint()
    assert(game.overview)
    game:onClose()
    plugin.library:onClose()
    homeButton(plugin, "akari").callback()
    plugin:showGame(akari.id)
    game = assert(plugin.game)
    UI:forceRePaint()
    assert(plugin:libraryItems("akari")[3].mandatory == "5×1  Not started")
    assert(game:statusText() == "4 unlit · 0 clues left · 0 conflicts")
    tap(1, 3)
    assert(game.board:marks() == ".....")
    game:onButton("cross")
    tap(1, 2)
    tap(1, 4)
    assert(game:save())
    -- Crosses alone earn no credit beyond the already-satisfied zero clue.
    assert(plugin:libraryItems("akari")[3].mandatory == "5×1  20%")
    assert(game:statusText() == "4 unlit · 0 clues left · 0 conflicts")
    game:onButton("fill")
    tap(1, 1)
    assert(game.board.clueStates[2] == "lit")
    assert(game:save())
    assert(plugin:libraryItems("akari")[3].mandatory == "5×1  60%")
    assert(game:statusText() == "2 unlit · 0 clues left · 0 conflicts")
    compareRedraw()
    tap(1, 5)
    assert(game.board:isComplete() and game.board:marks() == akari.solution)
    assert(game:save())
    assert(plugin:libraryItems("akari")[3].mandatory == "5×1  Solved")
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("undo")
    assert(not game.board:isComplete())
    assert(game:save())
    assert(plugin:libraryItems("akari")[3].mandatory == "5×1  60%")
    compareRedraw()
    game:onButton("redo")
    assert(game.board:isComplete())
    UI:close(UI:getTopmostVisibleWidget())
    game:onButton("overview")
    UI:forceRePaint()
    assert(game.overview)
    game:onClose()
    plugin.library:onClose()
    plugin.home:onClose()

    local fresh = assert(Store.open(home .. "/imported-grid-restore"))
    assert(Sync.restore(fresh, function()
        local saved = {}
        for key, puzzle in pairs(puzzles) do
            local record = store.records[puzzle.id]
            assert(record.completed and record.marks == puzzle.solution, key)
            saved[#saved + 1] = { puzzle = puzzle, progress = { puzzleId = puzzle.id, schemaVersion = 1,
                marks = record.marks, completed = true } }
        end
        return saved
    end) == 3)
    assert(fresh.records[shikaku.id].completed and fresh.records[shakashaka.id].completed
        and fresh.records[akari.id].completed)
end

dofile(arg[0]:match("^(.*[/\\])") .. "akari-progress.lua")

do
    local Akari = require("kobologicpuzzles/akariboard")
    local puzzle = { id = "akari-" .. string.rep("c", 64), game = "akari", schemaVersion = 1,
        title = "Light Up fixture", width = 5, height = 1, clues = {-2, -2, 0, -2, -2}, solution = "#x.x#" }
    assert(Puzzle.fromWire(puzzle))
    assert(Akari.validMarks(puzzle, "#...#", true))
    assert(not Akari.validMarks(puzzle, "##.x#", true))
    assert(not Akari.validMarks(puzzle, "#x#x#", false))
    local board = Akari:new(puzzle)
    assert(not board:isComplete())
    assert(board:beginStroke(1, 1, "#"))
    board:finishStroke()
    assert(board.clueStates[2] == "lit")
    assert(board:beginStroke(1, 5, "#"))
    board:finishStroke()
    assert(board:isComplete())
    assert(board:undoStroke() and not board:isComplete())
    assert(board:redoStroke() and board:isComplete())
end

do
    local C=require("kobologicpuzzles/connectivity")
    local function inspect(kind,w,h,marks,clues)
        local board={width=w,height=h,cells={},puzzle={game=kind,clues=clues or {}}}
        for i=1,#marks do
            board.cells[i]=marks:sub(i,i)
            if not clues then board.puzzle.clues[i]=kind=="masyu" and 0 or -1 end
        end
        return C.analyze(board)
    end
    local g=inspect("masyu",4,3,"6c..39..28..")
    assert(#g.groups==2 and g.groups[1].closed and g.groups[2].ends==2 and g.warning)
    assert(g.byCell[1]==g.byCell[6] and g.byCell[1]~=g.byCell[9])
    assert(not inspect("masyu",2,2,"6c39").warning)
    assert(inspect("masyu",3,2,"6c.39.",{0,0,2,0,0,0}).warning)
    assert(inspect("yajilin",4,2,"6c..39..").warning)
    assert(not inspect("yajilin",3,3,"6ac5.53a9",{-1,-1,-1,-1,0,-1,-1,-1,-1}).warning)
    assert(not inspect("tapa",3,1,"#.#").warning)
    assert(inspect("tapa",3,1,"#x#").warning)
    assert(inspect("tapa",3,1,"#.#",{-1,0,-1}).warning)
    assert(inspect("heyawake",3,1,".#.").warning)
    assert(not inspect("heyawake",3,1,"x.x").warning)
    assert(inspect("fillomino",2,2,"222.").warning)
    assert(inspect("fillomino",2,2,"2333").warning)
    assert(not inspect("fillomino",2,2,"2...").warning)
    g=inspect("nurikabe",3,1,"#x#")
    assert(g.warning and g.byCell[1]~=g.byCell[3] and g.byCell[2].kind=="white")
    assert(not inspect("nurikabe",3,1,"#.#").warning)
end

do
    local Logic=require("kobologicpuzzles/logicboard")
    local samples={
        masyu={3,3,{2,1,2,1,0,1,2,1,2},"6ac5.53a9"},
        yajilin={3,3,{-1,-1,-1,-1,0,-1,-1,-1,-1},"6ac5.53a9"},
        tapa={2,2,{3,-1,-1,-1},".###"},
        heyawake={2,2,{2,1001,2001,3001},"#xxx"},
        fillomino={2,2,{3,3,3,0},"3331"},
    }
    local store=assert(Store.open(home.."/logic-grid-ui"))
    local puzzles,games={}, {advancedFilters=true}
    local targets={}
    for game,s in pairs(samples) do
        local p={id=game.."-"..string.rep("a",64),game=game,schemaVersion=1,width=s[1],height=s[2],clues=s[3],solution=s[4],title="Fixture"}
        p.metadata={difficulty="easy",solvability="basic_logic",attributions={{source="janko",sourceName="Janko",author="Fixture"}}}
        assert(Puzzle.fromWire(p),game)
        puzzles[game]=p;games[game]=true;targets[game.."Target"]=1
        local b=Logic:new(p)
        assert(not b:isComplete(),game)
        assert(b:restoreCheckpoint(p.solution))
        assert(b:isComplete(),game)
        assert(b:undoStroke() and not b:isComplete())
        assert(b:redoStroke() and b:isComplete())
    end
    assert(store:updateSettings(targets))
    assert(Sync.run(store,function(method,path,payload)
        if path=="/restore" then return {} end
        assert(path=="/offline-queue")
        return {puzzles={assert(puzzles[payload.game])},remaining=0}
    end,games).added==5)
    local plugin=dofile(pluginRoot.."/main.lua"):new{ui={menu={registerToMainMenu=function() end}},store=store}
    plugin.online=function() error("Unexpected network access") end
    plugin:showHome()
    for kind,p in pairs(puzzles) do
        assert(homeButton(plugin,kind)).callback()
        plugin:showGame(p.id)
        local game=assert(plugin.game)
        UI:forceRePaint()
        local function tap(r,c,dx,dy)
            local l=game.layout
            assert(game:onGesture{ges="tap",pos=Geom:new{x=l.gridX+(c-game.column+(dx or .5))*l.cell,y=l.gridY+(r-game.row+(dy or .5))*l.cell}})
        end
        if kind=="masyu" or kind=="yajilin" then
            tap(1,1,.95,.5);assert(game.board:marks():sub(1,2)=="28")
        elseif kind=="fillomino" then
            tap(2,2)
        elseif kind=="tapa" then
            tap(1,2)
        else tap(1,1) end
        if game.board:isComplete() then UI:close(UI:getTopmostVisibleWidget()) end
        local before=game.board:marks()
        local previous=game.mode
        game:onButton("groups")
        if kind=="tapa" or kind=="heyawake" then tap(1,2) else tap(1,1) end
        UI:forceRePaint()
        assert(game.mode=="groups" and game:activeGroup() and game.board:marks()==before,kind)
        game:onButton("overview");UI:forceRePaint()
        game:onButton("overview");UI:forceRePaint()
        game:onButton("groups")
        assert(game.mode==previous and not game:activeGroup() and game.board:marks()==before,kind)
        game:onButton("undo")
        assert(not game.board:isComplete())
        UI:forceRePaint()
        game:changed(game.board:restoreCheckpoint(p.solution),true)
        assert(game.board:isComplete())
        UI:close(UI:getTopmostVisibleWidget())
        game:onButton("overview");UI:forceRePaint()
        game:onClose();plugin.library:onClose()
    end
    plugin.home:onClose()
    local fresh=assert(Store.open(home.."/logic-grid-restore"))
    assert(Sync.restore(fresh,function()
        local saved={}
        for _,p in pairs(puzzles) do
            local r=store.records[p.id]
            assert(r.completed and r.marks==p.solution)
            saved[#saved+1]={puzzle=p,progress={puzzleId=p.id,schemaVersion=1,marks=r.marks,completed=true}}
        end
        return saved
    end)==5)
end
-- Test the three display policies with actual KOReader buffers, not a screenshot
-- approximation. Hardware-specific waveforms still require a physical panel.
do
    local BB = require("ffi/blitbuffer")
    local Display = require("kobologicpuzzles/displayprofile")
    local Drawing = require("kobologicpuzzles/drawing")
    local Palette = require("kobologicpuzzles/palette")
    local Refresh = require("kobologicpuzzles/refreshpolicy")
    local Render = require("kobologicpuzzles/hashirender")
    local HashiGame = require("kobologicpuzzles/hashigame")
    local AkariGame = require("kobologicpuzzles/akarigame")
    local Akari = require("kobologicpuzzles/akariboard")
    local rgb = BB.new(140, 140, BB.TYPE_BBRGB32)
    local gray = BB.new(140, 140, BB.TYPE_BB8)
    local fake = {
        hasEinkScreen = function() return true end,
        hasColorScreen = function() return true end,
        screen = { bb = rgb, isColorEnabled = function() return true end },
    }
    local function equalRGB(actual, expected)
        assert(actual:getR() == expected:getR() and actual:getG() == expected:getG()
            and actual:getB() == expected:getB(), "Unexpected RGB pixel")
    end
    local function color(name)
        local profile = Display.resolve(name, fake)
        assert(profile.color and profile.bufferType == BB.TYPE_BBRGB32)
        return profile
    end
    assert(Display.resolve("auto", fake).name == "color-eink")
    assert(Refresh.mode(color("auto"), "fast") == "ui" and Refresh.dither(color("auto")))
    assert(Refresh.mode(Display.resolve("mono", fake), "fast") == "fast")
    assert(color("color-lcd").eink and Refresh.dither(color("color-lcd")))
    fake.hasEinkScreen = function() return false end
    assert(Display.resolve("auto", fake).name == "color-lcd")
    assert(Refresh.mode(color("auto"), "fast") == "ui" and not Refresh.dither(color("auto")))
    fake.hasColorScreen = function() return false end
    assert(Display.resolve("color-lcd", fake).fallback)
    assert(Display.resolve("auto", fake).name == "mono")
    fake.hasColorScreen = function() return true end
    fake.screen.bb = gray
    assert(Display.resolve("color-eink", fake).fallback)
    fake.screen.bb = rgb
    fake.screen.isColorEnabled = function() return false end
    assert(Display.resolve("color-lcd", fake).fallback)
    fake.screen.isColorEnabled = function() return true end
    assert(Display.resolve("invalid", fake).preference == "auto")
    gray:free()

    local region = Geom:new{ x = 0, y = 0, w = 140, h = 140 }
    local board = Hashi:new(hashiSquare("a"), "1xx2")
    local group = board.groups[1]
    for _, name in ipairs({"color-eink", "color-lcd"}) do
        local palette = Palette.get(color(name))
        for _, inverse in ipairs({0, 1}) do
            rgb:setInverse(inverse)
            Drawing.rect(rgb, 0, 0, 25, 25, palette.selection)
            equalRGB(rgb:getPixel(5, 5), palette.selection)
            Drawing.border(rgb, 30, 30, 10, 10, 2, palette.conflict)
            equalRGB(rgb:getPixel(31, 31), palette.conflict)
            Render.paint(rgb, board, 0, 0, 28, region, nil, nil, false, group, palette)
            equalRGB(rgb:getPixel(14, 70), palette.groupActive)
            equalRGB(rgb:getPixel(123, 70), palette.groupInactive)
        end
    end
    rgb:free()

    local store = assert(Store.open(home .. "/display-profiles"))
    assert(store.settings.displayProfile == "auto")
    assert(not store:updateSettings({ displayProfile = "bad" }))
    local p = { id = "akari-" .. string.rep("f", 64), game = "akari", schemaVersion = 1,
        title = "Color fixture", width = 5, height = 1, clues = {-2, -2, 0, -2, -2}, solution = "#x.x#" }
    assert(store:download(p))
    local akari = Akari:new(p, "#....")
    local game = AkariGame:new{ board = akari, record = store.records[p.id], store = store,
        onExit = function() end }
    local target = BB.new(game.layout.width, game.layout.height, BB.TYPE_BBRGB32)
    local function litPixel()
        local l = game.layout
        return game.buffers.screen:getPixel(l.gridX + l.cell + math.floor(l.cell / 2),
            l.gridY + math.floor(l.cell / 2))
    end
    game:paintTo(target)
    assert(game.buffers.screen:getType() == BB.TYPE_BB8)
    assert(litPixel() == BB.COLOR_GRAY_D)
    G_reader_settings:saveSetting("color_rendering", true)
    for _, name in ipairs({"color-eink", "color-lcd"}) do
        assert(store:updateSettings({ displayProfile = name }))
        assert(Store.open(store.root).settings.displayProfile == name)
        game:paintTo(target)
        assert(game.display.name == name and game.buffers.screen:getType() == BB.TYPE_BBRGB32)
        equalRGB(litPixel(), Palette.get(name).illuminated)
        local l = game.layout
        equalRGB(game.buffers.screen:getPixel(l.gridX + math.floor(l.cell / 2),
            l.gridY + math.floor(l.cell / 2)), Palette.get(name).lampFill)
    end
    assert(store:updateSettings({ displayProfile = "mono" }))
    game:paintTo(target)
    assert(game.display.name == "mono" and game.buffers.screen:getType() == BB.TYPE_BB8)
    assert(litPixel() == BB.COLOR_GRAY_D)
    assert(akari:marks() == "#....")
    game:freeBuffers()
    target:free()

    -- Verify the real Hashi widget allocates RGB, including its clipped renderer.
    local hp = hashiSquare("b")
    assert(store:download(hp))
    assert(store:updateSettings({ displayProfile = "color-lcd" }))
    local hg = HashiGame:new{ board = Hashi:new(hp, "1xx2"), record = store.records[hp.id], store = store,
        onExit = function() end }
    local hb = BB.new(hg.layout.width, hg.layout.height, BB.TYPE_BBRGB32)
    hg.mode, hg.selectedIsland = "groups", 1
    hg:paintTo(hb)
    assert(hg.buffers.screen:getType() == BB.TYPE_BBRGB32)
    local oldSetDirty, requestedMode, requestedDither = UI.setDirty
    UI.setDirty = function(_, widget, mode, _, dither)
        assert(widget == hg)
        requestedMode, requestedDither = mode, dither
    end
    hg:requestRefresh("fast")
    UI.setDirty = oldSetDirty
    assert(requestedMode == "ui" and not requestedDither)
    local GroupColors = require("kobologicpuzzles/groupcolors")
    local assigned = GroupColors.assign({1,9,17},8)
    assert(assigned[1]~=assigned[9] and assigned[9]~=assigned[17])
    local merged = GroupColors.assign({1,17},8,assigned)
    assert(merged[1]==assigned[1] and merged[17]==assigned[17])
    local split = GroupColors.assign({1,9,17},8,merged)
    assert(split[1]==assigned[1] and split[17]==assigned[17] and split[9]~=split[1])
    hg:onButton("groups")
    assert(hg.mode=="groups" and hg.allGroups)
    hg:paintTo(hb)
    local ha=hg.colorAssignments
    assert(ha[1] and ha[3] and ha[1]~=ha[3])
    hg:onButton("overview");hg:paintTo(hb)
    assert(hg.colorAssignments==ha)
    hg:onButton("overview")
    hg:onButton("groups")
    assert(hg.mode=="bridge" and not hg.allGroups and hg.board:marks()=="1xx2")

    -- Exercise actual RGB Slitherlink marks, endpoint colors and stable anchors.
    local sr=require("kobologicpuzzles/slitherlinkrender")
    local sp={vertices={{x=10,y=10},{x=10,y=50},{x=50,y=10},{x=50,y=50}},
        edges={{first=0,second=1},{first=0,second=2},{first=2,second=3}},faces={}}
    local sb=Slitherlink:new(sp,"#.#")
    for _,name in ipairs({"color-eink","color-lcd"}) do
        local palette=Palette.get(name)
        local graph=sb:wallComponents()
        local a,b=graph.byEdge[1],graph.byEdge[3]
        local buffer=BB.new(64,64,BB.TYPE_BBRGB32)
        sr.paint(buffer,sb,0,0,1,nil,false,{graph=graph,selected=a,palette=palette,endpointMode="circles"})
        equalRGB(buffer:getPixel(10,30),palette.groupActive)
        equalRGB(buffer:getPixel(50,30),palette.groupInactive)
        local colors={[a]=palette.groupColors[1],[b]=palette.groupColors[2]}
        sr.paint(buffer,sb,0,0,1,nil,false,{graph=graph,colors=colors,palette=palette})
        equalRGB(buffer:getPixel(10,30),colors[a])
        equalRGB(buffer:getPixel(50,30),colors[b])
        buffer:free()
    end

    -- Masyu/Yajilin: two independent paths and a color-to-mono fallback.
    local Logic=require("kobologicpuzzles/logicboard")
    local LogicGame=require("kobologicpuzzles/logicgame")
    for _,kind in ipairs({"masyu","yajilin"}) do
        local lp={id=kind.."-"..string.rep("c",64),game=kind,schemaVersion=1,title="Two lines",
            width=3,height=3,clues=kind=="masyu" and {0,0,0,0,1,0,0,0,0} or {-1,-1,-1,-1,0,-1,-1,-1,-1}}
        assert(store:download(lp))
        local lg=LogicGame:new{board=Logic:new(lp,"28....28."),record=store.records[lp.id],store=store,onExit=function() end}
        local lb=BB.new(lg.layout.width,lg.layout.height,BB.TYPE_BBRGB32)
        lg:onButton("groups");lg:paintTap(1,1);lg:paintTo(lb)
        assert(lg:activeGroup())
        equalRGB(lg:loopColor(lg:groupAt(1)),lg.palette.groupActive)
        equalRGB(lg:loopColor(lg:groupAt(7)),lg.palette.groupInactive)
        lg:onButton("groups");lg:paintTo(lb)
        assert(lg:allLoopGroups() and lg.loopColors[lg:groupAt(1)]~=lg.loopColors[lg:groupAt(7)])
        local l=lg.layout
        local cx,cy=l.gridX+math.floor(l.cell/2),l.gridY+math.floor(l.cell/2)
        equalRGB(lg.buffers.screen:getPixel(cx+math.floor(l.cell/4),cy),lg.loopColors[lg:groupAt(1)])
        lg:onButton("overview");lg:paintTo(lb)
        lg:onButton("overview");lg:onButton("groups")
        assert(lg.mode=="draw" and lg.board:marks()=="28....28.")
        lg:freeBuffers();lb:free()
    end

    local Link=require("kobologicpuzzles/linkapixboard")
    local LinkGame=require("kobologicpuzzles/linkapixgame")
    local Thumbnail=require("kobologicpuzzles/thumbnail")
    local lp={id="link-a-pix-"..string.rep("c",64),game="link-a-pix",schemaVersion=1,title="Color path",
        width=3,height=2,clues={{cell=0,length=4},{cell=1,length=4},{cell=5,length=1}}}
    assert(store:download(lp))
    local link=Link:new(lp)
    link:beginStroke(1,1);link:extendStroke(2,1);assert(link:finishStroke())
    local lg=LinkGame:new{board=link,record=store.records[lp.id],store=store,onExit=function() end}
    local lb=BB.new(lg.layout.width,lg.layout.height,BB.TYPE_BBRGB32)
    lg:paintTo(lb)
    local l=lg.layout
    equalRGB(lg.buffers.screen:getPixel(l.gridX+math.floor(l.cell/2),l.gridY+l.cell+math.floor(l.cell/4)),lg.palette.groupActive)
    lg.active=4;lg:refreshStatus();lg:paintTo(lb)
    assert(lg.paintedAnchor==1 and lg:activePath(4))
    local thumb=Thumbnail:new{record={puzzle=lp,marks=link:marks()},displayProfile="color-lcd",dimen=Geom:new{w=62,h=62}}
    thumb:render()
    equalRGB(thumb.preview:getPixel(10,30),lg.palette.groupActive)
    thumb:free()
    link:beginStroke(2,1);link:extendStroke(2,2);link:extendStroke(1,2);assert(link:finishStroke() and link:isComplete())
    lg.active=nil;lg.frame=nil;lg.overview=true;lg:paintTo(lb)
    local x,y,scale=lg.layout:overview()
    equalRGB(lg.buffers.screen:getPixel(x+math.floor(scale/2),y+math.floor(scale/2)),BB.COLOR_BLACK:getColorRGB32())
    lg:freeBuffers();lb:free()
    G_reader_settings:saveSetting("color_rendering", false)
    hg:paintTo(hb)
    assert(hg.display.fallback and hg.buffers.screen:getType() == BB.TYPE_BB8)
    hg:freeBuffers()
    hb:free()
    G_reader_settings:saveSetting("color_rendering", false)
end
-- Phase 3: all migrated widgets and thumbnails on both real RGB palettes.
do
    local BB=require("ffi/blitbuffer")
    local Palette=require("kobologicpuzzles/palette")
    local RegionStyle=require("kobologicpuzzles/regionstyle")
    local Thumbnail=require("kobologicpuzzles/thumbnail")
    local store=assert(Store.open(home.."/region-colors"))
    local function puzzle(kind,w,h,clues)
        return {id=kind.."-"..string.rep("d",64),game=kind,schemaVersion=1,title="Region colors",
            width=w,height=h,clues=clues}
    end
    local gp=puzzle("galaxies",3,2,nil)
    gp.metadata={picture=false,source="galaxies-pictures",sourceName="Fixture"}
    gp.centers={{x=1,y=2,black=true},{x=4,y=2,black=false}}
    local nono=wireNonogram("901")
    local cases={
        {nono,"board","game","#....#"},
        {wireFillAPix("901"),"fillapixboard","fillapixgame","######",true},
        {gp,"galaxiesboard","galaxiesgame","...#.#.",true},
        {puzzle("nurikabe",2,2,{2,0,0,0}),"nurikabeboard","nurikabegame","xx##",true},
        {puzzle("shikaku",3,2,{2,0,4,0,0,0}),"shikakuboard","shikakugame","0,0,1,0;0,1,1,2",true},
        {puzzle("shakashaka",3,2,{1,-2,-2,-1,-2,-2}),"shakashakaboard","shakashakagame",".12...",true},
        {puzzle("tapa",2,2,{3,-1,-1,-1}),"logicboard","logicgame",".###",true},
        {puzzle("heyawake",2,2,{2,1001,2001,3001}),"logicboard","logicgame","#xxx",true},
        {puzzle("fillomino",3,2,{2,0,0,0,0,0}),"logicboard","logicgame","223333",true},
    }
    local function rgbFound(bb)
        for y=0,bb:getHeight()-1 do for x=0,bb:getWidth()-1 do
            local c=bb:getPixel(x,y):getColorRGB32()
            if c:getR()~=c:getG() or c:getG()~=c:getB() then return true end
        end end
        return false
    end
    G_reader_settings:saveSetting("color_rendering",true)
    for _,name in ipairs({"color-eink","color-lcd"}) do
        assert(store:updateSettings({displayProfile=name}))
        local palette=Palette.get(name)
        local colors=RegionStyle.assign({1,2,3,4,5,6,7,8,9},9,1,palette)
        assert(colors[8]~=colors[9])
        for _,case in ipairs(cases) do
            local p,boardName,gameName,marks=unpack(case)
            local board=require("kobologicpuzzles/"..boardName):new(p,marks)
            local record={puzzle=p,marks=marks}
            local g=require("kobologicpuzzles/"..gameName):new{board=board,record=record,store=store,onExit=function() end}
            local buf=BB.new(g.layout.width,g.layout.height,BB.TYPE_BBRGB32)
            if p.game=="nonogram" then g.selectedRow,g.selectedColumn=1,1 end
            g:paintTo(buf)
            assert(g.display.name==name and rgbFound(g.buffers.screen),p.game.." missing color in "..name)
            -- Compare cached rendering to a full repaint after changing the viewport.
            g:onButton("plus");g:paintTo(buf)
            local before=BB.tostring(g.buffers.screen)
            g.frame=nil;g:paintTo(buf)
            assert(before==BB.tostring(g.buffers.screen),p.game.." zoom redraw mismatch")
            if p.game=="nurikabe" or p.game=="tapa" or p.game=="heyawake" or p.game=="fillomino" then
                g:onButton("groups");g:paintTo(buf)
                g:onButton("groups");g:paintTo(buf)
                assert(g.allGroups and g.inspectColors,p.game)
                g:paintTap(1,1);g:paintTo(buf)
                g:onButton("groups");g:paintTo(buf)
                assert(g.mode~="groups")
            end
            g.overview=true;g.frame=nil;g:paintTo(buf)
            local thumb=Thumbnail:new{record=record,displayProfile=name,dimen=Geom:new{w=62,h=62}}
            thumb:render()
            if p.game~="nonogram" and p.game~="fill-a-pix" then assert(rgbFound(thumb.preview),p.game.." preview missing color") end
            thumb:free()
            assert(board:marks()==marks)
            g.overview=false;g.frame=nil;g:paintTo(buf)
            local initial=board.initialMarks and board.initialMarks(p) or
                (p.game=="galaxies" and string.rep(".",#marks) or string.rep(".",#marks))
            if p.game=="shikaku" then initial="" end
            if initial~=marks then
                local changes=board:restoreCheckpoint(initial)
                assert(changes,p.game)
                g:refreshStroke(changes);g:paintTo(buf)
                local pixels=BB.tostring(g.buffers.screen)
                g.frame=nil;g:paintTo(buf)
                assert(pixels==BB.tostring(g.buffers.screen),p.game.." incremental edit mismatch")
            end
            g:freeBuffers();buf:free()
        end
        -- The final Galaxies picture must never become multicolor.
        gp.metadata.picture=true
        local gb=Galaxies:new(gp,"...#.#.")
        local render=require("kobologicpuzzles/galaxiesrender")
        local bb=BB.new(60,40,BB.TYPE_BBRGB32)
        render.paint(bb,gb,0,0,20,gb:regions(),"picture",nil,palette,render.fills(gb,palette))
        assert(not rgbFound(bb) and bb:getPixel(10,10):getColor8().a==0 and bb:getPixel(30,10):getColor8().a==255)
        bb:free();gp.metadata.picture=false
    end
    G_reader_settings:saveSetting("color_rendering",false)
end

-- Combined final phases: every game widget, profile switch, cache, normal and
-- inverse framebuffer, edit/full-redraw equivalence, previews and overviews.
do
    local BB=require("ffi/blitbuffer")
    local Palette=require("kobologicpuzzles/palette")
    local Thumbnail=require("kobologicpuzzles/thumbnail")
    local store=assert(Store.open(home.."/profile-matrix"))
    local function puzzle(kind,w,h,clues)
        return {id=kind.."-"..string.rep("e",64),game=kind,schemaVersion=1,title="Profile fixture",
            width=w,height=h,clues=clues}
    end
    local gp=puzzle("galaxies",3,2)
    gp.metadata={picture=false};gp.centers={{x=1,y=2,black=true},{x=4,y=2,black=false}}
    local sp=puzzle("slitherlink",1,2)
    sp.metadata={tiling="snub-square",faceCount=2}
    sp.vertices={{x=0,y=0},{x=0,y=40},{x=40,y=0},{x=40,y=40},{x=75,y=20}}
    sp.edges={{first=0,second=1},{first=0,second=2},{first=1,second=3},
        {first=2,second=3},{first=2,second=4},{first=3,second=4}}
    sp.faces={{x=20,y=20,clue=1,edges={0,1,2,3}},{x=52,y=20,clue=3,edges={3,4,5}}}
    local tp=puzzle("tents",3,3)
    tp.givens=".t.......";tp.rowClues={{1},{0},{0}};tp.columnClues={{1},{0},{0}}
    local bp=puzzle("battleships",3,3)
    bp.givens=".........";bp.rowClues={{2},{0},{0}};bp.columnClues={{1},{1},{0}};bp.fleet={0,1}
    local lp=puzzle("link-a-pix",3,2,{{cell=0,length=4},{cell=1,length=4},{cell=5,length=1}})
    local cases={
        {wireNonogram(902),"board","game","#....#"},
        {wireFillAPix(902),"fillapixboard","fillapixgame","##...."},
        {hashiSquare("e"),"hashiboard","hashigame","1xx2"},
        {sp,"slitherlinkboard","slitherlinkgame","#....#"},
        {gp,"galaxiesboard","galaxiesgame","...#.#."},
        {lp,"linkapixboard","linkapixgame","4..1.."},
        {puzzle("nurikabe",2,2,{2,0,0,0}),"nurikabeboard","nurikabegame","xx##"},
        {puzzle("shikaku",3,2,{2,0,4,0,0,0}),"shikakuboard","shikakugame","0,0,1,0;0,1,1,2"},
        {puzzle("shakashaka",3,2,{1,-2,-2,-1,-2,-2}),"shakashakaboard","shakashakagame",".12..."},
        {puzzle("masyu",3,3,{0,0,0,0,1,0,0,0,0}),"logicboard","logicgame","28....28."},
        {puzzle("yajilin",3,3,{-1,-1,-1,-1,0,-1,-1,-1,-1}),"logicboard","logicgame","28....28."},
        {puzzle("tapa",2,2,{3,-1,-1,-1}),"logicboard","logicgame",".##."},
        {puzzle("heyawake",2,2,{2,1001,2001,3001}),"logicboard","logicgame","#x.."},
        {puzzle("fillomino",3,2,{2,0,0,0,0,0}),"logicboard","logicgame","22.33."},
        {puzzle("akari",3,2,{-2,-2,0,-2,-2,-2}),"akariboard","akarigame","#....x"},
        {tp,"placementboard","placementgame","#.x#....."},
        {bp,"placementboard","placementgame","##.#....x"},
    }
    assert(#cases==17)
    local function samePixel(actual,expected,message)
        local a,b=actual:getColorRGB32(),expected:getColorRGB32()
        assert(a:getR()==b:getR() and a:getG()==b:getG() and a:getB()==b:getB(),message)
    end
    local function compare(g,buf,message)
        g:paintTo(buf)
        local before=BB.tostring(buf)
        g.frame=nil;g:paintTo(buf)
        assert(before==BB.tostring(buf),message)
    end
    G_reader_settings:saveSetting("color_rendering",true)
    for _,case in ipairs(cases) do
        local p,bname,gname,marks=unpack(case)
        local board=require("kobologicpuzzles/"..bname):new(p)
        local initial=board:marks()
        local record={puzzle=p,marks=initial}
        local g=require("kobologicpuzzles/"..gname):new{board=board,record=record,store=store,onExit=function() end}
        -- Every board exposes exactly one of each common action, with distinct
        -- labels and non-overlapping hit targets, in both grid and overview.
        for _,action in ipairs({"library","checkpoint","overview","restart","undo","redo","minus","plus","check"}) do
            assert(g.buttons[action],p.game.." missing "..action)
        end
        for _,overview in ipairs({false,true}) do
            g.overview=overview
            local seen={}
            for action,r in pairs(g.buttons) do
                local label=g:buttonLabel(action)
                if label then
                    assert(not seen[label],p.game.." duplicate "..label)
                    seen[label]=action
                else
                    assert(action=="frontlight")
                end
                assert(r.w>0 and r.h>0 and r.x>=0 and r.y>=0
                    and r.x+r.w<=g.layout.width and r.y+r.h<=g.layout.height,p.game.." invalid "..action)
                for other,b in pairs(g.buttons) do
                    assert(action==other or r.x+r.w<=b.x or b.x+b.w<=r.x
                        or r.y+r.h<=b.y or b.y+b.h<=r.y,p.game.." overlapping "..action.." and "..other)
                end
            end
            assert(seen[overview and "Grid" or "Overview"]=="overview")
            assert(not seen[overview and "Overview" or "Grid"])
        end
        g.overview=false
        -- Exercise the real shared zoom controls for all 17 boards, including
        -- fit-to-screen Slitherlink and Galaxies. Zoom must never edit marks.
        local initialZoom = g.zoom
        local _, _, initialScale = g:boardView()
        local initialFit = g.fit
        local function zoomStep(action, direction)
            local _, _, before = g:boardView()
            local zoom = g.zoom
            g:onButton(action)
            local _, _, after = g:boardView()
            assert(g.zoom == zoom + direction and direction * (after - before) > 0,
                p.game .. " zoom did not change board scale")
            assert(g.fit == initialFit, p.game .. " overview fit changed")
        end
        while g.zoom > Viewport.minZoom do zoomStep("minus", -1) end
        g:onButton("minus")
        assert(g.zoom == Viewport.minZoom)
        while g.zoom < Viewport.maxZoom do zoomStep("plus", 1) end
        g:onButton("plus")
        assert(g.zoom == Viewport.maxZoom)
        while g.zoom > initialZoom do zoomStep("minus", -1) end
        g:onButton("overview")
        assert(g.overview)
        zoomStep("plus", 1)
        assert(not g.overview, p.game .. " plus remained in fixed-size Overview")
        g:onButton("overview")
        assert(g.overview)
        zoomStep("minus", -1)
        assert(not g.overview, p.game .. " minus remained in fixed-size Overview")
        local _, _, restoredScale = g:boardView()
        assert(g.zoom == initialZoom and restoredScale == initialScale and board:marks() == initial)
        g:cancelAutosave()
        assert(not pcall(g.buttonLabel,g,"unknown-action"),"Unknown actions must not become Overview")
        if p.game=="galaxies" then
            assert(not g.buttons.trace and not g.buttons.ends)
            assert(g:buttonLabel("draw")=="Wall" and g:buttonLabel("cross")=="Open")
            assert(board:restoreCheckpoint(marks))
            local before=g.mode
            local x,y,scale=g:graphOrigin(false)
            g:onHold(nil,{pos=Geom:new{x=g.grid.x+x+scale,y=g.grid.y+y+scale/2}})
            assert(g.mode==before and board:marks()==marks,"Galaxies hold must not enter Slitherlink Trace")
            assert(board:restoreCheckpoint(initial))
            board.undo,board.redo={},{}
        elseif p.game=="slitherlink" then
            assert(g.buttons.trace and g:buttonLabel("trace")=="Trace")
            assert(g.buttons.ends and g:buttonLabel("ends")=="Ends")
        end
        local buf=BB.new(g.layout.width,g.layout.height,BB.TYPE_BBRGB32)
        local thumb=Thumbnail:new{record={puzzle=p,marks=marks},displayProfile="mono",dimen=Geom:new{w=62,h=62}}
        local tb=BB.new(64,64,BB.TYPE_BBRGB32)
        local originalMonoPreview
        for _,name in ipairs({"mono","color-eink","color-lcd","mono"}) do
            assert(store:updateSettings({displayProfile=name}))
            local profileType=name=="mono" and BB.TYPE_BB8 or BB.TYPE_BBRGB32
            for _,inverse in ipairs({0,1}) do
                buf:setInverse(inverse)
                g:paintTo(buf)
                assert(g.display.name==name and g.buffers.screen:getType()==profileType,p.game)
                local r=assert(g.buttons[g.mode],p.game.." active control")
                local expected=name=="mono" and BB.COLOR_BLACK or Palette.get(name).selection
                samePixel(buf:getPixel(r.x+1,r.y+1),expected,p.game.." active mode "..name)
                if inverse==1 then
                    buf:setInverse(0)
                    samePixel(buf:getPixel(r.x+1,r.y+1),expected:invert(),p.game.." night inversion")
                    buf:setInverse(1)
                end
                local change=assert(board:restoreCheckpoint(marks),p.game.." edit")
                g:refreshStroke(change)
                compare(g,buf,p.game.." edit redraw "..name.." inverse "..inverse)
                assert(board:marks()==marks)
                g.overview=true;g.frame=nil;compare(g,buf,p.game.." overview")
                g.overview=false;g.frame=nil;g:paintTo(buf)
                change=assert(board:undoStroke(),p.game.." undo")
                g:refreshStroke(change);compare(g,buf,p.game.." undo redraw "..name)
                assert(board:marks()==initial)
                assert(board:redoStroke());g.frame=nil;g:paintTo(buf)
                assert(board:marks()==marks)
                change=assert(board:restoreCheckpoint(initial));g:refreshStroke(change)
                compare(g,buf,p.game.." clear redraw "..name)
            end
            thumb.displayProfile=name;thumb:paintTo(tb,1,1)
            assert(thumb.displayKey==g.display.key,p.game.." preview cache")
            if name=="mono" then
                local pixels=BB.tostring(thumb.preview)
                if originalMonoPreview then assert(originalMonoPreview==pixels,p.game.." mono preview after switching")
                else originalMonoPreview=pixels end
            end
            if p.game=="tents" or p.game=="battleships" or p.game=="akari" then
                assert(thumb.preview:getType()==profileType,p.game.." object preview type")
                if name~="mono" then
                    local palette=Palette.get(name)
                    local pixel=thumb.preview:getPixel(10,10)
                    samePixel(pixel,p.game=="akari" and palette.lampFill or p.game=="tents" and palette.tent or palette.ship,p.game.." preview color")
                end
            end
        end
        G_reader_settings:saveSetting("color_rendering",false)
        assert(store:updateSettings({displayProfile="color-lcd"}))
        g:paintTo(buf);assert(g.display.fallback and g.buffers.screen:getType()==BB.TYPE_BB8)
        G_reader_settings:saveSetting("color_rendering",true)
        thumb:free();tb:free();g:cancelAutosave();g:freeBuffers();buf:free()
        print("Profile matrix passed: "..p.game)
    end
    G_reader_settings:saveSetting("color_rendering",false)
end

-- Regression for Android LCD color Galaxies edge edits. Exercise the same
-- small classic grid shape as the reported crash, using real RGB32 buffers.
do
    local BB = require("ffi/blitbuffer")
    local GalaxiesGame = require("kobologicpuzzles/galaxiesgame")
    local store = assert(Store.open(home .. "/galaxies-lcd-edges"))
    local puzzle = { id = "galaxies-" .. string.rep("7", 64), game = "galaxies",
        schemaVersion = 1, title = "Classic 6x6", width = 6, height = 6,
        metadata = { picture = false, source = "galaxies-pictures", sourceName = "Fixture" },
        centers = {} }
    for _, point in ipairs({ {2,2}, {8,2}, {11,3}, {2,5}, {8,6}, {4,7}, {3,9}, {8,10}, {2,11} }) do
        puzzle.centers[#puzzle.centers+1] = { x = point[1], y = point[2], black = false }
    end
    assert(Puzzle.fromWire(puzzle))
    assert(store:download(puzzle))
    G_reader_settings:saveSetting("color_rendering", true)
    assert(store:updateSettings({ displayProfile = "color-lcd" }))
    local oldEink = device.hasEinkScreen
    device.hasEinkScreen = function() return false end
    local board = Galaxies:new(puzzle)
    local g = GalaxiesGame:new{ board = board, record = store.records[puzzle.id],
        store = store, onExit = function() end }
    local buf = BB.new(g.layout.width, g.layout.height, BB.TYPE_BBRGB32)
    g:paintTo(buf)
    assert(g.display.name == "color-lcd" and not g.display.eink)
    assert(g.graphBuffer:getType() == BB.TYPE_BBRGB32)
    local graph = g.graphBuffer
    local function redraw()
        assert(g.graphDirty and not g.graphClip and not g.frame, "LCD edit must request an unclipped redraw")
        g:paintTo(buf)
        assert(g.graphBuffer == graph and not g.graphClip, "LCD edit must reuse its graph buffer")
    end
    local function tapEdge(col, row, edge, expected)
        local ox, oy, scale = g:graphOrigin(false)
        g:onTap(nil, { pos = Geom:new{ x = g.grid.x + ox + col * scale,
            y = g.grid.y + oy + row * scale } })
        assert(board.state[edge] == expected, "Galaxies tap failed to change the expected edge")
        redraw()
    end
    for _, inverse in ipairs({0, 1}) do
        buf:setInverse(inverse)
        g:paintTo(buf)
        for _, mode in ipairs({"draw", "cross"}) do
            g:onButton(mode)
            g:paintTo(buf)
            local mark = mode == "draw" and "#" or "x"
            for _ = 1, 4 do
                tapEdge(2.5, 1, board:horizontal(1, 2), mark)
                tapEdge(5, 0.5, board:vertical(0, 5), mark)
                tapEdge(2.5, 1, board:horizontal(1, 2), ".")
                tapEdge(5, 0.5, board:vertical(0, 5), ".")
            end
            g:onButton("undo"); redraw()
            assert(board.state[board:vertical(0, 5)] == mark)
            g:onButton("redo"); redraw()
            assert(board.state[board:vertical(0, 5)] == ".")
            local pixels = BB.tostring(buf)
            g.frame = nil; g:paintTo(buf)
            assert(BB.tostring(buf) == pixels, "LCD Galaxies redraw differs from fresh frame")
        end
    end
    -- Selecting LCD colors on real e-ink must preserve clipped updates.
    device.hasEinkScreen = function() return true end
    buf:setInverse(0)
    g:onButton("draw"); g:paintTo(buf)
    local ox, oy, scale = g:graphOrigin(false)
    g:onTap(nil, { pos = Geom:new{ x = g.grid.x + ox + 2.5 * scale, y = g.grid.y + oy + scale } })
    assert(g.display.eink and g.display.color and g.graphClip, "E-ink color must keep clipped updates")
    g:paintTo(buf)
    local pixels = BB.tostring(buf)
    g.frame = nil; g:paintTo(buf)
    assert(BB.tostring(buf) == pixels, "Color e-ink Galaxies clip differs from fresh frame")
    g:cancelAutosave(); g:freeBuffers(); buf:free()
    device.hasEinkScreen = oldEink
    G_reader_settings:saveSetting("color_rendering", false)
    print("Galaxies LCD edge redraw passed")
end

-- Large placement boards: real pan events, changed-cell caching, memory and
-- sync round trip with the display preference deliberately excluded from progress.
do
    local BB=require("ffi/blitbuffer")
    local Placement=require("kobologicpuzzles/placementboard")
    local PlacementGame=require("kobologicpuzzles/placementgame")
    local Palette=require("kobologicpuzzles/palette")
    local store=assert(Store.open(home.."/profile-large"))
    local function fixture(kind)
        local p={id=kind.."-"..string.rep("f",64),game=kind,schemaVersion=1,title="50×50 profile fixture",
            width=50,height=50,rowClues={},columnClues={},givens=string.rep(".",2500)}
        for i=1,50 do p.rowClues[i]={0};p.columnClues[i]={0} end
        p.rowClues[1]={1};p.columnClues[1]={1}
        if kind=="tents" then p.givens=".t"..p.givens:sub(3)
        else p.fleet={1} end
        assert(Puzzle.fromWire(p))
        return p
    end
    local puzzles={tents=fixture("tents"),battleships=fixture("battleships")}
    assert(store:updateSettings({target=0,tentsTarget=0,battleshipsTarget=0}))
    G_reader_settings:saveSetting("color_rendering",true)
    for _,p in pairs(puzzles) do
        assert(store:download(p))
        local board=Placement:new(p)
        local g=PlacementGame:new{board=board,record=store.records[p.id],store=store,onExit=function() end}
        local l=g.layout
        local buf=BB.new(l.width,l.height,BB.TYPE_BBRGB32)
        for _,name in ipairs({"mono","color-eink","color-lcd"}) do
            assert(store:updateSettings({displayProfile=name}))
            g:paintTo(buf)
            g:moveViewport(12,12)
            g:paintTo(buf)
            local l=g.layout
            local function pos(row,col)
                return Geom:new{x=l.gridX+(col-g.column+.5)*l.cell,y=l.gridY+(row-g.row+.5)*l.cell}
            end
            local row,col=g.row+1,g.column+1
            local start,finish=pos(row,col),pos(row,col+4)
            local t=os.clock()
            g.mode="fill"
            local initial=board:marks()
            local count=0
            for _=1,5 do
                g:onPan(nil,{start_pos=start,pos=finish});g:paintTo(buf)
                g:onPanRelease(nil,{pos=finish});g:paintTo(buf)
                local cached=board:warnings()
                assert(cached==board:warnings())
                local idx=(row-1)*50+col
                assert(cached[idx] and cached[idx+4],p.game.." long conflict")
                if name~="mono" then
                    local x,y=math.floor(start.x-l.cell/2)+2,math.floor(start.y-l.cell/2)+2
                    local actual=buf:getPixel(x,y):getColorRGB32()
                    local expected=Palette.get(name).conflict
                    assert(actual:getR()==expected:getR() and actual:getG()==expected:getG()
                        and actual:getB()==expected:getB(),p.game.." conflict color")
                end
                local before=BB.tostring(buf);g.frame=nil;g:paintTo(buf);assert(before==BB.tostring(buf))
                g:onButton("undo");g:paintTo(buf)
                assert(board:marks()==initial and board:warnings()~=cached)
                count=count+1
            end
            local elapsed=os.clock()-t
            local memory=0
            for _,b in pairs(g.buffers) do memory=memory+#BB.tostring(b) end
            local pixelBytes=name=="mono" and 1 or 4
            assert(#BB.tostring(g.buffers.screen)==l.width*l.height*pixelBytes)
            assert(memory<l.width*l.height*pixelBytes*2,"Unexpected buffer memory growth")
            assert(elapsed<15,"Large-grid rendering CPU regression")
            print(string.format("50x50 %s %s: %d drag/undo iterations, %.3fs CPU, %.2f MiB buffers",
                p.game,name,count,elapsed,memory/1048576))
            g:cancelAutosave()
        end
        local initial=board:marks()
        assert(board:beginStroke(g.row,g.column,"#"))
        assert(board:finishStroke())
        assert(board:marks()~=initial)
        assert(store:saveGame(board,g,true));assert(store:saveCheckpoint(board))
        g:cancelAutosave();g:freeBuffers();buf:free()
    end
    local reopened=assert(Store.open(store.root))
    assert(reopened.settings.displayProfile=="color-lcd")
    local plugin=dofile(pluginRoot.."/main.lua"):new{ui={menu={registerToMainMenu=function() end}},store=reopened}
    plugin:showHome();UI:forceRePaint()
    local fixed=plugin.home.fixedRows
    plugin.home:setSyncStatus("Testing color sync")
    assert(plugin.home.syncButton.frame.background==Palette.get("color-lcd").selectionFill)
    assert(plugin.home.fixedRows==fixed and plugin.home.syncStatus)
    plugin.home:setSyncStatus(nil)
    assert(plugin.home.syncButton.frame.background==BB.COLOR_WHITE)
    plugin:showLibrary("tents");UI:forceRePaint()
    assert(plugin.library.item_table[3].statusKind=="progress")
    plugin.library:onClose();plugin.home:onClose()
    local backups
    assert(Sync.run(reopened,function(method,path,payload)
        if method=="GET" and path=="/restore" then return {} end
        assert(method=="POST" and path=="/progress",method.." "..path)
        backups=payload.boards
        for _,progress in ipairs(backups) do assert(progress.displayProfile==nil) end
        return {savedCount=#backups,backedUpAt="2026-12-07T00:00:00Z"}
    end,{tents=true,battleships=true,advancedFilters=true}).backedUp==2)
    local fresh=assert(Store.open(home.."/profile-large-restore"))
    assert(Sync.restore(fresh,function()
        local result={}
        for _,progress in ipairs(backups) do
            progress.schemaVersion=1
            result[#result+1]={puzzle=puzzles[Puzzle.game(progress.puzzleId)],progress=progress}
        end
        return result
    end)==2)
    assert(fresh.settings.displayProfile=="auto")
    for id,r in pairs(fresh.records) do
        assert(r.marks==reopened.records[id].marks and r.completed==reopened.records[id].completed)
        assert(reopened.records[id].checkpoint==r.marks)
    end
    G_reader_settings:saveSetting("color_rendering",false)
end
do
    local BB=require("ffi/blitbuffer")
    local FillAPixGame=require("kobologicpuzzles/fillapixgame")
    local store=assert(Store.open(home.."/profile-large-picture"))
    local p=wireFillAPix(903,118,100)
    local b=FillAPix:new(p)
    local g=FillAPixGame:new{board=b,record={puzzle=p},store=store,onExit=function() end}
    local buf=BB.new(g.layout.width,g.layout.height,BB.TYPE_BBRGB32)
    G_reader_settings:saveSetting("color_rendering",true)
    for _,name in ipairs({"mono","color-eink","color-lcd"}) do
        assert(store:updateSettings({displayProfile=name}))
        g:paintTo(buf);g:moveViewport(30,40);g:paintTo(buf)
        local row,col=g.row+1,g.column+1
        local l=g.layout
        local first=Geom:new{x=l.gridX+1.5*l.cell,y=l.gridY+1.5*l.cell}
        local last=Geom:new{x=first.x+5*l.cell,y=first.y}
        local t=os.clock()
        for _=1,5 do
            g:onPan(nil,{start_pos=first,pos=last});g:paintTo(buf)
            g:onPanRelease(nil,{pos=last});g:paintTo(buf)
            assert(b:get(row,col)=="#")
            local pixels=BB.tostring(buf);g.frame=nil;g:paintTo(buf);assert(pixels==BB.tostring(buf))
            g:onButton("undo");g:paintTo(buf);assert(b:get(row,col)==".")
        end
        g.overview=true;g.frame=nil;g:paintTo(buf);g.overview=false;g.frame=nil
        local elapsed=os.clock()-t
        local bytes=0
        for _,buffer in pairs(g.buffers) do bytes=bytes+#BB.tostring(buffer) end
        assert(elapsed<15 and bytes<l.width*l.height*(name=="mono" and 1 or 4)*2)
        print(string.format("118x100 fill-a-pix %s: 5 drag/undo iterations and overview, %.3fs CPU, %.2f MiB buffers",name,elapsed,bytes/1048576))
        g:cancelAutosave()
    end
    g:freeBuffers();buf:free()
    G_reader_settings:saveSetting("color_rendering",false)
end
-- LCD single-touch panning must repaint during the gesture, not on release.
-- Use the same gesture events as the real widget and the actual screen buffer.
do
    local BB = require("ffi/blitbuffer")
    local Game = require("kobologicpuzzles/game")
    local store = assert(Store.open(home .. "/live-lcd-pan"))
    local puzzle = squarePuzzle(80)
    assert(store:download(puzzle))
    assert(store:updateSettings({clueLimit = 2}))
    local board = Board:new(puzzle, "#" .. string.rep(".", 6399))
    local game = Game:new{board = board, record = store.records[puzzle.id],
        store = store, onExit = function() end}
    local original = board:marks()
    local oldEink = device.hasEinkScreen
    local function point(x, y) return Geom:new{x=x,y=y} end
    G_reader_settings:saveSetting("color_rendering", true)
    UI:show(game)
    for _,case in ipairs({
        {"color-lcd",false,true}, {"auto",false,true},
        {"mono",false,false}, {"color-eink",false,false},
        {"color-lcd",true,false}, {"mono",true,false},
    }) do
        local profile, eink, live = unpack(case)
        device.hasEinkScreen = function() return eink end
        assert(store:updateSettings({displayProfile=profile}))
        game:onButton("pan")
        game:moveViewport(1,1)
        UI:forceRePaint()
        local l = game.layout
        local start = point(l.gridX+6*l.cell,l.gridY+6*l.cell)
        local mid = point(start.x-2*l.cell,start.y-l.cell)
        local last = point(start.x-4*l.cell,start.y-3*l.cell)
        local before = BB.tostring(device.screen.bb)
        assert(game:onGesture{ges="pan",start_pos=start,pos=mid})
        assert(game.row==(live and 2 or 1) and game.column==(live and 3 or 1),profile)
        UI:forceRePaint()
        if live then assert(before~=BB.tostring(device.screen.bb),"LCD pan did not repaint before release") end
        assert(game:onGesture{ges="pan",start_pos=start,pos=last})
        assert(game.row==(live and 4 or 1) and game.column==(live and 5 or 1))
        UI:forceRePaint()
        if live then
            local pixels=BB.tostring(device.screen.bb)
            game.frame=nil;game:requestRefresh("ui");UI:forceRePaint()
            assert(pixels==BB.tostring(device.screen.bb),"Live viewport differs from full redraw")
        end
        assert(game:onGesture{ges="pan_release",pos=last})
        assert(game.row==4 and game.column==5 and not game.motion and board:marks()==original)
        game:cancelAutosave()
    end
    device.hasEinkScreen=oldEink
    assert(store:updateSettings({displayProfile="color-lcd"}))
    game:moveViewport(1,1);UI:forceRePaint()
    local l=game.layout
    local start=point(l.gridX+6*l.cell,l.gridY+6*l.cell)
    local mid=point(start.x-2*l.cell,start.y-l.cell)
    local last=point(start.x-4*l.cell,start.y-3*l.cell)
    -- Promoting the same gesture to two fingers must not accumulate the
    -- provisional single-finger displacement.
    game:onGesture{ges="pan",start_pos=start,pos=mid}
    game:onGesture{ges="two_finger_pan",start_pos=start,pos=last}
    game:onGesture{ges="two_finger_pan_release",pos=last}
    assert(game.row==4 and game.column==5 and board:marks()==original)
    game:moveViewport(1,1);UI:forceRePaint()
    -- The same behavior applies when starting in a clue gutter, even in Fill mode.
    game:onButton("fill")
    start=point(l.gridX-3,l.gridY+5*l.cell)
    mid=point(start.x-2*l.cell,start.y-l.cell)
    game:onGesture{ges="pan",start_pos=start,pos=mid}
    assert(game.column==3 and game.row==2 and not game.motion.paint)
    game:onGesture{ges="pan_release",pos=mid}
    assert(board:marks()==original)
    game:moveViewport(1,1);UI:forceRePaint()
    -- Hidden clues are revealed before release, and a cancelled motion restores them.
    game:onButton("pan")
    l=game.layout
    start=point(l.gridX+5,l.gridY+5)
    mid=point(start.x+2*l.cell,start.y+2*l.cell)
    game:onGesture{ges="pan",start_pos=start,pos=mid}
    assert(game.layout.leftReveal==2 and game.layout.topReveal==2)
    game:onGesture{ges="pinch",pos=mid}
    assert(game.layout.leftReveal==0 and game.layout.topReveal==0)
    -- An editing gesture still paints rather than moving the viewport.
    game:onButton("fill")
    start=point(l.gridX+1.5*l.cell,l.gridY+1.5*l.cell)
    mid=point(start.x+2*l.cell,start.y)
    game:onGesture{ges="pan",start_pos=start,pos=mid}
    assert(game.row==1 and game.column==1 and game.motion.paint and board:get(2,4)=="#")
    game:onGesture{ges="pan_release",pos=mid}
    assert(board:marks()~=original and #board.undo>0)
    game:cancelAutosave()
    game:onClose()
    G_reader_settings:saveSetting("color_rendering", false)
end
print("LCD live-pan regression checks passed.")

print("All display-profile regression and performance checks passed.")

-- Title language selection must never change stored definitions or progress.
do
    local store = assert(Store.open(home .. "/translation-smoke"))
    local puzzle = smallPuzzle(901)
    puzzle.title = "Снег"
    puzzle.titleTranslations = { original = puzzle.title, values = { en = "Snow", nl = "Sneeuw" } }
    assert(Puzzle.title(puzzle, "en") == "Snow")
    assert(Puzzle.title(puzzle, "nl") == "Sneeuw")
    assert(Puzzle.title(puzzle, "original") == "Снег")
    assert(Puzzle.title(puzzle, "de") == "Снег")
    puzzle.metadata = {difficulty = 3}
    assert(store:download(puzzle))
    assert(store:updateSettings({titleLanguage = "nl", titleLanguages = {"en", "nl", "de"}}))
    assert(store:saveMetadata(puzzle.id, { titleTranslations = { original = puzzle.title, values = { de = "Schnee", nl = "Sneeuw" } } }))
    assert(store.records[puzzle.id].puzzle.metadata.difficulty == 3)
    assert(store:saveMetadata(puzzle.id, { difficulty = 4 }))
    local reopened = assert(Store.open(home .. "/translation-smoke"))
    local stored = reopened.records[puzzle.id].puzzle
    assert(stored.title == "Снег" and reopened.settings.titleLanguage == "nl" and stored.metadata.difficulty == 4)
    assert(Puzzle.title(stored, "de") == "Schnee")
    assert(Puzzle.title(stored, "en") == "Snow")
    assert(Puzzle.title({id = 901, title = "Other", titleTranslations = puzzle.titleTranslations}, "en") == "Other")
end
print("Offline title translation regression checks passed.")

do
    local B=require("kobologicpuzzles/logigramboard")
    local p={width=2,height=2,categories={{label="Person",values={"A","B"}},{label="Pet",values={"Cat","Dog"}}},
        hints={"A has dog."},story="",solution="x++x"}
    assert(B.validPuzzle(p))
    local b=B:new(p)
    assert(b:marks()=="....0")
    assert(B.validMarks(p,".++.1",true))
    assert(not B.validMarks(p,"++++1",true))
    assert(b:set(5,"1") and b:history(true) and b:marks()=="....0")
end

-- Auto-fill conveniences must not use the publisher answer, overwrite
-- manual entries, change clue flags, or split an assisted move into undo steps.
do
    local B=require("kobologicpuzzles/logigramboard")
    local p={width=3,height=3,hints={"Fixture"}}
    local b=B:new(p)
    local blank=b:marks()
    assert(b:set(1,"+",{logicgridAutoExclude=true}))
    assert(b:marks():sub(1,9)=="+xxx..x.." and b:marks():sub(10)==blank:sub(10))
    local assisted=b:marks()
    assert(b:history(true) and b:marks()==blank)
    assert(b:history(false) and b:marks()==assisted)
    assert(b:set(2,".",{logicgridAutoExclude=true}) and b:marks():sub(2,2)==".")
    b=B:new(p)
    assert(b:set(1,"x",{logicgridAutoLast=true}))
    assert(b:set(2,"x",{logicgridAutoLast=true}))
    assert(b:marks():sub(1,9)=="xx+......")
    b=B:new(p)
    local marks="xx.xx...."..blank:sub(10)
    assert(b:withAssists(marks,{logicgridAutoLast=true})==marks)
    b=B:new(p)
    local ac2=b:relationIndex(1,1,3,2)
    local ac3=b:relationIndex(1,1,3,3)
    local bc2=b:relationIndex(2,1,3,2)
    local bc3=b:relationIndex(2,1,3,3)
    assert(b:set(1,"+"))
    assert(b:set(ac2,"x"))
    assert(b:set(ac3,"+",{logicgridAutoPropagate=true}))
    assert(b:marks():sub(bc2,bc2)=="x" and b:marks():sub(bc3,bc3)=="+" and b:marks():sub(2,2)==".")
    b=B:new(p);assert(b:set(1,"+"));assert(b:set(ac3,"+"))
    assert(b:set(bc3,"x",{logicgridAutoExclude=true,logicgridAutoLast=true,logicgridAutoPropagate=true}))
    assert(b:marks():sub(ac3,ac3)=="+" and b:marks():sub(bc3,bc3)=="x")
    local before=b:marks()
    assert(b:set(b.total+1,"1",{logicgridAutoExclude=true,logicgridAutoLast=true,logicgridAutoPropagate=true}))
    assert(b:marks()==before:sub(1,-2).."1")
end
-- Full triangular Logigram layout keeps the original pair-major storage.
do
    local B=require("kobologicpuzzles/logigramboard")
    for n=2,8 do for k=2,8 do
        local board=B:new({width=n,height=k,hints={"Fixture"}})
        local seen,count={},0
        local side=(k-1)*n
        for r=1,side do for c=1,side do
            local index=board:gridIndex(r,c)
            if math.floor((r-1)/n)+math.floor((c-1)/n)>=k-1 then assert(not index)
            else
                assert(index and not seen[index]);seen[index]=true;count=count+1
                local rr,cc=board:gridPosition(index)
                assert(rr==r and cc==c)
            end
        end end
        assert(count==board.total)
        for i,pair in ipairs(board.pairs) do
            for r=1,n do for c=1,n do
                assert(board:gridIndex((pair[1]-1)*n+r,(k-pair[2])*n+c)==(i-1)*n*n+(r-1)*n+c)
            end end
        end
    end end

    local p={id="logicgrid-"..string.rep("b",64),game="logicgrid",schemaVersion=1,title="Full grid fixture",
        width=4,height=5,categories={},story="",hints={"A sample clue."},solution=string.rep("+xxxx+xxxx+xxxx+",10)}
    for a=1,p.height do
        p.categories[a]={label="Category "..a,values={"One","Two","Three","Four"}}
    end
    assert(Puzzle.fromWire(p))
    local store=assert(Store.open(home.."/logigram-full-grid"))
    assert(store:download(p))
    local board=B:new(p)
    local G=require("kobologicpuzzles/logigramgame")
    local game=G:new{board=board,record=store.records[p.id],store=store,onExit=function() end}
    UI:show(game);UI:forceRePaint()
    local side=(p.height-1)*p.width
    assert(game.layout.columns==side and game.layout.rows==side)
    assert(game.buttons.library.x==game.toolbar.pad and game.buttons.library.y==game.toolbar.pad)
    assert(game.buttons.library.x<game.buttons.settings.x and game.buttons.settings.x<game.buttons.clues.x)
    local function tapButton(action)
        local r=assert(game.buttons[action])
        game:onTap(nil,{pos={x=r.x+r.w/2,y=r.y+r.h/2}});UI:forceRePaint()
    end
    tapButton("settings")
    local dialog=UI:getTopmostVisibleWidget()
    assert(dialog.title=="Logic Grid settings")
    dialog.buttons[1][1].callback()
    assert(store.settings.logicgridAutoExclude)
    UI:getTopmostVisibleWidget().buttons[1][1].callback()
    assert(not store.settings.logicgridAutoExclude)
    UI:getTopmostVisibleWidget().buttons[4][1].callback()
    assert(UI:getTopmostVisibleWidget()==game)
    local function tap(row,col)
        local l=game.layout
        return game:onTap(nil,{pos={x=l.gridX+(col-game.column+.5)*l.cell,y=l.gridY+(row-game.row+.5)*l.cell}})
    end
    local index=board:gridIndex(1,1)
    tap(1,1);assert(board:marks():sub(index,index)=="+")
    local previous=board:marks()
    tap(side,side);assert(board:marks()==previous)
    UI:forceRePaint()
    tapButton("no");tap(1,2);UI:forceRePaint()
    assert(board:marks():sub(board:gridIndex(1,2),board:gridIndex(1,2))=="x")
    device.screen.bb:writePNG(home.."/logigram-fit.png")
    tapButton("undo");tapButton("cycle");assert(board:marks()==previous)
    game:zoomBy(3);UI:forceRePaint()
    assert(game.layout.columns<side and game.layout.rows<side)
    game:pan(-10000,-10000);UI:forceRePaint()
    assert(game.column>1 and game.row>1 and board:marks()==previous)
    game:pan(10000,10000);UI:forceRePaint()
    assert(game.row==1 and game.column==1)
    local l=game.layout
    local start={x=l.gridX+2*l.cell,y=l.gridY+2*l.cell}
    game:onPan(nil,{start_pos=start,pos=start})
    game:onPanRelease(nil,{pos={x=start.x-l.cell*2,y=start.y-l.cell*2}})
    assert(game.row>1 and game.column>1 and board:marks()==previous)
    UI:forceRePaint()
    device.screen.bb:writePNG(home.."/logigram-zoom.png")
    -- Check jumps back to an incorrect mark, even from a panned viewport.
    local wrong=board:gridIndex(1,2)
    board:set(wrong,"+");game.dirty=true;assert(game:save())
    game:checkSolution();assert(game.error==wrong and game.row==1 and game.column==1)
    game:zoomBy(0,true);UI:forceRePaint()
    tapButton("clues")
    assert(game.clues)
    for _,target in ipairs(game.targets) do
        local r=target[1]
        if r.y>game.toolbar.top and r.y<game.toolbar.footer then target[2]();break end
    end
    assert(board:marks():sub(-1)=="1")
    tapButton("clues")
    assert(not game.clues and game.layout.columns==side and game.layout.rows==side)
    local rotation=device.screen:getRotationMode()
    device.screen:setRotationMode(device.screen.DEVICE_ROTATED_CLOCKWISE)
    game:onSetDimensions();UI:forceRePaint()
    assert(game.layout.columns==side and game.layout.rows==side)
    device.screen.bb:writePNG(home.."/logigram-landscape.png")
    device.screen:setRotationMode(rotation)
    game:onSetDimensions();UI:forceRePaint()
    game:zoomBy(3);game:pan(10000,10000)
    local Display=require("kobologicpuzzles/displayprofile")
    local originalResolve=Display.resolve
    Display.resolve=function() return {name="color-lcd",eink=false} end
    l=game.layout
    start={x=l.gridX+l.cell,y=l.gridY+l.cell}
    local endPos={x=start.x-l.cell*2,y=start.y-l.cell*2}
    game:onPan(nil,{start_pos=start,pos=endPos})
    assert(game.row>1 and game.column>1,"LCD panning must move before release")
    local liveRow,liveColumn=game.row,game.column
    game:onPanRelease(nil,{pos=endPos})
    assert(game.row==liveRow and game.column==liveColumn,"Release must not double-pan")
    Display.resolve=originalResolve
    assert(game:onClose())
    local reopened=assert(Store.open(home.."/logigram-full-grid"))
    local saved=reopened.records[p.id]
    assert(saved.marks==board:marks() and saved.row==liveRow and saved.column==liveColumn and saved.zoom==game.zoom)
end
print("Full Logigram grid, zoom, panning, clue toggling and saved marks passed.")

print("Kobo logic, sync recovery, and KOReader UI smoke checks passed. Screenshots in " .. home)
