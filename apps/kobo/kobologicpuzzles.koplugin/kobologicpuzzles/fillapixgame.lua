local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local Game = require("kobologicpuzzles/game")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local UIManager = require("ui/uimanager")

local FillAPixGame = Game:extend{
    buttonRows = { { "fill", "cross", "clear", "cycle", "pan", "restart" },
        { "undo", "redo", "minus", "plus", "clues", "check" } },
    buttonLabels = { clues = "Clue", restart = "Restart" },
}

function FillAPixGame:init()
    Game.init(self)
    if self.wasComplete and not self.record.marks then self.pendingSave = true end
end

function FillAPixGame:paintCell(bb, mark, row, column, full, index, clueState)
    local satisfied = clueState == "satisfied"
    local palette=self.palette
    if self.display.color and clueState then
        Game.paintCell(self,bb,mark=="x" and "." or mark,row,column,full)
        local l=self.layout
        local s=l.cell
        local x,y=l.gridX+column*s,l.gridY+row*s
        if satisfied and mark~="." then
            -- Preserve the finished black/white picture.
            if mark=="x" then Game.paintCell(self,bb,mark,row,column,full) end
            return
        end
        if mark~="#" and (satisfied or mark=="x") then
            Drawing.rect(bb,x+2,y+2,s-3,s-3,satisfied and palette.satisfiedFill or BB.COLOR_LIGHT_GRAY)
        end
        if clueState=="conflict" then Drawing.errorFrame(bb,x+1,y+1,s-1,s-1,palette.conflict) end
        Game.paintText(bb,tostring(self.board.puzzle.clues[index]),self.gridClueFace,
            Geom:new{x=x+2,y=y+2,w=s-3,h=s-3},mark=="#" and BB.COLOR_WHITE or BB.COLOR_BLACK,false,satisfied)
        return
    end
    if not clueState or (satisfied and mark ~= ".") then
        return Game.paintCell(self, bb, mark, row, column, full)
    end

    Game.paintCell(self, bb, mark == "x" and "." or mark, row, column, full)

    local layout = self.layout
    local cell = layout.cell
    local x, y = layout.gridX + column * cell, layout.gridY + row * cell
    if mark == "x" then bb:paintRect(x + 2, y + 2, cell - 3, cell - 3, BB.COLOR_LIGHT_GRAY) end
    local color = mark == "#" and BB.COLOR_WHITE or satisfied and BB.COLOR_GRAY_5 or BB.COLOR_BLACK
    if clueState == "conflict" then Drawing.errorFrame(bb,x+1,y+1,cell-1,cell-1,palette.conflict) end
    Game.paintText(bb, tostring(self.board.puzzle.clues[index]), self.gridClueFace,
        Geom:new{ x = x + 2, y = y + 2, w = cell - 3, h = cell - 3 }, color, false, satisfied)
end

function FillAPixGame.paintClueOverview(bb,board,x,y,scale,palette)
    if board:isComplete() then return end
    for i,state in pairs(board.clueStates) do
        local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
        local l,t=math.floor(col*scale),math.floor(row*scale)
        local w,h=math.floor((col+1)*scale)-l,math.floor((row+1)*scale)-t
        if w>=3 and h>=3 then
            if state=="conflict" then Drawing.border(bb,x+l,y+t,w,h,1,palette.conflict)
            elseif state=="satisfied" and board.cells[i]=="." then
                Drawing.rect(bb,x+l,y+t,w,h,palette.satisfiedFill)
            end
        end
    end
end

function FillAPixGame:paintOverview(bb)
    Game.paintOverview(self,bb)
    if self.display.color and self.board.puzzle.game=="fill-a-pix" then
        local x,y,scale=self.layout:overview()
        FillAPixGame.paintClueOverview(bb,self.board,x,y,scale,self.palette)
        self:paintOverviewFrame(bb,x,y,scale)
    end
end

function FillAPixGame:statusText()
    if self.board.puzzle.game == "fill-a-pix" and not self.overview then
        if self.checkTarget and self.checkTarget.index then
            local index = self.checkTarget.index
            return string.format("Error at row %d · column %d", math.floor((index - 1) / self.board.width) + 1,
                (index - 1) % self.board.width + 1)
        end
        if self.board.conflicts > 0 then
            return string.format("Warning: %d conflicting clue%s · Check to locate",
                self.board.conflicts, self.board.conflicts == 1 and "" or "s")
        end
    end
    return Game.statusText(self)
end

function FillAPixGame:showClues(row, column)
    local board = self.board
    local clue = board.puzzle.clues[(row - 1) * board.width + column]
    local message = "Tap or hold a numbered cell to inspect its clue."
    if clue then
        local filled, undecided = board:counts(row, column)
        message = string.format("Clue %d at row %d, column %d\n\n%d filled · %d undecided\n\n"
            .. "The clue counts all touching cells, including diagonals and the numbered cell itself.",
            clue, row, column, filled, undecided)
    end
    UIManager:show(InfoMessage:new{ text = message })
end

function FillAPixGame:checkSolution()
    local board = self.board
    if not board:isComplete() and board.solution then return Game.checkSolution(self) end
    local message = board:isComplete() and "All clues are satisfied."
        or board.conflicts == 1 and "1 clue conflicts with your marks."
        or board.conflicts > 1 and string.format("%d clues conflict with your marks.", board.conflicts)
        or string.format("No conflicts so far. Clues still open: %d.", board.unfinished)
    local firstError
    if board.conflicts > 0 then
        for index = 1, #board.cells do
            if board.clueStates[index] == "conflict" then
                firstError = { index = index }
                break
            end
        end
    end
    self:showCheckResult(message, firstError)
end

return FillAPixGame
