-- Carries crates from the arm to the bin, lap after lap. A Twist on rover/cmd_vel takes the wheel, and
-- messages on rover/joint_command take the head and the bed. The rover goes on by itself a few seconds
-- after the last one.

-- The lap, as places on the floor: {x, z}. At "dock" it waits for a crate, and at "bin" it tips it out.
local LAP = {
    {-3.5, 0.0}, {0.0, 0.0, stop = "dock", facing = {1, 0}}, {2.3, 0.6}, {4.6, 0.8}, {6.2, 0.4}, {7.0, -1.0},
    {7.0, -2.4, stop = "bin", facing = {0, -1}}, {7.0, -3.5}, {6.2, -4.1}, {5.3, -3.3}, {5.2, -0.6}, {4.6, 0.8},
    {2.4, 0.9}, {1.0, 1.9}, {-3.4, 1.9}, {-4.6, 1.0},
}
local DOORWAY = vec3(3.5, 0, 0.8)
local FASTEST, TURNING = 0.9, 1.4 -- meters and radians per second
local PUSH = 1.2 -- how fast the speed changes, in meters per second, per second
local TIPPED = -42 -- degrees of the bed over the bin
local HANDS_OFF = 3 -- seconds that the rover waits after the last message from another node
local WHEEL_RADIUS, HALF_TRACK = 0.14, 0.39

function start()
    bed, pan, tilt = entity:child("bed"), entity:child("head_pan"), entity:child("head_tilt")
    arm, gate = world.find("arm"), world.find("gate")
    wheels, wheel_turn = {}, {0, 0, 0, 0}
    for i = 1, 4 do wheels[i] = entity:child("wheel_" .. i) end
    index, speed, doing, since, still_since = 1, 0, "drive", 0, 0
    driven, posed = -100, -100
    ros.subscribe("rover/cmd_vel", "geometry_msgs/msg/Twist", function() another_node_drives() end)
    ros.subscribe("rover/joint_command", "sensor_msgs/msg/JointState", function() posed = time.seconds end)
end

function another_node_drives() driven = time.seconds end
function driven_by_another_node() return time.seconds - driven < HANDS_OFF end
function doing_what() return driven_by_another_node() and "driven" or doing end

-- The crate on the bed, if any.
function cargo()
    for _, crate in pairs(shared.crates or {}) do
        if crate.alive then
            local at = bed:to_local(crate.world_position)
            if math.abs(at.x) < 0.34 and math.abs(at.z) < 0.36 and at.y > 0 and at.y < 0.5 then return crate end
        end
    end
    return nil
end

-- Where the arm can put a crate: the middle of the bed, while the rover stands still with an empty, level bed.
function ready_for_a_crate()
    if time.seconds - still_since < 0.5 or cargo() or math.abs(bed:joint_state().position) > 1 then return nil end
    return bed:to_world(vec3(0, 0.02, 0))
end

local function flat(v) return vec3(v.x, 0, v.z) end

-- Radians to turn left until the rover faces along a direction on the floor.
local function turn_to(direction)
    local ahead = flat(entity:forward()):normalized()
    return math.atan(ahead.z * direction.x - ahead.x * direction.z, ahead:dot(direction))
end

local function nearest_place()
    local here, best, least = entity.world_position, 1, math.huge
    for i, place in ipairs(LAP) do
        local away = (vec3(place[1], 0, place[2]) - flat(here)):length()
        -- Never through the wall between the halls.
        if (place[1] > DOORWAY.x) == (here.x > DOORWAY.x) and away < least then best, least = i, away end
    end
    return best
end

local function drive(dt)
    local place = LAP[index]
    local way = vec3(place[1], 0, place[2]) - flat(entity.world_position)
    local far = way:length()
    local stops = (place.stop == "dock" and not cargo()) or (place.stop == "bin" and cargo() ~= nil)
    local wanted, turn = 0, 0
    if doing == "turn" then
        local off = turn_to(vec3(place.facing[1], 0, place.facing[2]))
        turn = math.max(-TURNING, math.min(TURNING, 3 * off))
        if math.abs(off) < 0.01 then doing, since = place.stop, time.seconds end
    elseif doing == "dock" then
        if cargo() and not arm:call("busy") then doing, index = "drive", index % #LAP + 1 end
    elseif doing == "bin" then
        bed.joint.target = cargo() and time.seconds - since < 8 and TIPPED or 0
        if not cargo() then clear = clear or time.seconds end
        if clear and time.seconds - clear > 1 and bed:joint_state().position > -1.5 then doing, clear, index = "drive", nil, index % #LAP + 1 end
    elseif far < (stops and 0.03 or 0.3) then
        if stops then doing = "turn" else index = index % #LAP + 1 end
    else
        local off = turn_to(way:normalized())
        turn = math.max(-TURNING, math.min(TURNING, 2.5 * off))
        wanted = FASTEST * math.max(0, 1 - math.abs(off) / 0.8)
        if stops then wanted = math.min(wanted, 0.04 + far * 1.2) end
        -- Wait in front of the gate until it is open.
        local to_gate = (DOORWAY - flat(entity.world_position)):length()
        if to_gate < 1.5 and to_gate > 0.9 and not gate:call("open") then wanted = 0 end
    end
    speed = speed + math.max(-PUSH * dt, math.min(PUSH * dt, wanted - speed))
    local ahead = flat(entity:forward()):normalized()
    entity:set_velocity(vec3(ahead.x * speed, entity:velocity().y, ahead.z * speed))
    entity:set_angular_velocity(vec3(0, turn, 0))
end

function update(dt)
    local moving = flat(entity:velocity()):length()
    local turning = entity:angular_velocity().y
    if moving > 0.02 or math.abs(turning) > 0.02 then still_since = time.seconds end
    if driven_by_another_node() then
        resume = true
    else
        if resume then resume, doing, index, speed = false, "drive", nearest_place(), 0 end
        drive(dt)
    end
    if time.seconds - posed >= HANDS_OFF then
        -- Looks around while it drives.
        pan.joint.target = 50 * math.sin(time.seconds * 0.7)
        tilt.joint.target = -8
        if doing ~= "bin" or driven_by_another_node() then bed.joint.target = 0 end
    end
    -- Wheels on the left are 1 and 3.
    local along = flat(entity:velocity()):dot(flat(entity:forward()))
    for i = 1, 4 do
        local side = i % 2 == 1 and -1 or 1
        wheel_turn[i] = (wheel_turn[i] + math.deg((along + side * turning * HALF_TRACK) / WHEEL_RADIUS) * dt) % 360
        wheels[i].transform.rotation = vec3(-wheel_turn[i], 0, 0)
    end
end
