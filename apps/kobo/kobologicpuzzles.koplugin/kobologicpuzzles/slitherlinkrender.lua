local Drawing = require("kobologicpuzzles/drawing")
local GroupColors = require("kobologicpuzzles/groupcolors")
local Palette = require("kobologicpuzzles/palette")
local BB = require("ffi/blitbuffer")
local Device = require("device")
local Font = require("ui/font")
local RenderText = require("ui/rendertext")

local Render = {}

local function line(bb, x1, y1, x2, y2, width, color)
    local dx, dy = x2 - x1, y2 - y1
    local first, last, margin = 0, 1, width
    local function clip(origin, direction, maximum)
        if direction == 0 then return origin >= -margin and origin <= maximum + margin end
        local low = (-margin - origin) / direction
        local high = (maximum + margin - origin) / direction
        if low > high then low, high = high, low end
        first, last = math.max(first, low), math.min(last, high)
        return first <= last
    end
    if not clip(x1, dx, bb:getWidth()) or not clip(y1, dy, bb:getHeight()) then return end
    local steps = math.max(1, math.ceil(math.max(math.abs(dx), math.abs(dy))))
    local half = math.floor(width / 2)
    for step = math.ceil(first * steps), math.floor(last * steps) do
        local x = math.floor(x1 + dx * step / steps + 0.5) - half
        local y = math.floor(y1 + dy * step / steps + 0.5) - half
        Drawing.rect(bb, x, y, width, width, color)
    end
end

