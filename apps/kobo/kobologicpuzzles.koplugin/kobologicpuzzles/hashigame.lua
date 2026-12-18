local GroupColors = require("kobologicpuzzles/groupcolors")
local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local ConfirmBox = require("ui/widget/confirmbox")
local Device = require("device")
local Font = require("ui/font")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local Puzzle = require("kobologicpuzzles/puzzle")
local Render = require("kobologicpuzzles/hashirender")
local UIManager = require("ui/uimanager")

local HashiGame = Game:extend{
    defaultMode = "bridge",
    buttonRows = { { "bridge", "noBridge", "clear", "groups", "pan", "restart" }, { "undo", "redo", "minus", "plus", "check" } },
    buttonLabels = { bridge = "Bridge", noBridge = "No bridge", groups = "Groups", restart = "Restart" },
}

local function rect(x, y, w, h) return Geom:new{ x = x, y = y, w = w, h = h } end
local function contains(region, x, y)
    return x >= region.x and x < region.x + region.w and y >= region.y and y < region.y + region.h
end

function HashiGame:resize()
    Game.resize(self)
    local l = self.layout
    local fontScale = Device.screen:scaleBySize(100) / 100
    self.islandFace = Font:getFace("cfont", math.max(3, math.floor(l.cell * 0.60 / fontScale)))
    self.bridgeClueRadius = math.min(l.pad - 2, math.max(3, math.floor(l.cell * 0.36)))
    self.bridgeClueFace = Font:getFace("cfont", math.max(3, math.floor(self.bridgeClueRadius * 1.65 / fontScale)))
    self.dragRadius = math.max(l.cell * 0.85, Device.screen:scaleByDPI(14))
    self.dragThreshold = Device.screen:scaleByDPI(8)
    self.grid = rect(l.gridX, l.gridY, l.columns * l.cell, l.rows * l.cell)
    self.dirtyGrid = {}
end

function HashiGame:makeBuffers()
    local l = self.layout
    self.buffers = { screen = Drawing.new(l.width, l.height, self.display) }
end

function HashiGame:gridOrigin()
    return self.grid.x - (self.column - 1) * self.layout.cell, self.grid.y - (self.row - 1) * self.layout.cell
end

function HashiGame:moveBounds(change)
    local edge = self.board.graph.edges[change.edge]
    local islands = self.board.puzzle.islands
    local a, b = islands[edge.first], islands[edge.second]
    return a.x + 0.5, a.y + 0.5, b.x + 0.5, b.y + 0.5, true
end

function HashiGame:paintBridgeClues(canvas, frame, full, x, y)
    local old = frame.bridgeClues or {}
    local l, radius = self.layout, self.bridgeClueRadius
    local current = Render.bridgeClues(self.board, x, y, l.cell, self.grid, l.pad, radius)
    local function clear(marker)
        local region = rect(marker.x - radius, marker.y - radius, 2 * radius + 1, 2 * radius + 1)
        canvas:paintCircle(marker.x, marker.y, radius, BB.COLOR_WHITE)
        if not full then UIManager:setDirty(nil, "ui", region) end
    end
    for key, marker in pairs(old) do
        if not current[key] then clear(marker) end
    end
    for key, marker in pairs(current) do
        if not old[key] or old[key].status ~= marker.status then
            clear(marker)
            Render.paintIsland(canvas, self.board, marker.id, marker.x, marker.y, radius, self.bridgeClueFace, false, 1, self.palette)
        end
    end
    frame.bridgeClues = current
end

