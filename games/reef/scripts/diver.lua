-- The diver: a slow, guided swim around the reef that dives down to its sights. Whoever moves the mouse or swims takes over at
-- any time, and some time after the last touch, the tour goes on from there. Breath moves the body, the sound, and the bubbles.
TOUR_SPEED = 0.42         -- meters per second between sights
SWIM_SPEED = 1.1
PATIENCE = 14             -- seconds without a touch until the tour goes on
LOWEST, HIGHEST = 0.55, -0.9

local IN, HOLD, OUT, REST = 2.7, 0.5, 4.3, 1.5

local function radius(a) return 21 + 4.0 * math.sin(2 * a + 0.5) + 2.2 * math.sin(3 * a + 2.0) + 0.8 * math.sin(5 * a) end
local function place(a)
    local r = radius(a)
    return vec3(r * math.cos(a), -7.3 + 1.0 * math.sin(2 * a + 1.0) + 0.6 * math.sin(5 * a + 0.3), r * math.sin(a))
end
local function turned(a) return (a + 180) % 360 - 180 end
local function smooth(t)
    t = math.max(0, math.min(1, t))
    return t * t * (3 - 2 * t)
end
local function apart(a, b) return (a - b + math.pi) % (2 * math.pi) - math.pi end

function start()
    at = START or 0
    body = place(at)
    speed, yaw, pitch, roll = vec3(0, 0, 0), nil, 0, 0
    yaw_speed, pitch_speed = 0, 0
    idle, own_way = 999, 0      -- own_way goes from 0, the tour, to 1, the player
    breath, part = 0, 0
    mouse_x, mouse_y = nil, nil
    dive = 0
    entity.transform.position = body
end

-- How close the tour is to a sight: how far down it dives, and how much it looks at it
local function sights()
    local near, down, look = nil, 0, 0
    for _, s in ipairs(shared.sights or {}) do
        local gap = math.abs(apart(at, s.at))
        local d, l = 1 - smooth((gap - 0.035) / 0.17), 1 - smooth((gap - 0.09) / 0.17)
        if l > look then near, down, look = s, d, l end
    end
    return near, down, look
end

local function breathe(dt)
    breath = breath + dt
    if part == 0 then
        part = 1
        audio.play_once("sounds/in_" .. math.random(3) .. ".ogg", {volume = 0.55, pitch = 0.96 + 0.08 * math.random(), group = "diver"})
    elseif part == 1 and breath > IN + HOLD then
        part = 2
        audio.play_once("sounds/out_" .. math.random(3) .. ".ogg", {volume = 0.75, pitch = 0.94 + 0.10 * math.random(), group = "diver"})
    elseif part == 2 and breath > IN + HOLD + OUT + REST then
        breath, part = breath - (IN + HOLD + OUT + REST), 0
    end
    local out = (breath - IN - HOLD) / OUT
    local bubbles = part == 2 and out < 0.8 and (1 - out) ^ 1.3 or 0
    for _, name in ipairs({"bubbles_left", "bubbles_right"}) do
        local e = world.find(name)
        if e then e.particles.rate = 46 * bubbles end
    end
    -- Full lungs lift the diver, a moment later
    return math.sin(2 * math.pi * (breath - 1.3) / (IN + HOLD + OUT + REST))
end

