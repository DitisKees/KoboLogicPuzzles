local BB = require("ffi/blitbuffer")

local Palette = {}
local function rgb(r, g, b) return BB.ColorRGB32(r, g, b, 255) end

-- Semantic roles; the mono entries deliberately keep the existing pixel values.
local mono = {
    groupActive = BB.COLOR_BLACK, groupInactive = BB.COLOR_GRAY_D,
    selection = BB.COLOR_BLACK, satisfied = BB.COLOR_GRAY_6,
    satisfiedFill = BB.COLOR_GRAY_D, conflictFill = BB.COLOR_BLACK,
    conflict = BB.COLOR_BLACK, illuminated = BB.COLOR_GRAY_D,
    lampOutline = BB.COLOR_BLACK, lampFill = BB.COLOR_WHITE,
    wallConflict = BB.COLOR_GRAY_D,
}
local function colors(active, inactive, satisfied, satisfiedFill, conflict, lit, lamp)
    return {
        groupActive = active, groupInactive = inactive, selection = active,
        satisfied = satisfied, satisfiedFill = satisfiedFill,
        conflictFill = conflict, conflict = conflict, illuminated = lit,
        lampOutline = BB.COLOR_BLACK, lampFill = lamp, wallConflict = rgb(245, 206, 202),
    }
end
local eink = colors(rgb(34, 96, 141), rgb(204, 204, 204), rgb(54, 112, 74),
    rgb(212, 229, 208), rgb(165, 44, 38), rgb(239, 215, 121), rgb(235, 181, 42))
local lcd = colors(rgb(37, 99, 235), rgb(208, 213, 221), rgb(21, 128, 61),
    rgb(220, 252, 231), rgb(185, 28, 28), rgb(254, 240, 138), rgb(234, 179, 8))

-- Restrained, dark colors for reflective displays; brighter LCD equivalents.
eink.groupColors = {rgb(34,96,141), rgb(165,44,38), rgb(54,112,74), rgb(119,66,139),
    rgb(144,87,24), rgb(25,112,112), rgb(102,80,49), rgb(115,61,82)}
lcd.groupColors = {rgb(37,99,235), rgb(185,28,28), rgb(21,128,61), rgb(126,34,206),
    rgb(180,83,9), rgb(15,118,110), rgb(100,75,40), rgb(190,24,93)}

-- Light, opaque region fills keep black clues and boundary lines readable.
eink.selectionFill, eink.warningFill = rgb(201,218,232), rgb(244,205,198)
lcd.selectionFill, lcd.warningFill = rgb(219,234,254), rgb(254,215,210)
eink.regionColors = {rgb(195,219,235),rgb(237,223,169),rgb(202,229,202),rgb(222,205,235),
    rgb(238,210,178),rgb(192,226,223),rgb(227,219,199),rgb(232,204,219)}
lcd.regionColors = {rgb(191,219,254),rgb(254,240,138),rgb(187,247,208),rgb(221,214,254),
    rgb(254,215,170),rgb(165,243,252),rgb(231,229,209),rgb(251,207,232)}

-- Object-placement symbols retain their original silhouettes and fixed-given
-- backgrounds. Dark ink plus light fills are intentionally distinct in luminance.
eink.tree, eink.tent, eink.tentSide = rgb(42,93,57), rgb(143,66,22), rgb(190,124,74)
eink.grass, eink.grassFill = rgb(54,112,74), rgb(220,232,205)
eink.ship, eink.water, eink.waterFill = rgb(36,75,116), rgb(45,105,150), rgb(208,226,237)
lcd.tree, lcd.tent, lcd.tentSide = rgb(22,101,52), rgb(154,65,15), rgb(217,132,54)
lcd.grass, lcd.grassFill = rgb(21,128,61), rgb(220,252,231)
lcd.ship, lcd.water, lcd.waterFill = rgb(30,64,175), rgb(37,99,235), rgb(219,234,254)

function Palette.statusFill(palette, status)
    if status == "conflict" then return palette.warningFill end
    if status == "solved" then return palette.satisfiedFill end
    if status == "progress" or status == "syncing" then return palette.selectionFill end
end

function Palette.get(profile)
    local name = type(profile) == "table" and profile.name or profile
    return name == "color-eink" and eink or name == "color-lcd" and lcd or mono
end

return Palette
