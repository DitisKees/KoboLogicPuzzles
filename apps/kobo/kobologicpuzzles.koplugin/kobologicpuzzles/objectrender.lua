local BB = require("ffi/blitbuffer")
local Drawing = require("kobologicpuzzles/drawing")

local Render = {}

-- Compact normal-state view for object puzzles. No inspection or solution data.
function Render.paint(bb, board, x, y, scale, palette)
    local game = board.puzzle.game
    local akari, tents = game == "akari", game == "tents"
    local warnings = not akari and board:warnings()
    for i, mark in ipairs(board.cells) do
        local col,row = (i-1)%board.width,math.floor((i-1)/board.width)
        local left,top = x+math.floor(col*scale),y+math.floor(row*scale)
        local w,h = x+math.floor((col+1)*scale)-left,y+math.floor((row+1)*scale)-top
        if w>0 and h>0 then
            local color, conflict
            if akari then
                local clue,state = board.puzzle.clues[i],board.clueStates[i]
                color = clue >= -1 and BB.COLOR_BLACK or mark == "#" and palette.lampFill
                    or state == "lit" and palette.illuminated or mark == "x" and BB.COLOR_GRAY_B
                conflict = state == "conflict"
            else
                local clue = board.puzzle.givens:sub(i,i)
                color = clue == "t" and palette.tree or mark == "#" and (tents and palette.tent or palette.ship)
                    or mark == "x" and (tents and palette.grassFill or palette.waterFill)
                conflict = warnings[i]
            end
            if color then Drawing.rect(bb,left,top,w,h,color) end
            if conflict then
                if w >= 3 and h >= 3 then Drawing.border(bb,left,top,w,h,1,palette.conflict)
                else Drawing.rect(bb,left,top,w,h,palette.conflict) end
            end
        end
    end
end

return Render
