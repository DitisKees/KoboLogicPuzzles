local RegionStyle = require("kobologicpuzzles/regionstyle")
local Drawing = require("kobologicpuzzles/drawing")
local Geom = require("ui/geometry")
local GroupColors = require("kobologicpuzzles/groupcolors")
local BB = require("ffi/blitbuffer")
local Connectivity = require("kobologicpuzzles/connectivity")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local Game = require("kobologicpuzzles/game")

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

function GroupGame:allLoopGroups()
    return self.loop and self.display and self.display.color and self.mode=="groups" and self.allGroups
end

function GroupGame:loopColor(group)
    return GroupColors.line(self.palette, group, self:activeGroup(), self:allLoopGroups(), self.loopColors, BB.COLOR_GRAY_D)
end

function GroupGame:onButton(action)
    if action=="groups" then
        self:ensureDisplay()
        local inspecting, all=GroupColors.next(self.mode=="groups", self.allGroups, self.display.color)
        if not inspecting then self.mode=self.previousGroupMode or self.defaultMode or "fill"
        elseif self.mode~="groups" then self.previousGroupMode, self.mode=self.mode, "groups" end
        self.allGroups=all
        self.groupAnchor=nil
        self.frame=nil
        self:requestRefresh("ui")
        return true
    end
    local before=self.mode
    local result=FillAPixGame.onButton(self,action)
    if before=="groups" and self.mode~="groups" then
        self.groupAnchor=nil
        self.frame=nil
        self:requestRefresh("ui")
    end
    return result
end

function GroupGame:paintTap(row,col,double)
    if self.mode~="groups" then return Game.paintTap(self,row,col,double) end
    self:connectivity()
    local i=(row-1)*self.board.width+col
    self.groupAnchor=self.groupAnchor~=i and self:groupAt(i) and i or nil
    self.frame=nil
    self:requestRefresh("ui")
end

function GroupGame:markAt(row,col)
    if self.mode=="groups" then return nil end
    return Game.markAt(self,row,col)
end

function GroupGame:preview(...)
    if not self.loop and self.display.color then
        self.frame=nil
        self:requestRefresh("ui")
    else Game.preview(self,...) end
end

function GroupGame:changed(changes,refreshAll)
    if changes then self:connectivity() end
    Game.changed(self,changes,refreshAll or self.mode=="groups" or self.display.color)
end

function GroupGame:paintTo(bb)
    self:ensureDisplay()
    local graph=self:connectivity()
    if self.display.color and not self.loop then
        if self.regionGraph~=graph or self.regionPalette~=self.palette then
            local owners,colors,_,states=RegionStyle.grid(self.board,self.palette,graph)
            self.regionOwners,self.regionColors,self.regionStates=owners,colors,states
            self.regionGraph,self.regionPalette=graph,self.palette
            self.frame=nil
        end
        if self.mode=="groups" and self.allGroups then
            local anchors={}
            for _,g in ipairs(graph.groups) do anchors[g]=g.cells[1] end
            self.inspectColors=GroupColors.prepare(self,graph,anchors,self.palette)
            for _,g in ipairs(graph.groups) do
                if g.kind~="black" then self.inspectColors[g]=self.palette.regionColors[self.colorAssignments[anchors[g]]] end
            end
        else self.inspectColors=nil end
    end
    if self:allLoopGroups() then
        local anchors={}
        for _, group in ipairs(graph.groups) do anchors[group]=group.cells[1] end
        self.loopColors=GroupColors.prepare(self, graph, anchors, self.palette)
    else self.loopColors=nil end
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
    if self.mode=="groups" then
        local active=self:activeGroup()
        if self.display.color and self.allGroups and not active then return "All groups · tap a group · Groups to exit" end
        return (self.loop and self.display.color and active and "Group "..active.cells[1].." · " or "")..Connectivity.describe(active,self.board.puzzle.game)
    end
    return Game.statusText(self)
