local B = {}
B.__index = B
local function count(p) return p.height*(p.height-1)/2*p.width*p.width end
function B.validSolution(p, s)
    if type(s)~="string" or #s~=count(p) or s:find("[^+x]") then return false end
    local n=p.width
    for start=1,#s,n*n do
        for r=0,n-1 do
            local row,col=0,0
            for c=0,n-1 do
                if s:sub(start+r*n+c,start+r*n+c)=="+" then row=row+1 end
                if s:sub(start+c*n+r,start+c*n+r)=="+" then col=col+1 end
            end
            if row~=1 or col~=1 then return false end
        end
    end
    return true
end
function B.validPuzzle(p)
    local n,k=p.width,p.height
    if type(n)~="number" or type(k)~="number" or n%1~=0 or k%1~=0 or n<2 or n>8 or k<2 or k>8
        or type(p.categories)~="table" or #p.categories~=k or type(p.hints)~="table" or #p.hints<1 or #p.hints>200
        or type(p.story)~="string" then return false end
    for _,cat in ipairs(p.categories) do
        if type(cat)~="table" or type(cat.label)~="string" or type(cat.values)~="table" or #cat.values~=n then return false end
        local seen={}
        for _,value in ipairs(cat.values) do if type(value)~="string" or value=="" or seen[value] then return false end;seen[value]=true end
    end
    for _,hint in ipairs(p.hints) do if type(hint)~="string" or hint=="" then return false end end
    return B.validSolution(p,p.solution)
end
function B.validMarks(p, marks, complete)
    local total=count(p)
    if type(marks)~="string" or #marks~=total+#p.hints or marks:sub(1,total):find("[^.+x]") or marks:sub(total+1):find("[^01]") then return false end
    if complete then
        for i=1,total do
            local m,s=marks:sub(i,i),p.solution:sub(i,i)
            if (s=="+" and m~="+") or (s=="x" and m=="+") then return false end
        end
    end
    return true
end
function B.progress(p,marks)
    local done=0
    for i=1,count(p) do if marks:sub(i,i)=="+" then done=done+1 end end
    return math.min(done,p.height*(p.height-1)/2*p.width),p.height*(p.height-1)/2*p.width
