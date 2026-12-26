-- Turns the controls of a player, or of the car's own driver, into driving, sound, and dust.

local HALF_WIDTH = 3.0
local MAX_STEER = 34 -- degrees, as in the prefab
local WHEELS = {"wheel_1", "wheel_2", "wheel_3", "wheel_4"}

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function start()
    control = "auto" -- player, auto, or hold
    along, off = 20, 0
    steer, throttle = 0, 0
    gear, boost, rolled = 1, 0, 0
    air = 0
    shared.car = {speed = 0, rpm = 1000, gear = 1, along = along, off = 0, rolled = 0, jump = 0}
end

function set_control(kind) control = kind end

-- Puts the car on the road, standing still.
function place(where)
    along = where
    local position, direction = shared.track.at(where)
    entity.transform.position = position + vec3(0, 0.62, 0)
    entity.transform.rotation = vec3(math.deg(math.asin(clamp(direction.y, -1, 1))),
                                     math.deg(math.atan(-direction.x, -direction.z)), 0)
    entity:set_velocity(vec3(0, 0, 0))
    entity:set_angular_velocity(vec3(0, 0, 0))
    steer, throttle, boost, rolled, air = 0, 0, 0, 0, 0
end

-- A driver who follows the road at the speed that track.lua suggests.
local function own_driver(position, speed, side_speed)
    local ahead = shared.track.at(along + 5 + math.max(speed, 0) * 0.50)
    local to = entity:to_local(ahead)
    local angle = math.deg(math.atan(to.x, -to.z))
    local wanted = shared.track.speed(along + math.max(speed, 0) * 0.12)
    local gas = clamp((wanted - speed) * 0.5, 0, 1)
    local brake = clamp((speed - wanted - 0.8) * 0.35, 0, 1)
    -- Steer into a slide.
    local slide = speed > 4 and math.deg(math.atan(side_speed, speed)) or 0
    return gas, brake, clamp((angle * 1.25 + slide * 0.35) / MAX_STEER, -1, 1), 0
end

local function player(speed, side_speed, dt)
    local gas, brake = math.max(0, input.value("gas")), math.max(0, input.value("brake"))
    local wanted = input.value("steer")
    -- Less at high speed, so that a key press does not throw the car off the road.
    local limit = 1 / (1 + (math.max(speed, 0) / 21) ^ 1.6)
    limit = math.max(limit, 0.16)
    -- The wheels turn into a slide by themselves, as a driver's hands would do.
    local slide = speed > 5 and math.deg(math.atan(side_speed, speed)) or 0
    local help = clamp(slide / MAX_STEER, -1, 1) * 0.75
    local target = clamp(wanted * limit + help, -1, 1)
    local rate = (math.abs(target) < math.abs(steer) and 6.0 or 3.6) * dt
    steer = steer + clamp(target - steer, -rate, rate)
    return gas, brake, steer, input.down("handbrake") and 1 or 0
end

local function sounds(state, gas, speed, slip, grounded, dt)
    local rpm = math.max(state.rpm, 1100)
    local quiet = (shared.game and shared.game.paused) and 0 or (shared.game and shared.game.state == "menu") and 0.45 or 1
    local pitch = clamp(rpm / 4500, 0.22, 2)
    local load, coast, turbo = entity:child("engine_load").audio_source, entity:child("engine_coast").audio_source, entity:child("turbo").audio_source
    load.pitch, coast.pitch = pitch, pitch
    loudness = (loudness or 0) + (gas - (loudness or 0)) * math.min(1, dt * 14)
    load.volume = quiet * (0.05 + 0.55 * loudness) * (0.65 + 0.35 * pitch)
    coast.volume = quiet * (0.38 - 0.24 * loudness)
    local before = boost
    boost = clamp(boost + ((gas > 0.6 and rpm > 2800) and 1.5 or -3.5) * dt, 0, 1)
    turbo.volume, turbo.pitch = quiet * boost * 0.10, 0.6 + boost * 0.35 + pitch * 0.2
    if before > 0.7 and gas < 0.2 and not vented then
        vented = true
        audio.play_once("sounds/blowoff.wav", {group = "effects", volume = 0.5 * quiet, pitch = 0.95 + math.random() * 0.1})
    elseif gas > 0.6 then
        vented = false
    end
    -- Unburned fuel bangs in the exhaust.
    if gas < 0.1 and rpm > 4200 and math.random() < 9 * dt then
        audio.play_once("sounds/pop_" .. math.random(3) .. ".wav", {group = "effects", volume = 0.55 * quiet, pitch = 0.9 + math.random() * 0.3})
        entity:child("flame"):emit(5)
    end
    if state.gear ~= gear and state.gear > 0 then
        audio.play_once("sounds/shift.wav", {group = "effects", volume = 0.5 * quiet})
        gear = state.gear
    end
    local gravel, slide, wind = entity:child("gravel").audio_source, entity:child("slide").audio_source, entity:child("wind").audio_source
    gravel.volume = quiet * grounded * clamp(speed / 30, 0, 1) * 0.55
    gravel.pitch = 0.7 + speed / 50
    slide.volume = quiet * grounded * clamp((slip - 1.5) / 9, 0, 1) * 0.55
    slide.pitch = 0.8 + clamp(slip / 30, 0, 0.5)
    wind.volume = quiet * clamp(speed / 50, 0, 1) ^ 2 * 0.5