function update(dt)
    local now = time.seconds
    local lift = breathe(dt)
    if held then  -- stands still for pictures
        entity.transform.position = held[1]
        entity:look_at(held[2])
        shared.eye = held[1]
        return
    end

    -- What the player does
    local x, y = input.mouse()
    local mx, my = x - (mouse_x or x), y - (mouse_y or y)
    mouse_x, mouse_y = x, y
    local side, ahead, up = input.value("side"), input.value("ahead"), input.value("rise")
    local sx, sy = input.value("look_x"), input.value("look_y")
    mx, my = mx + sx * 700 * dt, my - sy * 500 * dt
    local swims = math.abs(side) + math.abs(ahead) + math.abs(up) > 0.15
    if swims or math.abs(mx) + math.abs(my) > 0.3 then idle = 0 else idle = idle + dt end
    local back = idle > PATIENCE
    if idle == 0 then own_way = math.min(1, own_way + dt * 3) elseif back then own_way = math.max(0, own_way - dt * 0.22) end
    if back and not touring then  -- goes on with the tour where the diver is
        at = math.atan(body.z, body.x)
        touring = true
    elseif idle == 0 then
        touring = false
    end

    -- The tour
    local near, down, look = sights()
    local goal = place(at)
    local ahead_ = place(at + 0.16)
    local gaze = ahead_ - body + vec3(0, 0.25 + 0.35 * math.sin(now * 0.11), 0)
    if near then
        local s = near.position
        local from = place(near.at) - s
        from = vec3(from.x, 0, from.z):normalized()
        -- Drifts past it while it looks at it
        local along = vec3(-from.z, 0, from.x) * (apart(at, near.at) * 9)
        goal = goal + (s + from * near.far + along + vec3(0, near.above, 0) - goal) * down
        gaze = gaze:normalized() * (1 - look) + (s + vec3(0, near.height or 0.15, 0) - body):normalized() * look
    end
    if own_way < 0.5 then at = (at + dt * TOUR_SPEED * (1 - 0.80 * down) * (1 - own_way) / radius(at)) % (2 * math.pi) end

    -- Turning is slow and round, as with a heavy body in water
    if not yaw then
        yaw = math.deg(math.atan(-gaze.x, -gaze.z))
        for _ = 1, 3 do body = goal end
    end
    local flat = math.sqrt(gaze.x ^ 2 + gaze.z ^ 2)
    local wish_yaw = math.deg(math.atan(-gaze.x, -gaze.z)) + (1 - look) * (17 * math.sin(now * 0.13) + 9 * math.sin(now * 0.31 + 1))
    local wish_pitch = math.deg(math.atan(gaze.y, flat)) + (1 - look) * 5 * math.sin(now * 0.17 + 2)
    local lead = 1 - own_way
    yaw_speed = yaw_speed + (turned(wish_yaw - yaw) * 0.55 * lead - yaw_speed) * math.min(1, 1.6 * dt)
    pitch_speed = pitch_speed + ((wish_pitch - pitch) * 0.55 * lead - pitch_speed) * math.min(1, 1.6 * dt)
    yaw = yaw + math.max(-24, math.min(24, yaw_speed)) * dt - mx * 0.055
    pitch = math.max(-84, math.min(84, pitch + math.max(-16, math.min(16, pitch_speed)) * dt - my * 0.055))

    local r, p = math.rad(yaw), math.rad(pitch)
    local front = vec3(-math.sin(r) * math.cos(p), math.sin(p), -math.cos(r) * math.cos(p))
    local right = vec3(math.cos(r), 0, -math.sin(r))
    local wanted = (front * ahead + right * side + vec3(0, 1, 0) * up)
    if wanted:length() > 1 then wanted = wanted:normalized() end
    -- Legs push in long strokes
    wanted = wanted * (SWIM_SPEED * (0.86 + 0.22 * math.sin(now * 2.1)))
    local to_goal = (goal - body) * 0.75
    if to_goal:length() > 0.9 then to_goal = to_goal:normalized() * 0.9 end
    speed = speed + (wanted * own_way + to_goal * lead - speed) * math.min(1, 1.5 * dt)
    body = body + speed * dt

    -- Not into the ground, out of the water, or away from the reef
    -- From the body, because above it may be the ceiling of an arch
    local ground = physics.raycast(vec3(body.x, body.y + 0.2, body.z), vec3(0, -1, 0), 12) or physics.raycast(vec3(body.x, -0.5, body.z), vec3(0, -1, 0), 12)
    if ground and body.y < ground.point.y + LOWEST then body = vec3(body.x, body.y + (ground.point.y + LOWEST - body.y) * math.min(1, 5 * dt), body.z) end
    if body.y > HIGHEST then body = vec3(body.x, body.y + (HIGHEST - body.y) * math.min(1, 5 * dt), body.z) end
    local out = math.sqrt(body.x ^ 2 + body.z ^ 2)
    if out > 40 then body = vec3(body.x * 40 / out, body.y, body.z * 40 / out) end

    roll = roll + (math.max(-5, math.min(5, -yaw_speed * 0.14 - mx * 0.05)) + 0.8 * math.sin(now * 0.37) - roll) * math.min(1, 1.2 * dt)
    local sway = vec3(0.035 * math.sin(now * 0.29), 0.045 * lift + 0.02 * math.sin(now * 0.41), 0.035 * math.cos(now * 0.23))
    entity.transform.position = body + sway
    entity.transform.rotation = vec3(pitch + 0.5 * lift, yaw, roll)
    shared.eye = body + sway
    shared.tour = {at = at, near = near and near.name, down = down, own_way = own_way}
end

-- For pictures and tests: a place of the tour, or a fixed look
function go(a)
    held, at, yaw = nil, a, nil
    body, speed = place(a), vec3(0, 0, 0)
    world.cut()
end
function look(from, to)
    held = {from, to}
    world.cut()
end
