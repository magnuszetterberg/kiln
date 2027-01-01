-- Outside of the base, one of three dances, and the first one films it. Then they notice that somebody on the Earth is looking.
-- At the end of the film, the same three walk up along the stream in the woods.
-- Everything follows from shared.watched and shared.visited, the seconds since the eye came to the telescope, so that it is the same each time.
--
-- A pose says where the hips, the chest, the head, the hands, and the feet are, in meters and degrees from the place where
-- somebody stands: X is to the right, and -Z to the front. Knees and elbows follow from that, so feet never slide.
local function clamp(x, a, b) return math.max(a, math.min(b, x)) end
local function ease(u) u = clamp(u, 0, 1) return u * u * (3 - 2 * u) end
local function wave(x) return math.sin(x * 2 * math.pi) end

local GROUND, THIGH, SHIN, ARM, FOREARM = -0.15, 0.50, 0.50, 0.33, 0.32
ROBOT, TURN, TWERK, CAUGHT = 8.6, 13.3, 13.9, 17.9 -- when each part starts, in seconds
BEAT = 0.44 -- seconds

-- Turns first by the roll, then the pitch, and then the yaw, which is how one thinks of a body
local function spin(v, turn)
    local x, y, z = v.x, v.y, v.z
    local a = math.rad(turn.z)
    x, y = x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)
    a = math.rad(turn.x)
    y, z = y * math.cos(a) - z * math.sin(a), y * math.sin(a) + z * math.cos(a)
    a = math.rad(turn.y)
    return vec3(x * math.cos(a) + z * math.sin(a), y, z * math.cos(a) - x * math.sin(a))
end

-- Kiln turns around X, then Y, then Z. These are its degrees for a part whose right, top, and back should be there
local function degrees(right, top, back)
    local y, z = math.atan(-right.z, math.sqrt(right.x ^ 2 + right.y ^ 2)), math.atan(right.y, right.x)
    local x = math.atan(math.sin(z) * back.x - math.cos(z) * back.y, math.cos(z) * top.y - math.sin(z) * top.x)
    return vec3(math.deg(x), math.deg(y), math.deg(z))
end

local function turned(turn)
    return degrees(spin(vec3(1, 0, 0), turn), spin(vec3(0, 1, 0), turn), spin(vec3(0, 0, 1), turn))
end

-- Along a direction, with the top of the mesh toward `up`
local function aim(part, from, way, up)
    way = way:normalized()
    local right = way:cross(up):normalized()
    part.position, part.rotation = from, degrees(right, right:cross(way), vec3(0, 0, 0) - way)
end

-- Where the knee or the elbow is, and how far the foot or the hand can reach
local function joint(from, to, first, second, pole)
    local way = to - from
    local far = clamp(way:length(), 0.08, first + second - 0.004)
    way = way:normalized()
    local along = (first * first - second * second + far * far) / (2 * far)
    local side = pole - way * pole:dot(way)
    side = side:length() > 1e-4 and side:normalized() or vec3(0, 0, -1)
    return from + way * along + side * math.sqrt(math.max(0, first * first - along * along)), from + way * far
end

local function shoulder(p, side)
    local waist = p.hips + spin(vec3(0, 0.10, 0), p.hips_turn)
    return waist + spin(vec3(0.165 * side, 0.315, 0), p.chest), waist
end

-- A hand from the directions of both halves of its arm, as seen from the chest. X is outward
local function arm(p, side, upper, lower)
    local from = shoulder(p, side)
    local elbow = from + spin(vec3(upper.x * side, upper.y, upper.z):normalized(), p.chest) * ARM
    return {hand = elbow + spin(vec3(lower.x * side, lower.y, lower.z):normalized(), p.chest) * FOREARM, elbow = elbow - from}
end

local function mix(a, b, u)
    if type(a) ~= "table" then return a + (b - a) * u end
    local out = {}
    for key, value in pairs(a) do out[key] = mix(value, b[key], u) end
    return out
end

local function stand()
    return {at = vec3(0, 0, 0), yaw = 0, hips = vec3(0, 1.04, 0), hips_turn = vec3(0, 0, 0), chest = vec3(0, 0, 0), head = vec3(0, 0, 0),
            left = {foot = vec3(-0.11, 0, 0), toes = 8}, right = {foot = vec3(0.11, 0, 0), toes = -8}}
end

