local GroupColors = require("kobologicpuzzles/groupcolors")
local Drawing = require("kobologicpuzzles/drawing")
local Palette = require("kobologicpuzzles/palette")
local BB = require("ffi/blitbuffer")
local Geom = require("ui/geometry")
local RenderText = require("ui/rendertext")

local Render = {}

function Render.clip(a, b)
    local x, y = math.max(a.x, b.x), math.max(a.y, b.y)
    local right, bottom = math.min(a.x + a.w, b.x + b.w), math.min(a.y + a.h, b.y + b.h)
    if right > x and bottom > y then return Geom:new{ x = x, y = y, w = right - x, h = bottom - y } end
end

function Render.islandRect(island, x, y, cell)
    return Geom:new{ x = x + island.x * cell, y = y + island.y * cell, w = cell, h = cell }
end

function Render.edgeRect(board, edge, x, y, cell)
    local a, b = board.puzzle.islands[edge.first], board.puzzle.islands[edge.second]
    return Geom:new{ x = x + a.x * cell, y = y + a.y * cell,
        w = (b.x - a.x + 1) * cell, h = (b.y - a.y + 1) * cell }
end

local function stroke(bb, x1, y1, x2, y2, offset, width, color)
    if y1 == y2 then
        Drawing.rect(bb, x1, y1 + offset, x2 - x1 + 1, width, color)
    else
        Drawing.rect(bb, x1 + offset, y1, width, y2 - y1 + 1, color)
    end
end

local function dots(bb, x1, y1, x2, y2, cell, color, crossed, crossColor)
    local horizontal = y1 == y2
    local first, last = horizontal and x1 or y1, horizontal and x2 or y2
    local size, step = math.max(1, math.floor(cell / 12)), math.max(4, math.floor(cell / 3))
    -- Align dots to the segment so clipped redraws match the full view.
    local visible = math.max(1 - size, first)
    local start = first + math.ceil((visible - first) / step) * step
    local stop = math.min(last, horizontal and bb:getWidth() or bb:getHeight())
    for point = start, stop, step do
        Drawing.rect(bb, horizontal and point or x1, horizontal and y1 or point, size, size, color)
    end
    if crossed then
        local x, y = math.floor((x1 + x2) / 2), math.floor((y1 + y2) / 2)
        local radius = math.max(2, math.floor(cell / 6))
        for offset = -radius, radius do
            Drawing.rect(bb, x + offset, y + offset, size, size, crossColor or BB.COLOR_BLACK)
            Drawing.rect(bb, x + offset, y - offset, size, size, crossColor or BB.COLOR_BLACK)
        end
    end
end

function Render.paintIsland(bb, board, id, x, y, radius, face, selected, strikeWidth, palette)
    palette = palette or Palette.get("mono")
    local island = board.puzzle.islands[id]
    local done, conflict = board.degree[id] == island.clue, board.degree[id] > island.clue
    local outline = done and BB.COLOR_GRAY_6 or BB.COLOR_BLACK
    local fill = conflict and palette.conflictFill or (done and palette.satisfiedFill or BB.COLOR_WHITE)
    Drawing.circle(bb, x, y, radius, fill)
    bb:setPixelClamped(x, y, fill)
    Drawing.circle(bb, x, y, radius, outline, 1)
    if selected then Drawing.circle(bb, x, y, radius + 2, palette.selection, 1) end
    local label = tostring(island.clue)
    local size = RenderText:sizeUtf8Text(0, false, face, label, false)
    RenderText:renderUtf8Text(bb, x - math.floor(size.x / 2),
        y + math.floor((size.y_top - size.y_bottom) / 2), face, label,
        false, false, conflict and BB.COLOR_WHITE or outline)
    if done then
        local strike = math.min(radius - 1, math.ceil(size.x / 2) + 1)
        Drawing.rect(bb, x - strike, y, 2 * strike + 1, strikeWidth, outline)
    end
end

