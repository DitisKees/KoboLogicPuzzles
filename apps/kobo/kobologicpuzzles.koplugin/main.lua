local LogigramGame = require("kobologicpuzzles/logigramgame")
local Battery = require("kobologicpuzzles/battery")
local Device = require("device")
local Board = require("kobologicpuzzles/board")
local Display = require("kobologicpuzzles/displayprofile")
local LogicGame = require("kobologicpuzzles/logicgame")
local API = require("kobologicpuzzles/api")
local TLS = require("kobologicpuzzles/tls")
local ButtonDialog = require("ui/widget/buttondialog")
local ConfirmBox = require("ui/widget/confirmbox")
local DataStorage = require("datastorage")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")
local ShikakuGame = require("kobologicpuzzles/shikakugame")
local AkariGame = require("kobologicpuzzles/akarigame")
local ShakashakaGame = require("kobologicpuzzles/shakashakagame")
local HashiGame = require("kobologicpuzzles/hashigame")
local Home = require("kobologicpuzzles/home")
local InfoMessage = require("ui/widget/infomessage")
local InputDialog = require("ui/widget/inputdialog")
local NetworkMgr = require("ui/network/manager")
local GalaxiesGame = require("kobologicpuzzles/galaxiesgame")
local PlacementGame = require("kobologicpuzzles/placementgame")
local LinkGame = require("kobologicpuzzles/linkapixgame")
local NurikabeGame = require("kobologicpuzzles/nurikabegame")
local Puzzle = require("kobologicpuzzles/puzzle")
local PuzzleMenu = require("kobologicpuzzles/puzzlemenu")
local Slitherlink = require("kobologicpuzzles/slitherlinkboard")
local SlitherlinkGame = require("kobologicpuzzles/slitherlinkgame")
local Store = require("kobologicpuzzles/store")
local Sync = require("kobologicpuzzles/sync")
local Trapper = require("ui/trapper")
local UIManager = require("ui/uimanager")
local Update = require("kobologicpuzzles/update")
local UpdateArchive = require("kobologicpuzzles/updatearchive")
local Viewport = require("kobologicpuzzles/viewport")
local WidgetContainer = require("ui/widget/container/widgetcontainer")
local logger = require("logger")
local time = require("ui/time")
local _ = require("gettext")

local LogicPuzzles = WidgetContainer:extend{ name = "kobologicpuzzles", is_doc_only = false }
local gameWidgets = { nonogram = Game, hashi = HashiGame, ["fill-a-pix"] = FillAPixGame, slitherlink = SlitherlinkGame, nurikabe = NurikabeGame, galaxies = GalaxiesGame,
    tents = PlacementGame, battleships = PlacementGame, ["link-a-pix"] = LinkGame,
    shikaku = ShikakuGame, shakashaka = ShakashakaGame, akari = AkariGame, masyu = LogicGame, tapa = LogicGame, yajilin = LogicGame, heyawake = LogicGame, fillomino = LogicGame, logicgrid = LogigramGame }

local function notice(text)
    UIManager:show(InfoMessage:new{ text = text })
end

local function backupLabel(timestamp)
    if type(timestamp) == "string" then
        local date, time = timestamp:match("^(%d%d%d%d%-%d%d%-%d%d)T(%d%d:%d%d)")
        if date then return "Last backup  " .. date .. " " .. time .. " UTC" end
    end
    return "No progress backup yet"
end