local function hang(p)
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        local a = arm(p, side, vec3(0.16, -1, 0.05), vec3(0.06, -1, -0.28))
        p[name].hand, p[name].elbow = a.hand, a.elbow
    end
    return p
end

local function show(i, p)
    local function part(name) return world.find(entity.name .. "/alien_" .. i .. name).transform end
    part("").position, part("").rotation = vec3(p.at.x, (p.ground or GROUND) + p.at.y, p.at.z), vec3(0, p.yaw, 0)
    local _, waist = shoulder(p, 1)
    part("_pelvis").position, part("_pelvis").rotation = p.hips, turned(p.hips_turn)
    part("_chest").position, part("_chest").rotation = waist, turned(p.chest)
    part("_head").position, part("_head").rotation = waist + spin(vec3(0, 0.47, 0), p.chest), turned(p.head)
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        local one, end_ = p[name], "_" .. name
        local hip, ankle = p.hips + spin(vec3(0.088 * side, -0.015, 0), p.hips_turn), one.foot + vec3(0, 0.07, 0)
        local toes = spin(vec3(0, 0, -1), vec3(0, one.toes, 0))
        local knee, foot = joint(hip, ankle, THIGH, SHIN, toes)
        aim(part("_thigh" .. end_), hip, knee - hip, toes)
        aim(part("_shin" .. end_), knee, foot - knee, toes)
        aim(part("_foot" .. end_), foot, toes, vec3(0, 1, 0))
        local from = shoulder(p, side)
        local goal = one.on_knee and knee + vec3(0.02 * side, 0.055, 0.02) or one.hand
        local elbow, hand = joint(from, goal, ARM, FOREARM, one.elbow)
        local front = spin(vec3(0, 0, -1), p.chest)
        aim(part("_arm" .. end_), from, elbow - from, front)
        aim(part("_forearm" .. end_), elbow, hand - elbow, front)
        aim(part("_hand" .. end_), hand, one.palm or hand - elbow, one.back or front)
    end
end

