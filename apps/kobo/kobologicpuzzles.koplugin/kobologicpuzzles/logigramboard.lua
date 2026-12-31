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
function B:set(i,v)
    if self.state:sub(i,i)==v then return false end
    self.undo[#self.undo+1]=self.state;self.redo={}
    self.state=self.state:sub(1,i-1)..v..self.state:sub(i+1)
    return true
end
function B:history(back)
    local from,to=back and self.undo or self.redo,back and self.redo or self.undo
    if #from==0 then return false end
    to[#to+1]=self.state;self.state=table.remove(from);return true
end
return B