function Render.paint(bb, board, originX, originY, scale, face, thumbnail, display)
    bb:fill(BB.COLOR_WHITE)
    local puzzle = board.puzzle
    local detail = board.edgeSize * scale
    local screen = Device.screen
    local guide = detail >= 16 and 2 or 1
    -- Keep undecided guides legible on irregular grids; increase the contrast of marks instead.
    local thick = math.max(guide + 2, math.min(math.max(5, screen:scaleBySize(7)), math.floor(detail / 8)))
    local dot = math.min(screen:scaleBySize(4), math.max(2, math.floor(detail / 14)))
    local cross = math.min(math.max(5, screen:scaleBySize(9)), math.max(5, math.floor(detail / 6)))
    local stroke = math.max(2, math.min(3, math.floor(detail / 18)))
    local graph = not thumbnail and display and display.graph
    local selected = graph and display.selected
    local colors = graph and display.colors
    local palette = display and display.palette or Palette.get("mono")
    local endpointMode = graph and display.endpointMode or "off"
    local function endpoints(edge)
        local a, b = puzzle.vertices[edge.first + 1], puzzle.vertices[edge.second + 1]
        return originX + a.x * scale, originY + a.y * scale, originX + b.x * scale, originY + b.y * scale
    end
    local function crossGeometry(x1, y1, x2, y2)
        local dx, dy = x2 - x1, y2 - y1
        local length = math.sqrt(dx * dx + dy * dy)
        if length == 0 then return end
        -- Individual edge lengths vary substantially on some tilings.
        local size = math.min(cross, length / 4)
        local gap = math.min(length * 0.45, size + stroke + 1)
        return (x1 + x2) / 2, (y1 + y2) / 2, dx / length, dy / length, size, gap
    end
    -- A fulfilled clue excludes every remaining undecided edge, including a shared
    -- edge next to an unfulfilled clue. Keep this a visual cue, not an automatic mark.
    local fulfilledEdges, clueStates = {}, {}
    if face or palette.groupColors then
        for _, polygon in ipairs(puzzle.faces) do
            local clue = polygon.clue
            if clue then
                local drawn, undecided = 0, 0
                for _, index in ipairs(polygon.edges) do
                    local mark = board.state[index + 1]
                    if mark == "#" then drawn = drawn + 1
                    elseif mark == "." then undecided = undecided + 1 end
                end
                local fulfilled = drawn == clue
                clueStates[polygon] = { fulfilled = fulfilled, conflict = drawn > clue or drawn + undecided < clue }
                if fulfilled then
                    for _, index in ipairs(polygon.edges) do
                        if board.state[index + 1] == "." then fulfilledEdges[index + 1] = true end
                    end
                end
            end
        end
    end
    if not thumbnail then
        for i, edge in ipairs(puzzle.edges) do
            local mark = board.state[i]
            if mark ~= "#" then
                local x1, y1, x2, y2 = endpoints(edge)
                if mark == "x" and face then
                    local x, y, ux, uy, _, gap = crossGeometry(x1, y1, x2, y2)
                    if x then
                        -- Break only this guide, rather than erasing nearby edges or vertices.
                        line(bb, x1, y1, x - ux * gap, y - uy * gap, 1, BB.COLOR_GRAY_9)
                        line(bb, x + ux * gap, y + uy * gap, x2, y2, 1, BB.COLOR_GRAY_9)
                    end
                elseif fulfilledEdges[i] then
                    line(bb, x1, y1, x2, y2, 1, BB.COLOR_GRAY_9)
                else
                    line(bb, x1, y1, x2, y2, guide, BB.COLOR_GRAY_5)
                end
            end
        end
        for _, vertex in ipairs(puzzle.vertices) do
            local x, y = math.floor(originX + vertex.x * scale + 0.5), math.floor(originY + vertex.y * scale + 0.5)
            bb:paintRect(x - math.floor(dot / 2), y - math.floor(dot / 2), dot, dot, BB.COLOR_GRAY_3)
        end
    end
    if face then
        for i, edge in ipairs(puzzle.edges) do
            if board.state[i] == "x" then
                local x1, y1, x2, y2 = endpoints(edge)
                local x, y, ux, uy, size = crossGeometry(x1, y1, x2, y2)
                if x then
                    -- Arms are at 45 degrees to the edge, including diagonal edges.
                    local ax, ay = (ux - uy) * size, (uy + ux) * size
                    local bx, by = (ux + uy) * size, (uy - ux) * size
                    line(bb, x - ax, y - ay, x + ax, y + ay, stroke, BB.COLOR_BLACK)
                    line(bb, x - bx, y - by, x + bx, y + by, stroke, BB.COLOR_BLACK)
                end
            end
        end
    end
    -- Walls are painted last so they stay continuous at shared vertices.
    for i, edge in ipairs(puzzle.edges) do
        if board.state[i] == "#" then
            local x1, y1, x2, y2 = endpoints(edge)
            local active = selected and graph.byEdge[i] == selected
            local color = GroupColors.line(palette, graph and graph.byEdge[i], selected, colors ~= nil, colors, BB.COLOR_GRAY_6)
            line(bb, x1, y1, x2, y2, thumbnail and 1 or thick + (active and 1 or 0), color)
        end
    end
    if graph then
        local w, h = bb:getWidth(), bb:getHeight()
        local radius = math.max(4, math.min(screen:scaleBySize(7), math.floor(detail / 5)))
        local labelFace
        if endpointMode == "labels" and (not selected or colors) and detail >= 18 then
            labelFace = Font:getFace("cfont", math.max(8, math.min(12, math.floor(detail / 4))))
        end
        for _, component in ipairs(graph.components) do
            if component == selected or ((not selected or colors) and endpointMode ~= "off") then
                local label = labelFace and (colors and component.colorLabel or component.label)
                local size = label and RenderText:sizeUtf8Text(0, false, labelFace, label, true, true)
                local r = size and math.max(radius, math.ceil(size.x / 2) + 2,
                    math.ceil((size.y_top + size.y_bottom) / 2) + 2) or radius
                for _, index in ipairs(component.endpoints) do
                    local v = puzzle.vertices[index]
                    local x, y = math.floor(originX + v.x * scale + 0.5), math.floor(originY + v.y * scale + 0.5)
                    if x >= 0 and x < w and y >= 0 and y < h then
                        Drawing.circle(bb, x, y, r, GroupColors.line(palette, component, selected, colors ~= nil, colors, BB.COLOR_GRAY_6))
                        if label and x - r >= 0 and x + r < w and y - r >= 0 and y + r < h then
                            RenderText:renderUtf8Text(bb, x - math.floor(size.x / 2),
                                y + math.floor((size.y_top - size.y_bottom) / 2), labelFace, label,
                                true, true, BB.COLOR_WHITE)
                        else
                            bb:paintCircle(x, y, r - 2, BB.COLOR_WHITE)
                        end
                    end
                end
            end
            if palette.groupColors then
                for _, index in ipairs(component.junctions) do
                    local v = puzzle.vertices[index]
                    local x, y = math.floor(originX + v.x * scale + .5), math.floor(originY + v.y * scale + .5)
                    if x >= 0 and x < w and y >= 0 and y < h then
                        Drawing.circle(bb, x, y, radius, palette.conflict, 2)
                    end
                end
            end
        end
    end
    if not face then
        -- Compact views omit numbers but keep small normal-state clue accents.
        if palette.groupColors and detail >= 6 then
            for polygon,state in pairs(clueStates) do
                if state.conflict or state.fulfilled then
                    local x,y = math.floor(originX+polygon.x*scale+.5),math.floor(originY+polygon.y*scale+.5)
                    local radius = math.max(1,math.min(3,math.floor(detail/8)))
                    Drawing.circle(bb,x,y,radius,state.conflict and palette.conflict or palette.satisfied)
                end
            end
        end
        return
    end
    local w, h = bb:getWidth(), bb:getHeight()
    for _, polygon in ipairs(puzzle.faces) do
        local clue = polygon.clue
        if clue then
            local x, y = math.floor(originX + polygon.x * scale + 0.5), math.floor(originY + polygon.y * scale + 0.5)
            if x >= 0 and x < w and y >= 0 and y < h then
                local state = clueStates[polygon]
                local conflict, fulfilled = state.conflict, state.fulfilled
                local label = tostring(clue)
                local size = RenderText:sizeUtf8Text(0, false, face, label, true, not fulfilled)
                local left = x - math.floor(size.x / 2)
                local top = y - math.ceil((size.y_top + size.y_bottom) / 2)
                local labelHeight = math.max(1, size.y_top + size.y_bottom)
                if conflict then
                    Drawing.rect(bb, left - 2, top - 2, size.x + 4, labelHeight + 4, palette.conflictFill)
                end
                RenderText:renderUtf8Text(bb, left, y + math.floor((size.y_top - size.y_bottom) / 2), face, label,
                    true, not fulfilled, conflict and BB.COLOR_WHITE or fulfilled and BB.COLOR_GRAY or BB.COLOR_BLACK)
            end
        end
    end
end

return Render
