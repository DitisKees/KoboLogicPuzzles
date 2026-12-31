local InputContainer=require("ui/widget/container/inputcontainer")
local Geom=require("ui/geometry")
local GestureRange=require("ui/gesturerange")
local Device=require("device")
local UIManager=require("ui/uimanager")
local Font=require("ui/font")
local RenderText=require("ui/rendertext")
local BB=require("ffi/blitbuffer")
local Game=require("kobologicpuzzles/game")
local InfoMessage=require("ui/widget/infomessage")
local ButtonDialog=require("ui/widget/buttondialog")
local G=InputContainer:extend{modal=true,covers_fullscreen=true,disable_double_tap=true}
local function rect(x,y,w,h) return Geom:new{x=math.floor(x),y=math.floor(y),w=math.floor(w),h=math.floor(h)} end
local function hit(r,x,y) return x>=r.x and y>=r.y and x<r.x+r.w and y<r.y+r.h end
local function wrap(str,face,width)
    local lines={}
    for paragraph in (str.."\n"):gmatch("(.-)\n") do
        local line=""
        for word in paragraph:gmatch("%S+") do
            local nextLine=line=="" and word or line.." "..word
            if line~="" and RenderText:sizeUtf8Text(0,false,face,nextLine,true).x>width then
                lines[#lines+1]=line;line=word
            else line=nextLine end
        end
        lines[#lines+1]=line
    end
    return lines
end
function G:init()
    self.pair=math.max(1,math.min(#self.board.pairs,tonumber(self.record.row) or 1))
    self.row=self.pair;self.column=1;self.zoom=0;self.cluePage=1;self.mode="cycle"
    self.key_events={Close={{"Back"},{"Esc"}}}
    self:resize()
end
function G:resize()
    self.dimen=rect(0,0,Device.screen:getWidth(),Device.screen:getHeight())
    self.ges_events={Tap={GestureRange:new{ges="tap",range=self.dimen}},Swipe={GestureRange:new{ges="swipe",range=self.dimen}}}
    self.face=Font:getFace("cfont",18);self.small=Font:getFace("cfont",14)
end
function G:draw(bb,value,r,face,leading,color)
    Game.paintText(bb,value,face or self.face,r,color or BB.COLOR_BLACK,leading,false)
end
function G:button(bb,label,r,fn,active)
    bb:paintBorder(r.x,r.y,r.w,r.h,1,BB.COLOR_BLACK)
    if active then bb:paintRect(r.x+1,r.y+1,r.w-2,r.h-2,BB.COLOR_GRAY_3) end
    self:draw(bb,label,r,nil,false,active and BB.COLOR_WHITE or BB.COLOR_BLACK)
    self.targets[#self.targets+1]={r,fn}
end
function G:refresh() UIManager:setDirty(self,"ui") end
function G:save()
    self.row=self.pair
    local ok=self.store:saveGame(self.board,self,self.dirty==true)
    if ok then self.dirty=false end
    return ok
end
function G:flushForBattery() return self:save() end
function G:onSuspend() self:save() end
function G:onResume() self:resize();self:refresh() end
function G:onSetDimensions() self:resize();self:refresh() end
function G:onClose()
    if self:save() then UIManager:close(self,"full");self.onExit() else UIManager:show(InfoMessage:new{text="Could not save progress."}) end
    return true
end
function G:change(fn)
    if self.batteryCheck and not self.batteryCheck(true) then return end
    local was=self.board:isComplete()
    if fn() then self.dirty=true;self.error=nil;self:save();self:refresh()
        if not was and self.board:isComplete() then UIManager:show(InfoMessage:new{text="Puzzle solved",timeout=2}) end
    end
end
function G:choosePair()
    local cats=self.board.puzzle.categories
    local buttons,dialog={},nil
    for a=1,#cats-1 do
        local first=a
        buttons[#buttons+1]={{text=cats[a].label,callback=function()
            UIManager:close(dialog)
            local secondButtons,second={},nil
            for i,pair in ipairs(self.board.pairs) do
                if pair[1]==first then
                    local index=i
                    secondButtons[#secondButtons+1]={{text=cats[pair[2]].label,callback=function()
                        self.pair=index;self:save();UIManager:close(second);self:refresh()
                    end}}
                end
            end
            second=ButtonDialog:new{title=cats[first].label.." / …",buttons=secondButtons};UIManager:show(second)
        end}}
    end
    dialog=ButtonDialog:new{title="Choose first category",buttons=buttons};UIManager:show(dialog)
end
function G:checkSolution()
    local s,m=self.board.solution,self.board.state
    for i=1,self.board.total do
        local c=m:sub(i,i)
        if c~="." and c~=s:sub(i,i) then
            self.pair=math.floor((i-1)/self.board.puzzle.width^2)+1
            self.error=i;self.clues=false;self:refresh();return
        end
    end
    UIManager:show(InfoMessage:new{text=self.board:isComplete() and "Puzzle solved" or "No incorrect marks so far."})
end
function G:paintTo(bb,x,y)
    local w,h=self.dimen.w,self.dimen.h
    bb:paintRect(x,y,w,h,BB.COLOR_WHITE)
    self.targets={}
    local p=self.board.puzzle;local n=p.width
    local top=44;local bottom=h-88
    self:button(bb,self.clues and "Grid" or "Clues",rect(x,y,w/3,top),function() self.clues=not self.clues;self:refresh() end)
    self:button(bb,"Check",rect(x+w/3,y,w/3,top),function() self:checkSolution() end)
    self:button(bb,"Library",rect(x+2*w/3,y,w/3,top),function() self:onClose() end)
    if self.clues then
        local lineHeight=math.max(26,Device.screen:scaleBySize(24))
        local items={}
        local function add(value,id)
            local lines=wrap(value,self.face,w-50)
            for _,line in ipairs(lines) do items[#items+1]={line,id} end
        end
        if p.story~="" then add(p.story) end
        for _,cat in ipairs(p.categories) do add(cat.label..": "..table.concat(cat.values,", ")) end
        for i,hint in ipairs(p.hints) do add(tostring(i)..". "..hint,i) end
        local capacity=math.max(1,math.floor((bottom-top-10)/lineHeight))
        local pages=math.max(1,math.ceil(#items/capacity));self.cluePage=math.min(pages,self.cluePage)
        for i=1,capacity do
            local entry=items[(self.cluePage-1)*capacity+i]
            if not entry then break end
            local r=rect(x+8,y+top+5+(i-1)*lineHeight,w-16,lineHeight)
            local checked=entry[2] and self.board.state:sub(self.board.total+entry[2],self.board.total+entry[2])=="1"
            self:draw(bb,(checked and "✓ " or "")..entry[1],r,self.face,true,checked and BB.COLOR_GRAY_6 or BB.COLOR_BLACK)
            if entry[2] then local idx=self.board.total+entry[2];self.targets[#self.targets+1]={r,function()
                self:change(function() return self.board:set(idx,self.board.state:sub(idx,idx)=="1" and "0" or "1") end)
            end} end
        end
        self:button(bb,"Prev",rect(x,y+bottom,w/3,44),function() self.cluePage=math.max(1,self.cluePage-1);self:refresh() end)
        self:draw(bb,self.cluePage.." / "..pages,rect(x+w/3,y+bottom,w/3,44))
        self:button(bb,"Next",rect(x+2*w/3,y+bottom,w/3,44),function() self.cluePage=math.min(pages,self.cluePage+1);self:refresh() end)
        return
    end
    local pair=self.board.pairs[self.pair];local a,b=p.categories[pair[1]],p.categories[pair[2]]
    self:button(bb,a.label.." / "..b.label.." ("..self.pair.."/"..#self.board.pairs..")",rect(x,y+top,w,44),function() self:choosePair() end)
    local legendH=math.min(28,math.floor((bottom-top-44)/(2*n+2)))
    local yy=y+top+48
    for i,value in ipairs(b.values) do self:draw(bb,i..": "..value,rect(x+8,yy+(i-1)*legendH,w-16,legendH),self.small,true) end
    yy=yy+n*legendH+4
    local labelW=math.floor(w*0.36)
    local cell=math.floor(math.min((w-labelW-12)/n,(y+bottom-yy-32)/(n+1)))
    for c=1,n do self:draw(bb,tostring(c),rect(x+labelW+(c-1)*cell,yy,cell,cell),self.small) end
    for r=1,n do
        self:draw(bb,a.values[r],rect(x+4,yy+r*cell,labelW-8,cell),self.small,true)
        for c=1,n do
            local index=(self.pair-1)*n*n+(r-1)*n+c
            local mark=self.board.state:sub(index,index)
            local region=rect(x+labelW+(c-1)*cell,yy+r*cell,cell,cell)
            self:button(bb,mark=="." and "" or mark=="+" and "✓" or "×",region,function()
                self:change(function()
                    local mode=self.mode
                    return self.board:set(index,mode=="cycle" and ({["."]="+",["+"]="x",x="."})[self.board.state:sub(index,index)] or mode)
                end)
            end,self.error==index)
        end
    end
    local modes={{"Cycle","cycle"},{"Yes","+"},{"No","x"},{"Clear","."},{"Undo","undo"},{"Redo","redo"}}
    for i,item in ipairs(modes) do local mode=item[2]
        self:button(bb,item[1],rect(x+(i-1)*w/6,y+bottom,w/6,44),function()
            if mode=="undo" or mode=="redo" then self:change(function() return self.board:history(mode=="undo") end)
            else self.mode=mode;self:refresh() end
        end,self.mode==mode)
    end
    self:button(bb,"Prev pair",rect(x,y+bottom+44,w/3,44),function() self.pair=math.max(1,self.pair-1);self:save();self:refresh() end)
    self:draw(bb,self.board:isComplete() and "Solved!" or "Tap to mark",rect(x+w/3,y+bottom+44,w/3,44))
    self:button(bb,"Next pair",rect(x+2*w/3,y+bottom+44,w/3,44),function() self.pair=math.min(#self.board.pairs,self.pair+1);self:save();self:refresh() end)
end
function G:onTap(_,gesture)
    for _,t in ipairs(self.targets or {}) do if hit(t[1],gesture.pos.x,gesture.pos.y) then t[2]();return true end end
    return true
end
function G:onSwipe(_,gesture)
    local delta=gesture.direction=="west" and 1 or gesture.direction=="east" and -1 or 0
    if self.clues then self.cluePage=math.max(1,self.cluePage+delta)
    else self.pair=math.max(1,math.min(#self.board.pairs,self.pair+delta));self:save() end
    self:refresh();return true
end
return G
