-- Outside of the base, one of three dances, and the first one films it. Then they notice that somebody on the Earth is looking.
-- Everything follows from shared.watched, the seconds since the eye came to the telescope, so that it is the same each time.
local function clamp(x, a, b) return math.max(a, math.min(b, x)) end
local function ease(u) u = clamp(u, 0, 1) return u * u * (3 - 2 * u) end
local function mix(a, b, u) return a + (b - a) * u end

local GROUND, THIGH, SHIN = -0.15, 0.58, 0.62
local ROBOT, TWERK, CAUGHT = 9, 14.0, 17.9 -- when each part starts, in seconds
local BEAT = 0.46 -- seconds

-- A body in numbers, in degrees: where it turns to, how far it leans and rolls, how far the knees are bent, and for the left and
-- the right arm: forward, sideways, and the elbow. The feet stay on the ground, whatever the knees do.
local function pose(i, x, z, p)
    local function part(name) return world.find("aliens/alien_" .. i .. name).transform end
    local knee = math.rad(p.knee or 0)
    local back = math.asin(THIGH * math.sin(knee) / SHIN)
    part("").position, part("").rotation = vec3(x, GROUND, z), vec3(0, p.yaw, 0)
    part("_body").position = vec3(0, 1.19 - THIGH * (1 - math.cos(knee)) - SHIN * (1 - math.cos(back)), 0)
    part("_body").rotation = vec3(-p.lean, p.twist or 0, p.roll or 0)
    part("_head").rotation = vec3(p.nod or 0, p.turn or 0, p.tilt or 0)
    for side, name in pairs({[-1] = "_left", [1] = "_right"}) do
        local arm = side < 0 and p.left or p.right
        part("_thigh" .. name).rotation = vec3(math.deg(knee) + p.lean, -(p.twist or 0), 0)
        part("_shin" .. name).rotation = vec3(-math.deg(knee + back), 0, 0)
        part("_arm" .. name).rotation = vec3(arm[1], 0, side * arm[2])
        part("_forearm" .. name).rotation = vec3(arm[3], 0, 0)
    end
end

local function blend(a, b, u)
    local out = {}
    for _, key in ipairs({"yaw", "lean", "knee", "twist", "roll", "nod", "turn", "tilt"}) do out[key] = mix(a[key] or 0, b[key] or 0, u) end
    for _, key in ipairs({"left", "right"}) do
        out[key] = {}
        for i = 1, 3 do out[key][i] = mix(a[key][i], b[key][i], u) end
    end
    return out
end

-- The robot: each beat, everything snaps to the next place, and shakes a little as it stops
local MOVES = {
    {yaw = 90, lean = 0, twist = 0, turn = 0, left = {0, 6, 90}, right = {90, 6, 0}},
    {yaw = 90, lean = 0, twist = 24, turn = -50, left = {90, 4, 90}, right = {0, 8, 90}},
    {yaw = 90, lean = 0, twist = -24, turn = 50, left = {0, 84, 0}, right = {0, 84, 90}},
    {yaw = 90, lean = 24, twist = 0, turn = 0, left = {0, 78, 90}, right = {0, 78, -90}},
    {yaw = 90, lean = 0, twist = 0, turn = 45, tilt = 18, left = {0, 78, -90}, right = {0, 78, 90}},
    {yaw = 90, lean = 0, twist = 28, turn = -28, left = {90, 4, 0}, right = {-35, 6, 90}},
}
local function robot(s)
    local beat = (s - ROBOT) / BEAT
    local n = math.floor(beat)
    local u = beat - n
    local snap = ease(u / 0.24)
    local p = blend(MOVES[n % #MOVES + 1], MOVES[(n + 1) % #MOVES + 1], snap)
    local shake = math.exp(-math.max(0, u - 0.24) * 9) * math.sin(u * 46) * (u > 0.24 and 1 or 0)
    p.left[3], p.right[3], p.lean, p.knee = p.left[3] + 7 * shake, p.right[3] + 7 * shake, p.lean + 1.5 * shake, 8 + 8 * (1 - snap)
    return p
end

-- Low in the knees, hands on them, and the hips go up and down, three times with each beat. Its back is toward the camera of the
-- first one, over its shoulder it checks that this is being filmed
local function twerk(s)
    local a = s * 2 * math.pi * 1.5 / BEAT
    local low = 46 + 11 * math.sin(a)
    return {yaw = 180, lean = 52 - 13 * math.sin(a + 0.5), knee = low, roll = 7 * math.sin(a / 3), nod = 34, turn = 48 + 22 * math.sin(s * 1.3),
            left = {72, 14, 14}, right = {72, 14, 14}}
end

function update()
    local s = shared.watched or 0
    local seen = ease((s - CAUGHT) / 0.35)
    local EARTH = 90

    -- The second one dances, and freezes when it is caught
    local p = blend(robot(math.min(s, TWERK + 0.6)), twerk(s), ease((s - TWERK) / 0.6))
    p = blend(p, {yaw = 112, lean = 3, knee = 6, nod = 24, turn = -22, left = {4, 10, 16}, right = {4, 10, 16}}, seen)
    pose(2, -47.4, 5.6, p)

    -- The first one films it, with both hands and soft knees. At the end, it turns its camera to whoever is watching
    local follow = ease((s - CAUGHT - 0.55) / 0.8)
    local sway = math.sin(s * 1.7)
    local up, lean = 52 + 22 * follow, 7 - 6 * follow
    pose(1, -48.8, 2.7, {yaw = mix(205, EARTH, follow), lean = lean, knee = 14 + 5 * sway, roll = 2 * sway, nod = -2 + 20 * follow, turn = 3 * sway, left = {up - 8, -9, 42}, right = {up, -7, 38}})
    world.find("aliens/alien_recorder").transform.rotation = vec3(lean - up - 38 + 24 * follow, 0, 0)

    -- The third one nods with the beat, until it feels the eye on it. It turns around, and lifts a hand
    local knows, greets = ease((s - 16.6) / 0.7), ease((s - 17.4) / 0.8)
    local nods = (1 - knows) * math.abs(math.sin(s * math.pi / BEAT))
    pose(3, -46.3, 8.5, {yaw = mix(20, EARTH, ease((s - 16.8) / 1.0)), lean = 2, knee = 12 * nods, nod = mix(-12 * nods, 25, knows), turn = 40 * knows * (1 - ease((s - 17.1) / 0.9)),
                         left = {6, 6, 18 + 20 * nods}, right = {mix(6, 0, greets), mix(6, 122 + 4 * math.sin(s * 7), greets), mix(18 + 20 * nods, 0, greets)}})
    -- Their lamp goes with the beat too
    world.find("aliens/alien_glow").light.intensity = 3 + 14 * math.exp(-(s / BEAT % 1) * 4) * (1 - seen)
end