-- Check at plugin entry, before expensive operations and periodically while
-- awake. Gestures normally use the last sample rather than reading power
-- hardware on each pan event. A blocked action checks charging again.
function LogicPuzzles:checkBattery(interactive, quiet, cached)
    if not self.store then return true end
    local enabled = self.store.settings.batteryProtection ~= false
    if enabled and cached and self.batteryState and self.batteryState ~= "critical"
        and self.batteryLastCheck and time.now() - self.batteryLastCheck < time.s(5) then return true end
    self.batteryLastCheck = time.now()
    local capacity, charging
    if enabled then capacity, charging = Battery.read(Device) end
    local state = Battery.state(enabled, capacity, charging, self.batteryState)
    self.batteryState = state
    if capacity then self.batteryCapacity = capacity end
    if state ~= "critical" then
        self.batteryCriticalShown, self.batterySavedGame, self.batterySaved = nil, nil, nil
        if self.batteryDialog and UIManager:isWidgetShown(self.batteryDialog) then
            UIManager:close(self.batteryDialog)
        end
        self.batteryDialog = nil
    end
    if state == "normal" then
        self.batteryWarned = nil
        return true
    end

    local canNotify = not quiet and not self.busy and not self.batterySuspended and not Device.screen_saver_mode
    if state == "warning" then
        if canNotify and not self.batteryWarned and not (self.game and (self.game.motion or self.game.cycleTap)) then
            self.batteryWarned = true
            UIManager:show(InfoMessage:new{
                text = string.format("Battery low — %d%%.\nConnect a charger soon. At 5%%, gameplay and sync will pause.", self.batteryCapacity),
                timeout = 5, modal = true,
            })
        end
        return true
    end

    self.batteryWarned = true
    if self.game and self.batterySavedGame ~= self.game then
        -- Finish any provisional stroke/tap and commit it before showing a
        -- protection dialog, including when a timer fires mid-gesture.
        self.batterySavedGame = self.game
        self.batterySaved = self.game:flushForBattery()
    end
    if canNotify and (interactive or not self.batteryCriticalShown)
        and not (self.batteryDialog and UIManager:isWidgetShown(self.batteryDialog)) then
        self.batteryCriticalShown = true
        local progress = ""
        if self.game then
            progress = (self.batterySaved or (not self.game.pendingSave and not self.game:viewChanged())) and "\nPuzzle progress saved."
                or "\nLatest progress could not be saved. Connect a charger and retry leaving the board."
        end
        local game = self.game
        local dialog
        local buttons = {}
        -- Only offer direct exit if the board itself is visible. A checkpoint,
        -- restart or other confirmation underneath the warning must be
        -- dismissed normally, not left alive after its board has closed.
        if game and UIManager:getTopmostVisibleWidget() == game then
            buttons[#buttons + 1] = {{ text = "Return to library", callback = function()
                UIManager:close(dialog)
                if self.game == game and UIManager:getTopmostVisibleWidget() == game then
                    game:onClose()
                end
            end }}
        end
        buttons[#buttons + 1] = {{ text = "Dismiss", callback = function() UIManager:close(dialog) end }}
        dialog = ButtonDialog:new{
            title = string.format("Battery critically low — %d%%.%s\n\nGameplay, sync and updates are paused. Connect a charger to continue. You can still return to the library or exit the plugin.", self.batteryCapacity, progress),
            buttons = buttons, modal = true, honor_silent_mode = false,
        }
        self.batteryDialog = dialog
        UIManager:show(dialog)
    end
    return false
end

function LogicPuzzles:stopBatteryMonitor()
    if self.batteryTask then
        UIManager:unschedule(self.batteryTask)
        self.batteryTask = nil
    end
end

function LogicPuzzles:scheduleBatteryMonitor()
    if not self.home or self.batteryTask or self.batterySuspended
        or self.store.settings.batteryProtection == false or not Battery.supported(Device) then return end
    local function task()
        if self.batteryTask ~= task then return end
        self.batteryTask = nil
        if self.home then
            self:checkBattery(false)
            self:scheduleBatteryMonitor()
        end
    end
    self.batteryTask = task
    UIManager:scheduleIn(Battery.interval, task)
end

function LogicPuzzles:resumeBatteryMonitor()
    self.batterySuspended = false
    self:checkBattery(false)
    self:scheduleBatteryMonitor()
end

function LogicPuzzles:init()
    self.ui.menu:registerToMainMenu(self)
end

function LogicPuzzles:addToMainMenu(menu_items)
    menu_items.kobologicpuzzles = {
        text = "Kobo Logic Puzzles",
        sorting_hint = "tools",
        callback = function() self:showHome() end,
    }
end

-- A display preference only; never filter the underlying store or sync queue.
function LogicPuzzles:showPuzzle(record, serverStatus)
    if not self.store.settings.hideSolved then return true end
    if record and record.syncConflict then return true end
    if record and record.marks then return not record.completed end
    return serverStatus ~= "solved"
end

function LogicPuzzles:homeStatus()
    local counts = {}
    for id, record in pairs(self.store.records) do
        if self:showPuzzle(record) and not Puzzle.gameHidden(self.store.settings, Puzzle.game(id)) then
            local game = Puzzle.game(id)
            counts[game] = (counts[game] or 0) + 1
        end
    end
    local resume = self.store.records[self.store.settings.lastPlayedId]
    if not resume or not resume.marks or resume.completed or Puzzle.gameHidden(self.store.settings, Puzzle.game(resume.puzzle.id)) then
        resume = nil
        for _, record in ipairs(self.store:list()) do
            if not record.marks or record.completed then break end
            local game = Puzzle.game(record.puzzle.id)
            if not Puzzle.gameHidden(self.store.settings, game) then
                resume = resume or record
                if game == self.store.settings.lastGame then
                    resume = record
                    break
                end
            end
        end
    end
    return counts, resume
end

function LogicPuzzles:showHome()
    if self.home then return end
    if not self.store then
        local store, err = Store.open(DataStorage:getDataDir() .. "/kobologicpuzzles")
        if not store then return notice("Could not open the local puzzle library.\n" .. tostring(err)) end
        self.store = store
    end
    local counts, resume = self:homeStatus()
    self.home = Home:new{
        counts = counts, resume = resume, hiddenGames = self.store.settings.hiddenGames, backup = backupLabel(self.store.settings.lastBackup),
        titleLanguage = self.store.settings.titleLanguage,
        displayProfile = self.store.settings.displayProfile,
        openGame = function(game) self:showLibrary(game) end,
        continueGame = function(id) self:showGame(id) end,
        sync = function() self:sync() end,
        settings = function() self:settings() end,
        onBatterySuspend = function()
            self.batterySuspended = true
            self:stopBatteryMonitor()
            self:checkBattery(false, true)
        end,
        onBatteryResume = function() self:resumeBatteryMonitor() end,
        onBatteryPowerChange = function() self:checkBattery(false) end,
        onExit = function()
            self:stopBatteryMonitor()
            self.batterySuspended = false
            self.batteryCriticalShown = nil
            if self.batteryDialog and UIManager:isWidgetShown(self.batteryDialog) then UIManager:close(self.batteryDialog) end
            self.batteryDialog = nil
            self.home = nil
        end,
    }
    UIManager:show(self.home)
    local messages = {}
    if self.store.recoveryNotice then
        messages[#messages + 1] = self.store.recoveryNotice
        self.store.recoveryNotice = nil
    end
    if self.store.skipped then
        messages[#messages + 1] = string.format("%d local puzzle files could not be read.\n\nUse Sync now to look for backed-up progress.",
            self.store.skipped)
        self.store.skipped = nil
    end
    if #messages > 0 then notice(table.concat(messages, "\n\n")) end
    self:resumeBatteryMonitor()
end

function LogicPuzzles:updateHome()
    if not self.home then return end
    self.home.counts, self.home.resume = self:homeStatus()
    self.home.backup = backupLabel(self.store.settings.lastBackup)
    self.home.displayProfile = self.store.settings.displayProfile
    self.home.titleLanguage = self.store.settings.titleLanguage
    self.home.hiddenGames = self.store.settings.hiddenGames
    self.home:rebuild(true)
    UIManager:setDirty(self.home, "ui")
end

function LogicPuzzles:libraryItems(game)
    game = game or self.store.settings.lastGame
    local items = {
        { text = "Browse server catalog", callback = function() self:browse() end },
        { text = "Game settings", callback = function() self:gameSettings(game) end },
    }
    for _, record in ipairs(self.store:list(game)) do
        if self:showPuzzle(record) then
            local puzzle = record.puzzle
            local progressLabel
            if (game ~= "nonogram" and not record.marks)
                or (game == "akari" and not record.marks:find("[#x]")) then
                progressLabel = "Not started"
            elseif game ~= "nonogram" and record.completed then
                progressLabel = "Solved"
            else
                local marks = record.marks or ""
                local placed, total
                if game == "hashi" then
                    placed, total = Puzzle.rules(puzzle.id).bridgeTotals(puzzle, marks)
                elseif game == "slitherlink" or game == "galaxies" or game == "link-a-pix" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game) then
                    placed, total = Puzzle.rules(puzzle.id).progress(puzzle, marks)
                else
                    local _, marked = marks:gsub("[#x]", "")
                    placed, total = marked, puzzle.width * puzzle.height
                end
                local progress = math.min(100, math.floor(100 * placed / total))
                progressLabel = placed > 0 and progress == 0 and "<1%" or progress .. "%"
                if record.completed then progressLabel = progressLabel .. "  Solved" end
            end
            items[#items + 1] = {
                text = Puzzle.title(puzzle, self.store.settings.titleLanguage),
                details = PuzzleMenu.details(puzzle.metadata, game, puzzle.author),
                mandatory = game == "slitherlink" and string.format("%d cells  %s", puzzle.metadata.faceCount, progressLabel)
                    or string.format("%d×%d  %s", puzzle.width, puzzle.height, progressLabel),
                displayProfile = self.store.settings.displayProfile,
                statusKind = record.syncConflict and "conflict" or record.completed and "solved"
                    or record.marks and "progress" or nil,
                preview = (record.marks or game == "nurikabe" or game == "galaxies" or game == "link-a-pix" or game == "shakashaka" or game == "akari" or Puzzle.isLogicGrid(game) or Puzzle.isPlacement(game)) and record,
                callback = function() self:showGame(puzzle.id) end,
                hold_callback = function() self:deleteLocalPuzzle(puzzle.id) end,
            }
            if record.syncConflict then items[#items].mandatory = "Sync conflict" end
        end
    end
    if #items == 2 then
        local message = self.store.settings.hideSolved and #self.store:list(game) > 0
            and "No unsolved offline puzzles" or "No offline puzzles yet"
        items[#items + 1] = { text = message, select_enabled = false }
    end
    return items
end

function LogicPuzzles:showLibrary(game)
    self:showHome()
    if not self.home or not self:checkBattery(true) then return end
    game = game or self.store.settings.lastGame
    if Puzzle.gameHidden(self.store.settings, game) then game = Puzzle.visibleGames(self.store.settings)[1] end
    if self.library then return self.store.settings.lastGame == game end
    local ok, err = self.store:updateSettings({ lastGame = game })
    if not ok then
        notice(tostring(err))
        return
    end
    local library = PuzzleMenu:new{
        title = Puzzle.gameNames[game] .. " library",
        item_table = self:libraryItems(game),
        is_borderless = true,
        is_popout = false,
        close_callback = function()
            self.library = nil
            self:updateHome()
        end,
    }
    self.library = library
    UIManager:show(library)
    return true
end

function LogicPuzzles:updateLibrary()
    if self.library then
        self.library:switchItemTable(nil, self:libraryItems(), self.library:getFirstVisibleItemIndex())
    end
end

function LogicPuzzles:deleteLocalPuzzle(id)
    if not self:checkBattery(true) then return end
    local record = self.store.records[id]
    if not record then return end
    local detail = "\n\nAny server backup is kept."
    if record.dirty then detail = detail .. " Unsynced moves on this Kobo will be lost." end
    UIManager:show(ConfirmBox:new{
        text = 'Delete "' .. Puzzle.title(record.puzzle, self.store.settings.titleLanguage) .. '" from this Kobo?' .. detail,
        ok_text = "Delete local puzzle",
        ok_callback = function()
            if not self:checkBattery(true) then return end
            local ok, err = self.store:delete(id)
            self:updateLibrary()
            self:updateHome()
            if not ok then notice(tostring(err)) end
        end,
    })
end

function LogicPuzzles:reviewConflict(id)
    if not self:checkBattery(true) then return end
    local record = self.store.records[id]
    if not record or not record.syncConflict then return end
    local dialog
    local function choose(keepLocal)
        UIManager:close(dialog)
        if not self:checkBattery(true) then return end
        local ok, err = self.store:resolveProgress(id, keepLocal)
        if not ok then return notice(tostring(err)) end
        self:updateLibrary()
        self:updateHome()
        if keepLocal then self:sync() end
    end
    dialog = ButtonDialog:new{
        -- KOReader stacks non-modal widgets underneath modal library screens.
        modal = true,
        title = Puzzle.title(record.puzzle, self.store.settings.titleLanguage) .. "\n" .. (record.syncConflict.missing
            and "There is no longer a saved copy on the server."
            or "This Kobo and the server have different progress."),
        buttons = {
            {{ text = "Keep this Kobo’s copy", callback = function() choose(true) end }},
            {{ text = record.syncConflict.missing and "Discard local progress" or "Use server copy",
                callback = function() choose(false) end }},
            {{ text = "Decide later", callback = function() UIManager:close(dialog) end }},
        },
    }
    UIManager:show(dialog)
end

function LogicPuzzles:showGame(id)
    local record = self.store.records[id]
    if not record or self.game or not self:checkBattery(true) then return end
    local game = Puzzle.game(id)
    if not self:showLibrary(game) then return end
    if self.catalog then self.catalog:onClose() end
    -- Every entry point (library, Continue, or server catalog) must resolve
    -- progress conflicts before allowing the board to be edited.
    if record.syncConflict then return self:reviewConflict(id) end
    local widget = gameWidgets[game]
    local rules = Puzzle.rules(id)
    local fetchSolution = game == "nonogram" or game == "nurikabe" or game == "link-a-pix" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game)
    self.game = widget:new{
        board = rules:new(record.puzzle, record.marks, (game == "nonogram" or game == "fill-a-pix") and self.store.settings or nil),
        record = record,
        store = self.store,
        batteryCheck = function(interactive, cached, quiet) return self:checkBattery(interactive, quiet, cached) end,
        cycleTapDelay = game == "nonogram" and 0.15 or nil,
        showGridNumbers = game == "nonogram" and self.store.settings.nonogramNumbers,
        fetchSolution = fetchSolution and function(active) self:fetchSolution(active) end or nil,
        onExit = function()
            self.game = nil
            self.batterySavedGame, self.batterySaved = nil, nil
            self:updateLibrary()
        end,
    }
    local ok, err = self.store:updateSettings({ lastPlayedId = id })
    if not ok then logger.warn("Kobo Logic Puzzles: could not remember the last puzzle", err) end
    UIManager:show(self.game, "full")
end

local function input(title, value, hint, save, numeric, description, secret)
    local dialog
    dialog = InputDialog:new{
        title = title, input = tostring(value), input_hint = hint, description = description, modal = true,
        input_type = (numeric or type(value) == "number") and "number" or nil,
        text_type = secret and "password" or nil,
        buttons = {{
            { text = "Cancel", callback = function() UIManager:close(dialog) end },
            { text = "Save", is_enter_default = true, callback = function()
                local ok, err = save(dialog:getInputText())
                if ok then UIManager:close(dialog) else notice(tostring(err)) end
            end },
        }},
    }
    UIManager:show(dialog)
    dialog:onShowKeyboard()
end

function LogicPuzzles:editServer()
    local current = self.store.settings.server
    local credential = self.store:serverCredential()
    -- Settings may have been lost but the independently stored token may
    -- survive. Suggest its validated HTTPS origin; the user must confirm
    -- the full URL (including a possible deployment path).
    local suggested = current
    if current == "" and credential and TLS.origin(credential.origin) == credential.origin then
        suggested = credential.origin
    end
    input("Home server URL", suggested, "https://puzzles.example.com", function(value)
        local address = API.normalize(value)
        if not address then return nil, "Enter a valid http:// LAN address or https:// DNS hostname." end
        if address == self.store.settings.server then return true end
        local nextOrigin = TLS.origin(address)
        local credential = self.store:serverCredential()
        local recovering = self.store.settings.server == "" and nextOrigin
            and credential and credential.origin == nextOrigin
        local changedOrigin = nextOrigin ~= TLS.origin(self.store.settings.server)
        local mismatchedCredential = credential and credential.origin ~= nextOrigin
        if (changedOrigin or mismatchedCredential) and not recovering then
            local cleared, clearError = self.store:clearServerCredential()
            if not cleared then return nil, clearError end
        end
        local ok, err = self.store:updateSettings({ server = address, restoredV2Server = false,
            restoredV2Games = false, lastBackup = false })
        if ok then
            self.slitherlinkSources, self.puzzleSources = nil, nil
            self:updateHome()
        end
        return ok, err
    end)
end

function LogicPuzzles:saveApiToken(value)
    local origin = TLS.origin(self.store.settings.server)
    if not origin then return nil, "Configure an HTTPS server URL first." end
    local token = value:match("^%s*(.-)%s*$")
    if not API.validToken(token) then return nil, "Enter a 64-character hexadecimal API token." end
    local ok = self.store:saveServerCredential(origin, token)
    if not ok then return nil, "Could not save the API token." end
    return true
end

function LogicPuzzles:editApiToken()
    input("API access token", "", "64 hexadecimal characters", function(value)
        return self:saveApiToken(value)
    end, false, "Token is stored separately from puzzle settings.", true)
end

function LogicPuzzles:importApiToken()
    local path = self.store.root .. "/server-token.txt"
    local file = io.open(path, "rb")
    if not file then return notice("Copy server-token.txt to the Kobo Logic Puzzles data folder first.") end
    local value = file:read(257) or ""
    file:close()
    local ok, err = self:saveApiToken(value)
    if not ok then return notice(err) end
    if not os.remove(path) then return notice("Token saved. Remove server-token.txt over USB.") end
    notice("API token imported.")
end

function LogicPuzzles:apiTokenSettings()
    local credential = self.store:serverCredential()
    local configured = credential and credential.origin == TLS.origin(self.store.settings.server)
        and API.validToken(credential.token)
    local dialog
    dialog = ButtonDialog:new{
        title = configured and "API token configured" or "API token not configured",
        modal = true,
        buttons = {
            {{ text = "Set / replace token", callback = function()
                UIManager:close(dialog); self:editApiToken()
            end }},
            {{ text = "Import from USB file", callback = function()
                UIManager:close(dialog); self:importApiToken()
            end }},
            {{ text = "Reveal token", callback = function()
                UIManager:close(dialog)
                if not configured then return notice("No token configured for this server.") end
                notice(credential.token)
            end }},
            {{ text = "Clear token", callback = function()
                UIManager:close(dialog)
                local ok, err = self.store:clearServerCredential()
                notice(ok and "API token removed." or err)
            end }},
            {{ text = "Close", callback = function() UIManager:close(dialog) end }},
        },
    }
    UIManager:show(dialog)
end

local function choose(title, choices, apply)
    local dialog
    local buttons = {}
    for index, option in ipairs(choices) do
        if index % 2 == 1 then buttons[#buttons + 1] = {} end
        local row = buttons[#buttons]
        row[#row + 1] = { text = option[1], callback = function()
            UIManager:close(dialog)
            apply(option[2])
        end }
    end
    buttons[#buttons + 1] = {{ text = "Close", callback = function() UIManager:close(dialog) end }}
    dialog = ButtonDialog:new{ title = title, modal = true, buttons = buttons }
    UIManager:show(dialog)
end

function LogicPuzzles:filterOptions(game, key)
    local values, labels
    if game == "slitherlink" then
        if key == "difficulty" then return Slitherlink.difficulties, Slitherlink.difficultyNames end
        if key == "tiling" then return Slitherlink.tilings, Slitherlink.tilingNames end
    end
    if game == "logicgrid" and key == "variant" then return {"en","nl"}, {en="English",nl="Dutch"} end
    if game == "logicgrid" and key == "difficulty" then return {"easy","medium","hard","expert","unknown"}, {easy="Easy",medium="Medium",hard="Hard",expert="Expert",unknown="Unknown"} end
    if game == "galaxies" and key == "variant" then return Puzzle.galaxiesVariants, Puzzle.galaxiesVariantNames end
    if key == "source" then
        labels = {}
        if Puzzle.isImportedGrid(game) and game ~= "akari" and game ~= "logicgrid" and not Puzzle.isLogicGrid(game) then labels["puzzle-team"] = "Puzzle Team" end
        if game == "slitherlink" then labels.loopy = Puzzle.sourceLabel(game, "loopy", "Loopy") end
        if game == "nonogram" then labels.webpbn = "WebPBN" end
        if game == "hashi" then labels.bridges = Puzzle.sourceLabel(game, "bridges") end
        local _, selected = Puzzle.filterSelection(game, key, self.store.settings.filters[game].source)
        for source in pairs(selected or {}) do labels[source] = labels[source] or source end
        for id, record in pairs(self.store.records) do
            local metadata = record.puzzle.metadata
            if Puzzle.game(id) == game and type(metadata) == "table" and Slitherlink.validSource(metadata.source) then
                labels[metadata.source] = Puzzle.sourceLabel(game, metadata.source, metadata.sourceName, metadata.sourceKind)
            end
        end
        if game == "slitherlink" then
            for source, name in pairs(self.slitherlinkSources or {}) do labels[source] = Puzzle.sourceLabel(game, source, name) end
        end
        for source, name in pairs(self.puzzleSources and self.puzzleSources[game] or {}) do labels[source] = name end
        values = {}
        for source in pairs(labels) do values[#values + 1] = source end
        table.sort(values, function(a, b)
            if labels[a] == labels[b] then return a < b end
            return labels[a] < labels[b]
        end)
    elseif key == "difficulty" and (game == "hashi" or game == "nurikabe" or game == "galaxies" or game == "link-a-pix" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game)) then
        values, labels = Puzzle.difficulties, Puzzle.difficultyNames
    elseif key == "solvability" and (game == "hashi" or game == "nurikabe" or game == "galaxies" or game == "link-a-pix" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game)) then
        values = game == "nurikabe" and Puzzle.nurikabeSolvabilities or Puzzle.hashiSolvabilities
        labels = Puzzle.hashiSolvabilityNames
    elseif key == "solvability" then
        values, labels = {}, Puzzle.nonogramSolvabilityNames
        for index in ipairs(labels) do values[index] = index end
    end
    return values, labels
end

local function filterChecklist(title, values, labels, selected, save, refresh)
    local dialog
    local buttons = {}
    for _, value in ipairs(values) do
        buttons[#buttons + 1] = {{ text = labels[value], checked_func = function() return selected[value] end,
            callback = function() selected[value] = not selected[value] end }}
    end
    if refresh then
        buttons[#buttons + 1] = {{ text = "Refresh sources", callback = function()
            UIManager:close(dialog)
            refresh()
        end }}
    end
    local function apply(expression)
        local ok, err = save(expression)
        if ok then UIManager:close(dialog) else notice(err) end
    end
    buttons[#buttons + 1] = {
        { text = "Any", callback = function() apply(false) end },
        { text = "Cancel", callback = function() UIManager:close(dialog) end },
        { text = "Save", callback = function()
            local choices = {}
            for _, value in ipairs(values) do
                if selected[value] then choices[#choices + 1] = tostring(value) end
            end
            apply(#choices > 0 and table.concat(choices, ",") or false)
        end },
    }
    dialog = ButtonDialog:new{ title = title, modal = true, buttons = buttons }
    UIManager:show(dialog)
end

function LogicPuzzles:filterSettings(game, onChange)
    local filters = self.store.settings.filters[game]
    local function save(key, expression)
        local patch = {}
        for name, value in pairs(filters) do patch[name] = value end
        patch[key] = expression
        if key == "size" then patch.width, patch.height = nil, nil
        elseif key == "width" or key == "height" then patch.size = nil end
        local ok, err = self.store:setFilters(game, patch)
        if ok and onChange then UIManager:nextTick(onChange) end
        return ok, err
    end

    local keys = game == "hashi" and { "size", "difficulty", "solvability", "source", "width", "height" }
        or game == "fill-a-pix" and { "width", "height", "source" }
        or game == "slitherlink" and { "tiling", "source", "width", "height", "difficulty" }
        or game == "galaxies" and { "variant", "source", "width", "height", "difficulty", "solvability" }
        or game == "logicgrid" and { "variant", "source", "width", "height", "difficulty" }
        or (game == "nurikabe" or game == "link-a-pix" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game)) and { "source", "width", "height", "difficulty", "solvability" }
        or { "width", "difficulty", "height", "solvability", "source" }
    local titles = { size = "Grid size", width = "Width", height = "Height", difficulty = "Difficulty", solvability = "Solvability",
        tiling = "Tiling", source = "Source", variant = "Puzzle type" }
    if game == "logicgrid" then titles.width, titles.height, titles.variant = "Values per category", "Categories", "Language" end
    if game == "slitherlink" then titles.width, titles.height = "Nominal width", "Nominal height" end
    local choices = {}
    for _, key in ipairs(keys) do
        local value = filters[key]
        if key == "size" and filters.width == filters.height then value = value or filters.width end
        local values, labels = self:filterOptions(game, key)
        local _, selected = Puzzle.filterSelection(game, key, value)
        local summary = value or "Any"
        if selected and values then
            local count, single = 0, nil
            for _, option in ipairs(values) do
                if selected[option] then count, single = count + 1, labels[option] end
            end
            summary = count == 1 and single or count .. " selected"
        end
        choices[#choices + 1] = { titles[key] .. "  ·  " .. summary, key }
    end
    choices[#choices + 1] = { "Puzzle order  ·  " .. Puzzle.orderNames[Puzzle.order(filters)], "order" }
    choose(Puzzle.gameNames[game] .. " catalog and queue filters", choices, function(key)
        if key == "order" then
            local options = {}
            for _, order in ipairs(Puzzle.orders) do
                options[#options + 1] = { Puzzle.orderNames[order] .. (order == Puzzle.order(filters) and "  (selected)" or ""), order }
            end
            return choose("Puzzle order", options, function(order) return save("order", order) end)
        end
        local values = self:filterOptions(game, key)
        if values then
            local _, selected = Puzzle.filterSelection(game, key, filters[key])
            local function showChecklist()
                local choices, names = self:filterOptions(game, key)
                filterChecklist(titles[key], choices, names, selected or {}, function(expression)
                    return save(key, expression)
                end, key == "source" and function()
                    self:online(function(_, games)
                        if not games[game] then return notice("The home server does not currently offer " .. Puzzle.gameNames[game] .. ".") end
                        showChecklist()
                    end)
                end or nil)
            end
            selected = selected or {}
            showChecklist()
            return
        end

        local value = filters[key]
        if key == "size" and filters.width == filters.height then value = value or filters.width end
        local hint = "Use whole numbers from 1 to 100, e.g. 20-35 or 25,40."
        if game == "fill-a-pix" then hint = "Use positive whole numbers, e.g. 30-120 or 50,118." end
        if game == "link-a-pix" then hint = "Use whole numbers from 1 to 200, e.g. 30-80 or 50,120." end
        if game == "galaxies" then hint = "Use whole numbers from 1 to 250, e.g. 30-80 or 35,50." end
        if game == "nurikabe" or game == "hashi" or Puzzle.isPlacement(game) or Puzzle.isImportedGrid(game) then hint = "Use whole numbers from 1 to 50, e.g. 25-50 or 25,40." end
        if key == "size" then hint = "Use 20 to 50 in steps of 5, e.g. 20-30 or 25,40." end
        if key == "difficulty" then hint = "Use 1 to 5 in steps of 0.25, e.g. 3.5-4.25 or 2,4." end
        input(titles[key], tostring(value or ""), "Any", function(text)
            if text:match("^%s*$") then return save(key, false) end
            local expression = Puzzle.filterSelection(game, key, text)
            if not expression then return nil, hint end
            return save(key, expression)
        end, false, hint)
    end)
end

function LogicPuzzles:displaySettings()
    local display = Display.resolve(self.store.settings.displayProfile)
    local dialog
    local buttons = {}
    for _, value in ipairs(Display.options) do
        local preference = value
        buttons[#buttons + 1] = {{ text = Display.names[preference]
            .. (display.preference == preference and "  (selected)" or ""), callback = function()
            local ok, err = self.store:updateSettings({ displayProfile = preference })
            if not ok then return notice(tostring(err)) end
            UIManager:close(dialog)
            self:updateHome()
            self:updateLibrary()
            local effective = Display.resolve(preference)
            if effective.fallback then
                notice("Color rendering is unavailable. Using black-and-white instead. Check KOReader's Screen settings.")
            else
                self:settings()
            end
        end }}
    end
    buttons[#buttons + 1] = {{ text = "Back", callback = function()
        UIManager:close(dialog)
        self:settings()
    end }}
    dialog = ButtonDialog:new{
        title = "Display profile · Active: " .. Display.names[display.name],
        modal = true, buttons = buttons,
    }
    UIManager:show(dialog)
end

function LogicPuzzles:titleLanguageSettings()
    local dialog, buttons = nil, {}
    local current = self.store.settings.titleLanguage or "en"
    local languages, seen = { "original" }, { original = true }
    for _, code in ipairs(self.store.settings.titleLanguages or {"en", "nl"}) do
        if Puzzle.validTitleLanguage(code) and not seen[code] then
            languages[#languages + 1], seen[code] = code, true
        end
    end
    if not seen[current] then languages[#languages + 1] = current end
    for _, code in ipairs(languages) do
        local language = code
        buttons[#buttons + 1] = {{ text = Puzzle.titleLanguageName(language)
            .. (language == current and "  (selected)" or ""), callback = function()
            local ok, err = self.store:updateSettings({ titleLanguage = language })
            if not ok then return notice(tostring(err)) end
            UIManager:close(dialog)
            self:updateHome()
            self:updateLibrary()
            self:settings()
        end }}
    end
    buttons[#buttons + 1] = {{ text = "Back", callback = function()
        UIManager:close(dialog)
        self:settings()
    end }}
    dialog = ButtonDialog:new{ title = "Puzzle title language", modal = true, buttons = buttons }
    UIManager:show(dialog)
end

function LogicPuzzles:visibilityItems()
    local items = {}
    for _, game in ipairs(Puzzle.games) do
        items[#items + 1] = {
            text = (Puzzle.gameHidden(self.store.settings, game) and "[ ] " or "[x] ") .. Puzzle.gameNames[game],
            callback = function()
                local hidden = {}
                for _, id in ipairs(Puzzle.games) do
                    if Puzzle.gameHidden(self.store.settings, id) then hidden[id] = true end
                end
                hidden[game] = not hidden[game] or nil
                local ok, err = self.store:updateSettings({ hiddenGames = hidden })
                if not ok then return notice(err) end
                self:updateHome()
                self:updateVisibilityMenu()
            end,
        }
    end
    return items
end

function LogicPuzzles:updateVisibilityMenu()
    if self.visibilityMenu then
        self.visibilityMenu:switchItemTable(nil, self:visibilityItems(), self.visibilityMenu:getFirstVisibleItemIndex())
    end
end

function LogicPuzzles:gameVisibilitySettings()
    self.visibilityMenu = PuzzleMenu:new{
        title = "Visible puzzle types", item_table = self:visibilityItems(), is_borderless = true, is_popout = false,
        close_callback = function() self.visibilityMenu = nil end,
    }
    UIManager:show(self.visibilityMenu)
end

function LogicPuzzles:settings()
    local dialog
    dialog = ButtonDialog:new{
        title = "Settings",
        modal = true,
        buttons = {
            {{ text = "Home server URL", callback = function()
                UIManager:close(dialog)
                self:editServer()
            end }},
            {{ text = "API access token", callback = function()
                UIManager:close(dialog)
                self:apiTokenSettings()
            end }},
            {{ text = "Test connection", callback = function()
                UIManager:close(dialog)
                self:online(function() notice("Connection to puzzle server successful.") end)
            end }},
            {{ text = "Update plugin", callback = function()
                UIManager:close(dialog)
                self:checkPluginUpdate()
            end }},
            {{ text = "Autosave interval  (" .. self.store.settings.autosaveMinutes .. " min)", callback = function()
                UIManager:close(dialog)
                local maximum = Store.maxAutosaveMinutes
                input("Autosave interval in minutes", self.store.settings.autosaveMinutes, "1–" .. maximum,
                    function(value)
                        local minutes = tonumber(value)
                        if not Store.validAutosaveMinutes(minutes) then
                            return nil, "Enter a whole number from 1 to " .. maximum .. "."
                        end
                        return self.store:updateSettings({ autosaveMinutes = minutes })
                    end)
            end }},
            {{ text = "Low battery protection  ·  " .. (self.store.settings.batteryProtection ~= false and "On" or "Off"),
                callback = function()
                    UIManager:close(dialog)
                    local ok, err = self.store:updateSettings({ batteryProtection = self.store.settings.batteryProtection == false })
                    if not ok then return notice(tostring(err)) end
                    self:stopBatteryMonitor()
                    self:settings()
                    self:resumeBatteryMonitor()
                end }},
            {{ text = "Display profile  ·  " .. Display.names[Display.resolve(self.store.settings.displayProfile).name],
                callback = function()
                    UIManager:close(dialog)
                    self:displaySettings()
                end }},
            {{ text = "Puzzle title language  ·  " .. Puzzle.titleLanguageName(self.store.settings.titleLanguage or "en"),
                callback = function()
                    UIManager:close(dialog)
                    self:titleLanguageSettings()
                end }},
            {{ text = "Visible puzzle types", callback = function()
                UIManager:close(dialog)
                self:gameVisibilitySettings()
            end }},
            {{ text = "Hide solved puzzles  ·  " .. (self.store.settings.hideSolved and "On" or "Off"),
                callback = function()
                    UIManager:close(dialog)
                    local ok, err = self.store:updateSettings({ hideSolved = not self.store.settings.hideSolved })
                    if not ok then return notice(tostring(err)) end
                    self:updateHome()
                    self:updateLibrary()
                    self:settings()
                end }},
            {{ text = "Close", callback = function() UIManager:close(dialog) end }},
        },
    }
    UIManager:show(dialog)
end

function LogicPuzzles:gameSettings(game)
    local dialog
    local targetKey = Store.targetKeys[game]
    local boardSetting
    if game == "hashi" then
        local guides = self.store.settings.hashiGuides
        boardSetting = { text = "Candidate bridges  ·  " .. (guides and "On" or "Off"), callback = function()
            UIManager:close(dialog)
            local ok, err = self.store:updateSettings({ hashiGuides = not guides })
            if not ok then notice(err) else self:gameSettings(game) end
        end }
    elseif game == "nonogram" then
        boardSetting = { text = "Clues to show  (" .. self.store.settings.clueLimit .. ")", callback = function()
            UIManager:close(dialog)
            local maximum = Viewport.maxClueLimit
            input("Clues shown per row or column", self.store.settings.clueLimit, "1–" .. maximum,
                function(value)
                    local limit = tonumber(value)
                    if not limit or limit < 1 or limit > maximum or limit ~= math.floor(limit) then
                        return nil, "Enter a whole number from 1 to " .. maximum .. "."
                    end
                    return self.store:updateSettings({ clueLimit = limit })
                end)
        end }
    end
    local buttons = {
        {{ text = "Offline queue size  (" .. self.store:target(game) .. ")", callback = function()
            UIManager:close(dialog)
            input("Unstarted puzzles to keep offline", self.store:target(game), "0–100", function(value)
                local target = tonumber(value)
                if not target or target < 0 or target > 100 or target ~= math.floor(target) then
                    return nil, "Enter a whole number from 0 to 100."
                end
                return self.store:updateSettings({ [targetKey] = target })
            end)
        end }},
        {{ text = "Catalog and queue filters", callback = function()
            UIManager:close(dialog)
            self:filterSettings(game)
        end }},
        {{ text = "Close", callback = function() UIManager:close(dialog) end }},
    }
    if boardSetting then table.insert(buttons, 3, { boardSetting }) end
    if game == "nonogram" then
        local numbers = self.store.settings.nonogramNumbers
        table.insert(buttons, 4, {{ text = "Row and column numbers  ·  " .. (numbers and "On" or "Off"),
            callback = function()
                UIManager:close(dialog)
                local ok, err = self.store:updateSettings({ nonogramNumbers = not numbers })
                if not ok then notice(err) else self:gameSettings(game) end
            end }})
    end
    local function toggle(key, label)
        local enabled = self.store.settings[key]
        table.insert(buttons, #buttons, {{ text = label .. "  ·  " .. (enabled and "On" or "Off"),
            callback = function()
                UIManager:close(dialog)
                local ok, err = self.store:updateSettings({ [key] = not enabled })
                if not ok then notice(err) else self:gameSettings(game) end
            end }})
    end
    if game == "nonogram" then
        local labels = { off = "Off", start = "At puzzle start", every_move = "After every move" }
        local current = self.store.settings.nonogramAutoTrivial
        table.insert(buttons, #buttons, {{ text = "Auto fill trivial lines  ·  " .. labels[current], callback = function()
            UIManager:close(dialog)
            local picker, choices
            choices = {}
            for _, mode in ipairs(Board.trivialLineModes) do
                local value = mode
                choices[#choices + 1] = {{ text = labels[value] .. (current == value and "  ✓" or ""), callback = function()
                    UIManager:close(picker)
                    local ok, err = self.store:updateSettings({ nonogramAutoTrivial = value })
                    if not ok then notice(err) else self:gameSettings(game) end
                end }}
            end
            choices[#choices + 1] = {{ text = "Cancel", callback = function()
                UIManager:close(picker)
                self:gameSettings(game)
            end }}
            picker = ButtonDialog:new{ title = "Auto fill trivial lines", modal = true, buttons = choices }
            UIManager:show(picker)
        end }})
    elseif game == "fill-a-pix" then
        toggle("fillAutoZeros", "Auto cross zeros")
        toggle("fillAutoMax", "Auto fill full neighborhoods")
        toggle("fillAutoMatched", "Auto cross matched clues")
    elseif game == "logicgrid" then
        for _, setting in ipairs(require("kobologicpuzzles/logigramboard").assistSettings) do
            toggle(setting[1],setting[2])
        end
    end
    dialog = ButtonDialog:new{
        title = Puzzle.gameNames[game] .. " settings",
        modal = true,
        buttons = buttons,
    }
    UIManager:show(dialog)
