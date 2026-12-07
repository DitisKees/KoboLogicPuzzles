local Drawing = require("kobologicpuzzles/drawing")
local BB = require("ffi/blitbuffer")
local Board = require("kobologicpuzzles/logicboard")
local Game = require("kobologicpuzzles/game")
local GroupGame = require("kobologicpuzzles/groupgame")
local Geom = require("ui/geometry")
local InfoMessage = require("ui/widget/infomessage")
local ButtonDialog = require("ui/widget/buttondialog")
local UIManager = require("ui/uimanager")

local LogicGame = GroupGame:extend{ checkSolution=Game.checkSolution, clueSample="88" }
local rules={
    masyu="Draw one closed loop through every pearl. White pearls must be straight, with a turn immediately before or after. Black pearls must turn, with straight passages on both sides. Tap near the shared edge of two cells to toggle a line. Clear or mark unused cells with Cross.",
    yajilin="Shade isolated cells; no two black cells may touch along an edge. Arrows count black cells in their direction to the edge of the board. Draw one loop through all other non-clue cells. Tap near shared cell edges in Draw mode; use Shade and Clear for black cells.",
    tapa="Shade a single connected region. Never shade a 2×2 block. The numbers in a clue describe the lengths of separate black runs around its eight surrounding cells, including wraparound. Tap Rules on a selected clue to inspect its numbers.",
    heyawake="Shade cells so black cells do not touch along an edge and all white cells remain connected. Numbered rooms count black cells; unnumbered rooms have no count. A straight white run cannot cross two room boundaries.",
    fillomino="Fill all cells with their region size. Equal numbers sharing an edge belong to the same region, whose size must equal the number. Tap Number to select a value, then tap or drag across cells to enter it. Givens cannot be edited.",
}
function LogicGame:init()
    local kind=self.record.puzzle.game
    self.loop=kind=="masyu" or kind=="yajilin"
    self.numeric=kind=="fillomino"
    self.number=1
    if self.loop then
        self.buttonRows={{"draw","fill","cross","clear","pan","restart"},{"undo","redo","minus","plus","clues","check"}}
        if kind=="masyu" then self.buttonRows[1]={"draw","cross","clear","pan","restart"} end
        self.defaultMode="draw"; self.buttonLabels={draw="Draw",fill="Shade",clues="Rules",restart="Restart"}
    elseif self.numeric then
        self.buttonRows={{"number","enter","clear","pan","restart"},{"undo","redo","minus","plus","clues","check"}}
        self.defaultMode="enter"; self.buttonLabels={number="Number",enter="Enter",clues="Rules",restart="Restart"}
    else self.buttonLabels={fill="Shade",cross="White",clues="Rules",restart="Restart"} end
    -- Keep existing tools; Groups is an additional read-only inspection mode.
    if not self.loop and not self.numeric then
        self.buttonRows={{"fill","cross","clear","cycle","pan","groups","restart"},{"undo","redo","minus","plus","clues","check"}}
    else
        table.insert(self.buttonRows[1],#self.buttonRows[1],"groups")
    end
    self.buttonLabels.groups="Groups"
    GroupGame.init(self)
end
function LogicGame:markAt(row,col)
    local p=self.board.puzzle;local i=(row-1)*p.width+col
    if Board.locked(p,i) then return end
    if self.mode=="draw" then return end
    if self.numeric and self.mode=="enter" then return Board.alphabet:sub(self.number+1,self.number+1) end
    return GroupGame.markAt(self,row,col)
end
function LogicGame:onButton(action)
    if action=="number" then
        local buttons,dialog={},nil
        for i=1,math.min(18,#self.board.cells) do
            local row=math.floor((i-1)/6)+1
            buttons[row]=buttons[row] or {}
            buttons[row][#buttons[row]+1]={text=tostring(i),callback=function() self.number=i;self.mode="enter";self.groupAnchor=nil;self.frame=nil;UIManager:close(dialog);UIManager:setDirty(self,"ui") end}
        end
        if #self.board.cells>18 then
            buttons[#buttons+1]={{text="Other size…",callback=function()
                UIManager:close(dialog)
                local InputDialog=require("ui/widget/inputdialog")
                local input
                input=InputDialog:new{title="Region size",input=tostring(self.number),input_type="number",
                    buttons={{{text="Cancel",callback=function() UIManager:close(input) end},{text="Set",callback=function()
                        local n=tonumber(input:getInputText())
                        if n and n%1==0 and n>=1 and n<=#self.board.cells then self.number=n;self.mode="enter";self.groupAnchor=nil;self.frame=nil;UIManager:close(input);UIManager:setDirty(self,"ui") end
                    end}}}}
                UIManager:show(input);input:onShowKeyboard()
            end}}
        end
        dialog=ButtonDialog:new{title="Select region size",buttons=buttons,modal=true};UIManager:show(dialog);return true
    end
    return GroupGame.onButton(self,action)
end
function LogicGame:onTap(arg,gesture)
    if self.loop and self.mode=="draw" and not self.overview then
        local l=self.layout;local x,y=gesture.pos.x,gesture.pos.y
        local row,col=l:cellAt(x,y,self.row,self.column)
        if row then
            if self.motion then self:finishMotion() end
            local px,py=(x-l.gridX)%l.cell,(y-l.gridY)%l.cell
            local distances={py,l.cell-px,l.cell-py,px}
            local d=1;for k=2,4 do if distances[k]<distances[d] then d=k end end
            self:selectCell(row,col)
            self:changed(self.board:toggleEdge((row-1)*self.board.width+col,d))
            return true
        end
    end
    return Game.onTap(self,arg,gesture)
end
function LogicGame:statusText()
    if self.numeric and self.mode~="groups" and not self.overview and not self:connectivity().warning then return "Region size: "..self.number.."  ·  "..Game.statusText(self) end
    return GroupGame.statusText(self)
end
function LogicGame:showClues(row,col)
    local p=self.board.puzzle;local msg=rules[p.game]
    if row and col and p.game=="tapa" then local clue=p.clues[(row-1)*p.width+col];if clue>=0 then msg="Clue: "..tostring(clue):gsub("(%d)","%1 " ).."\n\n"..msg end end
    UIManager:show(InfoMessage:new{text=msg})
end
function LogicGame:paintCell(bb,mark,row,col,full,index)
    local p,l=self.board.puzzle,self.layout;local clue=p.clues[index]
    local s=l.cell;local x,y=l.gridX+col*s,l.gridY+row*s
    local cx,cy=x+math.floor(s/2),y+math.floor(s/2)
    Game.paintCell(self,bb,self.loop and mark~="#" and mark~="x" and "." or self.numeric and "." or mark,row,col,full)
    if mark=="#" or (self.display.color and not self.loop) then self:paintGroupCell(bb,index,mark,x,y,s) end
    local function label(text,color)
        Game.paintText(bb,text,self.gridClueFace,Geom:new{x=x+2,y=y+2,w=s-3,h=s-3},color or BB.COLOR_BLACK,false,false)
    end
    if p.game=="masyu" and clue>0 then
        local r=math.max(2,math.floor(s/4));bb:paintCircle(cx,cy,r,BB.COLOR_BLACK)
        if clue==1 then bb:paintCircle(cx,cy,math.max(1,r-2),BB.COLOR_WHITE) end
    elseif p.game=="yajilin" and clue>=0 then
        bb:paintRect(x+2,y+2,s-3,s-3,BB.COLOR_GRAY_D)
        label(tostring(clue%100)..({"↑","→","↓","←"})[math.floor(clue/100)+1])
    elseif p.game=="tapa" and clue>=0 then label(tostring(clue))
    elseif p.game=="heyawake" then
        local room=Board.room(p,index)
        local function border(d)
            local j=Board.nextCell(p,index,d);return not j or Board.room(p,j)~=room
        end
        local t=math.max(2,math.floor(s/12))
        if border(1) then bb:paintRect(x+1,y+1,s-1,t,BB.COLOR_BLACK) end
        if border(2) then bb:paintRect(x+s-t,y+1,t,s-1,BB.COLOR_BLACK) end
        if border(3) then bb:paintRect(x+1,y+s-t,s-1,t,BB.COLOR_BLACK) end
        if border(4) then bb:paintRect(x+1,y+1,t,s-1,BB.COLOR_BLACK) end
        if border(1) and border(4) and clue%1000>0 then
            label(tostring(clue%1000-1),mark=="#" and BB.COLOR_WHITE or BB.COLOR_BLACK)
        end
    elseif self.numeric then
        local v=Board.alphabet:find(mark,1,true)
        if v and v>1 then
            if clue>0 then
                if self.display.color then Drawing.border(bb,x+3,y+3,s-5,s-5,1,BB.COLOR_BLACK)
                else bb:paintRect(x+2,y+2,s-3,s-3,BB.COLOR_GRAY_D) end
            end
            label(tostring(v-1))
        end
    end
    if mark~="#" and (not self.display.color or self.loop) then self:paintGroupCell(bb,index,mark,x,y,s) end
    if self.loop then
        local v=tonumber(mark,16)
        if v then
            local selected=self:activeGroup()
            local active=selected and self:groupAt(index)==selected
            local t=math.max(2,math.floor(s/10));if active then t=math.min(t*2,math.max(t,math.floor(s/3))) end
            local a=math.floor(t/2)
            local lineColor=self:loopColor(self:groupAt(index))
            local color=p.game=="masyu" and clue==2 and BB.COLOR_WHITE or BB.COLOR_BLACK
            -- Retain black pearl visibility: use a contrasting inner line through its center.
            if Board.has(v,1) then Drawing.rect(bb,cx-a,y+1,t,cy-y+1,lineColor) end
            if Board.has(v,2) then Drawing.rect(bb,cx,cy-a,x+s-cx,t,lineColor) end
            if Board.has(v,4) then Drawing.rect(bb,cx-a,cy,t,y+s-cy,lineColor) end
            if Board.has(v,8) then Drawing.rect(bb,x+1,cy-a,cx-x+1,t,lineColor) end
            if clue==2 and p.game=="masyu" then bb:paintCircle(cx,cy,math.max(1,a),color) end
            if self.display.color then
                local group=self:groupAt(index)
                local degree=0
                for _, flag in ipairs({1,2,4,8}) do if math.floor(v/flag)%2==1 then degree=degree+1 end end
                if degree>2 or (group and group.invalid) then
                    Drawing.circle(bb,cx,cy,math.max(3,math.floor(s*.38)),self.palette.conflict,2)
                elseif degree==1 and self.mode=="groups" and (active or self:allLoopGroups()) then
                    Drawing.circle(bb,cx,cy,math.max(3,t),lineColor,1)
                end
            end
        end
    end
end
return LogicGame
