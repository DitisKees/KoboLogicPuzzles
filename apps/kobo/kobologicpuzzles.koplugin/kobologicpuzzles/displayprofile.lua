local BB = require("ffi/blitbuffer")
local Device = require("device")

local Display = {}
Display.names = {
    auto = "Automatic", mono = "Black-and-white e-ink",
    ["color-eink"] = "Color e-ink", ["color-lcd"] = "Color LCD/OLED",
}
Display.options = { "auto", "mono", "color-eink", "color-lcd" }

function Display.normalize(preference)
    return type(preference) == "string" and Display.names[preference] and preference or "auto"
end

function Display.isRGB(bufferType)
    return bufferType == BB.TYPE_BBRGB16 or bufferType == BB.TYPE_BBRGB24 or bufferType == BB.TYPE_BBRGB32
end

local function capability(object, key, default)
    if not object or type(object[key]) ~= "function" then return default end
    local ok, result = pcall(object[key], object)
    if not ok or type(result) ~= "boolean" then return default end
    return result
end

-- The requested palette is not a hardware override. In particular LCD colors
-- on an e-ink device must never select LCD refresh behavior.
function Display.resolve(preference, device, screen)
    device = device or Device
    screen = screen or device.screen
    preference = Display.normalize(preference)
    local eink = capability(device, "hasEinkScreen", true)
    local colorScreen = capability(device, "hasColorScreen", false)
    local enabled = capability(screen, "isColorEnabled", colorScreen)
    local buffer = screen and screen.bb
    local bufferType = buffer and buffer:getType()
    local rgb = Display.isRGB(bufferType)
    local color = colorScreen and enabled and rgb and buffer.paintRectRGB32 and buffer.paintBorderRGB32
    local detected = color and (eink and "color-eink" or "color-lcd") or "mono"
    local requested = preference == "auto" and detected or preference
    local effective = color and requested or "mono"
    return {
        name = effective, preference = preference, detected = detected,
        eink = eink, color = effective ~= "mono",
        bufferType = effective == "mono" and BB.TYPE_BB8 or BB.TYPE_BBRGB32,
        fallback = requested ~= effective,
        -- A change in hardware/format requires invalidating cached rendering.
        key = effective .. ":" .. tostring(eink) .. ":" .. tostring(bufferType),
    }
end

return Display