end

-- Keep KOReader's network policy and power saving, but avoid starting a
-- blocking Wi-Fi connection inside its confirmation button callback.
function LogicPuzzles:runWhenConnected(operation)
    if self.busy or NetworkMgr.pending_connection or not self:checkBattery(true) then return end
    local function allowedOperation()
        if not self.busy and self:checkBattery(true) then operation() end
    end
    if NetworkMgr:isConnected() then
        return NetworkMgr:runWhenConnected(allowedOperation)
    end
    local function connected()
        -- Let KOReader finish closing its connection widgets and updating its
        -- network state before launching the cancellable HTTP operation.
        UIManager:nextTick(function()
            if not self.busy and NetworkMgr:isConnected() then allowedOperation() end
        end)
    end
    local policy = G_reader_settings:readSetting("wifi_enable_action")
    if policy == "turn_on" or policy == "ignore" then
        return NetworkMgr:runWhenConnected(connected)
    end
    UIManager:show(ConfirmBox:new{
        text = _("Do you want to turn on Wi-Fi?"),
        ok_text = _("Turn on"),
        ok_callback = function()
            -- ConfirmBox closes itself after ok_callback returns.
            UIManager:nextTick(function()
                if self.busy or NetworkMgr.pending_connection or not self:checkBattery(true) then return end
                NetworkMgr:turnOnWifiAndWaitForConnection(connected)
            end)
        end,
    })
