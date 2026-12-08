local Refresh = {}

function Refresh.mode(profile, requested)
    -- Fast / A2 waveforms may discard color. LCD doesn't need low-fidelity
    -- e-ink previews either. Let KOReader choose its normal native update.
    if (requested == "fast" or requested == "a2") and (profile.color or not profile.eink) then
        return "ui"
    end
    return requested
end

-- A requested palette cannot override physical e-ink refresh constraints.
function Refresh.livePan(profile)
    return profile.name == "color-lcd" and not profile.eink
end

function Refresh.dither(profile)
    return profile.eink and profile.color or nil
end

return Refresh
