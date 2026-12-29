-- A sliding gate that opens for the rover and closes behind it.

local OPEN = 1.7 -- meters that the gate slides aside
local NEAR = 2.0 -- distance of the rover at which it opens

function start() doorway = entity.world_position end

function open() return entity:joint_state().position > OPEN - 0.25 end

function update(dt)
    local rover = world.find("rover")
    local away = rover and rover.world_position - doorway
    entity.joint.target = away and vec3(away.x, 0, away.z):length() < NEAR and OPEN or 0
end
