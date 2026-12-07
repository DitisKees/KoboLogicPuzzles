local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local GroupGame = require("kobologicpuzzles/groupgame")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local UIManager = require("ui/uimanager")

local NurikabeGame = GroupGame:extend{
    buttonLabels = { clues = "Rules", cross = "White", restart = "Restart", groups = "Groups" },
    buttonRows = {{"fill","cross","clear","cycle","pan","groups","restart"},{"undo","redo","minus","plus","clues","check"}},
    checkSolution = Game.checkSolution,
}

function NurikabeGame:init()
    local maxClue = 1
    for _, clue in ipairs(self.board.puzzle.clues) do maxClue = math.max(maxClue, clue) end
    self.clueSample = string.rep("0", #tostring(maxClue))
    GroupGame.init(self)
end

function NurikabeGame:paintCell(bb, mark, row, col, full, index, state)
    local clue = self.board.puzzle.clues[index]
    local layout = self.layout
    local cell = layout.cell
    local x, y = layout.gridX + col * cell, layout.gridY + row * cell
    Game.paintCell(self, bb, clue > 0 and "." or mark, row, col, full)
    if self.display.color or mark=="#" then self:paintGroupCell(bb,index,mark,x,y,cell) end
    local color = mark == "#" and BB.COLOR_WHITE or BB.COLOR_BLACK
    if state == "conflict" then
        Drawing.border(bb,x+2,y+2,cell-3,cell-3,2,self.display.color and self.palette.conflict or color)
    elseif state == "satisfied" and self.display.color then
        Drawing.border(bb,x+2,y+2,cell-3,cell-3,1,self.palette.satisfied)
    elseif state == "satisfied" and clue == 0 then
        bb:paintRect(x + 3, y + 3, cell - 5, cell - 5, BB.COLOR_LIGHT_GRAY)
    end
    if not self.display.color and mark~="#" then self:paintGroupCell(bb,index,mark,x,y,cell) end
    if clue > 0 then
        if state == "satisfied" then color = BB.COLOR_GRAY_5 end
        Game.paintText(bb, tostring(clue), self.gridClueFace,
            Geom:new{ x = x + 2, y = y + 2, w = cell - 3, h = cell - 3 }, color, false, state == "satisfied")
    end
end

function NurikabeGame:refreshStroke(changes)
    local repaint = {}
    for _, change in ipairs(changes) do repaint[#repaint + 1] = change end
    if self.frame then
        local board = self.board
        for row = self.row, self.row + self.layout.rows - 1 do
            for col = self.column, self.column + self.layout.columns - 1 do
                local index = (row - 1) * board.width + col
                if self.frame.clueStates[index] ~= board.clueStates[index] then
                    repaint[#repaint + 1] = { row = row, column = col }
                end
            end
        end
    end
    Game.refreshStroke(self, repaint)
end

function NurikabeGame:showClues()
    UIManager:show(InfoMessage:new{ text = "Shade one connected black sea with no 2×2 black blocks. "
        .. "Every white island must contain exactly one clue and have that many cells. "
        .. "Count connections by sides. Mark island cells with White." })
end

return NurikabeGame