end
function B:new(p,marks)
    local o=setmetatable({puzzle=p,solution=p.solution,total=count(p),pairs={},undo={},redo={}},self)
    o.state=B.validMarks(p,marks) and marks or string.rep(".",o.total)..string.rep("0",#p.hints)
    for a=1,p.height-1 do for b=a+1,p.height do o.pairs[#o.pairs+1]={a,b} end end
    return o
end
-- Triangular presentation, without changing the publisher's pair-major marks.
-- Rows are categories 1..k-1, columns are categories k..2.
function B:gridIndex(row,column)
    local n,k=self.puzzle.width,self.puzzle.height
    local side=(k-1)*n
    if row<1 or column<1 or row>side or column>side then return nil end
    local a,b=math.floor((row-1)/n)+1,k-math.floor((column-1)/n)
    if a>=b then return nil end
    local pair=(a-1)*(2*k-a)/2+b-a-1
    return pair*n*n+(row-1)%n*n+(column-1)%n+1
end
function B:gridPosition(index)
    local n,k=self.puzzle.width,self.puzzle.height
    local pair=self.pairs[math.floor((index-1)/(n*n))+1]
    if not pair or index<1 or index>self.total then return nil end
    return (pair[1]-1)*n+math.floor((index-1)%(n*n)/n)+1,
        (k-pair[2])*n+(index-1)%n+1
end
function B:marks() return self.state end
function B:isComplete() return B.validMarks(self.puzzle,self.state,true) end
-- Input conveniences operate exclusively on the player's marks. No clue
-- analysis, search or use of the publisher's solution. Gather proposals from
-- a snapshot, so conflicting inferences cannot overwrite a mark or each other.
B.assistSettings = {
    {"logicgridAutoExclude", "Auto exclude alternatives"},
    {"logicgridAutoLast", "Auto confirm last possibility"},
    {"logicgridAutoPropagate", "Auto propagate known relations"},
}
function B:relationIndex(a,r,b,c)
    if a>b then a,b,r,c=b,a,c,r end
    local n,k=self.puzzle.width,self.puzzle.height
    return ((a-1)*(2*k-a)/2+b-a-1)*n*n+(r-1)*n+c
end
function B:withAssists(marks,options)
    options=options or {}
    if not (options.logicgridAutoExclude or options.logicgridAutoLast or options.logicgridAutoPropagate) then return marks end
    local n,k=self.puzzle.width,self.puzzle.height
    local cells={}
    for i=1,self.total do cells[i]=marks:sub(i,i) end
    local hints=marks:sub(self.total+1)
    while true do
        local proposals={}
        local function propose(i,v)
            if cells[i]~="." then return end
            if not proposals[i] then proposals[i]=v
            elseif proposals[i]~=v then proposals[i]="?" end
        end
        for pi,pair in ipairs(self.pairs) do
            local base=(pi-1)*n*n
            local ry,cy,rb,cb,rl,cl={},{},{},{},{},{}
            for i=1,n do ry[i]=0;cy[i]=0;rb[i]=0;cb[i]=0 end
            for r=1,n do for c=1,n do
                local i=base+(r-1)*n+c
                if cells[i]=="+" then ry[r]=ry[r]+1;cy[c]=cy[c]+1
                elseif cells[i]=="." then rb[r]=rb[r]+1;cb[c]=cb[c]+1;rl[r]=i;cl[c]=i end
            end end
            if options.logicgridAutoLast then
                for i=1,n do
                    if ry[i]==0 and rb[i]==1 then propose(rl[i],"+") end
                    if cy[i]==0 and cb[i]==1 then propose(cl[i],"+") end
                end
            end
            for r=1,n do for c=1,n do
                if cells[base+(r-1)*n+c]=="+" and ry[r]==1 and cy[c]==1 then
                    if options.logicgridAutoExclude then
                        for j=1,n do propose(base+(r-1)*n+j,"x");propose(base+(j-1)*n+c,"x") end
                    end
                    if options.logicgridAutoPropagate then
                        for other=1,k do if other~=pair[1] and other~=pair[2] then
                            for v=1,n do
                                local i=self:relationIndex(pair[1],r,other,v)
                                local j=self:relationIndex(pair[2],c,other,v)
                                if cells[i]~="." then propose(j,cells[i]) end
                                if cells[j]~="." then propose(i,cells[j]) end
                            end
                        end end
                    end
                end
            end end
        end
        local changed=false
        -- Reject competing positive proposals within any row or column.
        for pi=1,#self.pairs do
            local base=(pi-1)*n*n
            local ry,cy={},{}
            for i=1,n do ry[i]=0;cy[i]=0 end
            for r=1,n do for c=1,n do
                local i=base+(r-1)*n+c
                if cells[i]=="+" or proposals[i]=="+" then ry[r]=ry[r]+1;cy[c]=cy[c]+1 end
            end end
            for r=1,n do for c=1,n do
                local i=base+(r-1)*n+c
                local v=proposals[i]
                if v=="x" or v=="+" and ry[r]==1 and cy[c]==1 then cells[i]=v;changed=true end
            end end
        end
        if not changed then break end
    end
    return table.concat(cells)..hints
end
function B:set(i,v,options)
    if self.state:sub(i,i)==v then return false end
    self.undo[#self.undo+1]=self.state;self.redo={}
    self.state=self.state:sub(1,i-1)..v..self.state:sub(i+1)
    if i<=self.total and v~="." then self.state=self:withAssists(self.state,options) end
    return true
end
function B:history(back)
    local from,to=back and self.undo or self.redo,back and self.redo or self.undo
    if #from==0 then return false end
    to[#to+1]=self.state;self.state=table.remove(from);return true
end
return B