end

-- Active shading remains black and inactive shading becomes light gray.
-- White/numbered regions are outlined without sacrificing clue legibility.
function GroupGame:paintGroupCell(bb,index,mark,x,y,s)
    local selected=self:activeGroup()
    local group=self:groupAt(index)
    if self.display.color and not self.loop then
        local color=RegionStyle.cell(self.board,index,self.palette,self.regionOwners,self.regionColors,self.groupGraph)
        if selected and group==selected then
            color=mark=="#" and self.palette.groupActive or self.palette.selectionFill
        elseif self.inspectColors and self.inspectColors[group] then color=self.inspectColors[group]
        elseif selected and mark=="#" then color=self.palette.groupInactive end
        if color then Drawing.rect(bb,x+2,y+2,s-3,s-3,color) end
        if mark=="x" and self.board.puzzle.game=="heyawake" then
            Game.paintText(bb,"×",self.markFace,Geom:new{x=x+2,y=y+2,w=s-3,h=s-3},BB.COLOR_GRAY_5)
        end
        if self.board.puzzle.game=="fillomino" then
            RegionStyle.boundaries(bb,self.regionOwners,index,self.board.width,self.board.height,
                x+2,y+2,s-3,s-3,math.max(1,math.floor(s/16)),BB.COLOR_GRAY_5)
        end
        local state=self.regionStates[index]
        if group and group.invalid or state=="conflict" then Drawing.border(bb,x+2,y+2,s-3,s-3,2,self.palette.conflict)
        elseif group and group==selected then Drawing.border(bb,x+2,y+2,s-3,s-3,2,self.palette.selection)
        elseif state=="satisfied" or group and group.target and #group.cells==group.target then
            Drawing.border(bb,x+2,y+2,s-3,s-3,1,self.palette.satisfied)
        end
        return
    end
    if not selected then return end
    if mark=="#" and group~=selected then
        bb:paintRect(x+2,y+2,s-3,s-3,BB.COLOR_GRAY_D)
    elseif group==selected and group.kind~="black" and group.kind~="loop" then
        bb:paintBorder(x+2,y+2,s-3,s-3,math.max(1,math.floor(s/9)),BB.COLOR_BLACK)
    end
end

function GroupGame:paintOverview(bb)
    local selected=self:activeGroup()
    if self.display.color and not self.loop then
        local x,y,scale=self.layout:overview()
        RegionStyle.paintGrid(bb,self.board,self.palette,self.regionOwners,self.regionColors,self.groupGraph,
            x,y,scale,selected,self.inspectColors,self.regionStates)
        self:paintOverviewFrame(bb,x,y,scale)
        return
    end
    if not selected and not (self.loop and self.display.color) then return Game.paintOverview(self,bb) end
    local l,board=self.layout,self.board
    local x,y,cell=l:overview()
    for i,mark in ipairs(board.cells) do
        local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
        local left,top=math.floor(col*cell),math.floor(row*cell)
        local w,h=math.floor((col+1)*cell)-left,math.floor((row+1)*cell)-top
        local group=self:groupAt(i)
        if w>0 and h>0 and group then
            local color=group.kind=="loop" and self:loopColor(group) or group==selected and BB.COLOR_BLACK or BB.COLOR_GRAY_D
            if group.kind=="loop" then
                local v=tonumber(mark,16) or 0
                GroupColors.paintMask(bb,x+left,y+top,w,h,v,color,group==selected)
            else
                bb:paintRect(x+left,y+top,w,h,color)
            end
        elseif w>0 and h>0 and self.loop and self.display.color then
            local overview=board:getOverviewMark(row+1,col+1)
            if overview~="." then bb:paintRect(x+left,y+top,w,h,overview=="#" and BB.COLOR_BLACK or BB.COLOR_LIGHT_GRAY) end
        end
    end
    self:paintOverviewFrame(bb,x,y,cell)
end

return GroupGame