end

function LogicPuzzles:updateRequest(message, task, onResult)
    self:runWhenConnected(function()
        if self.busy then return end
        self.busy = true
        Trapper:wrap(function()
            local ok, completed, result, err = pcall(Trapper.dismissableRunInSubprocess, Trapper, task, message)
            self.busy = false
            if not ok then
                notice("The plugin update could not finish.")
            elseif completed and self:checkBattery(true) then
                onResult(result, err)
            end
        end)
    end)
end

function LogicPuzzles:checkPluginUpdate()
    if self.updateInstalled then return UIManager:askForRestart("Restart KOReader to load the new plugin.") end
    if not self.path then return notice("Could not determine the installed plugin directory.") end
    self:updateRequest("Checking for a Kobo Logic Puzzles update…", function()
        return Update.check(self.path, self.store.root, self.version)
    end, function(release, err)
        if release == false then return notice("Kobo Logic Puzzles is up to date (" .. self.version .. ").") end
        if not release then return notice(err or "Could not check for an update.") end
        UIManager:show(ConfirmBox:new{
            text = string.format("Update Kobo Logic Puzzles from %s to %s?", self.version, release.version),
            ok_text = "Install update",
            ok_callback = function()
                UIManager:nextTick(function() self:installPluginUpdate(release) end)
            end,
        })
    end)
