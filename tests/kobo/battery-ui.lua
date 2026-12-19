-- Executed by the packaged KOReader smoke test with real UI widgets and a
-- controlled battery device. No actual low-battery hardware is required.
local pluginRoot, home, smallPuzzle, hashiSquare = ...
local Device = require("device")
local UI = require("ui/uimanager")
local Store = require("kobologicpuzzles/store")
local API = require("kobologicpuzzles/api")
local Network = require("ui/network/manager")
local Trapper = require("ui/trapper")
local Geom = require("ui/geometry")
local Event = require("ui/event")

local power = Device:getPowerDevice()
local originalHasBattery, originalCapacity, originalCharging =
    rawget(Device, "hasBattery"), rawget(power, "getCapacity"), rawget(power, "isCharging")
local capacity, charging = 11, false
Device.hasBattery = function() return true end
power.getCapacity = function() return capacity end
power.isCharging = function() return charging end

local store = assert(Store.open(home .. "/battery-protection"))
assert(store.settings.batteryProtection == true)
assert(store:download(smallPuzzle(1)))
local hashi = hashiSquare("b")
assert(store:download(hashi))
local plugin = dofile(pluginRoot .. "/main.lua"):new{
    ui = { menu = { registerToMainMenu = function() end } }, store = store, path = pluginRoot,
}
local function dismissCritical()
    assert(plugin.batteryDialog and UI:isWidgetShown(plugin.batteryDialog))
    UI:close(plugin.batteryDialog)
end
local function tapCell(game, row, column)
    local l = game.layout
    assert(game:onGesture{ ges = "tap", pos = Geom:new{
        x = l.gridX + (column - game.column + 0.5) * l.cell,
        y = l.gridY + (row - game.row + 0.5) * l.cell,
    } })
end
local function gesture(kind, pos)
    UI:sendEvent(Event:new("Gesture", { ges = kind, pos = pos }))
end
local function libraryPosition(game)
    local button = game.buttons.library
    return Geom:new{ x = button.x + math.floor(button.w / 2), y = button.y + math.floor(button.h / 2) }
end
local function tapLibrary(game)
    local pos = libraryPosition(game)
    gesture("touch", pos)
    assert(UI:getTopmostVisibleWidget() == game, "Initial touch must not raise a battery dialog")
    gesture("tap", pos)
end
local function setting(dialog)
    for _, row in ipairs(dialog.buttons) do
        for _, button in ipairs(row) do
            if button.text:find("Low battery protection", 1, true) then return button end
        end
    end
    error("Battery setting missing")
end

