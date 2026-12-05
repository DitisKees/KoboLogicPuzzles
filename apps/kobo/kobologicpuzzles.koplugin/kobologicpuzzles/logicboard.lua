local Board = require("kobologicpuzzles/board")
local Logic = setmetatable({ autoCross = false }, { __index = Board })
Logic.__index = Logic
Logic.games = { masyu = true, tapa = true, yajilin = true, heyawake = true, fillomino = true }
Logic.alphabet = ".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
local bits = { 1, 2, 4, 8 }
local function has(v, bit) return math.floor(v / bit) % 2 == 1 end
Logic.has = has
local function loop(p) return p.game == "masyu" or p.game == "yajilin" end
local function nextCell(p, i, d)
    local x,y = (i-1)%p.width, math.floor((i-1)/p.width)
    if d==1 then y=y-1 elseif d==2 then x=x+1 elseif d==3 then y=y+1 else x=x-1 end
    if x>=0 and x<p.width and y>=0 and y<p.height then return y*p.width+x+1 end
end
Logic.nextCell=nextCell
local function adj(p,i)
    local a={} for d=1,4 do local j=nextCell(p,i,d); if j then a[#a+1]=j end end return a
end
local function value(p,m)
    if loop(p) then return m=="#" and 16 or (m=="." or m=="x") and 0 or tonumber(m,16) end
    if p.game=="fillomino" then local i=Logic.alphabet:find(m,1,true); return i and i-1 end
    return m=="#" and 1 or (m=="x" or m==".") and 0 or nil
end
local function room(p,i) return math.floor(p.clues[i]/1000) end
Logic.room=room
function Logic.locked(p,i)
    return (p.game=="tapa" or p.game=="yajilin") and p.clues[i]>=0 or p.game=="fillomino" and p.clues[i]>0
end
function Logic.validPuzzle(p)
    if type(p.width)~="number" or type(p.height)~="number" or p.width<2 or p.height<2 or p.width>12 or p.height>12
        or p.width%1~=0 or p.height%1~=0 or type(p.title)~="string" or type(p.clues)~="table" or #p.clues~=p.width*p.height or not Logic.games[p.game] then return false end
    if p.game=="fillomino" and #p.clues>=#Logic.alphabet then return false end
    for _,v in ipairs(p.clues) do
        if type(v)~="number" or v%1~=0 then return false end
        if p.game=="masyu" and (v<0 or v>2) or p.game=="tapa" and (v< -1 or v>1111)
            or p.game=="yajilin" and (v< -1 or v>=400 or v>=0 and v%100>12)
            or p.game=="heyawake" and (v<0 or v>=#p.clues*1000)
            or p.game=="fillomino" and (v<0 or v>#p.clues) then return false end
    end
    return true
end
function Logic.initialMarks(p)
    local a={} for i,c in ipairs(p.clues) do a[i]=p.game=="fillomino" and c>0 and Logic.alphabet:sub(c+1,c+1) or "." end
    return table.concat(a)
end
local function reach(start, neighbors, allowed)
    local seen={[start]=true}; local q={start}; local k=1
    while k<=#q do local i=q[k]; k=k+1; for _,j in ipairs(neighbors(i)) do if allowed(j) and not seen[j] then seen[j]=true; q[#q+1]=j end end end
    return #q,seen
end
local function complete(p,a)
    local n=#a
    local function connected(selected,neighbors)
        local first,total=nil,0
        for i=1,n do if selected(i) then first=first or i;total=total+1 end end
        return first and reach(first,neighbors,selected)==total or false
    end
    local function adjacent(i) return adj(p,i) end
    local function straight(v) return v==5 or v==10 end
    if loop(p) then
        local function links(i)
            local cells={} for d,b in ipairs(bits) do if has(a[i],b) then local j=nextCell(p,i,d); if j then cells[#cells+1]=j end end end return cells
        end
        for i,v in ipairs(a) do
            if v~=0 and v~=16 and v~=3 and v~=5 and v~=6 and v~=9 and v~=10 and v~=12 then return false end
            for d,b in ipairs(bits) do local j=nextCell(p,i,d); if has(v,b)~=(j~=nil and has(a[j],bits[(d+1)%4+1])) then return false end end
            local c=p.clues[i]
            if p.game=="masyu" and c>0 then
                if v==0 or straight(v)~=(c==1) then return false end
                local all=true
                for _,j in ipairs(links(i)) do
                    if c==2 and not straight(a[j]) then return false end
                    all=all and straight(a[j])
                end
                if c==1 and all then return false end
            elseif p.game=="yajilin" then
                if c>=0 then
                    local d=math.floor(c/100)+1; local j,count=nextCell(p,i,d),0
                    while j do if a[j]==16 then count=count+1 end; j=nextCell(p,j,d) end
                    if v~=0 or count~=c%100 then return false end
                elseif v==0 then return false
                elseif v==16 then for _,j in ipairs(adj(p,i)) do if a[j]==16 then return false end end end
            end
        end
        return connected(function(i) return a[i]>0 and a[i]<16 end,links)
    elseif p.game=="fillomino" then
        local seen={}
        for i,v in ipairs(a) do
            if v<1 or p.clues[i]>0 and p.clues[i]~=v then return false end
            if not seen[i] then
                local size,cells=reach(i,adjacent,function(j) return a[j]==v end)
                if size~=v then return false end
                for j in pairs(cells) do seen[j]=true end
            end
        end
        return true
    elseif p.game=="tapa" then
        local offsets={{-1,-1},{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0}}
        for i,c in ipairs(p.clues) do
            local x,y=(i-1)%p.width, math.floor((i-1)/p.width)
            if c>=0 then
                if a[i]~=0 then return false end
                local ring,start={},nil
                for k,o in ipairs(offsets) do
                    local xx,yy=x+o[1],y+o[2]
                    ring[k]=xx>=0 and xx<p.width and yy>=0 and yy<p.height and a[yy*p.width+xx+1] or 0
                    if ring[k]==0 then start=k end
                end
                local code=8
                if start then
                    local runs,len={},0
                    for k=1,8 do if ring[(start+k-1)%8+1]==1 then len=len+1 elseif len>0 then runs[#runs+1]=len;len=0 end end
                    table.sort(runs,function(a,b) return a>b end);code=0; for _,r in ipairs(runs) do code=code*10+r end
                end
                if code~=c then return false end
            end
            if x<p.width-1 and y<p.height-1 and a[i]+a[i+1]+a[i+p.width]+a[i+p.width+1]==4 then return false end
        end
        return connected(function(i) return a[i]==1 end,adjacent)
    else
        local counts={}
        for i,v in ipairs(a) do
            local r=room(p,i); counts[r]=(counts[r] or 0)+v
            if v==1 then for _,j in ipairs(adj(p,i)) do if a[j]==1 then return false end end
            else
                for _,d in ipairs({2,3}) do
                    local rooms,prev,j=1,i,nextCell(p,i,d)
                    while j and a[j]==0 do
                        if room(p,prev)~=room(p,j) then rooms=rooms+1; if rooms>=3 then return false end end
                        prev=j;j=nextCell(p,j,d)
                    end
                end
            end
        end
        for i,c in ipairs(p.clues) do if c%1000>0 and counts[room(p,i)]~=c%1000-1 then return false end end
        return connected(function(i) return a[i]==0 end,adjacent)
    end
end
function Logic.validMarks(p,marks,completed)
    if type(marks)~="string" or #marks~=#p.clues then return false end
    local a={}
    for i,c in ipairs(p.clues) do
        local m=marks:sub(i,i); a[i]=value(p,m)
        if a[i]==nil or a[i]<0 or loop(p) and (a[i]>16 or a[i]==16 and p.game=="masyu" or m:match("[A-F]")) then return false end
        if Logic.locked(p,i) and (p.game=="fillomino" and a[i]~=c and a[i]~=0 or p.game~="fillomino" and m~=".") then return false end
        if p.game=="fillomino" and a[i]>#p.clues then return false end
    end
    return not completed or complete(p,a)
end
Logic.validSolution=function(p,solution) return Logic.validMarks(p,solution,true) end
function Logic:new(p,marks)
    local b=self:newGrid(p,marks or self.initialMarks(p)); b.clueStates={}; b:refreshClues();return b
end
function Logic:refreshClues() self.completed=self.validMarks(self.puzzle,self:marks(),true) end
function Logic:isComplete() return self.completed end
function Logic:markCell(row,col,stroke)
    local i=(row-1)*self.width+col
    if Logic.locked(self.puzzle,i) then return false end
    if loop(self.puzzle) and value(self.puzzle,self.cells[i])>0 and self.cells[i]~="#" then return false end
    return Board.markCell(self,row,col,stroke)
end
function Logic:cancelStroke() Board.cancelStroke(self); self:refreshClues() end
function Logic:toggleEdge(i,d)
    local p=self.puzzle;local j=nextCell(p,i,d); if not j or Logic.locked(p,i) or Logic.locked(p,j) then return end
    if self.cells[i]=="#" or self.cells[j]=="#" then return end
    local a,b=value(p,self.cells[i]),value(p,self.cells[j]); local bit,op=bits[d],bits[(d+1)%4+1]
    local remove=has(a,bit) and has(b,op)
    if not remove and (self.cells[i]=="x" or self.cells[j]=="x") then return end
    local function set(v,k) return remove and (has(v,k) and v-k or v) or (has(v,k) and v or v+k) end
    local chars={} for k,m in ipairs(self.cells) do chars[k]=m end
    local function repr(v) return v==0 and "." or string.format("%x",v) end
    chars[i]=repr(set(a,bit)); chars[j]=repr(set(b,op))
    return self:restoreCheckpoint(table.concat(chars))
end
function Logic:checkSolution()
    local errors,remaining,first=0,0,nil
    for i,m in ipairs(self.cells) do
        local answer=self.solution:sub(i,i);local v,sol=value(self.puzzle,m),value(self.puzzle,answer)
        local wrong=false
        if loop(self.puzzle) then
            wrong=m=="#" and answer~="#" or m=="x" and sol~=0
            if v>0 and v<16 then for _,b in ipairs(bits) do if has(v,b) and not has(sol,b) then wrong=true end end end
        else wrong=m~="." and v~=sol end
        if wrong then errors=errors+1; first=first or i elseif v~=sol then remaining=remaining+1 end
    end
    return errors,remaining,first and {index=first}
end
function Logic:getOverviewMark(row,col)
    local i=(row-1)*self.width+col;local m=self.cells[i]; local v=value(self.puzzle,m)
    return m=="#" and "#" or v and v>0 and "t" or Logic.locked(self.puzzle,i) and "x" or "."
end
function Logic.progress(p,marks)
    local done,total=0,0
    for i in ipairs(p.clues) do if not Logic.locked(p,i) then total=total+1;if marks and marks:sub(i,i)~="." then done=done+1 end end end
    return done,total
end
return Logic
