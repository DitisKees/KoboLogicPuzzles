local Battery = require("kobologicpuzzles/battery")
local percentage, charging, supported = 100, false, true
local power = {
    getCapacity = function() return percentage end,
    isCharging = function() return charging end,
}
local device = {
    hasBattery = function() return supported end,
    getPowerDevice = function() return power end,
}
local function state(enabled, previous)
    local level, plugged = Battery.read(device)
    return Battery.state(enabled, level, plugged, previous)
end

assert(state(true) == "normal")
percentage = 11
assert(state(true) == "normal")
percentage = 10
assert(state(true) == "warning")
percentage = 6
assert(state(true) == "warning")
percentage = 5
assert(state(true) == "critical")
percentage = 0
assert(state(true) == "critical")
assert(state(false, "critical") == "normal")
charging = true
assert(state(true, "critical") == "normal")
percentage = nil
assert(state(true, "critical") == "normal")
charging = false
assert(state(true) == "normal")
assert(state(true, "critical") == "critical")
percentage = -1
assert(state(true) == "normal")
percentage = 101
assert(state(true) == "normal")
percentage = 6
assert(state(true, "critical") == "warning")
percentage = 4
supported = false
assert(not Battery.supported(device) and state(true) == "normal")
supported = true
power.getCapacity = function() error("unknown battery") end
assert(state(true) == "normal")
charging = true
assert(state(true, "critical") == "normal")
print("Battery threshold and charging policy passed")
