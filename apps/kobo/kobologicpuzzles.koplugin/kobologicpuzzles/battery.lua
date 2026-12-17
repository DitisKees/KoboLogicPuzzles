-- KOReader's power device caches capacity for 60 seconds. Never read sysfs
-- directly, and do not assume a desktop/emulator has a battery.
local Battery = { warning = 10, critical = 5, interval = 60 }

function Battery.supported(device)
    local ok, supported = pcall(function() return device:hasBattery() end)
    return ok and supported
end

function Battery.read(device)
    if not Battery.supported(device) then return end
    local ok, power = pcall(function() return device:getPowerDevice() end)
    if not ok or not power then return end
    local chargingOK, charging = pcall(power.isCharging, power)
    if not chargingOK then return end
    -- Charging is enough to release protection, even without a capacity reading.
    if charging == true then return nil, true end
    local capacityOK, capacity = pcall(power.getCapacity, power)
    if capacityOK and type(capacity) == "number" and capacity >= 0 and capacity <= 100
        and charging == false then
        return math.floor(capacity), false
    end
end

function Battery.state(enabled, capacity, charging, previous)
    if not enabled or charging then return "normal" end
    -- An unknown reading must not lock an unsupported device or incorrectly
    -- release an already critical battery.
    if capacity == nil then return previous or "normal" end
    if capacity <= Battery.critical then return "critical" end
    if capacity <= Battery.warning then return "warning" end
    return "normal"
end

return Battery
