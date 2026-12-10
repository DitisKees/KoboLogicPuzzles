-- Presentation ranks are independent of component identities and colors.
local GroupLabels = {}

function GroupLabels.letter(n)
    local label = ""
    repeat
        n = n - 1
        label = string.char(65 + n % 26) .. label
        n = math.floor(n / 26)
    until n == 0
    return label
end

function GroupLabels.topmost(current, x, y)
    if not current or y < current.y or (y == current.y and x < current.x) then
        return {x = x, y = y}
    end
    return current
end

-- Each record has a size, a top-left position and a stable numeric anchor.
-- Rank by size first, then reading order; never use the rank as a color key.
function GroupLabels.rank(records)
    table.sort(records, function(a, b)
        if a.size ~= b.size then return a.size > b.size end
        if a.position.y ~= b.position.y then return a.position.y < b.position.y end
        if a.position.x ~= b.position.x then return a.position.x < b.position.x end
        return a.anchor < b.anchor
    end)
    for i, record in ipairs(records) do record.label = GroupLabels.letter(i) end
    return records
end

return GroupLabels