-- --- The robot ---------------------------------------------------------------------------------------------------------
-- Each beat, one part after the other snaps to its next place: first the head, then the chest, then the arms. In between,
-- nothing moves at all. Directions of the arms are as in `arm`.
local OUT, UP, DOWN, AHEAD = vec3(1, 0, 0), vec3(0.05, 1, -0.05), vec3(0.05, -1, -0.05), vec3(0, 0.02, -1)
local SIDE = vec3(0.22, -1, 0.05)
local MOVES = {
    {head = 0, chest = 0, left = {OUT, UP}, right = {OUT, DOWN}},
    {head = 0, chest = 0, left = {OUT, DOWN}, right = {OUT, UP}},
    {head = 50, chest = 0, left = {OUT, UP}, right = {OUT, DOWN}},
    {head = 50, chest = 42, left = {SIDE, AHEAD}, right = {SIDE, AHEAD}, lift = -1},
    {head = -50, chest = -42, left = {SIDE, UP}, right = {SIDE, AHEAD}, lift = 1},
    {head = 42, chest = 42, left = {SIDE, AHEAD}, right = {SIDE, UP}, lift = -1},
    {head = 0, chest = 0, bow = 38, left = {OUT, DOWN}, right = {OUT, DOWN}, loose = true},
    {head = 0, chest = 0, bow = 19, left = {OUT, DOWN}, right = {OUT, DOWN}, loose = true},
    {head = -45, chest = 0, left = {OUT, AHEAD}, right = {SIDE, AHEAD}},
    {head = 45, chest = 0, left = {SIDE, AHEAD}, right = {OUT, AHEAD}},
}
local function robot(s)
    local beat = math.max(0, (s - ROBOT) / BEAT)
    local n = math.floor(beat)
    local u = beat - n
    local a, b = MOVES[n % #MOVES + 1], MOVES[(n + 1) % #MOVES + 1]
    -- A fast, even move that stops hard. Then the motor lets it shake
    local function snap(from, long)
        local v = clamp((u - from) / long, 0, 1)
        local after = math.max(0, u - from - long)
        return v + (after > 0 and 0.07 * math.exp(-after * 13) * math.sin(after * 70) or 0)
    end
    local head, chest, arms = snap(0.0, 0.16), snap(0.10, 0.20), snap(0.16, 0.26)
    local p = stand()
    local bow = mix(a.bow or 0, b.bow or 0, chest)
    p.hips = vec3(0, 1.03, 0.10 * bow / 38)
    p.hips_turn = vec3(-0.35 * bow, 0, 0)
    p.chest = vec3(-bow, mix(a.chest, b.chest, chest), 0)
    p.head = vec3(-0.6 * bow, mix(a.head, b.head, head), 0)
    if b.lift then
        -- Stiff steps on the spot
        local one = b.lift < 0 and p.left or p.right
        one.foot = one.foot + vec3(0, 0.15 * math.sin(math.pi * clamp(u / 0.6, 0, 1)), -0.03)
    end
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        local function way(k)
            local from, to = a[name][k], b[name][k]
            local turned = from:dot(to) / (from:length() * to:length())
            -- From up to down, it goes to the front and not through the chest
            return mix(from, to, arms) + vec3(0, 0, -1) * (turned < -0.5 and 0.9 * math.sin(math.pi * clamp(arms, 0, 1)) or 0)
        end
        local lower = way(2)
        if b.loose then
            -- Elbows stay up, and what hangs below them swings as if nobody were in it
            local swing = 1.0 * math.exp(-u * 1.6) * math.sin(u * 11 + side) * side
            lower = lower + vec3(swing, 0, 0.15 * swing)
        end
        local one = arm(p, side, way(1), lower)
        p[name].hand, p[name].elbow = one.hand, one.elbow
    end
    return p
end

-- --- The twerk ---------------------------------------------------------------------------------------------------------
-- How many times the hips have gone up and down: first once with each beat, then twice, and low above the ground at the end
local function bounces(s)
    local t, b = s - TWERK, BEAT
    return math.min(t, 4 * b) / b + clamp(t - 4 * b, 0, 3 * b) / b * 2 + math.max(0, t - 7 * b) / b * 1.5
end
local function twerk(s)
    local n = bounces(s)
    local quick, low = ease((s - TWERK - 3.8 * BEAT) / 0.25) * (1 - ease((s - TWERK - 6.8 * BEAT) / 0.3)), ease((s - TWERK - 6.6 * BEAT) / 0.6)
    -- Out and up is quick, and back is softer
    local out = 0.5 + 0.5 * math.sin(2 * math.pi * n + 0.55 * math.sin(2 * math.pi * n))
    local p = stand()
    p.left.foot, p.left.toes, p.right.foot, p.right.toes = vec3(-0.27, 0, 0), 30, vec3(0.27, 0, 0), -30
    local deep = 1 - 0.25 * quick
    p.hips = vec3(0.06 * wave(n / 4) * (1 + low), 0.64 - 0.08 * low + 0.17 * out * deep, 0.17 + 0.10 * out)
    p.hips_turn = vec3(18 - 80 * out * deep, 7 * wave(n / 4), 13 * wave(n / 2) * (0.3 + 0.7 * quick))
    -- The back leans against it, so that the shoulders stay where they are
    p.chest = vec3(-44 - 8 * low - 24 * out * deep, -4 * wave(n / 4), -5 * wave(n / 2) * quick)
    -- Over its shoulder, it checks that this is filmed
    local back = ease((s - TWERK - 1.2 * BEAT) / 0.4) * (1 - ease((s - TWERK - 4.2 * BEAT) / 0.4)) + ease((s - TWERK - 7 * BEAT) / 0.4)
    p.head = vec3(-8 + 6 * out, 88 * back, 6 * wave(n / 2))
    for _, name in ipairs({"left", "right"}) do
        p[name].on_knee, p[name].hand, p[name].elbow = true, vec3(0, 0.5, -0.3), vec3(name == "left" and -1 or 1, 0.5, 0.3)
    end
    return p
end

local DANCER, EARTH = vec3(-47.4, 0, 5.5), 90
local AWAY = 236 -- with its back to the camera, and half of it to the telescope

local function dance(s)
    if s < TURN then
        local p = robot(s)
        p.yaw = EARTH + 8
        return p
    end
    local p = twerk(math.min(s, CAUGHT))
    p.yaw = AWAY
    if s < TWERK then
        -- A small jump, half around
        local u = (s - TURN) / (TWERK - TURN)
        local was = robot(TURN)
        p = twerk(TWERK)
        for _, key in ipairs({"hips", "hips_turn", "chest", "head"}) do p[key] = mix(was[key], p[key], ease(u)) end
        for _, name in ipairs({"left", "right"}) do
            p[name].foot, p[name].toes = mix(was[name].foot, p[name].foot, ease(u)), mix(was[name].toes, p[name].toes, ease(u))
            p[name].on_knee = u > 0.85
            p[name].hand = mix(was[name].hand, vec3(name == "left" and -0.25 or 0.25, 0.55, -0.35), ease(u))
        end
        p.at, p.yaw = vec3(0, 0.22 * math.sin(math.pi * u), 0), mix(EARTH + 8, AWAY, ease(u))
        return p
    end
    if s > CAUGHT then
        -- It freezes, only the head turns. Then it stands up, turns around, and hides its hands
        p.head = mix(p.head, vec3(4, -92, 0), ease((s - CAUGHT) / 0.22))
        local u = ease((s - CAUGHT - 0.75) / 0.8)
        if u > 0 then
            local calm = stand()
            calm.chest, calm.hips, calm.head = vec3(-4, 0, 0), vec3(0, 1.02, 0), vec3(18, 0, 7)
            for _, key in ipairs({"hips", "hips_turn", "chest", "head"}) do p[key] = mix(p[key], calm[key], u) end
            for side, name in pairs({[-1] = "left", [1] = "right"}) do
                p[name].foot, p[name].toes = mix(p[name].foot, calm[name].foot, u), mix(p[name].toes, calm[name].toes, u)
                p[name].on_knee = false
                p[name].hand, p[name].elbow = mix(vec3(0.27 * side, 0.52, -0.30), vec3(0.05 * side, 0.98, 0.16), u), mix(p[name].elbow, vec3(side, 0, 0.4), u)
            end
            p.yaw = mix(AWAY, EARTH, u)
        end
    end
    return p
end

-- --- The one with the camera ---------------------------------------------------------------------------------------------
local function film(s)
    local follow, down = ease((s - CAUGHT - 0.5) / 0.7), ease((s - TWERK) / 0.9) * (1 - ease((s - CAUGHT - 0.4) / 0.7))
    local p = stand()
    local n = (s - ROBOT) / BEAT
    p.at = vec3(-48.5 + 0.18 * down, 0, 3.25 + 0.30 * down)
    p.yaw = mix(207, EARTH, follow)
    p.hips = vec3(0.03 * wave(n / 4), 1.01 - 0.30 * down - 0.018 * math.abs(wave(n / 2)), 0.05 + 0.10 * down)
    p.hips_turn, p.chest = vec3(-6 - 14 * down, 0, 2 * wave(n / 4)), vec3(-8 - 12 * down + 10 * follow, 3 * wave(n / 7), 0)
    p.head = vec3(-6 + 26 * follow, 2 * wave(n / 7), 5 * wave(n / 4) * (1 - follow))
    p.left.foot, p.right.foot = vec3(-0.15, 0, -0.10), vec3(0.15, 0, 0.12)
    -- It is heavy for its size, and never quite still
    local lens = vec3(0.01 * wave(n / 5), 1.36 - 0.40 * down + 0.05 * follow + 0.008 * wave(n / 2), -0.40)
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        p[name].hand, p[name].elbow = lens + vec3(0.065 * side, -0.05, 0.16), vec3(0.8 * side, -1, 0.1)
        p[name].palm, p[name].back = vec3(-0.15 * side, 0.25, -1), vec3(side, 0.2, 0)
    end
    show(1, p)
    local camera = world.find("aliens/alien_recorder").transform
    camera.position, camera.rotation = lens, turned(vec3(mix(-7 - 3 * down, 24, follow), 1.5 * wave(n / 5), 3 * wave(n / 6)))
end

-- --- The one that claps --------------------------------------------------------------------------------------------------
local function clap(s)
    local knows, points = ease((s - 16.7) / 0.5), ease((s - 17.2) / 0.35)
    local n = (s - ROBOT) / BEAT
    local p = stand()
    local open = math.abs(math.sin(math.pi * n)) ^ 0.7 * (1 - knows)
    p.at, p.yaw = vec3(-46.3, 0, 7.55), mix(30, EARTH, ease((s - 16.9) / 0.6))
    p.hips = vec3(0.05 * wave(n / 4) * (1 - knows), 1.03 - 0.05 * (1 - open) * (1 - knows), 0.01)
    p.hips_turn, p.chest = vec3(0, 0, 5 * wave(n / 4) * (1 - knows)), vec3(-3, 6 * wave(n / 4) * (1 - knows), 0)
    p.head = vec3(mix(-9 + 12 * open, 22, knows), 45 * knows * (1 - ease((s - 16.9) / 0.6)), 8 * wave(n / 4) * (1 - knows))
    local calm = hang(stand())
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        local hand = vec3((0.03 + 0.19 * open) * side, 1.27 + 0.03 * open, -0.34)
        p[name].hand, p[name].elbow = mix(hand, calm[name].hand, knows), mix(vec3(side, -0.8, 0), calm[name].elbow, knows)
        if knows < 0.5 then p[name].palm, p[name].back = vec3(-0.1 * side, 0.6, -0.8), vec3(side, 0.1, 0.1) end
    end
    -- With its whole arm, right at whoever is looking
    p.right.hand = mix(p.right.hand, vec3(0.44 + 0.09 * wave(s * 1.6), 1.88, -0.12), points)
    p.right.elbow = mix(p.right.elbow, vec3(0.6, -0.7, 0), points)
    show(3, p)
end

-- --- Through the woods ---------------------------------------------------------------------------------------------------
local SPEED, STRIDE = 0.95, 1.16 -- meters a second, and for two steps
local FIRST, APART = -2.3, 1.55 -- where the first one is when the eye comes to the telescope, and how far the next ones are behind

local function way(along)
    local list = shared.walkers
    local u = clamp(along / 0.2 + 1, 1, #list - 0.001)
    local a, b, v = list[math.floor(u)], list[math.floor(u) + 1], u % 1
    return vec3(a[1] + (b[1] - a[1]) * v, a[2] + (b[2] - a[2]) * v, a[3] + (b[3] - a[3]) * v)
end

local function walk(i, s)
    local along = math.max(0.5, FIRST + SPEED * s - APART * (i - 1))
    local here, ahead = way(along), way(along + 0.35) - way(along - 0.35)
    local turn = along / STRIDE + 0.37 * i
    local p = stand()
    p.at, p.ground, p.yaw = here, 0, math.deg(math.atan(-ahead.x, -ahead.z))
    -- Long, careful steps, as of somebody who weighs six times as much as at home
    p.hips = vec3(0.035 * wave(turn), 0.95 + 0.025 * math.cos(turn * 4 * math.pi), 0)
    p.hips_turn, p.chest = vec3(-4, 7 * wave(turn + 0.25), 3 * wave(turn)), vec3(-9, -7 * wave(turn + 0.25), 0)
    p.head = vec3(4 + 5 * wave(s / 3.1 + i * 0.3), 38 * math.sin(s * 0.9 + i * 2.1), 5 * wave(turn))
    for side, name in pairs({[-1] = "left", [1] = "right"}) do
        -- On the ground, a foot stays where it is while the body goes past it
        local step = (turn + (side > 0 and 0.5 or 0)) % 1
        local up = clamp((step - 0.6) / 0.4, 0, 1)
        local rel = step < 0.6 and (0.3 - step) * STRIDE or (-0.3 + 0.6 * ease(up)) * STRIDE
        p[name].foot = vec3(0.10 * side, way(along + rel).y - here.y + 0.17 * math.sin(math.pi * up), -rel)
        p[name].toes = -7 * side
        local swing = -0.55 * rel / (0.3 * STRIDE)
        local one = arm(p, side, vec3(0.2, -1, -0.45 * swing), vec3(0.08, -1, -0.35 - 0.5 * swing))
        p[name].hand, p[name].elbow = one.hand, one.elbow
    end
    if i ~= 2 then
        -- It holds its lamp up high, so that the light is on all of them, as seen from above
        p.right.hand, p.right.elbow = vec3(0.30, 1.86 + 0.02 * wave(turn * 2), -0.20), vec3(0.9, -0.2, -0.3)
        world.find("visitors/lamp_" .. i).transform.position = p.right.hand + vec3(0.02, 0.20, -0.02)
    end
    show(i, p)
end

function update()
    if entity.name == "visitors" then
        for i = 1, 3 do walk(i, shared.visited or 0) end
        return
    end
    local s = shared.watched or 0
    film(s)
    local p = dance(s)
    p.at = p.at + DANCER
    show(2, p)
    clap(s)
    -- Their lamp goes with the beat too, until they are caught
    world.find("alien_glow").light.intensity = 3 + 14 * math.exp(-((s - ROBOT) / BEAT % 1) * 4) * (1 - ease((s - CAUGHT) / 0.3))
end
