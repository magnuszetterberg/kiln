-- Drives around the lake.

local LAKE, RADIUS, SPEED = vec3(0, 0, 32), 21, 11

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function start()
    stuck, limit, gear = 0, SPEED, 0
    -- For other programs, when the game runs with --ros.
    ros.subscribe("car/speed_limit", "std_msgs/msg/Float64", function(message)
        limit = clamp(message.data, 0, SPEED)
    end)
end

function update(dt)
    local state = entity:vehicle_state()
    local from_lake = entity.world_position - LAKE
    local angle = math.atan(from_lake.z, from_lake.x) - 0.32
    local ahead = entity:to_local(LAKE + vec3(math.cos(angle) * RADIUS, 0, math.sin(angle) * RADIUS))
    -- Steer into a slide.
    local speed = entity:velocity()
    local slide = state.speed > 3 and math.atan(speed:dot(entity:right()), speed:dot(entity:forward())) or 0
    entity.vehicle.steer = clamp(math.atan(ahead.x, -ahead.z) * 2 + slide * 0.5, -1, 1)
    entity.vehicle.throttle = clamp((limit - state.speed) * 0.4, 0, 1)
    entity.vehicle.brake = state.speed > limit + 2 and 0.4 or 0
    entity:child("engine").audio_source.pitch = clamp(state.rpm / 4500, 0.3, 1.6)
    -- The hood holds back the high notes, less so the harder the engine works.
    entity:child("engine").audio_effect.low_pass = clamp(state.rpm * 1.5, 1200, 9000)
    entity:child("dust").particles.emitting = state.speed > 4 and state.wheels[3].ground ~= nil

    if ros.active() and state.gear ~= gear then
        gear = state.gear
        ros.publish("car/gear", "std_msgs/msg/Int32", {data = gear})
    end

    -- Off the road or on its side: back to the start.
    local upright = entity:up():dot(vec3(0, 1, 0))
    stuck = (entity:velocity():length() < 0.5 or upright < 0.3) and stuck + dt or 0
    if stuck > 4 then
        stuck = 0
        ros.call("car/report_accident", "std_srvs/srv/Trigger", {}, function(answer)
            if answer then log("accident reported: " .. answer.message) end
        end)
        entity.transform.position, entity.transform.rotation = vec3(RADIUS, 0.7, LAKE.z), vec3(0, 0, 0)
        entity:set_velocity(vec3(0, 0, 0))
        entity:set_angular_velocity(vec3(0, 0, 0))
    end
end
