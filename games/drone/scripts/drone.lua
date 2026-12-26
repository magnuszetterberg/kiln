-- Flies the drone. Two ways to steer:
--   easy: the sticks choose a speed, and the drone leans by itself to reach it, like a camera drone
--   acro: the sticks choose how fast it turns, and the throttle how hard the motors push
-- Both end in the same physics: a push along its own up direction, gravity, and drag.

local GRAVITY = 9.81
local UP = vec3(0, 1, 0)
local CRASH_SPEED = 7
local BORDER = 2850
local CEILING = 500

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function start()
    state = "ready" -- ready, flying, crashed
    acro = saved.get("acro") == true
    heading = entity.transform.rotation.y
    battery = 1
    thrust = 0
    spin = 0
    wait = 0
    trail = {}
    turn = vec3(0, 0, 0)
    shared.drone = {speed = 0, crashes = 0}
end

-- Places it somewhere, standing still. Air: whether it starts with running motors.
function place(position, yaw, air)
    entity.transform.position = position
    entity.transform.rotation = vec3(0, yaw, 0)
    entity:set_velocity(vec3(0, 0, 0))
    entity:set_angular_velocity(vec3(0, 0, 0))
    entity:child("smoke").particles.emitting = false
    heading = yaw
    turn = vec3(0, 0, 0)
    trail = {}
    wet = false
    state = air and "flying" or "ready"
end

function flying() return state == "flying" end

function set_acro(on)
    acro = on
    saved.set("acro", on)
end

function toggle_mode()
    set_acro(not acro)
    return acro
end

function is_acro() return acro end

function get_heading() return heading end

function recharge() battery = 1 end

function crash(point)
    if state == "crashed" then return end
    state = "crashed"
    wait = 1.7
    wet = false
    shared.drone.crashes = shared.drone.crashes + 1
    entity:child("sparks"):emit(50)
    entity:child("smoke").particles.emitting = true
    audio.play_once("sounds/crash.wav", {group = "effects"})
    entity:set_angular_velocity(vec3(math.random() - 0.5, math.random() - 0.5, math.random() - 0.5) * 30)
end

local function splash()
    if state ~= "crashed" then shared.drone.crashes = shared.drone.crashes + 1 end
    state = "crashed"
    wet = true
    wait = 1.3
    entity:child("spray"):emit(45)
    audio.play_once("sounds/splash.wav", {group = "effects"})
end

function on_collision(other, point, speed)
    if state ~= "flying" then return end
    if speed > CRASH_SPEED then
        crash(point)
    elseif speed > 1.5 then
        entity:child("sparks"):emit(6)
        audio.play_once("sounds/crash.wav", {group = "effects", volume = speed * 0.03, pitch = 1.7})
    end
end

-- Where to continue after a crash: the last gate of a race, or a place from a few seconds ago.
local function respawn()
    local game = shared.game
    if game and game.state == "race" and game.checkpoint then
        place(game.checkpoint, game.checkpoint_yaw, true)
    elseif trail[1] then
        place(trail[1].position + vec3(0, 2, 0), trail[1].yaw, true)
    else
        place(shared.game.pad, shared.game.pad_yaw, false)
    end
end

local function turn_props(dt)
    -- The propellers blur into disks once they spin fast.
    local target = state == "crashed" and 0 or state == "ready" and 0.25 or 1
    spin = spin + (target - spin) * math.min(1, dt * 4)
    for i = 1, 4 do
        local prop, blur = entity:child("prop_" .. i), entity:child("blur_" .. i)
        local way = (i == 1 or i == 4) and 1 or -1
        prop.transform.rotation = vec3(0, prop.transform.rotation.y + way * spin * 47 * 60 * dt, 0)
        blur.mesh.max_distance = spin > 0.5 and not shared.camera.on_board and 60 or 0.001
    end
end

local function sound(speed)
    local pull = state == "flying" and thrust / GRAVITY or 0
    local motor, wind = entity:child("motor").audio_source, entity:child("wind").audio_source
    local loud = shared.game and shared.game.paused and 0 or 1
    motor.volume = loud * spin * clamp(0.16 + 0.11 * pull, 0, 0.55)
    motor.pitch = clamp(0.35 + spin * (0.35 + 0.3 * math.sqrt(math.max(pull, 0))), 0.3, 1.9)
    wind.volume = loud * clamp((speed / 40) ^ 2, 0, 1) * 0.7
    wind.pitch = 0.8 + speed / 60
end

