local ObjectRender = require("kobologicpuzzles/objectrender")
local Drawing = require("kobologicpuzzles/drawing")
local Palette = require("kobologicpuzzles/palette")
local BB = require("ffi/blitbuffer")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local UIManager = require("ui/uimanager")

local AkariGame = FillAPixGame:extend{
    defaultMode = "fill",
    checkSolution = Game.checkSolution,
    clueSample = "0",
    buttonLabels = { fill = "Lamp", cross = "No lamp", clues = "Rules", restart = "Restart" },
}

function AkariGame:markAt(row, col)
    if self.board.puzzle.clues[(row - 1) * self.board.width + col] ~= -2 then return end
    return Game.markAt(self, row, col)
end

function AkariGame:paintCell(bb, mark, row, col, full, index, state)
    Game.paintCell(self, bb, ".", row, col, full)
    local l = self.layout
    local palette = self.palette or Palette.get("mono")
    local x, y, size = l.gridX + col * l.cell + 2, l.gridY + row * l.cell + 2, l.cell - 3
    local cx, cy = x + math.floor(size / 2), y + math.floor(size / 2)
    local clue = self.board.puzzle.clues[index]
    if clue >= -1 then
        local conflict = state == "conflict"
        Drawing.rect(bb, x, y, size, size, conflict and palette.wallConflict or BB.COLOR_BLACK)
        if conflict then Drawing.border(bb, x, y, size, size, 1, palette.conflict)
        elseif self.display.color and state == "satisfied" then
            Drawing.border(bb,x,y,size,size,2,palette.satisfied)
        end
        if clue >= 0 then
            Game.paintText(bb, tostring(clue), self.gridClueFace, Geom:new{ x = x, y = y, w = size, h = size },
                conflict and BB.COLOR_BLACK or state == "satisfied" and BB.COLOR_GRAY_B or BB.COLOR_WHITE, false, state == "satisfied")
        end
    else
        if state == "lit" then Drawing.rect(bb, x, y, size, size, palette.illuminated) end
        if mark == "#" then
            local radius = math.max(1, math.floor(size / 3))
            Drawing.circle(bb, cx, cy, radius, palette.lampOutline)
            if radius > 2 then Drawing.circle(bb, cx, cy, radius - 2, palette.lampFill) end
            if state == "conflict" then Drawing.border(bb, x, y, size, size, 2, palette.conflict) end
        elseif mark == "x" then
            bb:paintCircle(cx, cy, math.max(1, math.floor(size / 10)), BB.COLOR_BLACK)
        end
    end
end

-- A lamp can change a whole row and column. Keep the shared cell-frame diff
-- (only changed cells are repainted) but widen the display refresh rectangle.
function AkariGame:preview(_, _, _, _, refreshType)
    self.board:refreshClues()
    local l = self.layout
    Game.preview(self, self.row, self.column, self.row + l.rows - 1, self.column + l.columns - 1, refreshType)
end

function AkariGame:refreshStroke()
    self:preview(nil, nil, nil, nil, "ui")
end

function AkariGame:statusText()
    if self.overview then return Game.statusText(self) end
    if self.checkTarget and self.checkTarget.index then
        local index = self.checkTarget.index
        return string.format("Error at row %d · column %d", math.floor((index - 1) / self.board.width) + 1,
            (index - 1) % self.board.width + 1)
    end
    local stats = self.board.stats
    return string.format("%d unlit · %d clues left · %d conflicts",
        stats.unlit, stats.numbered - stats.satisfied, stats.conflicts)
end

function AkariGame:paintOverview(bb)
    if not self.display.color then return Game.paintOverview(self,bb) end
    local x,y,scale = self.layout:overview()
    ObjectRender.paint(bb,self.board,x,y,scale,self.palette)
    self:paintOverviewFrame(bb,x,y,scale)
end

function AkariGame:showClues()
    UIManager:show(InfoMessage:new{ text = "Place lamps to illuminate every white cell. Light travels horizontally and vertically until blocked by a black wall. No two lamps may illuminate each other. A numbered wall counts adjacent lamps, not diagonals. Use No lamp to mark cells where a lamp cannot go." })
end
return AkariGame