function Render.bridgeClues(board, x, y, cell, grid, pad, radius)
    local markers, islands = {}, board.puzzle.islands
    local right, bottom = grid.x + grid.w, grid.y + grid.h
    local half = math.floor(cell / 2)
    local fromEdge, fromBridge = 2 * pad - radius - 1, radius + 1
    x, y = x + half, y + half
    local function add(key, id, cx, cy)
        local degree, clue = board.degree[id], islands[id].clue
        markers[key] = { id = id, x = cx, y = cy, status = degree == clue and 0 or degree < clue and -1 or 1 }
    end
    for id, edge in ipairs(board.graph.edges) do
        if board.counts[id] > 0 then
            local a, b = islands[edge.first], islands[edge.second]
            local x1, y1, x2, y2 = x + a.x * cell, y + a.y * cell, x + b.x * cell, y + b.y * cell
            if y1 == y2 and y1 >= grid.y and y1 < bottom then
                local below = y1 + fromBridge
                if x1 < grid.x and x2 >= grid.x then add(2 * id - 1, edge.first, grid.x - fromEdge, below) end
                if x1 < right and x2 >= right then add(2 * id, edge.second, right + fromEdge - 1, below) end
            elseif x1 == x2 and x1 >= grid.x and x1 < right then
                local beside = x1 + fromBridge
                if y1 < grid.y and y2 >= grid.y then add(2 * id - 1, edge.first, beside, grid.y - fromEdge) end
                if y1 < bottom and y2 >= bottom then add(2 * id, edge.second, beside, bottom + fromEdge - 1) end
            end
        end
    end
    return markers
end

function Render.paint(canvas, board, originX, originY, cell, region, face, selected, guides, group, palette, colors)
    palette = palette or Palette.get("mono")
    -- KOReader's fill shortcuts can write over a viewport's full stride.
    local bb = BB.new(region.w, region.h, canvas:getType())
    bb:setInverse(canvas:getInverse())
    bb:fill(BB.COLOR_WHITE)
    local half = math.floor(cell / 2)
    local x, y = originX - region.x + half, originY - region.y + half
    local width, spacing = math.max(1, math.floor(cell / 14)), math.max(2, math.floor(cell / 8))
    for id, edge in ipairs(board.graph.edges) do
        local mark = board.states[id]
        local hint = guides and (edge.first == selected or edge.second == selected)
        if (mark ~= "." or hint) and Render.clip(Render.edgeRect(board, edge, originX, originY, cell), region) then
            local a, b = board.puzzle.islands[edge.first], board.puzzle.islands[edge.second]
            local x1, y1, x2, y2 = x + a.x * cell, y + a.y * cell, x + b.x * cell, y + b.y * cell
            -- E-ink needs a much stronger separation than mid-gray.
            local active = group and board.groups[edge.first] == group
            local color = GroupColors.line(palette, board.groups[edge.first], group, colors ~= nil, colors, palette.groupInactive)
            -- Double the active stroke width when there is room, without merging
            -- parallel bridges or spilling into adjacent grid cells at tiny zooms.
            local lineWidth = active and math.min(2 * width, math.max(width, math.floor(cell / 3))) or width
            local extra = lineWidth - width
            if mark == "2" and cell > 4 then
                -- Expand outwards to preserve the original gap wherever possible.
                local lineSpacing = math.min(spacing + extra, math.floor((cell - 1) / 2))
                stroke(bb, x1, y1, x2, y2, -lineSpacing, lineWidth, color)
                stroke(bb, x1, y1, x2, y2, lineSpacing - lineWidth + 1, lineWidth, color)
            elseif mark == "1" or mark == "2" then
                stroke(bb, x1, y1, x2, y2, -math.floor(extra / 2), lineWidth, color)
            elseif cell > 4 then
                local markColor = group and palette.groupInactive or (mark == "x" and BB.COLOR_GRAY_5 or BB.COLOR_GRAY_8)
                dots(bb, x1, y1, x2, y2, cell, markColor, mark == "x", group and palette.groupInactive)
            end
        end
    end

    for id, island in ipairs(board.puzzle.islands) do
        if Render.clip(Render.islandRect(island, originX, originY, cell), region) then
            local centerX, centerY = x + island.x * cell, y + island.y * cell
            if not face then
                local mark = math.max(1, math.floor(cell / 2))
                local outline = board.degree[id] == island.clue and palette.satisfied or BB.COLOR_BLACK
                if palette.groupColors and board.degree[id] > island.clue then outline = palette.conflict end
                if group or colors then outline = GroupColors.line(palette, board.groups[id], group, colors ~= nil, colors, palette.groupInactive) end
                Drawing.rect(bb, centerX - math.floor(mark / 2), centerY - math.floor(mark / 2), mark, mark, outline)
            else
                Render.paintIsland(bb, board, id, centerX, centerY, math.max(2, math.floor(cell * 0.36)),
                    face, (group and board.groups[id] == group) or (not group and selected == id), math.max(1, math.floor(cell / 24)), palette)
                if colors then
                    Drawing.circle(bb, centerX, centerY, math.max(2, math.floor(cell * 0.36)) + 2,
                        colors[board.groups[id]], board.groups[id] == group and 2 or 1)
                end
            end
        end
    end
    canvas:blitFrom(bb, region.x, region.y)
    bb:free()
end

return Render