end

function LogicPuzzles:installPluginUpdate(release)
    self:updateRequest("Downloading the Kobo Logic Puzzles update…", function()
        return Update.download(self.path, self.store.root, release)
    end, function(zip, err)
        if not zip then return notice(err or "Could not download the update ZIP.") end
        if not self:checkBattery(true) then return end
        local ok, installError = UpdateArchive.install(self.path, zip, release.version)
        if not ok then return notice("Could not install the update.\n" .. tostring(installError)) end
        self.updateInstalled = true
        UIManager:askForRestart("Kobo Logic Puzzles " .. release.version .. " was installed. Restart KOReader now?")
    end)
end

function LogicPuzzles:online(operation, showSyncProgress)
    if self.busy or not self:checkBattery(true) then return end
    if self.store.settings.server == "" then return self:editServer() end
    self:runWhenConnected(function()
        if self.busy then return end
        self.busy = true
        local server = self.store.settings.server
        local credential = self.store:serverCredential()
        local origin = TLS.origin(server)
        local token = origin and credential and credential.origin == origin and API.validToken(credential.token)
            and credential.token or nil
        local caFile = self.path and self.path .. "/ca-bundle.pem"
        Trapper:wrap(function()
            local ok, err = xpcall(function()
                local function request(method, path, payload, message)
                    -- Allow in-flight requests and local atomic saves to finish;
                    -- stop before issuing another network request.
                    if not self:checkBattery(false, true) then
                        return nil, "Battery critically low. Connect a charger to continue."
                    end
                    message = message or "Syncing with home server…"
                    if showSyncProgress and self.home then self.home:setSyncStatus(message) end
                    return API.request(server, method, path, payload, message, token, caFile)
                end
                local games, capabilityError = API.capabilities(request)
                if not games then return notice(capabilityError) end
                self.slitherlinkSources, self.puzzleSources = games.slitherlinkSources, games.puzzleSources
                if type(games.titleLanguages) == "table" and #games.titleLanguages > 0 then
                    local previous = self.store.settings.titleLanguages or {}
                    if table.concat(previous, ",") ~= table.concat(games.titleLanguages, ",") then
                        self.store:updateSettings({ titleLanguages = games.titleLanguages })
                    end
                end
                operation(request, games)
            end, debug.traceback)
            self.busy = false
            if showSyncProgress and self.home then self.home:setSyncStatus(nil) end
            self:checkBattery(false)
            if not ok then
                logger.warn("Kobo Logic Puzzles network operation failed", err)
                notice("The operation could not finish. Please try again.")
            end
        end)
    end)
