-- The camera is a slow film along the stream, from the spring down to the pond. Whoever presses a key to walk takes over from there.
WALK, RUN = 1.35, 2.7
EYES = 1.62   -- above the ground
CLEAR = 0.40  -- from the feet to the lowest point of the body, so that stones and roots do not stop it
HALF = 0.60

-- Where the camera goes from and to, what it looks at, for how many seconds, its angle, and its lens
SHOTS = {
    {from = {0.95, 3.30, -3.75}, to = {0.55, 3.00, -3.45}, at = {-0.10, 2.45, -5.95}, till = {-0.30, 2.15, -5.10}, long = 11, fov = 45, f = 5.6},
    {from = {0.55, 2.10, -0.10}, to = {0.10, 1.95, -0.45}, at = {-0.36, 1.32, -2.3}, till = {-0.36, 1.30, -2.3}, long = 11, fov = 44, f = 5.6},
    {from = {1.05, 1.22, 3.05}, to = {0.35, 1.10, 2.95}, at = {0.15, 0.72, 1.2}, till = {0.12, 0.85, 0.2}, long = 11, fov = 46, f = 5.6},
    {from = {-0.80, 2.02, -0.85}, to = {-0.72, 1.92, -1.25}, at = {-1.45, 1.62, -1.75}, till = {-1.35, 1.60, -2.15}, long = 9, fov = 38, f = 4},
    {from = {2.0, 1.65, 6.6}, to = {2.7, 1.50, 5.7}, at = {4.0, 1.30, 0.0}, till = {4.3, 1.35, 0.0}, long = 13, fov = 46, f = 0},
    {from = {0.35, 2.30, -0.25}, to = {-0.10, 2.45, -0.45}, at = {-1.4, 2.75, -1.8}, till = {-1.4, 2.85, -1.8}, long = 9, fov = 42, f = 4},
    {from = {1.9, 1.72, 9.5}, to = {0.7, 1.62, 8.5}, at = {1.0, 1.0, 0.8}, till = {0.7, 1.0, 0.0}, long = 16, fov = 50, f = 0},
}

local function vec(p) return vec3(p[1], p[2], p[3]) end

function start()
    walker, words, spring = world.find("walker"), world.find("words"), world.find("spring")
    flow = spring.fluid_source.flow
    yaw, pitch, fall, bob, told = -20, -2, 0, 0, 0
    shot, clock = 1, 0
    shared.walking = false
    show(0)
end

-- One of the shots, some seconds after its start
function show(seconds)
    local s = SHOTS[shot]
    local t = seconds / s.long
    t = t - 0.09 * math.sin(2 * math.pi * t)  -- starts and stops softly
    local place = vec(s.from) + (vec(s.to) - vec(s.from)) * t
    local target = vec(s.at) + (vec(s.till) - vec(s.at)) * t
    entity.transform.position = place
    entity:look_at(target)
    entity.camera.fov, entity.camera.f_stop, entity.camera.focus = s.fov, s.f, (target - place):length()
end

function film(dt)
    clock = clock + dt
    if clock >= SHOTS[shot].long then
        shot, clock = shot % #SHOTS + 1, 0
        world.cut()
    end
    show(clock)
end

-- For tests, and to look at one shot
function go(n)
    shared.walking, shot, clock = false, n, 0
    show(0)
    world.cut()
end

function ground(p)
    local best
    for _, o in ipairs({{0, 0}, {0.14, 0}, {-0.14, 0}, {0, 0.14}, {0, -0.14}}) do
        local hit = physics.raycast(p + vec3(o[1], 0, o[2]), vec3(0, -1, 0), CLEAR + HALF + 0.4, walker)
        if hit and (not best or hit.point.y > best) then best = hit.point.y end
    end
    return best
end

function walk(dt)
    yaw = yaw - input.value("look_x") * 110 * dt
    pitch = math.max(-80, math.min(80, pitch + input.value("look_y") * 80 * dt))
    local a = math.rad(yaw)
    local wish = vec3(-math.sin(a), 0, -math.cos(a)) * input.value("ahead") + vec3(math.cos(a), 0, -math.sin(a)) * input.value("side")
    if wish:length() > 1 then wish = wish:normalized() end
    wish = wish * (input.down("fast") and RUN or WALK)

    local p, v = walker.transform.position, walker:velocity()
    -- The land ends behind the trees, so the way there gets slower until it stops
    local far = math.sqrt(p.x * p.x + (p.z + 2) * (p.z + 2))
    if far > 19 then
        local out = vec3(p.x, 0, p.z + 2) * (1 / far)
        local away = wish:dot(out)
        if away > 0 then wish = wish - out * away * math.min(1, (far - 19) / 2) end
        wish = wish - out * math.max(0, far - 21) * 2
    end
    local feet, floor = p.y - CLEAR - HALF, ground(p)
    local up
    if floor then
        fall = 0
        up = math.max(-3, math.min(2.5, (floor - feet) * 12))
    else
        fall = fall - 9.8 * dt
        up = fall
    end
    local now = vec3(v.x, 0, v.z)
    now = now + (wish - now) * math.min(1, dt * 9)
    walker:set_velocity(vec3(now.x, up, now.z))
    bob = bob + now:length() * dt
    entity.transform.position = vec3(p.x, p.y - CLEAR - HALF + EYES + 0.014 * math.sin(bob * 7) * math.min(1, now:length()), p.z)
    entity.transform.rotation = vec3(pitch, yaw, 0)
end

function update(dt)
    -- The pools are dry at first, so more water comes until they are full. The hollow trunk cannot carry that much for
    -- long, or water piles up behind it.
    spring.fluid_source.flow = time.seconds < 10 and flow * 2.8 or flow

    local x, y = input.mouse()
    local dx, dy = 0, 0
    if last_x then dx, dy = x - last_x, y - last_y end
    last_x, last_y = x, y
    if not shared.walking and (math.abs(input.value("ahead")) > 0.3 or math.abs(input.value("side")) > 0.3) then
        shared.walking, told = true, time.seconds
        entity.camera.fov, entity.camera.f_stop = 62, 0
        world.cut()
    elseif shared.walking and input.pressed("film") then
        walker:set_velocity(vec3(0, 0, 0))
        go(shot)
    end
    if shared.walking then
        yaw = yaw - dx * 0.12
        pitch = math.max(-80, math.min(80, pitch - dy * 0.12))
        walk(dt)
    else
        film(dt)
    end
    -- The words come and go softly, once at the start and once when somebody begins to walk
    local t = time.seconds - told
    words.text.opacity = math.max(0, math.min(1, t - 2, (9 - t) / 2)) * 0.75
end
