local BB = require("ffi/blitbuffer")
local Drawing = require("kobologicpuzzles/drawing")
local Connectivity = require("kobologicpuzzles/connectivity")

local R = {}

-- Deterministic, first-cell ordered greedy coloring of orthogonal neighbors.
-- Unlike modulo-only assignment, adjacent regions avoid sharing a color
-- whenever possible. Identical marks always produce identical colors,
-- including in a fresh overview/thumbnail, regardless of edit history.
function R.assign(owners, width, height, palette)
    local anchors, adjacent, order, result = {}, {}, {}, {}
    if not palette.regionColors then return result end
    for i=1,width*height do
        local owner=owners[i]
        if owner and not anchors[owner] then
            anchors[owner]=i
            order[#order+1]=owner
            adjacent[owner]={}
        end
    end
    local function link(a,b)
        if a and b and a~=b then adjacent[a][b],adjacent[b][a]=true,true end
    end
    for i=1,width*height do
        local owner=owners[i]
        if (i-1)%width<width-1 then link(owner,owners[i+1]) end
        if i<=width*(height-1) then link(owner,owners[i+width]) end
    end
    local indices, count={},#palette.regionColors
    for _,owner in ipairs(order) do
        local used={}
        for neighbor in pairs(adjacent[owner]) do
            if indices[neighbor] then used[indices[neighbor]]=true end
        end
        local start=(anchors[owner]-1)%count+1
        local index=start
        while used[index] do
            index=index%count+1
            if index==start then break end
        end
        indices[owner],result[owner]=index,palette.regionColors[index]
    end
    return result
end

-- Conservative clue feedback derived entirely from visible marks.
function R.clueStates(board)
    local p,states=board.puzzle,{}
    if p.game=="heyawake" then
        local counts={}
        for i,mark in ipairs(board.cells) do
            local room=math.floor(p.clues[i]/1000)
            local c=counts[room] or {black=0,unknown=0}
            counts[room]=c
            if mark=="#" then c.black=c.black+1 elseif mark=="." then c.unknown=c.unknown+1 end
        end
        for i,clue in ipairs(p.clues) do
            local n=clue%1000-1
            if n>=0 then
                local c=counts[math.floor(clue/1000)]
                states[i]=(c.black>n or c.black+c.unknown<n) and "conflict" or c.black==n and "satisfied" or nil
            end
        end
    elseif p.game=="tapa" then
        local offsets={{-1,-1},{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0}}
        for i,clue in ipairs(p.clues) do
            if clue>=0 then
                local x,y=(i-1)%p.width,math.floor((i-1)/p.width)
                local ring,black,unknown,required,start={},0,0,0,nil
                for digit in tostring(clue):gmatch("%d") do required=required+tonumber(digit) end
                for k,o in ipairs(offsets) do
                    local xx,yy=x+o[1],y+o[2]
                    local j=yy*p.width+xx+1
                    local m=xx>=0 and xx<p.width and yy>=0 and yy<p.height and p.clues[j]<0 and board.cells[j] or "x"
                    ring[k]=m=="#" and 1 or 0
                    if m=="#" then black=black+1
                    else start=k;if m=="." then unknown=unknown+1 end end
                end
                if black>required or black+unknown<required then states[i]="conflict"
                elseif unknown==0 or black==required then
                    local code=8
                    if start then
                        local runs,len={},0
                        for k=1,8 do
                            if ring[(start+k-1)%8+1]==1 then len=len+1
                            elseif len>0 then runs[#runs+1]=len;len=0 end
                        end
                        table.sort(runs,function(a,b) return a>b end)
                        code=0;for _,r in ipairs(runs) do code=code*10+r end
                    end
                    states[i]=code==clue and "satisfied" or "conflict"
                end
            end
        end
    end
    return states
end

function R.grid(board,palette,graph)
    graph=graph or Connectivity.analyze(board)
    local owners={}
    local kind=board.puzzle.game
    for i,mark in ipairs(board.cells) do
        if kind=="heyawake" then owners[i]=math.floor(board.puzzle.clues[i]/1000)
        elseif kind=="fillomino" or kind=="nurikabe" and mark=="x" then owners[i]=graph.byCell[i] end
    end
    return owners,R.assign(owners,board.width,board.height,palette),graph,R.clueStates(board)
end

-- Base display colors of cells in the partition games. Inspection overlays
-- are separate so the preview never retains a transient selected group.
function R.cell(board,index,palette,owners,colors,graph)
    local mark=board.cells[index]
    local kind=board.puzzle.game
    local group=graph and graph.byCell[index]
    if mark=="#" then return BB.COLOR_BLACK end
    if kind=="fillomino" and group and group.invalid then return palette.warningFill end
    if kind=="nurikabe" and board.clueStates[index]=="conflict" then return palette.warningFill end
    if owners[index] then return colors[owners[index]] end
    if mark=="x" or kind=="tapa" and board.puzzle.clues[index]>=0 then return BB.COLOR_LIGHT_GRAY end
end

-- A shared, non-color-only boundary for adjacent numbered regions.
function R.boundaries(bb, owners, index, width, height, x,y,w,h,t,color)
    local owner=owners[index]
    if not owner then return end
    local col=(index-1)%width
    if index<=width or owners[index-width]~=owner then Drawing.rect(bb,x,y,w,t,color) end
    if col==0 or owners[index-1]~=owner then Drawing.rect(bb,x,y,t,h,color) end
    if col==width-1 or owners[index+1]~=owner then Drawing.rect(bb,x+w-t,y,t,h,color) end
    if index>width*(height-1) or owners[index+width]~=owner then Drawing.rect(bb,x,y+h-t,w,t,color) end
end

function R.paintGrid(bb, board, palette, owners, colors, graph, x,y,scale, selected, all, states)
    for i,mark in ipairs(board.cells) do
        local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
        local l,t=math.floor(col*scale),math.floor(row*scale)
        local w,h=math.floor((col+1)*scale)-l,math.floor((row+1)*scale)-t
        if w>0 and h>0 then
            local group=graph.byCell[i]
            local color=R.cell(board,i,palette,owners,colors,graph)
            if selected and group==selected then color=mark=="#" and palette.groupActive or palette.selectionFill
            elseif all and all[group] then color=all[group]
            elseif selected and mark=="#" then color=palette.groupInactive end
            if color then Drawing.rect(bb,x+l,y+t,w,h,color) end
            if board.puzzle.game=="fillomino" and w>=3 and h>=3 then
                R.boundaries(bb,owners,i,board.width,board.height,x+l,y+t,w,h,1,BB.COLOR_GRAY_5)
            end
            local state=states and states[i] or board.clueStates[i]
            if w>=3 and h>=3 then
                if group and group.invalid or state=="conflict" then
                    Drawing.border(bb,x+l,y+t,w,h,1,palette.conflict)
                elseif selected and group==selected then
                    Drawing.border(bb,x+l,y+t,w,h,1,palette.selection)
                elseif state=="satisfied" or group and group.target and #group.cells==group.target then
                    Drawing.border(bb,x+l,y+t,w,h,1,palette.satisfied)
                end
            end
        end
    end
end

return R