end

function LogicPuzzles:fetchSolution(game)
    self:online(function(request)
        local id = game.board.puzzle.id
        local wire, err = request("GET", "/puzzles/" .. Puzzle.wireId(id) .. "?includeSolution=true",
            nil, "Looking for the puzzle solution…")
        if not wire then return notice(err) end
        local puzzle = Puzzle.fromWire(wire)
        if not puzzle or puzzle.id ~= id or not Puzzle.rules(id).validSolution(game.board.puzzle, puzzle.solution) then
            return notice("No known solution is available for this puzzle.")
        end
        local ok, saveError = self.store:saveSolution(id, puzzle.solution)
        if not ok then logger.warn("Kobo Logic Puzzles: could not cache the puzzle solution", saveError) end
        game.board.solution = puzzle.solution
        if self.game == game then game:checkSolution() end
    end)
end

function LogicPuzzles:sync()
    self:online(function(request, games)
        local metadataSession = { checked = {}, conditional = games.metadataSync }
        local result, err = Sync.run(self.store, request, games, metadataSession)
        if not err then
            local _, metadataError = Sync.refreshMetadata(self.store, request, nil, metadataSession)
            err = metadataError
        end
        if self.home and self.home.syncStatus then self.home:setSyncStatus("Updating local library…") end
        self:updateLibrary()
        self:updateHome()
        local summary = string.format("%d backed up · %d restored · %d downloaded",
            result.backedUp, result.restored, result.added)
        if result.updated > 0 then summary = summary .. string.format("\n%d updated from the server", result.updated) end
        for _, game in ipairs(Puzzle.games) do
            local missing = result.shortfalls[game]
            if missing and missing > 0 then
                summary = summary .. string.format("\n%d %s queue slots still open", missing, Puzzle.gameNames[game])
            end
        end
        if result.pending > 0 then
            summary = summary .. string.format("\n%d changed boards are waiting for server support.", result.pending)
        end
        local conflicts = 0
        for _, record in ipairs(self.store:list()) do
            if record.syncConflict then conflicts = conflicts + 1 end
        end
        if conflicts > 0 then
            summary = summary .. string.format("\n%d sync conflict%s. Open a puzzle marked Sync conflict in its library to choose a copy.",
                conflicts, conflicts == 1 and "" or "s")
        end
        notice(err and ("Sync incomplete\n" .. summary .. "\n\n" .. tostring(err)) or ("Sync complete\n" .. summary))
    end, true)