end

function on_collision(other, point, speed)
    if speed < 1.8 then return end
    local quiet = shared.game and shared.game.state == "menu" and 0.3 or 1
    local soft = other.name == "land"
    if soft and speed < 4 then
        audio.play_once("sounds/thud.wav", {group = "effects", volume = clamp(speed / 9, 0.1, 0.6) * quiet})
        return
    end
    audio.play_once("sounds/hit.wav", {group = "effects", volume = clamp(speed / 16, 0.12, 1) * quiet, pitch = 0.85 + math.random() * 0.3})
    shared.car.hit = math.max(shared.car.hit or 0, speed)
end

function update(dt)
    local state = entity:vehicle_state()
    if not state then return end
    local vehicle = entity.vehicle
    local position, velocity = entity.world_position, entity:velocity()
    if shared.game.paused then
        held = held or {velocity, entity:angular_velocity(), entity.transform.position, entity.transform.rotation}
        entity.transform.position, entity.transform.rotation = held[3], held[4]
        entity:set_velocity(vec3(0, 0, 0))
        entity:set_angular_velocity(vec3(0, 0, 0))
        sounds(state, 0, 0, 0, 0, dt)
        return
    elseif held then
        entity:set_velocity(held[1])
        entity:set_angular_velocity(held[2])
        velocity, held = held[1], nil
    end
    local speed, side_speed = velocity:dot(entity:forward()), velocity:dot(entity:right())
    along, off = shared.track.nearest(position, along)

    local gas, brake, wheel, handbrake = 0, 0, 0, 0
    if control == "player" then
        gas, brake, wheel, handbrake = player(speed, side_speed, dt)
    elseif control == "auto" then
        gas, brake, wheel = own_driver(position, speed, side_speed)
    else
        gas, brake = control == "ready" and math.max(0, input.value("gas")) or 0, 1
        handbrake = 1
    end
    if control == "player" and brake > 0.05 and speed < 1.2 then
        vehicle.throttle, vehicle.brake = -brake, 0
    elseif control == "ready" or control == "hold" then
        vehicle.throttle, vehicle.brake = 0, 1
    else
        vehicle.throttle, vehicle.brake = gas, brake
    end
    vehicle.steer, vehicle.handbrake = wheel, handbrake

    -- Grass holds less than gravel and slows the car down.
    local rough = math.abs(off) > HALF_WIDTH + 0.9
    local grounded, slip = 0, 0
    for i, info in ipairs(state.wheels) do
        if info.ground then grounded = grounded + 0.25 end
        slip = math.max(slip, info.slip)
        info.entity.wheel.grip = rough and 0.72 or 1
    end
    if rough and grounded > 0 and speed > 6 then
        entity:push(velocity * (-1230 * 0.16 * dt))
    end
    -- Keep the car pointing roughly along its way when it slides far, or it spins on every mistake.
    if grounded > 0.4 and speed > 8 then
        local angle = math.atan(side_speed, speed)
        local turning = entity:angular_velocity().y
        local extra = math.abs(angle) - 0.45
        if extra > 0 and control == "player" then
            entity:spin(vec3(0, (-angle * 3200 - turning * 1500) * math.min(1, extra * 2.5) * dt, 0))
        end
    end
    if grounded == 0 then
        air = air + dt
        -- In the air, turn the nose slowly along the way it flies.
        entity:spin(entity:angular_velocity() * (-900 * dt))
    else
        if air > 0.35 then shared.car.jump = air end
        air = 0
    end
    rolled = entity:up().y < 0.35 and rolled + dt or 0

    -- Dust from the wheels that touch the ground.
    local dusty = clamp((math.abs(speed) - 3) / 22, 0, 1)
    for i, name in ipairs({"dust_left", "dust_right"}) do
        local particles = entity:child(name).particles
        local touching = state.wheels[i + 2] and state.wheels[i + 2].ground ~= nil
        particles.emitting = touching and (dusty > 0 or slip > 3)
        particles.rate = 9 + 34 * dusty + clamp(slip, 0, 10) * 2
        particles.opacity = (rough and 0.10 or 0.34) * clamp(0.35 + dusty + slip * 0.05, 0, 1)
        local chips = entity:child(name .. "_stones").particles
        chips.emitting = touching and slip > 3 and speed > 1
        chips.rate = clamp(slip * 7, 0, 90)
    end

    sounds(state, control == "ready" and gas * 0.6 or gas, math.abs(speed), slip, grounded, dt)
    if control == "ready" then
        -- Hold the engine at high turns before the start.
        revs = (revs or 1100) + ((1100 + gas * 4200) - (revs or 1100)) * math.min(1, dt * 7)
    else
        revs = math.max(state.rpm, 1000)
    end
    local car = shared.car
    -- Between two gears the box is in neutral for a moment, which nobody wants to read.
    local shown = state.gear == 0 and math.abs(speed) > 2 and gear or state.gear
    car.speed, car.rpm, car.gear, car.along, car.off = speed, revs, shown, along, off
    car.rolled, car.air, car.slip, car.gas, car.brake = rolled, air, slip, gas, brake
end
