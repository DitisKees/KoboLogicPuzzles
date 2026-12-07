local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local UIManager = require("ui/uimanager")

local ShakashakaGame = FillAPixGame:extend{
    defaultMode = "cycle",
    checkSolution = Game.checkSolution,
    clueSample = "0",
    buttonRows = { { "cycle", "nw", "ne", "se", "sw", "white", "clear", "pan" },
        { "undo", "redo", "minus", "plus", "clues", "restart", "check" } },
    buttonLabels = { nw = "↖", ne = "↗", se = "↘", sw = "↙", white = "White", clues = "Rules", restart = "Restart" },
}

local modes = { nw = "1", ne = "2", se = "3", sw = "4", white = "x", clear = "." }
local cycle = { ["."] = "1", ["1"] = "2", ["2"] = "3", ["3"] = "4", ["4"] = "x", x = "." }

function ShakashakaGame:markAt(row, col)
    if self.board.puzzle.clues[(row - 1) * self.board.width + col] ~= -2 then return end
    return self.mode == "cycle" and cycle[self.board:get(row, col)] or modes[self.mode]
end

local function paintTriangle(bb, x, y, width, height, mark)
    local left = mark == "1" or mark == "4"
    local top = mark == "1" or mark == "2"
    for line = 0, height - 1 do
        local span = math.ceil((top and height - line or line + 1) * width / height)
        bb:paintRect(left and x or x + width - span, y + line, span, 1, BB.COLOR_BLACK)
    end
end

function ShakashakaGame:paintCell(bb, mark, row, col, full, index, state)
    Game.paintCell(self, bb, ".", row, col, full)
    local l = self.layout
    local cell = l.cell
    local x, y = l.gridX + col * cell + 2, l.gridY + row * cell + 2
    local size = cell - 3
    local clue = self.board.puzzle.clues[index]
    if clue >= -1 then
        local conflict = state == "conflict"
        Drawing.rect(bb, x, y, size, size, conflict and (self.palette.warningFill or BB.COLOR_GRAY_D) or BB.COLOR_BLACK)
        if conflict then Drawing.border(bb,x,y,size,size,1,self.palette.conflict)
        elseif state=="satisfied" and self.display.color then
            Drawing.border(bb,x,y,size,size,1,self.palette.satisfied)
        end
        if clue >= 0 then
            local color = conflict and BB.COLOR_BLACK or state == "satisfied" and BB.COLOR_GRAY_B or BB.COLOR_WHITE
            Game.paintText(bb, tostring(clue), self.gridClueFace, Geom:new{ x = x, y = y, w = size, h = size }, color,
                false, state == "satisfied")
        end
    elseif mark == "x" then
        bb:paintCircle(x + math.floor(size / 2), y + math.floor(size / 2), math.max(1, math.floor(cell / 10)), BB.COLOR_GRAY_6)
    elseif mark ~= "." then
        paintTriangle(bb, x, y, size, size, mark)
    end
end

function ShakashakaGame.paintTiles(bb, puzzle, marks, x, y, scale, states, palette)
    for row = 0, puzzle.height - 1 do
        local top, bottom = math.floor(row * scale), math.floor((row + 1) * scale)
        for col = 0, puzzle.width - 1 do
            local left, right = math.floor(col * scale), math.floor((col + 1) * scale)
            local index = row * puzzle.width + col + 1
            local mark = marks and marks:sub(index, index) or "."
            if bottom > top and right > left then
                if puzzle.clues[index] >= -1 then
                    Drawing.rect(bb,x+left,y+top,right-left,bottom-top,states and states[index]=="conflict" and palette.warningFill or BB.COLOR_BLACK)
                    if states and bottom-top>=3 and right-left>=3 and states[index] then
                        if states[index]=="conflict" then Drawing.border(bb,x+left,y+top,right-left,bottom-top,1,palette.conflict)
                        elseif states[index]=="satisfied" then Drawing.border(bb,x+left,y+top,right-left,bottom-top,1,palette.satisfied) end
                    end
                elseif mark ~= "" and mark ~= "." and mark ~= "x" then
                    paintTriangle(bb, x + left, y + top, right - left, bottom - top, mark)
                end
            end
        end
    end
end

function ShakashakaGame:paintOverview(bb)
    local x, y, scale = self.layout:overview()
    ShakashakaGame.paintTiles(bb,self.board.puzzle,self.board:marks(),x,y,scale,self.display.color and self.board.clueStates,self.palette)
    self:paintOverviewFrame(bb, x, y, scale)
end

function ShakashakaGame:showClues()
    UIManager:show(InfoMessage:new{ text = "Place black triangles so the white areas form rectangles, including rectangles rotated 45°. Each numbered black square counts triangles directly above, below, left, and right. Use the arrows to choose the black corner, or tap in Cycle mode to rotate through the marks." })
end

return ShakashakaGame