end

function LogicPuzzles:browse(beforeId, beforeSolved, orderCursor)
    local game = self.store.settings.lastGame
    self:online(function(request, games)
        if not games[game] then return notice("The home server does not currently offer " .. Puzzle.gameNames[game] .. ".") end
        local filters = self.store.settings.filters[game]
        local order = Puzzle.order(filters)
        if order ~= "newest" and not games.catalogOrdering then
            return notice("Update the home server to use the selected puzzle order.")
        end
        if game == "galaxies" and filters.variant and not games.galaxiesVariantFilter then
            return notice(Puzzle.galaxiesVariantFilterMessage)
        end
        local query, advanced = Puzzle.catalogQuery(game, filters)
        if games.catalogOrdering then query = query .. "&order=" .. order end
        if advanced and not games.advancedFilters then return notice(Puzzle.advancedFilterMessage) end
        if games.extraCollections and (game == "nonogram" or game == "hashi") then
            query = query .. "&includeCollections=true"
        end
        if not games.progressSync then
            local restored, restoreError = Sync.restore(self.store, request, games.extraCollections)
            if not restored then return notice(restoreError) end
            if restored > 0 then self:updateLibrary() end
        end
        local matches = Puzzle.filterMatcher(game, filters)
        local continuation = beforeId and "&beforeId=" .. beforeId .. (beforeSolved and "&beforeSolved=true" or "") or ""
        if games.catalogOrdering and orderCursor then continuation = continuation .. "&orderCursor=" .. orderCursor end
        local page, err = request("GET", "/puzzles?limit=25&unsolvedFirst=true&" .. query .. continuation,
            nil, "Loading the puzzle catalog…")
        if not page then return notice(err) end
        if type(page.puzzles) ~= "table" or #page.puzzles > 25 then return notice("The server returned an invalid catalog page.") end
        local items = {{ text = "Filters", callback = function() self:filterSettings(game, function() self:browse() end) end }}
        for _, puzzle in ipairs(page.puzzles) do
            local id = type(puzzle) == "table" and Puzzle.localId(puzzle.id)
            if not id or Puzzle.game(id) ~= game or puzzle.game ~= game
                or (game ~= "hashi" and type(puzzle.title) ~= "string")
                or type(puzzle.width) ~= "number" or type(puzzle.height) ~= "number" then
                return notice("The server returned an invalid catalog entry.")
            end
            local record = self.store.records[id]
            if self:showPuzzle(record, puzzle.status) then
                local hasBackup = puzzle.status == "solved" or puzzle.status == "started"
                local status = ""
                if record and record.syncConflict then
                    status = "  Sync conflict"
                elseif record and record.marks then
                    status = record.completed and "  Solved" or "  In progress"
                elseif hasBackup then
                    status = puzzle.status == "solved" and "  Solved" or "  In progress"
                elseif record then
                    status = "  Offline"
                end
                local size = string.format("%d×%d", puzzle.width, puzzle.height)
                if game == "slitherlink" and type(puzzle.metadata) == "table" and type(puzzle.metadata.faceCount) == "number" then
                    size = string.format("%d cells", puzzle.metadata.faceCount)
                end
                items[#items + 1] = {
                    text = Puzzle.title(puzzle, self.store.settings.titleLanguage),
                    details = PuzzleMenu.details(puzzle.metadata, game, puzzle.author),
                    mandatory = size .. status .. (puzzle.sourceAvailability == "archived" and "  Archived" or ""),
                    displayProfile = self.store.settings.displayProfile,
                    statusKind = record and record.syncConflict and "conflict"
                        or (status == "  Solved" and "solved") or (status == "  In progress" and "progress") or nil,
                    callback = function() self:downloadAndPlay(id, matches, hasBackup) end,
                }
            end
        end
        local cursor = page.nextBeforeId
        local nextOrderCursor = page.nextOrderCursor
        if cursor and games.catalogOrdering and (type(nextOrderCursor) ~= "string" or #nextOrderCursor > 1024
            or not nextOrderCursor:match("^[%w_%-]+$")) then
            return notice("The server returned an invalid puzzle order cursor.")
        end
        if cursor ~= nil then
            local id = Puzzle.localId(cursor)
            if not id or Puzzle.game(id) ~= game or (page.nextBeforeSolved ~= nil and type(page.nextBeforeSolved) ~= "boolean") then
                return notice("The server returned an invalid catalog cursor.")
            end
            -- The server sorts solved puzzles last. Do not send the user through
            -- an arbitrarily long tail of hidden solved entries.
            if not (self.store.settings.hideSolved and page.nextBeforeSolved) then
                items[#items + 1] = { text = "More puzzles", callback = function() self:browse(cursor, page.nextBeforeSolved, nextOrderCursor) end }
            end
        end
        if #items == 1 then
            local message = self.store.settings.hideSolved and "No matching unsolved puzzles available"
                or "No matching puzzles available"
            items[#items + 1] = { text = message, select_enabled = false }
        end
        if order == "random" or order == "balanced" then
            items[#items + 1] = { text = "Shuffle again", callback = function() self:browse() end }
        elseif beforeId then
            items[#items + 1] = { text = games.catalogOrdering and "Back to first page" or "Back to newest puzzles", callback = function() self:browse() end }
        end
        if self.catalog then
            self.catalog:switchItemTable(nil, items)
        else
            self.catalog = PuzzleMenu:new{
                title = Puzzle.gameNames[game] .. " catalog", item_table = items,
                is_borderless = true, is_popout = false,
                close_callback = function() self.catalog = nil end,
            }
            UIManager:show(self.catalog)
        end
    end)
end

function LogicPuzzles:downloadAndPlay(id, matches, hasBackup)
    local record = self.store.records[id]
    if record and (record.marks or not hasBackup) then return self:showGame(id) end
    self:online(function(request, games)
        local puzzle, progress, key
        if games.progressSync then
            local backup, err = Sync.findProgress(request, id)
            if not backup then return notice(err) end
            puzzle, progress, key = backup.puzzle, backup.progress, backup.progressKey
        elseif hasBackup then
            local backup, err = Sync.findBackup(request, id, games.extraCollections)
            if not backup then return notice(err) end
            puzzle, progress = backup.puzzle, backup.progress
        else
            local path = "/puzzles/" .. Puzzle.wireId(id)
            local wire, err, status = request("GET", path .. "?includeSolution=true", nil, "Downloading puzzle…")
            if not wire and Puzzle.game(id) == "nonogram" and (status == 502 or status == 504) then
                wire, err = request("GET", path, nil, "Downloading puzzle…")
            end
            if not wire then return notice(err) end
            puzzle = Puzzle.fromWire(wire)
            if not puzzle or puzzle.id ~= id then return notice("The server returned an invalid puzzle definition.") end
        end
        if not record and matches and not matches(puzzle) then return notice("This puzzle no longer matches your filters.") end
        local localId = id
        if key and not record then
            for _, candidate in ipairs(self.store:list(Puzzle.game(id))) do
                if Store.progressKey(candidate) == key then
                    localId, puzzle = candidate.puzzle.id, candidate.puzzle
                    break
                end
            end
        end
        local ok, saveError
        if progress and key then
            ok, saveError = self.store:applyProgress(localId, key, progress, puzzle)
        elseif progress then
            ok, saveError = self.store:restore(puzzle, progress)
        else
            ok, saveError = self.store:download(puzzle)
        end
        if not ok then return notice(saveError) end
        self:showGame(localId)
    end)
end

return LogicPuzzles

