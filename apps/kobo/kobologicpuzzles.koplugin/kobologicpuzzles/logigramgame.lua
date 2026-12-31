local InputContainer=require("ui/widget/container/inputcontainer")
local Geom=require("ui/geometry")
local GestureRange=require("ui/gesturerange")
local Device=require("device")
local UIManager=require("ui/uimanager")
local Font=require("ui/font")
local RenderText=require("ui/rendertext")
local BB=require("ffi/blitbuffer")
local Drawing=require("kobologicpuzzles/drawing")
local Display=require("kobologicpuzzles/displayprofile")
local Refresh=require("kobologicpuzzles/refreshpolicy")
local Game=require("kobologicpuzzles/game")
local Puzzle=require("kobologicpuzzles/puzzle")
local Palette=require("kobologicpuzzles/palette")
local ButtonDialog=require("ui/widget/buttondialog")
local Logigram=require("kobologicpuzzles/logigramboard")
local InfoMessage=require("ui/widget/infomessage")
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
local zoomFactors={100,150,225,330,500,700}
local function clamp(v,lo,hi) return math.max(lo,math.min(hi,v)) end
function G:init()
    self.zoom=clamp(math.floor(tonumber(self.record.zoom) or 0),0,#zoomFactors-1)
    self.row=math.max(1,math.floor(tonumber(self.record.row) or 1))
    self.column=math.max(1,math.floor(tonumber(self.record.column) or 1))
    self.cluePage=1;self.mode="cycle"
    self.key_events={Close={{"Back"},{"Esc"}}}
    self:resize()
end
function G:resize()
    self.dimen=rect(0,0,Device.screen:getWidth(),Device.screen:getHeight())
    self.ges_events={}
    for event,gesture in pairs({Tap="tap",Swipe="swipe",Pan="pan",PanRelease="pan_release",Pinch="pinch",Spread="spread"}) do
        self.ges_events[event]={GestureRange:new{ges=gesture,range=self.dimen}}
    end
    self.face=Font:getFace("cfont",18);self.small=Font:getFace("cfont",14)
    self.buttonFace=Font:getFace("cfont",17);self.titleFace=Font:getFace("tfont",21)
    local font=Font:getFace("cfont",16)
    local size=RenderText:sizeUtf8Text(0,false,self.small,"Ag",true)
    self.groupHeight=math.max(24,size.y_top+size.y_bottom+8)
    local longest=0
    for _,cat in ipairs(self.board.puzzle.categories) do for _,value in ipairs(cat.values) do
        longest=math.max(longest,RenderText:sizeUtf8Text(0,false,font,value,true).x)
    end end
    local w,h=self.dimen.w,self.dimen.h
    local scale=math.min(w,h)/720
    local pad=math.max(5,math.floor(9*scale))
    local button=math.max(32,math.floor(42*scale))
    local title=math.max(26,math.floor(36*scale))
    local status=math.max(22,math.floor(29*scale))
    self.toolbar={pad=pad,button=button,title=title,top=pad+button+title,
        footer=h-2*(button+pad),status=status}
    self.labelWidth=math.max(50,math.min(math.floor(w*.32)-self.groupHeight,longest+12))
    self.headerHeight=math.min(math.floor(h*.24),math.max(self.groupHeight+50,self.groupHeight+longest+12))
    self:layoutGrid()
    self:layoutButtons()
end
function G:layoutGrid()
    local w,h=self.dimen.w,self.dimen.h
    local side=(self.board.puzzle.height-1)*self.board.puzzle.width
    local t=self.toolbar
    local left=self.groupHeight+self.labelWidth+t.pad+3
    local header=self.headerHeight
    local top=t.top+header
    local aw,ah=math.max(1,w-left-t.pad),math.max(1,t.footer-t.status-top-2)
    local fit=math.max(1,math.min(100,math.floor(math.min(aw,ah)/side)))
    local cell=math.max(1,math.min(aw,ah,math.floor(fit*zoomFactors[self.zoom+1]/100)))
    local cols,rows=math.min(side,math.floor(aw/cell)),math.min(side,math.floor(ah/cell))
    self.column=clamp(self.column,1,side-cols+1)
    self.row=clamp(self.row,1,side-rows+1)
    self.layout={gridX=left,gridY=top,cell=cell,columns=cols,rows=rows,side=side,header=header}
    return self.layout
end
function G:zoomBy(delta,fit)
    local l=self:layoutGrid()
    local r,c=self.row+math.floor(l.rows/2),self.column+math.floor(l.columns/2)
    if self.zoom==0 then r,c=self.row,self.column end
    if self.focus then
        local fr,fc=self.board:gridPosition(self.focus)
        if fr and fr>=self.row and fr<self.row+l.rows and fc>=self.column and fc<self.column+l.columns then
            r,c=fr,fc
        end
    end
    self.zoom=fit and 0 or clamp(self.zoom+delta,0,#zoomFactors-1)
    self:layoutGrid()
    self.row=fit and 1 or r-math.floor(self.layout.rows/2)
    self.column=fit and 1 or c-math.floor(self.layout.columns/2)
    self:layoutGrid();self:save();self:refresh()
end
function G:pan(dx,dy,originRow,originColumn,preview)
    local l=self:layoutGrid()
    local oldRow,oldColumn=self.row,self.column
    local function step(v)
        return v<0 and -math.floor(-v/l.cell+.5) or math.floor(v/l.cell+.5)
    end
    self.focus=nil
    self.column=(originColumn or self.column)-step(dx);self.row=(originRow or self.row)-step(dy)
    self:layoutGrid()
    if not preview then self:save() end
    if oldRow~=self.row or oldColumn~=self.column then self:refresh() end
end
function G:draw(bb,value,r,face,leading,color)
    Game.paintText(bb,value,face or self.face,r,color or BB.COLOR_BLACK,leading,false)
end
G.buttonLabels={yes="Yes",no="No",fit="Fit",settings="Settings",prev="Prev",next="Next"}
function G:buttonLabel(action)
    if action=="clues" then return self.clues and "Grid" or "Clues" end
    return Game.buttonLabel(self,action)
end
function G:buttonDisabled(action)
    return action=="undo" and #self.board.undo==0 or action=="redo" and #self.board.redo==0
        or action=="minus" and self.zoom==0 or action=="plus" and self.zoom==#zoomFactors-1
        or action=="prev" and self.cluePage==1 or action=="next" and self.cluePage==(self.cluePages or 1)
end
function G:layoutButtons()
    local t,w=self.toolbar,self.dimen.w
    local pad,button=t.pad,t.button
    self.buttons={}
    self.buttons.library=rect(pad,pad,2*button,button)
    local settingsWidth=math.floor(3.5*button)
    self.buttons.settings=rect(math.floor((w-settingsWidth)/2),pad,settingsWidth,button)
    self.buttons.clues=rect(w-pad-3*button,pad,3*button,button)
    if Device:hasFrontlight() then
        local left=self.buttons.library.x+self.buttons.library.w+pad
        local width=math.min(button,self.buttons.settings.x-left)
        if width>0 then self.buttons.frontlight=rect(left,pad,width,button) end
    end
    local function row(actions,y)
        local step=(w-pad)/#actions
        for i,action in ipairs(actions) do
            local x=math.floor((i-1)*step)+pad
            self.buttons[action]=rect(x,y,math.floor(i*step)-x,button)
        end
    end
    if self.clues then
        self.buttons.prev=rect(pad,t.footer,math.floor(w/3)-pad,button)
        self.buttons.next=rect(math.floor(w*2/3),t.footer,w-math.floor(w*2/3)-pad,button)
        row({"undo","redo","check"},t.footer+button+pad)
    else
        row({"yes","no","clear","cycle","fit"},t.footer)
        row({"undo","redo","minus","plus","check"},t.footer+button+pad)
    end
end
function G:showSettings()
    local dialog,buttons=nil,{}
    for _,setting in ipairs(Logigram.assistSettings) do
        local key,label=setting[1],setting[2]
        buttons[#buttons+1]={{text=label.."  ·  "..(self.store.settings[key] and "On" or "Off"),
            callback=function()
                UIManager:close(dialog)
                local ok,err=self.store:updateSettings({[key]=not self.store.settings[key]})
                if ok then self:showSettings() else UIManager:show(InfoMessage:new{text=tostring(err)}) end
            end}}
    end
    buttons[#buttons+1]={{text="Close",callback=function() UIManager:close(dialog) end}}
    dialog=ButtonDialog:new{title="Logic Grid settings",modal=true,buttons=buttons}
    UIManager:show(dialog)
end
function G:onButton(action)
    if self:buttonDisabled(action) then return true end
    if action=="library" then return self:onClose()
    elseif action=="clues" then self.clues=not self.clues;self.motion=nil;self:layoutButtons();self:refresh()
    elseif action=="settings" then self:showSettings()
    elseif action=="frontlight" then
        local FrontLightWidget=require("ui/widget/frontlightwidget")
        UIManager:show(FrontLightWidget:new{modal=true})
    elseif action=="check" then self:checkSolution()
    elseif action=="fit" then self:zoomBy(0,true)
    elseif action=="plus" or action=="minus" then self:zoomBy(action=="plus" and 1 or -1)
    elseif action=="undo" or action=="redo" then self:change(function() return self.board:history(action=="undo") end)
    elseif action=="prev" or action=="next" then
        self.cluePage=clamp(self.cluePage+(action=="prev" and -1 or 1),1,self.cluePages or 1);self:refresh()
    else self.mode=action;self:refresh() end
    return true
end
function G:refresh() UIManager:setDirty(self,"ui") end
function G:save()
    local ok=self.store:saveGame(self.board,self,self.dirty==true)
    if ok then self.dirty=false end
    return ok
end
function G:flushForBattery() return self:save() end
function G:onSuspend() self.motion=nil;self:save() end
function G:onResume() self.motion=nil;self:resize();self:refresh() end
function G:onSetDimensions() self.motion=nil;self:resize();self:refresh() end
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
function G:checkSolution()
    self.error=nil
    local s,m=self.board.solution,self.board.state
    for i=1,self.board.total do
        local c=m:sub(i,i)
        if c~="." and c~=s:sub(i,i) then
            local r,c=self.board:gridPosition(i)
            local l=self:layoutGrid()
            self.row=r-math.floor(l.rows/2);self.column=c-math.floor(l.columns/2)
            self.error=i;self.focus=i;self.clues=false;self:layoutButtons();self:layoutGrid();self:save();self:refresh();return
        end
    end
    UIManager:show(InfoMessage:new{text=self.board:isComplete() and "Puzzle solved" or "No incorrect marks so far."})
end
function G:paintTo(bb,x,y)
    local w,h=self.dimen.w,self.dimen.h
    bb:paintRect(x,y,w,h,BB.COLOR_WHITE)
    self.targets={}
    local p=self.board.puzzle;local n=p.width
    local t=self.toolbar
    local top,bottom=t.top,t.footer
    self.display=Display.resolve(self.store.settings.displayProfile);self.palette=Palette.get(self.display)
    self:layoutButtons()
    local title=Puzzle.title(p,self.store.settings.titleLanguage)
    if self.board:isComplete() then title=title.."  ·  Solved" end
    self:draw(bb,title,rect(t.pad,t.pad+t.button,w-2*t.pad,t.title),self.titleFace,true)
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
        local pages=math.max(1,math.ceil(#items/capacity));self.cluePages=pages;self.cluePage=math.min(pages,self.cluePage)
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
        self:draw(bb,self.cluePage.." / "..pages,rect(x+w/3,y+bottom,w/3,t.button))
        Game.paintButtons(self,bb,{buttons={}},true)
        return
    end
    local l=self:layoutGrid()
    local gx,gy,cell=x+l.gridX,y+l.gridY,l.cell
    local function fitFace(sample,available,maxSize)
        for size=maxSize,4,-1 do
            local face=Font:getFace("cfont",size)
            local metrics=RenderText:sizeUtf8Text(0,false,face,sample,true)
            if metrics.y_top+metrics.y_bottom<=available and (sample=="Ag" or metrics.x<=available) then
                return face
            end
        end
    end
    local valueFace=fitFace("Ag",cell-3,16)
    local markFace=fitFace("✓",math.floor(cell*.64),32)
    local function showLabel(r,cat,value)
        self.targets[#self.targets+1]={r,function()
            UIManager:show(InfoMessage:new{text=cat.label..": "..value})
        end}
    end
    -- Fixed, readable row and column headers travel with the visible cells.
    -- Rotated column labels are rendered into one small reusable strip.
    local groupH=self.groupHeight
    local strip=BB.new(l.header-groupH,cell,BB.TYPE_BB8)
    for c=0,l.columns-1 do
        local col=self.column+c
        local cat=p.categories[p.height-math.floor((col-1)/n)]
        local value=cat.values[(col-1)%n+1]
        local cx=gx+c*cell
        local header=rect(cx,y+top+groupH,cell,l.header-groupH)
        if valueFace then
            strip:fill(BB.COLOR_WHITE)
            self:draw(strip,value,rect(2,0,l.header-groupH-4,cell),valueFace)
            local rotated=strip:rotatedCopy(90)
            bb:blitFrom(rotated,header.x,header.y)
            rotated:free()
        end
        bb:paintBorder(header.x,header.y,header.w,header.h,1,BB.COLOR_BLACK)
        showLabel(header,cat,value)
        if c==0 or (col-1)%n==0 then
            local span=math.min(l.columns-c,n-(col-1)%n)*cell
            local group=rect(cx,y+top,span,groupH)
            self:draw(bb,cat.label,group,self.small)
            self.targets[#self.targets+1]={group,function()
                UIManager:show(InfoMessage:new{text=cat.label..": "..table.concat(cat.values,", ")})
            end}
        end
    end
    strip:free()
    for r=0,l.rows-1 do
        local row=self.row+r
        local cat=p.categories[math.floor((row-1)/n)+1]
        local value=cat.values[(row-1)%n+1]
        local ry=gy+r*cell
        local label=rect(x+groupH+t.pad,ry,self.labelWidth,cell)
        if valueFace then self:draw(bb,value,label,valueFace) end
        bb:paintBorder(label.x,label.y,label.w,label.h,1,BB.COLOR_BLACK)
        showLabel(label,cat,value)
        if r==0 or (row-1)%n==0 then
            local span=math.min(l.rows-r,n-(row-1)%n)*cell
            local group=rect(x+t.pad,ry,groupH,span)
            local category=BB.new(span,groupH,BB.TYPE_BB8)
            category:fill(BB.COLOR_WHITE)
            self:draw(category,cat.label,rect(2,0,math.max(1,span-4),groupH),self.small)
            local rotated=category:rotatedCopy(90)
            bb:blitFrom(rotated,group.x,group.y);rotated:free();category:free()
            bb:paintBorder(group.x,group.y,group.w,group.h,1,BB.COLOR_BLACK)
            self.targets[#self.targets+1]={group,function()
                UIManager:show(InfoMessage:new{text=cat.label..": "..table.concat(cat.values,", ")})
            end}
        end
        for c=0,l.columns-1 do
            local col=self.column+c
            local index=self.board:gridIndex(row,col)
            if index then
                local mark=self.board.state:sub(index,index)
                local region=rect(gx+c*cell,ry,cell,cell)
                bb:paintBorder(region.x,region.y,cell,cell,1,BB.COLOR_BLACK)
                local heavy=math.min(3,math.max(1,math.floor(cell/4)))
                if (col-1)%n==0 then bb:paintRect(region.x,region.y,heavy,cell,BB.COLOR_BLACK) end
                if (row-1)%n==0 then bb:paintRect(region.x,region.y,cell,heavy,BB.COLOR_BLACK) end
                if col%n==0 then bb:paintRect(region.x+cell-heavy,region.y,heavy,cell,BB.COLOR_BLACK) end
                if row%n==0 then bb:paintRect(region.x,region.y+cell-heavy,cell,heavy,BB.COLOR_BLACK) end
                if mark=="x" then
                    local width=math.max(1,math.floor(cell*.55))
                    local thick=math.max(1,math.min(5,math.floor(cell*.07)))
                    bb:paintRect(region.x+math.floor((cell-width)/2),region.y+math.floor((cell-thick)/2),width,thick,BB.COLOR_BLACK)
                elseif mark=="+" then
                    if markFace then self:draw(bb,"✓",region,markFace)
                    else
                        local inset=math.max(1,math.floor(cell/4))
                        local extent=math.max(0,cell-2*inset-1)
                        for i=0,extent do
                            bb:paintRect(region.x+inset+i,region.y+inset+extent-i,1,1,BB.COLOR_BLACK)
                        end
                    end
                end
                if self.error==index then Drawing.errorFrame(bb,region.x,region.y,cell,cell,BB.COLOR_BLACK) end
            end
        end
    end
    self:draw(bb,self.board:isComplete() and "Solved!" or "Swipe to pan",
        rect(t.pad,t.footer-t.status,w-2*t.pad,t.status),self.small)
    Game.paintButtons(self,bb,{buttons={}},true)
end
function G:onTap(_,gesture)
    local x,y=gesture.pos.x,gesture.pos.y
    for action,r in pairs(self.buttons) do if hit(r,x,y) then return self:onButton(action) end end
    for _,t in ipairs(self.targets or {}) do if hit(t[1],x,y) then t[2]();return true end end
    if not self.clues then
        local l=self.layout
        local r,c=math.floor((y-l.gridY)/l.cell),math.floor((x-l.gridX)/l.cell)
        if r>=0 and r<l.rows and c>=0 and c<l.columns then
            local index=self.board:gridIndex(self.row+r,self.column+c)
            if index then
                self.focus=index
                self:change(function()
                    local mode=self.mode
                    local mark=mode=="cycle" and ({["."]="+",["+"]="x",x="."})[self.board.state:sub(index,index)]
                        or ({yes="+",no="x",clear="."})[mode]
                    return self.board:set(index,mark,self.store.settings)
                end)
            end
        end
    end
    return true
end
function G:onPan(_,gesture)
    if not self.clues and not self.motion then
        local start=gesture.start_pos or (gesture.relative and {x=gesture.pos.x-gesture.relative.x,y=gesture.pos.y-gesture.relative.y})
        if start and start.y>=self.toolbar.top and start.y<self.toolbar.footer-self.toolbar.status then
            self.motion={x=start.x,y=start.y,row=self.row,column=self.column,
                live=Refresh.livePan(Display.resolve(self.store.settings.displayProfile))}
        end
    end
    local motion=self.motion
    if motion and motion.live then
        self:pan(gesture.pos.x-motion.x,gesture.pos.y-motion.y,motion.row,motion.column,true)
    end
    return true
end
function G:onPanRelease(_,gesture)
    if self.motion then
        local start=self.motion;self.motion=nil
        self:pan(gesture.pos.x-start.x,gesture.pos.y-start.y,start.row,start.column)
    end
    return true
end
function G:onSwipe(_,gesture)
    local motion=self.motion;self.motion=nil
    local dirs={west={-1,0},east={1,0},north={0,-1},south={0,1},
        northwest={-1,-1},northeast={1,-1},southwest={-1,1},southeast={1,1}}
    local d=dirs[gesture.direction]
    if not d then return true end
    if self.clues then
        local delta=(d[1]<0 or d[2]<0) and 1 or -1
        self.cluePage=math.max(1,self.cluePage+delta);self:refresh()
    else
        local start,last=motion or gesture.pos,gesture.end_pos
        if start and last then self:pan(last.x-start.x,last.y-start.y,motion and motion.row,motion and motion.column)
        else
            local distance=gesture.distance or self.layout.cell*3
            self:pan(d[1]*distance,d[2]*distance,motion and motion.row,motion and motion.column)
        end
    end
    return true
end
function G:onPinch() self.motion=nil;if not self.clues then self:zoomBy(-1) end;return true end
function G:onSpread() self.motion=nil;if not self.clues then self:zoomBy(1) end;return true end
return G
