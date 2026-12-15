local ObjectRender = require("kobologicpuzzles/objectrender")
local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local ButtonDialog = require("ui/widget/buttondialog")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local RenderText = require("ui/rendertext")
local TextBoxWidget = require("ui/widget/textboxwidget")
local UIManager = require("ui/uimanager")
local Widget = require("ui/widget/widget")

local FleetPanel = Widget:extend{ not_focusable = true }

function FleetPanel:init()
    local width, height = self.width, self.rowHeight
    self.shipSize = math.max(4, math.floor(height / 3))
    local gap = self.shipSize
    local countGap = math.max(2, math.floor(gap / 2))
    local ellipsis = RenderText:sizeUtf8Text(0, false, self.face, "…", true).x
    local available = self.singleRow and width - ellipsis - gap or width
    local row = { width = 0 }
    self.rows = { row }
    for length, total in ipairs(self.fleet) do
        if total > 0 then
            local count = self.remaining[length]
            local label = self.singleRow and ("×" .. count) or (("%d/%d"):format(count, total))
            local labelWidth = RenderText:sizeUtf8Text(0, false, self.face, label, true).x
            local shipWidth = math.min(length * self.shipSize, available - labelWidth - countGap)
            local groupWidth = shipWidth + countGap + labelWidth
            local left = row.width == 0 and 0 or row.width + gap
            if left + groupWidth > available then
                if self.singleRow then
                    row[#row + 1] = { x = left, labelWidth = ellipsis, label = "…" }
                    row.width = left + ellipsis
                    break
                end
                row = { width = 0 }
                self.rows[#self.rows + 1] = row
                left = 0
            end
            row[#row + 1] = { x = left, length = length, shipWidth = shipWidth,
                labelX = left + shipWidth + countGap, labelWidth = labelWidth, label = label, count = count }
            row.width = left + groupWidth
        end
    end
    self.dimen = Geom:new{ x = 0, y = 0, w = width, h = #self.rows * height }
end

function FleetPanel:paintTo(bb, x, y)
    local height, size = self.rowHeight, self.shipSize
    for _, row in ipairs(self.rows) do
        local left = x + math.floor((self.width - row.width) / 2)
        local top = y + math.floor((height - size) / 2)
        for _, group in ipairs(row) do
            local color = group.count == 0 and BB.COLOR_GRAY_6 or BB.COLOR_BLACK
            local ink = self.palette and group.count and (group.count < 0 and self.palette.conflict
                or group.count == 0 and self.palette.satisfied or self.palette.ship) or color
            if group.length then
                local shipX = left + group.x
                if self.palette then
                    bb:paintRoundedRectRGB32(shipX, top, group.shipWidth, size, ink, math.floor(size / 2))
                else bb:paintRoundedRect(shipX, top, group.shipWidth, size, color, math.floor(size / 2)) end
                local segment = group.shipWidth / group.length
                if segment >= 3 then
                    for part = 1, group.length - 1 do
                        bb:paintRect(shipX + math.floor(part * segment), top + 1, 1, size - 2, BB.COLOR_WHITE)
                    end
                end
            end
            Game.paintText(bb, group.label, self.face,
                Geom:new{ x = left + (group.labelX or group.x), y = y, w = group.labelWidth, h = height }, color)
        end
        y = y + height
    end
end

local PlacementGame = FillAPixGame:extend{
    defaultMode = "cycle",
    clueSample = "00",
    -- An empty placement clue means no specified total, not zero.
    blankEmptyClues = true,
    checkSolution = Game.checkSolution,
}

function PlacementGame:init()
    self.tents = self.board.puzzle.game == "tents"
    self.buttonLabels = { fill = self.tents and "Tent" or "Ship", cross = self.tents and "Grass" or "Water",
        clues = self.tents and "Rules" or "Fleet", restart = "Restart" }
    FillAPixGame.init(self)
end

function PlacementGame:ensureDisplay()
    Game.ensureDisplay(self)
    if self.tents then
        self.board.clueStates = self.display.color and (self.board.clueStates or {}) or nil
    end
end

function PlacementGame:paintGrid(bb, frame, full)
    local board, layout = self.board, self.layout
    if board.clueStates then
        local warnings = self.display.color and board:warnings() or {}
        for row = self.row, self.row + layout.rows - 1 do
            for col = self.column, self.column + layout.columns - 1 do
                local i = (row - 1) * board.width + col
                local shape = board.cells[i] == "#" and (self.tents and "tent" or board:shipShape(i)) or nil
                board.clueStates[i] = shape and (warnings[i] and shape .. "!" or shape) or nil
            end
        end
    end
    Game.paintGrid(self, bb, frame, full)
end

function PlacementGame:preview(firstRow, firstCol, lastRow, lastCol, refreshType)
    if self.display.color then
        -- A distant segment can become part of an invalid ship; repaint only
        -- changed cells but refresh the visible grid rather than its local patch.
        local l = self.layout
        return Game.preview(self, self.row, self.column, self.row+l.rows-1, self.column+l.columns-1, "ui")
    end
    if firstRow and not self.tents and not refreshType then
        firstRow, firstCol, lastRow, lastCol = firstRow - 1, firstCol - 1, lastRow + 1, lastCol + 1
    end
    Game.preview(self, firstRow, firstCol, lastRow, lastCol, refreshType)
end

function PlacementGame:refreshStroke(changes)
    Game.refreshStroke(self, changes)
    -- Undo can change the fleet even when every changed cell is outside the viewport.
    if not self.tents then UIManager:setDirty(self) end
end

function PlacementGame:paintCell(bb, mark, row, col, full, index, shape)
    local clue = self.board.puzzle.givens:sub(index, index)
    Game.paintCell(self, bb, ".", row, col, full)
    local l = self.layout
    local cell = l.cell
    if cell < 8 then return end
    local x, y = l.gridX + col * cell, l.gridY + row * cell
    local center = math.floor(cell / 2)
    local cx, cy = x + center, y + center
    local radius = math.max(2, math.floor(cell * 0.25))
    local palette = self.palette
    local colored = self.display.color
    local conflict = shape and shape:sub(-1) == "!"
    if conflict then shape = shape:sub(1, -2) end
    local color = colored and (self.tents and palette.tent or palette.ship) or BB.COLOR_BLACK
    if clue ~= "." then bb:paintRect(x + 2, y + 2, cell - 3, cell - 3, BB.COLOR_GRAY_D) end

    if clue == "t" then
        local trunk = math.max(1, math.floor(radius / 4))
        local crown = math.max(1, math.floor(2 * radius / 3))
        local branch = math.max(1, math.floor(radius / 2))
        Drawing.rect(bb, cx - trunk, cy, 2 * trunk + 1, radius + 1, colored and palette.tent or color)
        local canopy = colored and palette.tree or color
        Drawing.circle(bb, cx, cy - crown, radius, canopy)
        Drawing.circle(bb, cx - branch, cy, crown, canopy)
        Drawing.circle(bb, cx + branch, cy, crown, canopy)
    elseif mark == "#" and self.tents then
        local peak = cx - math.floor(radius / 3)
        local ridge = math.max(1, math.floor(radius * 0.9))
        for dy = 0, 2 * radius do
            local yLine = cy - radius + dy
            local wall = math.floor(0.65 * dy)
            local right = peak + ridge + math.floor(dy / 2)
            Drawing.rect(bb, peak - wall, yLine, right - peak + wall + 1, 1, color)
            if dy > 0 and dy < 2 * radius and right > peak + wall + 1 then
                Drawing.rect(bb, peak + wall + 1, yLine, right - peak - wall - 1, 1, colored and palette.tentSide or BB.COLOR_DARK_GRAY)
            end
            if dy >= radius then
                local door = math.floor((dy - radius) / 3)
                bb:paintRect(peak - door, yLine, 2 * door + 1, 1, BB.COLOR_WHITE)
            end
        end
    elseif mark == "x" then
        if colored and clue == "." then
            Drawing.rect(bb,x+2,y+2,cell-3,cell-3,self.tents and palette.grassFill or palette.waterFill)
        end
        local ink = colored and (self.tents and palette.grass or palette.water) or BB.COLOR_GRAY_5
        Drawing.rect(bb, cx - radius, cy, 2 * radius + 1, 1, ink)
        if not self.tents then Drawing.rect(bb, cx - radius + 1, cy + 2, 2 * radius - 1, 1, ink) end
    elseif mark == "#" then
        if shape == "o" then
            Drawing.circle(bb, cx, cy, radius, color)
        elseif shape == "#" or shape == "m" then
            Drawing.rect(bb, cx - radius, cy - radius, 2 * radius + 1, 2 * radius + 1, color)
        else
            local left = (shape == "e" or shape == "=") and x + 2 or cx - radius
            local right = (shape == "w" or shape == "=") and x + cell - 1 or cx + radius + 1
            local top = (shape == "s" or shape == "|") and y + 2 or cy - radius
            local bottom = (shape == "n" or shape == "|") and y + cell - 1 or cy + radius + 1
            if shape == "w" or shape == "e" or shape == "n" or shape == "s" then
                Drawing.circle(bb, cx, cy, radius, color)
                if shape == "w" then left = cx
                elseif shape == "e" then right = cx + 1
                elseif shape == "n" then top = cy
                else bottom = cy + 1 end
            end
            Drawing.rect(bb, left, top, right - left, bottom - top, color)
        end
    end
    if conflict then Drawing.border(bb,x+2,y+2,cell-3,cell-3,2,palette.conflict) end
end

function PlacementGame:paintOverview(bb)
    if not self.display.color then return Game.paintOverview(self,bb) end
    local x,y,scale = self.layout:overview()
    ObjectRender.paint(bb,self.board,x,y,scale,self.palette)
    self:paintOverviewFrame(bb,x,y,scale)
end

function PlacementGame:paintStatus(bb, frame, region, full)
    if self.tents or self.overview then return Game.paintStatus(self, bb, frame, region, full) end
    local remaining = self.board:remainingFleet()
    local status = table.concat(remaining, ",")
    if full or frame.status ~= status then
        if not full then bb:paintRect(region.x, region.y, region.w, region.h, BB.COLOR_WHITE) end
        FleetPanel:new{ width = region.w, rowHeight = region.h, face = self.clueFace,
            fleet = self.board.puzzle.fleet, remaining = remaining, singleRow = true, palette = self.display.color and self.palette or nil }:paintTo(bb, region.x, region.y)
        frame.status = status
        if not full then UIManager:setDirty(nil, "ui", region) end
    end
end

function PlacementGame:showClues(row, col)
    local board = self.board
    local lines = {}
    if row and board.puzzle.rowClues[row][1] ~= nil then
        lines[#lines + 1] = ("Row %d · %d"):format(row, board.puzzle.rowClues[row][1])
    end
    if col and board.puzzle.columnClues[col][1] ~= nil then
        lines[#lines + 1] = ("Column %d · %d"):format(col, board.puzzle.columnClues[col][1])
    end
    if self.tents then
        lines[#lines + 1] = "Pair each tree with its own tent by a shared side. Tents cannot touch, even diagonally. Match any given row and column totals."
        UIManager:show(InfoMessage:new{ text = table.concat(lines, "\n\n") })
        return
    end
    local dialog
    dialog = ButtonDialog:new{
        title = "Fleet remaining",
        modal = true,
        width_factor = 0.8,
        buttons = {{ { text = "Close", callback = function() UIManager:close(dialog) end } }},
    }
    local width = dialog:getAddedWidgetAvailableWidth()
    dialog:addWidget(FleetPanel:new{ width = width, rowHeight = self.layout.status, face = self.clueFace,
        fleet = board.puzzle.fleet, remaining = board:remainingFleet(), palette = self.display.color and self.palette or nil })
    lines[#lines + 1] = "Mark the ends of a ship with water to count it as placed. Ships are straight and cannot touch, even diagonally."
    dialog:addWidget(TextBoxWidget:new{ text = table.concat(lines, "\n\n"), width = width, face = self.clueFace,
        not_focusable = true })
    UIManager:show(dialog)
end

return PlacementGame
