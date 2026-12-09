local BB = require("ffi/blitbuffer")
local Display = require("kobologicpuzzles/displayprofile")

local Drawing = {}

function Drawing.new(w, h, profile)
    return BB.new(w, h, profile and profile.bufferType or BB.TYPE_BB8)
end

-- The standard KOReader primitives explicitly convert their argument to gray.
-- Preserve the original fast path on mono buffers; use RGB APIs on color ones.
function Drawing.rect(bb, x, y, w, h, color)
    if Display.isRGB(bb:getType()) and bb.paintRectRGB32 then
        bb:paintRectRGB32(x, y, w, h, color)
    else
        bb:paintRect(x, y, w, h, color)
    end
end

function Drawing.border(bb, x, y, w, h, width, color)
    if Display.isRGB(bb:getType()) and bb.paintBorderRGB32 then
        bb:paintBorderRGB32(x, y, w, h, width, color)
    else
        bb:paintBorder(x, y, w, h, width, color)
    end
end

-- A two-tone frame remains visible over both filled and empty cells, even
-- without color. Keep the center free for the clue or player's mark.
function Drawing.errorFrame(bb, x, y, w, h, color)
    local size = math.min(w, h)
    if size < 5 then return end
    local band = math.max(1, math.min(3, math.floor(size / 10)))
    Drawing.border(bb, x, y, w, h, band, BB.COLOR_WHITE)
    Drawing.border(bb, x + band, y + band, w - 2 * band, h - 2 * band, band, color)
end

-- paintCircle and setPixelClamped already preserve RGB in KOReader.
function Drawing.circle(bb, x, y, radius, color, width)
    bb:paintCircle(x, y, radius, color, width)
end

return Drawing