function HashiGame:paintTo(bb)
    self:ensureDisplay()
    if not self.buffers then self:makeBuffers() end
    local l, canvas, frame = self.layout, self.buffers.screen, self.frame
    if canvas:getInverse() ~= bb:getInverse() then
        canvas:setInverse(bb:getInverse())
        frame = nil
    end
    local complete, disconnected = self.board:isComplete(), self.board.degreesMatch and not self.board:isComplete()
    local group = self.mode == "groups" and self.selectedIsland and self.board.groups[self.selectedIsland] or nil
    local all = self.mode == "groups" and self.allGroups and self.display.color
    local colors
    if all then
        local anchors = {}
        for id, g in ipairs(self.board.groups) do anchors[g] = anchors[g] or id end
        colors = GroupColors.prepare(self, self.board.groups, anchors, self.palette)
    end
    local full = not frame or frame.overview ~= self.overview or frame.row ~= self.row or frame.column ~= self.column
        or frame.complete ~= complete
    if full then
        frame = { row = self.row, column = self.column, overview = self.overview, complete = complete, buttons = {} }
        self.frame = frame
        canvas:fill(BB.COLOR_WHITE)
        local title = string.format("%s  ·  %d×%d", Puzzle.title(self.board.puzzle, self.store.settings.titleLanguage), self.board.width, self.board.height)
        if complete then title = title .. "  ·  Solved" end
        Game.paintText(canvas, title, self.titleFace, rect(l.pad, l.pad + l.button, l.width - 2 * l.pad, l.title),
            BB.COLOR_BLACK, true)
    end

    if self.overview then
        if full then
            local x, y, cell = l:overview()
            Render.paint(canvas, self.board, x, y, cell, rect(x, y, self.board.width * cell, self.board.height * cell), nil, nil, false, group, self.palette, colors)
            local viewX, viewY = x + (self.column - 1) * cell, y + (self.row - 1) * cell
            canvas:paintBorder(viewX, viewY, l.columns * cell, l.rows * cell, 4, BB.COLOR_WHITE)
            canvas:paintBorder(viewX, viewY, l.columns * cell, l.rows * cell, 2, BB.COLOR_BLACK)
        end
    else
        local x, y = self:gridOrigin()
        for _, region in ipairs(full and { self.grid } or self.dirtyGrid) do
            Render.paint(canvas, self.board, x, y, l.cell, region, self.islandFace, self.selectedIsland,
                self.store.settings.hashiGuides and self.mode ~= "groups", group, self.palette, colors)
        end
        if full or self.bridgeCluesDirty then self:paintBridgeClues(canvas, frame, full, x, y) end
    end
    self.dirtyGrid = {}
    self.bridgeCluesDirty = nil

    local closed = self.board.closedGroupCount
    if full or frame.disconnected ~= disconnected or frame.closed ~= closed then
        local groupLabel
        if group then
            local ranked = self.board:groupLabels()[group]
            groupLabel = string.format("Group %s · %d island%s", ranked.label, ranked.size, ranked.size == 1 and "" or "s")
        end
        local status = self.overview and "Tap the overview to jump to a location" or group and self.board.closedGroups[group] and "Warning: selected group is closed"
            or closed > 0 and string.format("Warning: %d closed group%s", closed, closed == 1 and "" or "s")
            or groupLabel
            or all and "All groups · tap an island to inspect · Groups to exit"
            or self.mode == "groups" and "Tap an island to highlight its group"
            or disconnected and "Connect all islands"
            or string.format("Rows %d–%d  ·  Columns %d–%d  ·  %s", self.row, self.row + l.rows - 1,
                self.column, self.column + l.columns - 1, self.mode == "pan" and "Drag to pan" or "Two-finger drag to pan")
        local region = rect(l.pad, l.footerY - l.status, l.width - 2 * l.pad, l.status)
        canvas:paintRect(region.x, region.y, region.w, region.h, BB.COLOR_WHITE)
        Game.paintText(canvas, status, self.clueFace, region, BB.COLOR_BLACK)
        frame.disconnected, frame.closed = disconnected, closed
        if not full then UIManager:setDirty(nil, "ui", region) end
    end

    self:paintButtons(canvas, frame, full)
    bb:blitFrom(canvas)
    self:paintCheckTarget(bb)
end