plugin:showHome()
assert(plugin.batteryState == "normal" and plugin.batteryTask)
capacity = 10
assert(plugin:checkBattery(false))
local warning = UI:getTopmostVisibleWidget()
assert(warning.text:find("Battery low", 1, true))
UI:close(warning)
capacity = 6
assert(plugin:checkBattery(false) and UI:getTopmostVisibleWidget() == plugin.home)
plugin:showGame(1)
local game = assert(plugin.game)
game.mode = "cycle"
game:queueCycleTap(1, 1)
assert(game.cycleTap and not store.records[1].marks)
-- A confirmation left open before the threshold must also respect the lock.
game:showCheckpoint()
local checkpoint = UI:getTopmostVisibleWidget()
capacity = 5
local task = plugin.batteryTask
UI:unschedule(task)
task()
assert(plugin.batteryState == "critical" and plugin.batteryTask)
assert(plugin.batteryDialog.title:find("Puzzle progress saved", 1, true))
assert(not game.cycleTap and not game.autosaveTask)
assert(#plugin.batteryDialog.buttons == 1 and plugin.batteryDialog.buttons[1][1].text == "Dismiss")
local saved = assert(Store.open(store.root)).records[1].marks
assert(saved and saved == game.board:marks() and saved:sub(1, 1) == "#")
dismissCritical()
checkpoint.buttons[1][1].callback()
assert(not store.records[1].checkpoint)
dismissCritical()
tapCell(game, 2, 1)
assert(game.board:marks() == saved and not game.cycleTap)
dismissCritical()
-- Charging must remove the protection without closing or reopening the board.
assert(not plugin:checkBattery(true))
charging = true
plugin.home:onCharging()
assert(plugin.batteryState == "normal" and not plugin.batteryDialog and plugin.game == game)
game.mode = "fill"
tapCell(game, 2, 2)
assert(game.board:marks() ~= saved)
charging = false
capacity = 5
plugin.home:onNotCharging()
assert(plugin.batteryState == "critical")
assert(assert(Store.open(store.root)).records[1].marks == game.board:marks())
dismissCritical()
-- The Library button remains a safe way out even while locked.
tapLibrary(game)
assert(not plugin.game and plugin.library)
plugin.library:onClose()
assert(not plugin.library)
plugin:showGame(hashi.id)
assert(not plugin.game and not plugin.library)
dismissCritical()

-- No Wi-Fi activation, HTTP call, or update while critically low.
local originalConnected, originalRun = Network.isConnected, Network.runWhenConnected
local networkCalls = 0
Network.isConnected = function() networkCalls = networkCalls + 1; return true end
Network.runWhenConnected = function(_, callback) callback() end
assert(store:updateSettings({ server = "http://example.test:8080" }))
plugin:sync()
dismissCritical()
plugin:checkPluginUpdate()
dismissCritical()
plugin:browse()
dismissCritical()
assert(networkCalls == 0)

-- A recovered battery unlocks at 6%, and a drop during sync prevents the
-- next request while allowing the in-flight response to finish.
capacity = 6
assert(plugin:checkBattery(false) and plugin.batteryState == "warning")
local originalWrap, originalRequest = Trapper.wrap, API.request
Trapper.wrap = function(_, callback) callback() end
local requests = 0
API.request = function()
    requests = requests + 1
    capacity = 5
    return { apiVersion = 2, schemaVersion = 1, games = { "nonogram" } }
end
local paused
plugin:online(function(request)
    local value, err = request("GET", "/puzzles")
    paused = not value and err:find("Battery critically low", 1, true)
end)
assert(requests == 1 and paused and not plugin.busy)
dismissCritical()
API.request, Trapper.wrap = originalRequest, originalWrap
Network.isConnected, Network.runWhenConnected = originalConnected, originalRun

-- Opt out at critical level, persist the preference, and enable it again.
plugin:settings()
local settings = UI:getTopmostVisibleWidget()
assert(setting(settings).text:find("On", 1, true))
setting(settings).callback()
assert(not assert(Store.open(store.root)).settings.batteryProtection and not plugin.batteryTask)
UI:close(UI:getTopmostVisibleWidget())
plugin:showGame(hashi.id)
local active = assert(plugin.game)
active:onClose()
plugin.library:onClose()

plugin:settings()
settings = UI:getTopmostVisibleWidget()
assert(setting(settings).text:find("Off", 1, true))
setting(settings).callback()
assert(assert(Store.open(store.root)).settings.batteryProtection and plugin.batteryTask)
dismissCritical()
UI:close(UI:getTopmostVisibleWidget())
capacity = 15
assert(plugin:checkBattery(false))
plugin:showGame(hashi.id)
active = assert(plugin.game)
capacity = 3
plugin:checkBattery(false)
local marks = active.board:marks()
assert(plugin.batteryDialog.buttons[1][1].text == "Return to library")
dismissCritical()
local island = Geom:new{ x = active.grid.x + math.floor(active.layout.cell / 2),
    y = active.grid.y + math.floor(active.layout.cell / 2) }
gesture("touch", island)
assert(not active.touchStart and UI:getTopmostVisibleWidget() == active)
gesture("tap", island)
assert(active.board:marks() == marks and not active.selectedIsland)
dismissCritical()
-- Regression: the real touch + tap sequence, dispatched through UIManager
-- (rather than calling game:onClose or only synthesizing a tap), must exit
-- at 3% without the touch opening a modal that swallows the release.
tapLibrary(active)
assert(not plugin.game and plugin.library and UI:getTopmostVisibleWidget() == plugin.library)
plugin.library:onClose()

-- Also permit exit if the first critical reading happens on the touch
-- itself, before the periodic monitor has had a chance to warn the user.
capacity = 15
assert(plugin:checkBattery(false))
plugin:showGame(hashi.id)
active = assert(plugin.game)
capacity = 3
plugin.batteryLastCheck = nil
tapLibrary(active)
assert(not plugin.game and plugin.library and UI:getTopmostVisibleWidget() == plugin.library)
plugin.library:onClose()

-- The warning provides a direct safe exit without requiring its dismissal.
capacity = 15
assert(plugin:checkBattery(false))
plugin:showGame(hashi.id)
active = assert(plugin.game)
capacity = 3
plugin:checkBattery(false)
local exit = plugin.batteryDialog.buttons[1][1]
assert(exit.text == "Return to library")
exit.callback()
assert(not plugin.game and plugin.library and UI:getTopmostVisibleWidget() == plugin.library)
plugin.library:onClose()

-- A failed critical save must not claim success or discard the live board.
capacity = 100
plugin:checkBattery(false)
plugin:showGame(1)
game = assert(plugin.game)
game.mode = "cross"
tapCell(game, 1, 1)
assert(game.pendingSave)
local originalSave = store.saveGame
store.saveGame = function() return nil, "simulated storage failure" end
capacity = 5
plugin:checkBattery(false)
assert(plugin.batteryDialog.title:find("could not be saved", 1, true) and game.pendingSave)
assert(plugin.batteryDialog.buttons[1][1].text == "Return to library")
plugin.batteryDialog.buttons[1][1].callback()
assert(plugin.game == game and game.pendingSave and UI:isWidgetShown(game))
local errorMessage = UI:getTopmostVisibleWidget()
assert(errorMessage.text:find("Progress could not be saved", 1, true))
UI:close(errorMessage)
store.saveGame = originalSave
charging = true
plugin.home:onCharging()
game:onClose()
plugin.library:onClose()
charging = false
plugin.home:onSuspend()
assert(not plugin.batteryTask)
capacity = 100
plugin.home:onResume()
assert(plugin.batteryTask and plugin.batteryState == "normal")
plugin.home:onClose()
assert(not plugin.batteryTask and not plugin.home)
Device.hasBattery, power.getCapacity, power.isCharging = originalHasBattery, originalCapacity, originalCharging
print("KOReader low battery protection UI passed")
