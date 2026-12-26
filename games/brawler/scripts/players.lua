-- Turns keys and gamepads into what a hero wants to do.
-- k1 and k2 are the two halves of the keyboard, g1 and g2 the first two gamepads. See project.json.

local players = {}
shared.players = players

-- Which controls belong to a player.
local function devices(player, count)
    if count == 1 then return {"k1", "k2", "g1"} end
    if player == 1 then
        -- With a single gamepad, it goes to the second player, and the first one keeps the keyboard.
        return input.connected(2) and {"k1", "g1"} or {"k1"}
    end
    return input.connected(2) and {"k2", "g2"} or {"k2", "g1"}
end

function players.pressed(player, count, button)
    for _, device in ipairs(devices(player, count)) do
        if input.pressed(device .. "_" .. button) then return true end
    end
    return false
end

function players.think(f, count)
    local want = f.want
    want.x, want.z = 0, 0
    for _, device in ipairs(devices(f.player, count)) do
        want.x = want.x + input.value(device .. "_x")
        want.z = want.z - input.value(device .. "_y")
        for _, button in ipairs({"punch", "kick", "jump", "special"}) do
            if input.pressed(device .. "_" .. button) then want.button, want.at = button, f.now end
        end
    end
    want.x = math.max(-1, math.min(1, want.x))
    want.z = math.max(-1, math.min(1, want.z))
    -- Two quick steps the same way start a run.
    local way = want.x > 0.5 and 1 or want.x < -0.5 and -1 or 0
    if way ~= (f.way or 0) then
        if way ~= 0 then
            want.run = f.tapped == way and f.now - f.tapped_at < 0.28
            f.tapped, f.tapped_at = way, f.now
        else
            want.run = false
        end
        f.way = way
    end
end