function HashiGame:invalidate(region)
    region = Render.clip(region, self.grid)
    if region then
        self.dirtyGrid[#self.dirtyGrid + 1] = region
        self:requestRefresh("ui", region)
    end
end

function HashiGame:refreshStroke(changes)
    if self.mode == "groups" or not self.frame or #changes > 8 then
        self.frame = nil
        self:requestRefresh("ui")
        return
    end
    self.bridgeCluesDirty = true
    local x, y = self:gridOrigin()
    for _, change in ipairs(changes) do
        self:invalidate(Render.edgeRect(self.board, self.board.graph.edges[change.edge], x, y, self.layout.cell))
    end
    -- Buttons or the connectivity message can change when an edited edge is off screen.
    if #self.dirtyGrid == 0 then self:requestRefresh() end
end

function HashiGame:selectIsland(id)
    if self.selectedIsland == id then return end
    local old = self.selectedIsland
    self.selectedIsland = id
    if self.mode == "groups" then
        self.frame = nil
        self:requestRefresh("ui")
        return
    end
    local x, y = self:gridOrigin()
    local function invalidate(island)
        if not island then return end
        self:invalidate(Render.islandRect(self.board.puzzle.islands[island], x, y, self.layout.cell))
        if self.store.settings.hashiGuides then
            for _, edge in pairs(self.board.graph.neighbors[island]) do
                if self.board.states[edge] == "." then
                    self:invalidate(Render.edgeRect(self.board, self.board.graph.edges[edge], x, y, self.layout.cell))
                end
            end
        end
    end
    invalidate(old)
    invalidate(id)
end

function HashiGame:islandAt(position)
    local row, column = self.layout:cellAt(position.x, position.y, self.row, self.column)
    return row and self.board:islandAt(row, column)
end

function HashiGame:dragSource(position)
    local l = self.layout
    if self.overview or position.y < l.pad + l.button or position.y >= l.footerY then return end

    local x, y = self:gridOrigin()
    local half = math.floor(l.cell / 2)
    local closest, distance = nil, self.dragRadius * self.dragRadius
    for id, island in ipairs(self.board.puzzle.islands) do
        local cx, cy = x + island.x * l.cell + half, y + island.y * l.cell + half
        local dx, dy = cx - position.x, cy - position.y
        local squared = dx * dx + dy * dy
        if squared < distance and contains(self.grid, cx, cy) then
            closest, distance = id, squared
        end
    end
    return closest
end

function HashiGame:drawBridge(first, start, finish)
    if self.mode == "groups" or self.mode == "pan" then return false end
    local dx, dy = finish.x - start.x, finish.y - start.y
    local horizontal = math.abs(dx) >= math.abs(dy)
    local travel = horizontal and dx or dy
    if math.abs(travel) < self.dragThreshold then return false end

    local source = self.board.puzzle.islands[first]
    for id in pairs(self.board.graph.neighbors[first]) do
        local target = self.board.puzzle.islands[id]
        local offset = horizontal and target.x - source.x or target.y - source.y
        if travel * offset > 0 then
            self:editEdge(first, id, "bridge")
            break
        end
    end
    return true
end

function HashiGame:editEdge(first, second, mode)
    local changes, err = self.board:edit(first, second, mode)
    self:changed(changes)
    if err then UIManager:show(InfoMessage:new{ text = err, timeout = 2 }) end
end

function HashiGame:onGesture(gesture)
    if self:guardGesture(gesture) then return true end
    local kind = gesture.ges
    if kind == "touch" then
        self.touchStart = self.touchStart == nil and not self.motion and gesture.pos or false
        return true
    end
    if kind ~= "hold" and kind ~= "hold_pan" then
        local start = self.touchStart
        self.touchStart = nil
        -- KOReader reports release as a tap when movement is below its pan threshold.
        if start and (kind == "tap" or kind == "hold_release") then
            if self.mode == "pan" then
                local dx, dy = gesture.pos.x - start.x, gesture.pos.y - start.y
                if math.max(math.abs(dx), math.abs(dy)) >= self.dragThreshold then
                    if not self.motion then self:beginMotion(start) end
                    if self.motion then
                        self:finishMotion(gesture.pos)
                        return true
                    end
                end
            elseif self.mode ~= "groups" then
                local source = self:dragSource(start)
                if source and self:drawBridge(source, start, gesture.pos) then return true end
            end
        end
    end
    return Game.onGesture(self, gesture)
end

function HashiGame:onTap(_, gesture)
    if self.motion then
        local scrolled = self.motion.scrolled
        self:finishMotion()
        if scrolled then return true end
    end
    local x, y = gesture.pos.x, gesture.pos.y
    for action, button in pairs(self.buttons) do
        if contains(button, x, y) then return self:onButton(action) end
    end
    local l = self.layout
    if self.overview then
        local startX, startY, cell = l:overview()
        if contains(rect(startX, startY, self.board.width * cell, self.board.height * cell), x, y) then
            self.overview = false
            self:moveViewport(math.floor((y - startY) / cell) + 1 - math.floor(l.rows / 2),
                math.floor((x - startX) / cell) + 1 - math.floor(l.columns / 2))
        end
        return true
    end

    -- Buttons and overview navigation still work, but taps in the grid
    -- must never select islands or edit an edge while panning.
    if self.mode == "pan" then return true end
    local id = self:islandAt(gesture.pos)
    local selected = self.selectedIsland
    if self.mode == "groups" then
        self:selectIsland(id ~= selected and id or nil)
    elseif not id or id == selected then
        self:selectIsland(nil)
    elseif selected and self.board.graph.neighbors[selected][id] then
        self:editEdge(selected, id, self.mode)
    else
        self:selectIsland(id)
    end
    return true
end

function HashiGame:markAt() return nil end
function HashiGame:onHold() return true end

function HashiGame:beginMotion(start, multi)
    local island = self.mode ~= "groups" and self.mode ~= "pan" and not multi and start and self:dragSource(start)
    if island then
        self.motion = { start = start, island = island }
    else
        Game.beginMotion(self, start, multi)
    end
end

function HashiGame:onPan(_, gesture)
    if not self.motion then self:beginMotion(gesture.start_pos) end
    local motion = self.motion
    if motion and not motion.multi and not motion.island then
        -- A second finger can replace a live single-finger pan. Restore the
        -- original viewport before applying the new gesture's displacement.
        if self.mode == "pan" then motion.livePan = true end
        self:panMotion(motion, gesture.pos)
    end
    return true
end

function HashiGame:finishMotion(position)
    self.touchStart = nil
    local motion = self.motion
    if not motion or not motion.island then return Game.finishMotion(self, position) end
    -- Edit on release so a second finger can turn the gesture into a pan.
    self.motion = nil
    if position then self:drawBridge(motion.island, motion.start, position) end
end

function HashiGame:onButton(action)
    local editing = action == "bridge" or action == "noBridge" or action == "clear"
    if action == "groups" or action == "pan" or (editing and (self.mode == "groups" or self.mode == "pan")) then
        if action == "groups" then
            self:ensureDisplay()
            local inspecting, all = GroupColors.next(self.mode == "groups", self.allGroups, self.display.color)
            self.mode, self.allGroups = inspecting and "groups" or "bridge", all
        else self.mode, self.allGroups = action, false end
        self.selectedIsland = nil
        self.frame = nil
        self:requestRefresh("ui")
        return true
    end
    if action == "restart" then
        UIManager:show(ConfirmBox:new{
            text = "Clear all bridges and marks on this board?",
            ok_text = "Restart",
            ok_callback = function()
                if not self:canPlay() then return end
                self:selectIsland(nil)
                self:changed(self.board:restart(), true)
            end,
        })
        return true
    end
    return Game.onButton(self, action)
end

function HashiGame:checkSolution()
    local errors, complete, firstError = self.board:checkSolution()
    local message = errors == 1 and "1 marked edge disagrees with the solution."
        or errors > 1 and string.format("%d marked edges disagree with the solution.", errors)
        or complete and "Your bridges match the solution." or "No mistakes so far."
    self:showCheckResult(message, firstError)
end

return HashiGame
