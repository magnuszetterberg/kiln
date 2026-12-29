-- Flies a round over both halls and lands again. A Twist on drone/cmd_vel flies it instead, with linear.z
-- for up and down, and the round goes on a few seconds after the last one.

local ROUND = {{-5.0, -3.0}, {2.0, -3.3}, {7.6, -3.4}, {7.6, 2.6}, {2.0, 2.8}} -- places over the floor: {x, z}
local HEIGHT = 3.0 -- meters above the floor
local FASTEST, CLIMB, TURNING = 1.4, 0.8, 1.5
local REST = 8 -- seconds on the pad between two rounds
local HANDS_OFF = 3 -- seconds that the drone waits after the last message from another node

function start()
    pad, frame = entity.world_position, entity:child("frame")
    doing, index, since, flown, climb = "rest", 1, 0, -100, 0
    rotors, rotor_turn, rotor_speed = {}, 0, 0
    for i = 1, 4 do rotors[i] = entity:child("rotor_" .. i) end
    ros.subscribe("drone/cmd_vel", "geometry_msgs/msg/Twist", function(message)
        flown, climb = time.seconds, message.linear.z
    end)
end

function flown_by_another_node() return time.seconds - flown < HANDS_OFF end
function doing_what() return flown_by_another_node() and "flown" or doing end

-- Flies toward a place, and says how far it still is.
local function fly_to(place, fastest)
    local way = place - entity.world_position
    local far = way:length()
    local velocity = far > 0.001 and way / far * math.min(fastest, far * 2) or vec3(0, 0, 0)
    entity:set_velocity(velocity)
    local along = vec3(way.x, 0, way.z)
    local turn = 0
    if along:length() > 0.3 then
        local ahead, to = entity:forward(), along:normalized()
        turn = math.max(-TURNING, math.min(TURNING, 2 * math.atan(ahead.z * to.x - ahead.x * to.z, ahead:dot(to))))
    end
    entity:set_angular_velocity(vec3(0, turn, 0))
    return far
end

function update(dt)
    local here = entity.world_position
    if flown_by_another_node() then
        -- The engine moves it over the floor as the Twist says. Up and down is left to this script.
        local velocity = entity:velocity()
        entity:set_velocity(vec3(velocity.x, time.seconds - flown < 0.5 and climb or 0, velocity.z))
        doing, index = "up", 1
    elseif doing == "rest" then
        entity:set_velocity(vec3(0, 0, 0))
        entity:set_angular_velocity(vec3(0, 0, 0))
        if time.seconds - since > REST then doing, index = "up", 1 end
    elseif doing == "up" then
        if fly_to(vec3(here.x, HEIGHT, here.z), CLIMB) < 0.05 then doing = "round" end
    elseif doing == "round" then
        local place = ROUND[index]
        if fly_to(vec3(place[1], HEIGHT, place[2]), FASTEST) < 0.3 then index = index + 1 end
        if index > #ROUND then doing = "home" end
    elseif doing == "home" then
        if fly_to(vec3(pad.x, HEIGHT, pad.z), FASTEST) < 0.05 then doing = "down" end
    elseif doing == "down" then
        if fly_to(pad, CLIMB) < 0.01 then doing, since = "rest", time.seconds end
    end
    local wanted = doing == "rest" and 0 or 2400 -- degrees per second
    rotor_speed = rotor_speed + math.max(-1500 * dt, math.min(1500 * dt, wanted - rotor_speed))
    rotor_turn = (rotor_turn + rotor_speed * dt) % 360
    for i = 1, 4 do rotors[i].transform.rotation = vec3(0, (i % 2 == 0 and 1 or -1) * rotor_turn, 0) end
    -- It leans the way it flies, as these do.
    local speed = entity:velocity()
    frame.transform.rotation = vec3(-8 * speed:dot(entity:forward()), 0, -8 * speed:dot(entity:right()))
end