local function easy(velocity, dt, throttle, yaw, pitch, roll)
    heading = (heading - yaw * 125 * dt) % 360
    local a = math.rad(heading)
    local ahead, side = vec3(-math.sin(a), 0, -math.cos(a)), vec3(math.cos(a), 0, -math.sin(a))
    local wanted = ahead * (pitch * 31) + side * (roll * 22)
    local level = vec3(velocity.x, 0, velocity.z)
    local change = (wanted - level) * 1.7
    if change:length() > 15 then change = change:normalized() * 15 end
    local climb = throttle * (throttle > 0 and 13 or 11)
    if battery <= 0 then climb = -2.5 end
    local lift = clamp((climb - velocity.y) * 4, -9, 22)
    -- What the motors have to do so that gravity, drag, and their push add up to the change.
    local push = change + vec3(0, lift + GRAVITY, 0) + velocity * (0.06 + 0.012 * velocity:length())
    local up = push:normalized()
    if up.y < 0.5 then
        local flat = vec3(up.x, 0, up.z):normalized()
        up = flat * 0.866 + UP * 0.5
    end
    local right = ahead:cross(up):normalized()
    local forward = up:cross(right)
    local error = entity:up():cross(up) + entity:forward():cross(forward) + entity:right():cross(right)
    turn = turn + (error * 5.5 - turn) * math.min(1, dt * 22)
    if turn:length() > 12 then turn = turn:normalized() * 12 end
    return clamp(push:dot(entity:up()), 0, 45)
end

local function manual(velocity, dt, throttle, yaw, pitch, roll)
    local function curve(value) return value * (0.35 + 0.65 * math.abs(value)) end
    local wanted = entity:right() * (-curve(pitch) * 7.5) + entity:forward() * (curve(roll) * 9)
        + entity:up() * (-curve(yaw) * 4.5)
    turn = turn + (wanted - turn) * math.min(1, dt * 16)
    local ahead = entity:forward()
    if math.abs(ahead.y) < 0.95 then heading = math.deg(math.atan(-ahead.x, -ahead.z)) % 360 end
    if battery <= 0 then return GRAVITY * 0.7 end
    if throttle < 0 then return GRAVITY * (1 + throttle) end
    return GRAVITY * (1 + throttle * 3.4)
end

function update(dt)
    local game = shared.game
    local velocity = entity:velocity()
    if game.paused then
        held = held or {velocity, entity:angular_velocity()}
        entity:set_velocity(vec3(0, 0, 0))
        entity:set_angular_velocity(vec3(0, 0, 0))
        sound(0)
        return
    elseif held then
        velocity = held[1]
        entity:set_angular_velocity(held[2])
        held = nil
    end
    turn_props(dt)

    local position = entity.world_position
    local speed = velocity:length()
    shared.drone.speed, shared.drone.climb = speed, velocity.y
    shared.drone.heading, shared.drone.battery = -heading % 360, battery
    shared.drone.thrust, shared.drone.state = thrust / GRAVITY, state

    if state == "crashed" then
        thrust = 0
        local drag = position.y < 0 and 5 or 0.1
        local fall = position.y < 0 and -2 or -GRAVITY
        entity:set_velocity(velocity * (1 - drag * dt) + vec3(0, fall * dt, 0))
        if position.y < 0 and not wet then splash() end
        wait = wait - dt
        if wait <= 0 then respawn() end
        sound(0)
        return
    end

    local throttle, yaw = input.value("throttle"), input.value("yaw")
    local pitch, roll = input.value("pitch"), input.value("roll")
    if not game.controls then throttle, yaw, pitch, roll = 0, 0, 0, 0 end

    if state == "ready" then
        thrust = 0
        entity:set_velocity(vec3(0, math.min(velocity.y, 0) - GRAVITY * dt, 0))
        if throttle > 0.1 then
            state = "flying"
        end
        sound(0)
        return
    end

    thrust = (acro and manual or easy)(velocity, dt, throttle, yaw, pitch, roll)
    battery = clamp(battery - dt * (0.4 + 0.6 * thrust / GRAVITY) / 600, 0, 1)
    if game.state == "race" then battery = math.max(battery, 0.3) end
    local drag = velocity * (0.06 + 0.012 * speed)
    local gust = vec3(math.sin(time.seconds * 1.3), math.sin(time.seconds * 2.1) * 0.4, math.sin(time.seconds * 0.9)) * 0.35
    local change = entity:up() * thrust - vec3(0, GRAVITY, 0) - drag + gust
    -- A soft wall at the end of the map.
    if math.abs(position.x) > BORDER then change = change - vec3(position.x > 0 and 40 or -40, 0, 0) end
    if math.abs(position.z) > BORDER then change = change - vec3(0, 0, position.z > 0 and 40 or -40) end
    if position.y > CEILING then change = change - vec3(0, 25, 0) end
    entity:set_velocity(velocity + change * dt)
    entity:set_angular_velocity(turn)

    if position.y < 0.12 and not physics.raycast(position + vec3(0, 0.5, 0), vec3(0, -1, 0), 1.5, entity) then
        splash()
    end
    if time.tick % 30 == 0 then
        table.insert(trail, {position = position, yaw = heading})
        if #trail > 7 then table.remove(trail, 1) end
    end
    sound(speed)
end
