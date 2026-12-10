-- Connectivity of current player marks only; never inspect the stored solution.
local GroupLabels = require("kobologicpuzzles/grouplabels")
local C = {}
local bits = {1, 2, 4, 8}
local function has(v, bit) return math.floor(v / bit) % 2 == 1 end
local function neighbor(board, i, d)
    local x, y = (i-1) % board.width, math.floor((i-1) / board.width)
    if d == 1 then y = y-1 elseif d == 2 then x = x+1 elseif d == 3 then y = y+1 else x = x-1 end
    if x >= 0 and x < board.width and y >= 0 and y < board.height then return y*board.width+x+1 end
end
local function adjacent(board, i)
    local out = {}
    for d = 1, 4 do local j = neighbor(board, i, d); if j then out[#out+1] = j end end
    return out
end
local function components(board, key, links)
    local groups, byCell = {}, {}
    for i = 1, #board.cells do
        local k = key(i)
        if k and not byCell[i] then
            local group = {kind=k, cells={i}}
            groups[#groups+1] = group
            byCell[i] = group
            local pos = 1
            while pos <= #group.cells do
                for _, j in ipairs(links(group.cells[pos])) do
                    if not byCell[j] and key(j) == k then
                        byCell[j] = group
                        group.cells[#group.cells+1] = j
                    end
                end
                pos = pos+1
            end
        end
    end
    return groups, byCell
end

function C.analyze(board)
    local p, cells = board.puzzle, board.cells
    local kind = p.game
    local function adj(i) return adjacent(board, i) end
    local loop = kind == "masyu" or kind == "yajilin"
    local groups, byCell, warning
    if loop then
        local function v(i) return tonumber(cells[i], 16) or 0 end
        local function links(i)
            local out = {}
            for d, bit in ipairs(bits) do
                local j = neighbor(board, i, d)
                if j and has(v(i), bit) and has(v(j), bits[(d+1)%4+1]) then out[#out+1] = j end
            end
            return out
        end
        groups, byCell = components(board, function(i) return v(i)>0 and "loop" or nil end, links)
        local junctions, premature = 0, 0
        for _, group in ipairs(groups) do
            group.ends, group.junctions, group.closed = 0, 0, true
            group.anchor, group.size = group.cells[1], 0
            local topEndpoint, topCell
            for _, i in ipairs(group.cells) do
                local degree = #links(i)
                group.size = group.size + degree
                local x, y = (i-1) % board.width, math.floor((i-1) / board.width)
                topCell = GroupLabels.topmost(topCell, x, y)
                if degree == 1 then
                    group.ends = group.ends+1
                    topEndpoint = GroupLabels.topmost(topEndpoint, x, y)
                end
                if degree > 2 then group.junctions = group.junctions+1 end
                if degree ~= 2 then group.closed = false end
            end
            group.size, group.position = group.size / 2, topEndpoint or topCell
            junctions = junctions+group.junctions
            if group.closed then
                local invalid = #groups>1
                for i,c in ipairs(p.clues) do
                    if kind=="masyu" and c>0 and byCell[i]~=group then invalid=true end
                    -- Unvisited non-clue Yajilin cells would all need to be black.
                    -- If two would touch, there is no legal completion
                    -- without reopening the loop or changing marks.
                    if kind=="yajilin" and c<0 and byCell[i]~=group then
                        for _, j in ipairs(adj(i)) do
                            if p.clues[j]<0 and byCell[j]~=group then invalid=true end
                        end
                    end
                end
                group.invalid = invalid
                if invalid then premature=premature+1 end
            end
        end
        GroupLabels.rank(groups)
        if junctions>0 then warning="Invalid loop junctions: "..junctions
        elseif premature>0 then warning="Warning: premature closed loop" end
    elseif kind == "fillomino" then
        groups, byCell = components(board, function(i) return cells[i]~="." and cells[i] or nil end, adj)
        local oversized, sealed = 0, 0
        local alphabet = ".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
        for _, g in ipairs(groups) do
            g.target = alphabet:find(g.kind, 1, true)-1
            local open = false
            for _, i in ipairs(g.cells) do
                for _, j in ipairs(adj(i)) do if cells[j]=="." then open=true end end
            end
            g.invalid = #g.cells > g.target or #g.cells < g.target and not open
            if #g.cells > g.target then oversized=oversized+1
            elseif g.invalid then sealed=sealed+1 end
        end
        if oversized>0 then warning="Warning: oversized regions: "..oversized
        elseif sealed>0 then warning="Warning: undersized closed regions: "..sealed end
    elseif kind == "heyawake" then
        -- A non-black component separated by black cells necessarily has a
        -- white boundary cell (adjacent blacks are forbidden).
        groups, byCell = components(board, function(i) return cells[i]~="#" and "white" or nil end, adj)
        if #groups>1 then warning="Warning: white areas disconnected" end
    else
        -- Tapa and Nurikabe need a single black region. Nurikabe also has
        -- individually connected white islands, which can be inspected.
        groups, byCell = components(board, function(i)
            if cells[i]=="#" then return "black" end
            if kind=="nurikabe" and cells[i]=="x" then return "white" end
        end, adj)
        local _, possible = components(board, function(i)
            return cells[i]=="#" or (cells[i]=="." and (kind~="tapa" or p.clues[i]<0))
        end, adj)
        local first
        for i,m in ipairs(cells) do
            if m=="#" then
                first=first or possible[i]
                if possible[i]~=first then warning="Warning: black groups cannot connect"; break end
            end
        end
    end
    return {groups=groups, byCell=byCell, warning=warning}
end

function C.describe(group, kind)
    if not group then return "Tap a marked group to inspect" end
    if group.kind=="loop" then
        return group.closed and "Closed loop" or string.format("%d open ends · %d junctions", group.ends, group.junctions)
    elseif kind=="fillomino" then
        return string.format("Region: %d / %d cells", #group.cells, group.target)
    elseif kind=="heyawake" then
        return string.format("Potential white area: %d cells", #group.cells)
    end
    return string.format("%s group: %d cells", group.kind=="black" and "Black" or "White", #group.cells)
end

return C
