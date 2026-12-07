local RegionStyle = require("kobologicpuzzles/regionstyle")
local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local Game = require("kobologicpuzzles/game")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local Shikaku = require("kobologicpuzzles/shikakuboard")
local UIManager = require("ui/uimanager")

local ShikakuGame = FillAPixGame:extend{
    defaultMode = "draw",
    buttonRows = { { "draw", "clear", "pan", "restart" },
        { "undo", "redo", "minus", "plus", "clues", "check" } },
    buttonLabels = { draw = "Draw", clear = "Delete", clues = "Rules", restart = "Restart" },
}

local function inside(rect, row, col)
    return row >= rect.top and row <= rect.bottom and col >= rect.left and col <= rect.right
end

function ShikakuGame:init()
    local largest = 0
    for _, clue in ipairs(self.board.puzzle.clues) do largest = math.max(largest, clue) end
    self.clueSample = string.rep("0", #tostring(largest))
    FillAPixGame.init(self)
end

function ShikakuGame:paintGrid(bb, frame, full)
    local board, layout, preview = self.board, self.layout, self.rectanglePreview
    if self.display.color then
        if self.regionOwners~=board.owners or self.regionPalette~=self.palette then
            self.regionOwners,self.regionPalette=board.owners,self.palette
            self.regionColors=RegionStyle.assign(board.owners,board.width,board.height,self.palette)
            full=true
        end
        if frame.anchor~=self.anchor then full=true;frame.anchor=self.anchor end
    end
    for row = self.row, self.row + layout.rows - 1 do
        for col = self.column, self.column + layout.columns - 1 do
            local index = (row - 1) * board.width + col
            local rect = board.owners[index]
            if preview then
                if inside(preview, row, col) then rect = preview
                elseif rect == self.replacedRect then rect = nil end
            end
            if full or frame.clueStates[index] ~= rect then
                self:paintCell(bb, ".", row - self.row, col - self.column, false, index, rect)
                frame.clueStates[index] = rect
            end
        end
    end
    if full then
        local width, height = layout.columns * layout.cell, layout.rows * layout.cell
        bb:paintRect(layout.gridX + width, layout.gridY, 2, height + 1, BB.COLOR_BLACK)
        bb:paintRect(layout.gridX, layout.gridY + height, width + 1, 2, BB.COLOR_BLACK)
    end
end

function ShikakuGame:paintCell(bb, _, row, col, full, index, rect)
    Game.paintCell(self, bb, ".", row, col, full)
    local l = self.layout
    local x, y, cell = l.gridX + col * l.cell, l.gridY + row * l.cell, l.cell
    local color = BB.COLOR_BLACK
    if rect then
        local absoluteRow, absoluteCol = self.row + row, self.column + col
        local fill = rect.valid and BB.COLOR_GRAY_E or BB.COLOR_GRAY_C
        if self.display.color then
            fill=rect.valid and (self.regionColors[rect] or self.palette.selectionFill) or self.palette.warningFill
            color=rect.valid and (rect==self.rectanglePreview and self.palette.selection or BB.COLOR_BLACK) or self.palette.conflict
        end
        Drawing.rect(bb,x+2,y+2,cell-2,cell-2,fill)
        local stroke = math.max(1, math.floor(cell / 14))
        local top = y + (absoluteRow == rect.top and 2 or 0)
        local left = x + (absoluteCol == rect.left and 2 or 0)
        local right, bottom = x + cell, y + cell
        if absoluteRow == rect.top then Drawing.rect(bb,left, top, right - left, stroke, color) end
        if absoluteRow == rect.bottom then Drawing.rect(bb,left, bottom - stroke, right - left, stroke, color) end
        if absoluteCol == rect.left then Drawing.rect(bb,left, top, stroke, bottom - top, color) end
        if absoluteCol == rect.right then Drawing.rect(bb,right - stroke, top, stroke, bottom - top, color) end
    end
    if self.display.color and self.anchor and self.anchor.row==self.row+row and self.anchor.col==self.column+col then
        Drawing.border(bb,x+2,y+2,cell-3,cell-3,2,self.palette.selection)
    end
    local clue = self.board.puzzle.clues[index]
    if clue > 0 then
        Game.paintText(bb, tostring(clue), self.gridClueFace, Geom:new{ x = x + 2, y = y + 2, w = cell - 3, h = cell - 3 }, BB.COLOR_BLACK)
    end
end

function ShikakuGame:paintOverview(bb)
    Game.paintOverview(self, bb)
    local x, y, scale = self.layout:overview()
    local colors=self.display.color and RegionStyle.assign(self.board.owners,self.board.width,self.board.height,self.palette)
    ShikakuGame.paintRectangles(bb,self.board.rectangles,x,y,scale,self.palette,colors)
    if colors then self:paintOverviewFrame(bb,x,y,scale) end
end

function ShikakuGame.paintRectangles(bb, rectangles, x, y, scale, palette, colors)
    for _, rect in ipairs(rectangles) do
        local left, top = math.floor((rect.left - 1) * scale), math.floor((rect.top - 1) * scale)
        local right, bottom = math.floor(rect.right * scale), math.floor(rect.bottom * scale)
        if right > left and bottom > top then
            if colors then Drawing.rect(bb,x+left,y+top,right-left,bottom-top,rect.valid and colors[rect] or palette.warningFill) end
            Drawing.border(bb,x+left,y+top,right-left,bottom-top,1,colors and not rect.valid and palette.conflict or BB.COLOR_BLACK)
        end
    end
end

function ShikakuGame:statusText()
    if self.overview then return Game.statusText(self) end
    if self.overlap or self.rectanglePreview and self.rectanglePreview.overlap then return "Rectangles cannot overlap" end
    if self.rectanglePreview then return "Rectangle area  ·  " .. self.rectanglePreview.area end
    if self.anchor then return string.format("Start at row %d, column %d  ·  Tap the opposite corner", self.anchor.row, self.anchor.col) end
    return string.format("%d of %d cells in valid rectangles  ·  %s", self.board.correct, #self.board.cells, Game.statusText(self))
end

function ShikakuGame:showClues()
    UIManager:show(InfoMessage:new{ text = "Cover the grid with rectangles. Each rectangle must contain exactly one number equal to its area. Drag between opposite corners or tap them in order. Use Delete to remove a rectangle." })
end

function ShikakuGame:checkSolution()
    if not self.board.solution then return self.fetchSolution(self) end
    local errors, remaining, firstError = self.board:checkSolution()
    local message = errors > 0 and string.format("Rectangles that disagree with the solution: %d.", errors)
        or remaining > 0 and "No mistakes in the rectangles placed so far." or "Your rectangles match the solution."
    self:showCheckResult(message, firstError)
end

function ShikakuGame:markAt() return nil end

function ShikakuGame:changed(changes,refreshAll)
    Game.changed(self,changes,refreshAll or self.display.color)
end

function ShikakuGame:place(rect, previous)
    local changes = self.board:edit(rect, previous)
    self.overlap = rect and rect.overlap
    self:changed(changes)
    if self.overlap and not self.suspended then UIManager:setDirty(self) end
end

function ShikakuGame:onTap(arg, gesture)
    if self.motion then self:finishMotion() end
    local row, col = self.layout:cellAt(gesture.pos.x, gesture.pos.y, self.row, self.column)
    if self.overview or not row or self.mode == "pan" then return Game.onTap(self, arg, gesture) end
    local index = (row - 1) * self.board.width + col
    local previous = self.board.owners[index]
    self.overlap = nil
    if self.mode == "clear" then
        self:place(nil, previous)
    elseif self.anchor then
        local anchor = self.anchor
        self.anchor = nil
        self:place(Shikaku.rectangle(anchor.row, anchor.col, row, col), anchor.previous)
    elseif self.board.puzzle.clues[index] == 1 and not previous then
        self:place(Shikaku.rectangle(row, col, row, col))
    else
        self.anchor = { row = row, col = col, previous = previous }
    end
    UIManager:setDirty(self)
    return true
end

function ShikakuGame:beginMotion(start, multi)
    local row, col
    if start then row, col = self.layout:cellAt(start.x, start.y, self.row, self.column) end
    if self.overview or multi or self.mode ~= "draw" or not row then return Game.beginMotion(self, start, multi) end
    self.anchor, self.overlap = nil, nil
    self.motion = { start = start, rectRow = row, rectCol = col }
    self.replacedRect = self.board.owners[(row - 1) * self.board.width + col]
end

function ShikakuGame:updateRectangle(position)
    local row, col = self.layout:cellAt(position.x, position.y, self.row, self.column, true)
    local motion, before = self.motion, self.rectanglePreview
    if motion.lastRow == row and motion.lastCol == col then return end
    motion.lastRow, motion.lastCol = row, col
    local rect = self.board:evaluate(Shikaku.rectangle(motion.rectRow, motion.rectCol, row, col), self.replacedRect)
    self.rectanglePreview = rect
    self:refreshRectangles("fast", before, rect, self.replacedRect)
end

function ShikakuGame:refreshRectangles(refreshType, ...)
    local top, left, bottom, right = self.board.height, self.board.width, 0, 0
    for index = 1, select("#", ...) do
        local rect = select(index, ...)
        if rect then
            top, left = math.min(top, rect.top), math.min(left, rect.left)
            bottom, right = math.max(bottom, rect.bottom), math.max(right, rect.right)
        end
    end
    if bottom > 0 and not self.suspended then Game.preview(self, top, left, bottom, right, refreshType) end
end

function ShikakuGame:onPan(arg, gesture)
    if not self.motion then self:beginMotion(gesture.start_pos) end
    if self.motion and self.motion.rectRow then
        self:updateRectangle(gesture.pos)
        return true
    end
    return Game.onPan(self, arg, gesture)
end

function ShikakuGame:finishMotion(position)
    if not self.motion or not self.motion.rectRow then return Game.finishMotion(self, position) end
    if position then self:updateRectangle(position) end
    local rect, previous = self.rectanglePreview, self.replacedRect
    self.motion, self.rectanglePreview, self.replacedRect = nil, nil, nil
    self:refreshRectangles("ui", rect, previous)
    if rect then self:place(rect, previous) end
end

function ShikakuGame:cancelSingleTouch()
    if not self.motion or not self.motion.rectRow then return Game.cancelSingleTouch(self) end
    local rect, previous = self.rectanglePreview, self.replacedRect
    self.motion, self.rectanglePreview, self.replacedRect = nil, nil, nil
    self:refreshRectangles("ui", rect, previous)
end

function ShikakuGame:onButton(action)
    local previousAnchor = self.anchor
    if action == "clear" or action == "restart" or action == "undo" or action == "redo" then self.anchor = nil end
    if self.anchor ~= previousAnchor or self.overlap then
        self.overlap = nil
        UIManager:setDirty(self)
    end
    return FillAPixGame.onButton(self, action)
end

return ShikakuGame
