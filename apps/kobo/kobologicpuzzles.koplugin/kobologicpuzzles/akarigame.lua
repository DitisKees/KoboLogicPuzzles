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
    local x, y, size = l.gridX + col * l.cell + 2, l.gridY + row * l.cell + 2, l.cell - 3
    local cx, cy = x + math.floor(size / 2), y + math.floor(size / 2)
    local clue = self.board.puzzle.clues[index]
    if clue >= -1 then
        local conflict = state == "conflict"
        bb:paintRect(x, y, size, size, conflict and BB.COLOR_GRAY_D or BB.COLOR_BLACK)
        if conflict then bb:paintBorder(x, y, size, size, 1, BB.COLOR_BLACK) end
        if clue >= 0 then
            Game.paintText(bb, tostring(clue), self.gridClueFace, Geom:new{ x = x, y = y, w = size, h = size },
                conflict and BB.COLOR_BLACK or state == "satisfied" and BB.COLOR_GRAY_B or BB.COLOR_WHITE, false, state == "satisfied")
        end
    else
        if state == "lit" then bb:paintRect(x, y, size, size, BB.COLOR_GRAY_D) end
        if mark == "#" then
            local radius = math.max(1, math.floor(size / 3))
            bb:paintCircle(cx, cy, radius, BB.COLOR_BLACK)
            if radius > 2 then bb:paintCircle(cx, cy, radius - 2, BB.COLOR_WHITE) end
            if state == "conflict" then bb:paintBorder(x, y, size, size, 2, BB.COLOR_BLACK) end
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

function AkariGame:showClues()
    UIManager:show(InfoMessage:new{ text = "Place lamps to illuminate every white cell. Light travels horizontally and vertically until blocked by a black wall. No two lamps may illuminate each other. A numbered wall counts adjacent lamps, not diagonals. Use No lamp to mark cells where a lamp cannot go." })
end
return AkariGame
