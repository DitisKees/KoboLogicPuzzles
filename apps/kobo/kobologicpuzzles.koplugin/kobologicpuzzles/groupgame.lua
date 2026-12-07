local BB = require("ffi/blitbuffer")
local Connectivity = require("kobologicpuzzles/connectivity")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")
local UIManager = require("ui/uimanager")

local GroupGame = FillAPixGame:extend{}

function GroupGame:connectivity()
    local marks = self.board:marks()
    if self.groupMarks ~= marks then
        self.groupMarks, self.groupGraph = marks, Connectivity.analyze(self.board)
    end
    return self.groupGraph
end

function GroupGame:activeGroup()
    return self.mode=="groups" and self.groupAnchor and self.groupGraph and self.groupGraph.byCell[self.groupAnchor] or nil
end

function GroupGame:groupAt(index)
    return self.groupGraph and self.groupGraph.byCell[index]
end

function GroupGame:onButton(action)
    if action=="groups" then
        if self.mode=="groups" then self.mode=self.previousGroupMode or self.defaultMode or "fill"
        else self.previousGroupMode, self.mode=self.mode, "groups" end
        self.groupAnchor=nil
        self.frame=nil
        UIManager:setDirty(self,"ui")
        return true
    end
    local before=self.mode
    local result=FillAPixGame.onButton(self,action)
    if before=="groups" and self.mode~="groups" then
        self.groupAnchor=nil
        self.frame=nil
        UIManager:setDirty(self,"ui")
    end
    return result
end

function GroupGame:paintTap(row,col,double)
    if self.mode~="groups" then return Game.paintTap(self,row,col,double) end
    self:connectivity()
    local i=(row-1)*self.board.width+col
    self.groupAnchor=self.groupAnchor~=i and self:groupAt(i) and i or nil
    self.frame=nil
    UIManager:setDirty(self,"ui")
end

function GroupGame:markAt(row,col)
    if self.mode=="groups" then return nil end
    return Game.markAt(self,row,col)
end

function GroupGame:changed(changes,refreshAll)
    if changes then self:connectivity() end
    Game.changed(self,changes,refreshAll or self.mode=="groups")
end

function GroupGame:paintTo(bb)
    self:connectivity()
    Game.paintTo(self,bb)
end

function GroupGame:statusText()
    if self.overview then return Game.statusText(self) end
    local graph=self:connectivity()
    if graph.warning then
        local active=self:activeGroup()
        if active and active.invalid and active.target then return "Warning: "..Connectivity.describe(active,self.board.puzzle.game) end
        return graph.warning
    end
    if self.mode=="groups" then return Connectivity.describe(self:activeGroup(),self.board.puzzle.game) end
    return Game.statusText(self)
end

-- Active shading remains black and inactive shading becomes light gray.
-- White/numbered regions are outlined without sacrificing clue legibility.
function GroupGame:paintGroupCell(bb,index,mark,x,y,s)
    local selected=self:activeGroup()
    if not selected then return end
    local group=self:groupAt(index)
    if mark=="#" and group~=selected then
        bb:paintRect(x+2,y+2,s-3,s-3,BB.COLOR_GRAY_D)
    elseif group==selected and group.kind~="black" and group.kind~="loop" then
        bb:paintBorder(x+2,y+2,s-3,s-3,math.max(1,math.floor(s/9)),BB.COLOR_BLACK)
    end
end

function GroupGame:paintOverview(bb)
    local selected=self:activeGroup()
    if not selected then return Game.paintOverview(self,bb) end
    local l,board=self.layout,self.board
    local x,y,cell=l:overview()
    for i,mark in ipairs(board.cells) do
        local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
        local left,top=math.floor(col*cell),math.floor(row*cell)
        local w,h=math.floor((col+1)*cell)-left,math.floor((row+1)*cell)-top
        local group=self:groupAt(i)
        if w>0 and h>0 and group then
            local color=group==selected and BB.COLOR_BLACK or BB.COLOR_GRAY_D
            if group.kind=="loop" then
                local v=tonumber(mark,16) or 0
                local t=math.max(1,math.floor(math.min(w,h)*(group==selected and .28 or .14)))
                local cx,cy=math.floor(w/2),math.floor(h/2)
                local a=math.floor(t/2)
                if v%2==1 then bb:paintRect(x+left+cx-a,y+top,t,cy+1,color) end
                if math.floor(v/2)%2==1 then bb:paintRect(x+left+cx,y+top+cy-a,w-cx,t,color) end
                if math.floor(v/4)%2==1 then bb:paintRect(x+left+cx-a,y+top+cy,t,h-cy,color) end
                if math.floor(v/8)%2==1 then bb:paintRect(x+left,y+top+cy-a,cx+1,t,color) end
            else
                bb:paintRect(x+left,y+top,w,h,color)
            end
        end
    end
    self:paintOverviewFrame(bb,x,y,cell)
end

return GroupGame
