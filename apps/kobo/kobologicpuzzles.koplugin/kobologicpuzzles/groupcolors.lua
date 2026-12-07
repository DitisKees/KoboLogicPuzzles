-- Colors represent player-created components, never the stored solution.
local BB = require("ffi/blitbuffer")
local Drawing = require("kobologicpuzzles/drawing")
local GroupColors = {}

-- Keep assignments by the first (lowest indexed) member. Retain surviving
-- anchors across edits, and allocate distinct colors while the palette allows.
function GroupColors.assign(anchors, count, previous)
    local result, used = {}, {}
    local ordered = {}
    for _, anchor in pairs(anchors) do ordered[#ordered+1] = anchor end
    table.sort(ordered)
    for _, anchor in ipairs(ordered) do
        local index = previous and previous[anchor]
        if index and index <= count then result[anchor], used[index] = index, true end
    end
    for _, anchor in ipairs(ordered) do
        if not result[anchor] then
            local start = (anchor-1)%count+1
            local index = start
            while used[index] do
                index = index%count+1
                if index == start then break end
            end
            result[anchor], used[index] = index, true
        end
    end
    return result
end

function GroupColors.prepare(owner, groups, anchors, palette)
    if not palette.groupColors then return nil end
    if owner.colorGroups ~= groups then
        owner.colorAssignments = GroupColors.assign(anchors, #palette.groupColors, owner.colorAssignments)
        owner.colorGroups = groups
    end
    local result = {}
    for group, anchor in pairs(anchors) do
        result[group] = palette.groupColors[owner.colorAssignments[anchor]]
    end
    return result
end

function GroupColors.line(palette, group, selected, all, colors, monoInactive)
    if all and colors and colors[group] then return colors[group] end
    if selected then
        return group == selected and palette.groupActive or (not palette.groupColors and monoInactive or palette.groupInactive)
    end
    return BB.COLOR_BLACK
end

-- Three states on color screens; the legacy two-state tool stays unchanged in mono.
function GroupColors.next(inspecting, all, color)
    if not inspecting then return true, false end
    if color and not all then return true, true end
    return false, false
end

-- At overview scale use the same connected half-segments as the full board.
function GroupColors.paintMask(bb, x, y, w, h, v, color, active)
    local t=math.max(1,math.floor(math.min(w,h)*(active and .28 or .14)))
    local cx,cy=math.floor(w/2),math.floor(h/2)
    local a=math.floor(t/2)
    if v%2==1 then Drawing.rect(bb,x+cx-a,y,t,cy+1,color) end
    if math.floor(v/2)%2==1 then Drawing.rect(bb,x+cx,y+cy-a,w-cx,t,color) end
    if math.floor(v/4)%2==1 then Drawing.rect(bb,x+cx-a,y+cy,t,h-cy,color) end
    if math.floor(v/8)%2==1 then Drawing.rect(bb,x,y+cy-a,cx+1,t,color) end
end

return GroupColors
