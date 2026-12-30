-- Walks through the house. The body floats 0.45 m above the ground and follows its height, so that steps, thresholds,
-- and loose boards do not stop it. What it cannot step over, it bumps into.
WALK, RUN = 1.5, 2.8
CLEAR = 0.45   -- from the feet to the lowest point of the body
HALF = 0.65    -- from there to its middle

function start()
    yaw, pitch = entity.transform.rotation.y, 0
    fall = 0
    lag_yaw, lag_pitch = yaw, pitch
    camera, flashlight = world.find("camera"), world.find("flashlight")
    -- The lamp has several lights, for its hot spot and what surrounds it
    lamps = {}
    for _, part in ipairs({"spot", "cone", "spill"}) do
        local lamp = world.find("flashlight_" .. part)
        if lamp then lamps[#lamps + 1] = {lamp, lamp.light.intensity} end
    end
    lit = true
    bob = 0
    -- Other scripts and tests steer with these. They are added to what the player presses
    shared.walk = vec3(0, 0, 0)
end

-- Height of the ground below the body, or nil. The outer rays let it start to climb before it touches a step
function ground()
    local p, best = entity.transform.position, nil
    for _, o in ipairs({{0, 0}, {0.12, 0}, {-0.12, 0}, {0, 0.12}, {0, -0.12}}) do
        local hit = physics.raycast(p + vec3(o[1], 0, o[2]), vec3(0, -1, 0), CLEAR + HALF + 0.35, entity)
        if hit and (not best or hit.point.y > best) then best = hit.point.y end
    end
    return best
end

function look(dt)
    local x, y = input.mouse()
    if last_x and (x ~= last_x or y ~= last_y) then
        yaw = yaw - (x - last_x) * 0.14
        pitch = pitch - (y - last_y) * 0.14
    end
    last_x, last_y = x, y
    yaw = yaw - input.value("turn") * 110 * dt
    pitch = math.max(-85, math.min(85, pitch + input.value("look") * 80 * dt))
end

-- Turns the player, for tests and cut scenes: 0 looks to the back of the house, and 90 to the west
function face(degrees)
    yaw, pitch = degrees, 0
end

function update(dt)
    look(dt)
    local forward = input.value("forward") - input.value("back")
    local side = input.value("strafe")
    local angle = math.rad(yaw)
    local ahead, right = vec3(-math.sin(angle), 0, -math.cos(angle)), vec3(math.cos(angle), 0, -math.sin(angle))
    local wish = ahead * forward + right * side
    if wish:length() > 1 then wish = wish:normalized() end
    wish = wish * (input.down("run") and RUN or WALK) + shared.walk

    local feet = entity.transform.position.y - CLEAR - HALF
    local floor = ground()
    local up
    if floor then
        fall = 0
        up = math.max(-3.5, math.min(3, (floor - feet) * 14))
    else
        fall = fall - 9.8 * dt
        up = fall
    end
    local v = entity:velocity()
    local now = vec3(v.x, 0, v.z)
    now = now + (wish - now) * math.min(1, dt * 12)
    entity:set_velocity(vec3(now.x, up, now.z))
    entity.transform.rotation = vec3(0, yaw, 0)

    bob = bob + now:length() * dt
    camera.transform.position = vec3(0, 0.5 + 0.012 * math.sin(bob * 7.5) * math.min(1, now:length()), 0)
    camera.transform.rotation = vec3(pitch, 0, 0)
    -- The hand follows the eyes a little later
    lag_yaw = lag_yaw + (yaw - lag_yaw) * math.min(1, dt * 14)
    lag_pitch = lag_pitch + (pitch - lag_pitch) * math.min(1, dt * 14)
    flashlight.transform.rotation = vec3(lag_pitch - pitch, lag_yaw - yaw, 0)
    if input.pressed("flashlight") then
        lit = not lit
        for _, lamp in ipairs(lamps) do lamp[1].light.intensity = lit and lamp[2] or 0 end
    end
end
