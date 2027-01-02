-- The whole film is one shot. Where the camera goes comes from scripts/route.lua, and how long it takes from this table.
-- Change a number while the film runs, and the tempo changes at once.
SECONDS = {
    {"The telescope", 35},
    {"The woods", 47},
    {"Into the car", 11},
    {"The drive", 70},
    {"Out of the car", 5},
    {"Into the lake", 14},
    {"Under water", 36},
    {"To the house", 25},
    {"The house", 52},
    {"The ship", 19},
    {"Back over the forest", 32},
    {"Up into space", 18},
    {"The space station", 27},
    {"To the moon", 10},
    {"Down to the base", 27},
    {"The moon base", 24},
    {"Home", 27},
}
-- Chapter, share of it that has gone by, and hour of the day. The sun rises while the car drives, and is still low at the lake,
-- where it stands over the water. In the moment in which the camera dives, two hours go by, so that it comes over the trees and
-- into the meadow with the ship. Else, time stands still: when the sun or the moon moves, all their shadows have to be drawn
-- again in every frame.
HOURS = {{1, 0, 2.6}, {4, 0.09, 2.6}, {4, 0.17, 3.6}, {4, 1, 6.3}, {6, 1, 6.3}, {7, 0.001, 8.6}}
GLOOM = 1.5 -- how much brighter the picture can get in the house, in steps of two times
-- What somebody says at the first telescope, how many seconds before the eye leaves it, and for how long one can read it
SAYS = {"...wtf", 5, 3.5}
CLOSES = 10 -- seconds after the end until the program closes itself
SPEEDS = {0.25, 0.5, 1, 2, 4, 8}

-- How bright the moon is in the telescope, and the night beside it, in steps of two times
MOONLIT, NIGHT = -0.5, 4

-- What is only there while the camera is close: chapter and share of it, from and to
ZONES = {
    -- It comes back when the film looks at it from the moon
    {name = "woods_near", prefab = "zones/woods.prefab.json", from = {1, 0}, to = {4, 0.14}, again = {17, "earth_on"}},
    -- At the end, they are in the woods. What they filmed with still stands at the base
    {name = "visitors", prefab = "zones/visitors.prefab.json", from = {17, "earth_on"}, to = {17, 2}},
    {name = "aliens", prefab = "zones/aliens.prefab.json", parent = "moon", from = {1, 0}, to = {1, "moon_off"}},
    -- It is there before the car stops, so that there is time to load it
    {name = "lake_near", prefab = "zones/lake.prefab.json", from = {4, 0.72}, to = {8, 0.45}},
    -- The rooms. They go when the ship is so high that nobody can look into the house
    {name = "house_walls_1", prefab = "zones/house_walls_1.prefab.json", from = {7, 0.10}, to = {11, 0.35}},
    {name = "house_walls_2", prefab = "zones/house_walls_2.prefab.json", from = {7, 0.20}, to = {11, 0.35}},
    {name = "house_walls_3", prefab = "zones/house_walls_3.prefab.json", from = {7, 0.30}, to = {11, 0.35}},
    {name = "house_down", prefab = "zones/house_down.prefab.json", from = {7, 0.40}, to = {11, 0.35}},
    {name = "house_up", prefab = "zones/house_up.prefab.json", from = {7, 0.50}, to = {11, 0.35}},
    {name = "house_near", prefab = "zones/house_near.prefab.json", from = {7, 0.60}, to = {11, 0.35}},
    -- The bounced light of the base, for the eye at the telescope and for who lands there. Kiln only uses the first 4 boxes with
    -- light probes, so while these are there, the rooms of the house get none (#66)
    {name = "base_bounce_seen", prefab = "zones/base_bounce.prefab.json", parent = "moon", from = {1, 0}, to = {1, "moon_off"}},
    {name = "base_bounce", prefab = "zones/base_bounce.prefab.json", parent = "moon", from = {15, 0}, to = {17, "earth_on"}},
    -- Light probes take a lot of time, and out in the meadow nobody sees what they do
    {name = "house_bounce", prefab = "zones/house_bounce.prefab.json", from = {7, 0.60}, to = {10, 0.25}},
}
-- How thick the mist is, by chapter and share of it
MIST = {{1, 0, 0.016}, {2, 0, 0.020}, {2, 0.3, 0.034}, {3, 0, 0.022}, {4, 0.12, 0.009}, {4, 0.22, 0.0040}, {4, 0.34, 0.0013}, {4, 0.6, 0.00012}, {9, 0.02, 0.00012}, {9, 0.08, 0.0003}, {9, 0.9, 0.0003}, {9, 0.97, 0.00012}, {10, 1, 0.00012}, {11, 0.5, 0}}

-- Mist gets its color from the sun alone, which is deep red when it rises. The blue light of the sky is missing in it, so here
-- it comes back: how much, by chapter and share of it
MORNING = {{4, 0.07, 0}, {4, 0.16, 1}, {4, 0.26, 0.85}, {4, 0.55, 0}}

-- The share of the sky with clouds. The first night is clear, because somebody wants to see the moon
CLOUDS = {{1, 0, 0.06}, {4, 0.01, 0.06}, {4, 0.16, 0.3}}

-- How far from the camera there are shadows of the sun and the moon. By moonlight, nobody sees those far away. It grows slowly,
-- because shadows that appear all at once would be seen. By day, it is as SHADOWS in tools/drive.py
SHADOWS = {{1, 0, 45}, {4, 0.09, 45}, {4, 0.22, 450}}

-- The engines of the ship, by chapter and share of it: the large ones, and the small ones below it that lift it
PUSH = {{10, 0, 0}, {11, 0.28, 0}, {11, 0.45, 0.35}, {12, 0, 0.35}, {12, 0.15, 1}, {12, 0.8, 1}, {13, 0.05, 0.10}, {13, 0.92, 0.10}, {14, 0.15, 1}, {14, 0.8, 1}, {15, 0.1, 0.5}, {15, 0.35, 0.6}, {15, 0.5, 0.15}, {15, 0.75, 0}}
LIFT_UP = {{10, 0.93, 0}, {10, 1, 0.35}, {11, 0.03, 1}, {11, 0.3, 0.8}, {11, 0.45, 0}, {15, 0.45, 0}, {15, 0.55, 0.8}, {15, 0.96, 0.9}, {15, 1, 0.3}, {16, 0.026, 0}}
-- How bright it is in the cabin: dark in the air and in space, so that one sees what is outside
CABIN = {{10, 0.88, 1}, {10, 1, 0.12}, {12, 0.3, 0.12}, {12, 0.8, 0.05}, {15, 0.9, 0.05}, {16, 0.065, 1}}

-- What is heard all the time, and how loud, by chapter and share of it. move_sounds adds the engines and the air outside
HEARD = {
    meadow = {{8, 0.12, 0}, {8, 0.35, 0.5}, {8, 0.97, 0.5}, {9, 0.03, 0}, {9, 0.97, 0}, {10, 0.03, 0.5}, {10, 0.60, 0.5}, {10, 0.70, 0.22}, {10, 0.88, 0.22}, {10, 1, 0}},
    ship_cabin = {{10, 0.58, 0}, {10, 0.70, 0.35}, {16, 0.078, 0.35}, {16, 0.209, 0}},
    space_music = {{12, 0.2, 0}, {12, 0.9, 0.35}, {13, 0.15, 0.6}, {14, 0.9, 0.6}, {15, 0.4, 0.30}, {15, 0.75, 0}, {16, 0.653, 0}, {16, 0.941, 0.6}, {17, 0.5, 0.6}, {17, 0.75, 0}},
    base_air = {{15, 0.97, 0}, {16, 0.131, 0.45}, {16, 0.653, 0.45}, {16, 0.98, 0.15}, {17, 0.15, 0.10}, {17, 0.25, 0}},
}
-- What is heard once: chapter, share of it, sound, volume, and pitch. The ramp needs 2.4 seconds, as long as it moves
ONCE = {
    {1, 0.39, "lens_turn", 0.7}, {1, 0.455, "lens_way", 0.6}, {1, 0.625, "lens_turn", 0.6}, {1, 0.83, "lens_hello", 0.4},
    {17, 0.12, "lens_turn", 0.7}, {17, 0.24, "lens_way", 0.6, 0.9}, {17, 0.63, "lens_turn", 0.6},
    {10, 0.84, "ship_start", 0.6}, {10, 0.88, "ship_ramp", 0.6}, {11, 0.10, "ship_ramp", 0.16, 0.7}, {13, 0.30, "space_radio", 0.5}, {13, 0.78, "space_radio", 0.4, 0.97},
    {15, 0.28, "space_radio", 0.5}, {15, 0.62, "ship_ramp", 0.16, 0.8}, {15, 0.965, "ship_land", 0.8}, {16, 0.004, "ship_ramp", 0.6},
}

-- When the sun rises. Until then, trees have the shadows of their meshes, because lamps need them, and after it only those of
-- tools/drive.py for the sun. Kiln takes things that a shader moves for things that always move, and draws all shadows again in
-- each frame for them. In the woods at night, that took 25 ms
SUNRISE = 3.93
TREES = {"spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b"}

local function clamp(x, a, b) return math.max(a, math.min(b, x)) end
local function ease(u) u = clamp(u, 0, 1) return u * u * (3 - 2 * u) end
local function around(a) return (a + 180) % 360 - 180 end

function start()
    clock, speed, paused, words, leap = 0, 3, false, false, true
    earth, moon, ball, car, ship = world.find("earth"), world.find("moon"), world.find("moon_ball"), world.find("car"), world.find("ship")
    torch, spill, sun = world.find("torch"), world.find("torch_spill"), world.find("moon_sun")
    day, by_night, by_day, forest, deep = nil, {}, {}, {}, nil
    for _, tree in ipairs(TREES) do
        table.insert(by_night, world.find(tree .. "_shadow_leaf"))
        table.insert(by_day, world.find(tree .. "_shade"))
        for _, part in ipairs({"close", "close_leaf", "near", "near_leaf", "mid", "mid_leaf", "far"}) do table.insert(forest, world.find(tree .. "_" .. part)) end
    end
    lamps = {world.find("car_lamp_left"), world.find("car_lamp_right")}
    door, ramp = world.find("car_door"), world.find("ship_ramp")
    body, steering, gauges, glass = world.find("car_body"), world.find("car_steering"), world.find("car_gauges"), world.find("car_lamps")
    wheels = {}
    for i, name in ipairs({"left_front", "right_front", "left_rear", "right_rear"}) do wheels[i] = {world.find("car_hub_" .. name), world.find("car_wheel_" .. name)} end
    frame = "ground"
end

-- When each chapter starts, by the table above
function plan()
    begin, number = {}, {}
    local t = 0
    for i, row in ipairs(SECONDS) do
        begin[i], number[row[1]] = t, i
        t = t + row[2]
    end
    begin[#SECONDS + 1] = t
    shared.long, shared.begin = t, begin
end

function chapter_at(t)
    for i = #SECONDS, 2, -1 do
        if t >= begin[i] then return i, clamp((t - begin[i]) / SECONDS[i][2], 0, 1) end
    end
    return 1, clamp(t / SECONDS[1][2], 0, 1)
end

-- How the speed changes at a place, so that the way is smooth and never goes past it
local function slope(t0, a, t1, b, t2, c)
    local before, after = (b - a) / math.max(1e-6, t1 - t0), (c - b) / math.max(1e-6, t2 - t1)
    if before * after <= 0 then return 0 end
    return 2 * before * after / (before + after)
end

-- A place on the way, as x, height, z. Times go over the edges of chapters, so that a walk does not stop there.
local function place(t)
    t = clamp(t, 0, shared.long)
    local c, u = chapter_at(t)
    local chapter = shared.chapters[c]
    if chapter.name == "The drive" then return on_road(u) end
    local keys = chapter.keys
    local low, high = 1, #keys
    while high - low > 1 do
        local middle = (low + high) // 2
        if keys[middle][1] <= u then low = middle else high = middle end
    end
    local function key(i)
        if i >= 1 and i <= #keys then return keys[i], begin[c] + keys[i][1] * SECONDS[c][2] end
        local d = i < 1 and c - 1 or c + 1
        local other = shared.chapters[d]
        -- The moon has its own places, and the car stands still before and after the drive
        if not other or other.name == "The drive" or (d == number["Down to the base"] and c < d) or (c == number["Down to the base"] and d < c) then
            local k = keys[i < 1 and 1 or #keys]
            return k, begin[c] + k[1] * SECONDS[c][2] + (i < 1 and -1 or 1)
        end
        local k = other.keys[i < 1 and #other.keys - 1 or 2]
        return k, begin[d] + k[1] * SECONDS[d][2]
    end
    local a, ta = key(low)
    local b, tb = key(high)
    local z, tz = key(low - 1)
    local d, td = key(high + 1)
    local wide = math.max(1e-6, tb - ta)
    local s = clamp((t - ta) / wide, 0, 1)
    local out = {}
    for k = 2, 4 do
        -- Heights go from a few meters to millions of them, so they are followed as powers
        local bend = k == 3 and math.max(a[3], b[3]) > 300
        local function value(key) return bend and math.log(1 + math.max(0, key[k]) / 5) or key[k] end
        local p, q = value(a), value(b)
        local m, n = slope(tz, value(z), ta, p, tb, q), slope(ta, p, tb, q, td, value(d))
        local r = p + (q - p) * s * s * (3 - 2 * s) + wide * (m * s * (1 - s) ^ 2 - n * s * s * (1 - s))
        out[k - 1] = bend and 5 * (math.exp(r) - 1) or r
    end
    return out[1], out[2], out[3]
end

local STEP = 3 -- meters between places of the road

-- How far the car has come at a share of the drive: it starts calmly, is fastest in the second half, and brakes at the lake
local function distance(u)
    local long = (#shared.road - 1) * STEP
    local function gone(v)
        local up, down = 0.24, 0.86
        if v < up then return v * v / (2 * up) end
        if v < down then return v - up / 2 end
        return down - up / 2 + (v - down) - (v - down) ^ 2 / (2 * (1 - down))
    end
    return long * gone(u) / gone(1)
end

local function road(far)
    local r = shared.road
    local i = clamp(math.floor(far / STEP) + 1, 1, #r - 1)
    local s = far / STEP - (i - 1)
    return r[i][1] + (r[i + 1][1] - r[i][1]) * s, r[i][2] + (r[i + 1][2] - r[i][2]) * s, r[i][3] + (r[i + 1][3] - r[i][3]) * s
end

-- Where the car is at a share of the drive, and how it is turned and tilted
local function car_at(u)
    local far = distance(u)
    local long = (#shared.road - 1) * STEP
    local x, y, z = road(far)
    local x0, y0, z0 = road(math.max(0, far - 2.5))
    local x1, y1, z1 = road(math.min(long, far + 2.5))
    local flat = math.sqrt((x1 - x0) ^ 2 + (z1 - z0) ^ 2)
    -- It stands level where the driver gets in and out
    local level = ease(far / 12) * ease((long - far) / 12)
    return x, y, z, math.deg(math.atan(x0 - x1, z0 - z1)), math.deg(math.atan(y1 - y0, flat)) * level
end

-- How fast the car is, in meters per second, how much it speeds up, and how much the road bends, in radians per meter
local function motion(u)
    local long = SECONDS[number["The drive"]][2]
    local d = 0.25 / long
    local a, b, c = distance(clamp(u - d, 0, 1)), distance(u), distance(clamp(u + d, 0, 1))
    local pace = (c - a) / 0.5
    -- Over 12 meters, as the hands of a driver are softer than the line of a road
    local most = (#shared.road - 1) * STEP
    local function way(far)
        local x0, _, z0 = road(clamp(far - 2, 0, most))
        local x1, _, z1 = road(clamp(far + 2, 0, most))
        return math.atan(x0 - x1, z0 - z1)
    end
    local bend = math.rad(around(math.deg(way(b + 8) - way(b - 4)))) / 12
    return pace, u > d and u < 1 - d and (c - 2 * b + a) / 0.0625 or 0, bend * ease(b / 15) * ease((most - b) / 15)
end

-- The body leans out of bends, nods when it brakes, and the road shakes it a little
local function springs(u)
    local far = distance(u)
    local pace, push, bend = motion(u)
    local rough = clamp(pace / 20, 0, 1)
    local up = rough * (0.006 * math.sin(far * 0.9) + 0.004 * math.sin(far * 2.3 + 1))
    return up, clamp(push * 0.35, -2, 2) + rough * 0.12 * math.sin(far * 0.7), clamp(-pace * pace * bend * 0.28, -2.5, 2.5) + rough * 0.15 * math.sin(far * 0.53 + 2)
end

-- From a place in the car to the world. Turns as Kiln does: first roll, then pitch, then yaw
local function turned(p, pitch, yaw, roll)
    local x, y, z = p[1], p[2], p[3]
    local a = math.rad(roll or 0)
    x, y = x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)
    a = math.rad(pitch)
    y, z = y * math.cos(a) - z * math.sin(a), y * math.sin(a) + z * math.cos(a)
    a = math.rad(yaw)
    return {x * math.cos(a) + z * math.sin(a), y, z * math.cos(a) - x * math.sin(a)}
end

function on_road(u)
    local x, y, z, yaw, pitch = car_at(u)
    local up, nod, lean = springs(u)
    -- The head of the driver does not lean as much as the car
    local p = turned(shared.seat, nod * 0.8, 0, lean * 0.6)
    p = turned({p[1], p[2] + up * 0.6, p[3]}, pitch, yaw)
    return x + p[1], y + p[2], z + p[3]
end

local function angles(dx, dy, dz)
    return math.deg(math.atan(-dx, -dz)), math.deg(math.atan(dy, math.sqrt(dx * dx + dz * dz)))
end

-- Along the way. On foot, people look less up and down than they go
local function ahead(t, far, tilt)
    local x0, y0, z0 = place(t - 0.1)
    for wait = far, far + 4, 0.25 do
        local x, y, z = place(t + wait)
        if (x - x0) ^ 2 + (z - z0) ^ 2 > 0.16 then
            local yaw, pitch = angles(x - x0, y - y0, z - z0)
            return yaw, clamp(pitch * tilt, -50, 50)
        end
    end
    return last_yaw or 0, 0
end

local function direction(look, c, u, t, x, y, z)
    local kind = look[2]
    if kind == "turn" then return look[3], look[4] end
    if kind == "at" then return angles(look[3] - x, look[4] - y, look[5] - z) end
    if kind == "drive" then
        -- The driver looks where the road goes, and the more so the faster the car is
        local far = distance(u)
        local pace = motion(u)
        local tx, ty, tz = road(math.min((#shared.road - 1) * STEP, far + 9 + pace * 0.9))
        local cx, cy, cz, yaw, pitch = car_at(u)
        local want = angles(tx - cx, 0, tz - cz)
        if far > (#shared.road - 1) * STEP - 12 then want = yaw end
        return yaw + around(want - yaw) * 0.8, pitch * 0.7 - 2
    end
    return ahead(t, 0.9, kind == "fly" and 0.8 or 0.35)
end

-- Where the eyes want to look
local function wish(c, u, t, x, y, z)
    local looks = shared.chapters[c].looks
    local i = 1
    while i < #looks and u >= looks[i + 1][1] do i = i + 1 end
    local look, before, cb, ub = looks[i], looks[i - 1], c, u
    if not before and c > 1 and shared.chapters[c].name ~= "Down to the base" then
        cb, ub = c - 1, 1
        before = shared.chapters[cb].looks[#shared.chapters[cb].looks]
    end
    local yaw, pitch = direction(look, c, u, t, x, y, z)
    if before then
        local since = t - begin[c] - look[1] * SECONDS[c][2]
        local share = ease(since / look[#look])
        if share < 1 then
            local yaw0, pitch0 = direction(before, cb, ub, t, x, y, z)
            yaw, pitch = yaw0 + around(yaw - yaw0) * share, pitch0 + (pitch - pitch0) * share
        end
    end
    return yaw, pitch
end

-- Where the head is turned. What the eyes want to see can change at once, for example when the camera walks past it, and a head
-- that follows at once looks like a cut. So it has a top speed, and it starts and stops softly. It is planned for the whole
-- film, so that the head starts before its time and is the same wherever somebody jumps to.
local TICK, FASTEST, SOFT = 0.05, {42, 26}, 7 -- seconds, degrees in a second around and up, and ticks

local function soft(list, most)
    local n = #list
    local late, early = {list[1]}, {[n] = list[n]}
    for i = 2, n do late[i] = late[i - 1] + clamp(list[i] - late[i - 1], -most, most) end
    for i = n - 1, 1, -1 do early[i] = early[i + 1] + clamp(list[i] - early[i + 1], -most, most) end
    for _ = 1, 2 do
        local sums = {[0] = 0}
        for i = 1, n do sums[i] = sums[i - 1] + 0.5 * (late[i] + early[i]) end
        for i = 1, n do
            local d = math.min(SOFT, i - 1, n - i)
            late[i] = (sums[i + d] - sums[i - d - 1]) / (2 * d + 1)
            early[i] = late[i]
        end
    end
    return late
end

local function plan_head()
    heads = {}
    local moon = begin[number["Down to the base"]]
    for _, part in ipairs({{0, moon - 1e-3}, {moon, shared.long}}) do
        local yaws, pitches = {}, {}
        for i = 0, math.ceil((part[2] - part[1]) / TICK) do
            local t = math.min(part[1] + i * TICK, part[2])
            local c, u = chapter_at(t)
            local yaw, pitch = wish(c, u, t, place(t))
            last_yaw = yaw
            yaws[i + 1] = i == 0 and yaw or yaws[i] + around(yaw - yaws[i])
            pitches[i + 1] = pitch
        end
        heads[#heads + 1] = {from = part[1], yaws = soft(yaws, FASTEST[1] * TICK), pitches = soft(pitches, FASTEST[2] * TICK)}
    end
end

local function view(t)
    if not heads then plan_head() end
    local head = t >= heads[2].from and heads[2] or heads[1]
    local at = clamp((t - head.from) / TICK, 0, #head.yaws - 1.001)
    local i = math.floor(at)
    local f = at - i
    return around(head.yaws[i + 1] * (1 - f) + head.yaws[i + 2] * f), head.pitches[i + 1] * (1 - f) + head.pitches[i + 2] * f
end

-- Positions have 32 bits. So for the space station, everything on Earth moves down until the station is at a height of 0,
-- and for the moon, its base is in the middle of the world
local LIFT = {ground = 0, orbit = 400000, moon = 0, lens = 0}
-- While the eye is at the telescope, the base stands this high above the woods. They stay where they are, so that the water in
-- the stream goes on. The land around them would reach out of the moon, so it is hidden
local HIGH = 30000

local function change_frame(to)
    if frame == to then return end
    frame = to
    local space, base = to == "moon" or to == "lens", to == "lens" and HIGH or 0
    earth.transform.position = vec3(0, to == "moon" and -4e8 or -LIFT[to], 0)
    moon.transform.position = vec3(0, space and base or -4e8, 0)
    ball.transform.position = vec3(0, space and base - shared.moon_radius - 1200 or shared.moon_away + shared.moon_radius - LIFT[to], 0)
    -- Seen from the Earth, it shows the side that everybody knows. While it is still small, it turns to where the base is
    ball.transform.rotation = vec3(space and 0 or 180, 0, 0)
    for _, name in ipairs({"country", "region", "continent"}) do world.find(name).mesh.visible = to ~= "lens" end
    world.find("woods_from_above").mesh.visible = false
    if space and world.find("sky") then
        world.find("sky"):destroy()
        world.spawn("stars", {environment = {image = "terrain/black.hdr", intensity = 0, sun = false}})
    elseif not space and world.find("stars") then
        world.find("stars"):destroy()
        world.spawn("sky", {transform = {}, atmosphere = {time = 11, clouds = 0.3, cloud_height = 3500, cloud_thickness = 900, cloud_density = 0.5, haze = 0.9, moonlight = 4, shadow_distance = 450, air_before_land = 1}})
    end
    local sky = world.find("sky")
    if sky then sky.transform.position = vec3(0, -LIFT[to], 0) end
    world.cut()
end

-- Between the Earth and the moon, a step of a position is many meters, and the ship would shake to pieces. So from some
-- height on, the camera stays where it is, and what it sees moves instead. It only sees the moon and the stars there.
FAR_OUT = 150000

function far_out(y)
    if frame == "ground" or frame == "lens" then return y end
    local over = math.max(0, y - FAR_OUT)
    if over > 0 or was_over then
        if frame == "orbit" then
            ball.transform.position = vec3(0, shared.moon_away + shared.moon_radius - LIFT.orbit - over, 0)
            world.find("sky").transform.position = vec3(0, -LIFT.orbit - over, 0)
        else
            ball.transform.position = vec3(0, -shared.moon_radius - 1200 - over, 0)
            -- The ground with craters comes along, as long as one could see them
            moon.transform.position = vec3(0, over < 4e6 and -over or -4e8, 0)
        end
    end
    was_over = over > 0
    return y - over
end

-- When something happens at a telescope, by its name in shared.eye
local function moment(name) return begin[name == "earth_on" and #SECONDS or 1] + shared.eye[name] * SECONDS[name == "earth_on" and #SECONDS or 1][2] end

-- What the eye looks at through a telescope, if it does, and for how many seconds already
local function looking(t)
    if t >= moment("moon_on") and t < moment("moon_off") then return "moon", t - moment("moon_on") end
    if t >= moment("earth_on") then return "earth", t - moment("earth_on") end
end

-- How close the eye is to the glass, from 0 to 1 when it is there
local function near_glass(t)
    local most, which = 0, nil
    for _, name in ipairs({"moon_on", "earth_on", "moon_off"}) do
        local s = (t - moment(name)) * (name == "moon_off" and -1 or 1)
        if s < 0 and s > -1.9 then most, which = 1 + s / 1.9, name end
    end
    return most, which
end

-- The way of the eye through a telescope: first it searches, then it goes there, by the same share of the way in every moment.
-- Nobody sees that it goes instead of making things larger, because it starts hundreds of thousands of kilometers away.
LENS = {
    moon = {find = 3.4, arrive = 9.3, near = 170, wide = {1.0, 5.0}, closer = {7.4, 9.9, 2.0}, blur = 0.030},
    earth = {find = 4.0, arrive = 15.0, near = 78, wide = {3.0, 17}, closer = {15, 24, 13.6}, blur = 0.022},
}
-- Up from the cabin, over the creek, to where the moon is then
HOME = {0.2636, 0.7660, 0.5857}
RECORDER = {"case", "glass", "red", "rim", "rubber", "screen"}
-- How far the eye has come after some seconds, what it sees at once, in degrees, where that is beside the goal, and how
-- blurred. It also holds for the seconds before, when the picture is still small in the eyepiece
local function sight(which, s)
    local l = LENS[which]
    local first, last = math.log(shared.moon_away), math.log(l.near)
    local log_far = first + (last - first) * ease((s - l.find) / (l.arrive - l.find))
    local close = ease((first - log_far) / (first - last))
    local zoom = l.wide[1] * (l.wide[2] / l.wide[1]) ^ close
    zoom = zoom * (l.closer[3] / l.wide[2]) ^ ease((s - l.closer[1]) / (l.closer[2] - l.closer[1]))
    -- The hand has to bring it to the middle first, and is never quite still
    local lost, still = 1 - ease(s / (l.find - 0.4)), 0.0035 + 0.008 * (1 - ease(s / l.find))
    local yaw = zoom * (0.20 * lost * math.cos(s * 1.1) + still * math.sin(s * 2.3) + 0.5 * still * math.sin(s * 5.1))
    local pitch = zoom * (0.15 * lost * math.sin(s * 1.5 + 0.9) + still * math.sin(s * 1.7 + 1) + 0.5 * still * math.sin(s * 4.3))
    -- A turn of the knob makes it sharp, and when the eye leaves, everything melts
    local sharp = math.max(1 - ease((s - 0.9) / 1.9), 0.35 * ease((s - l.find - 1) / 1.5) * (1 - ease((s - l.arrive + 0.6) / 1.3)))
    local leaves = which == "moon" and ease((s - (moment("moon_off") - moment("moon_on")) + 0.9) / 0.85) or 0
    return {log_far = log_far, zoom = zoom, yaw = yaw, pitch = pitch, close = close, blur = math.max(l.blur * sharp, 0.20 * leaves), veil = which == "moon" and 0.022 * (1 - close) or 0}
end

local function through(which, s)
    local l, now, line = LENS[which], sight(which, s), which == "moon" and shared.to_earth or HOME
    local middle, goal, radius
    if which == "moon" then
        radius = shared.moon_radius
        middle = vec3(0, HIGH - radius - 1200, 0)
        goal = vec3(-46.5 - 0.9 * ease((s - l.closer[1]) / 3), HIGH + 0.9, 2.2 + 3.15 * ease((s - l.closer[1]) / 3))
    else
        radius = 6371e3
        middle = vec3(0, -radius - 5000, 0)
        local at = shared.telescope
        goal = vec3(at[1] - 0.2, at[2] - 1.5, at[3] + 2.8)
    end
    local far = math.exp(now.log_far)
    local aim = middle + (goal - middle) * ease((math.log(40 * radius) - now.log_far) / math.log(14))
    local p = aim + vec3(line[1], line[2], line[3]) * far
    local yaw, pitch = math.deg(math.atan(line[1], line[3])) + now.yaw, -math.deg(math.asin(line[2])) + now.pitch
    -- The air shows more, the closer one looks. It starts still, as the picture in the eyepiece is
    local starts = ease(s / 0.9)
    return p, yaw, pitch, now.zoom, far, {on = 1, hole = GLASS, soft = 0.012, glass = starts, shake = starts * (0.004 + 0.0055 * now.close), blur = now.blur, veil = now.veil, moment = s}
end

-- How long the light comes in, in steps of two times. The land on the night side needs more than the whole Earth
local function light_in(which, far)
    if which == "moon" then return MOONLIT end
    local low = math.log(far) / math.log(10)
    return -0.4 + 2.2 * ease((7.2 - low) / 1.2) + 1.4 * ease((5 - low) / 1) - 0.8 * ease((3 - low) / 1)
end

-- The picture in the eyepiece while the eye comes, and the light in it when it leaves
GLASS = 0.455 -- with its soft edge, this is the 0.467 of eye_at in tools/make_world.py
LEFT = 0.158 -- how bright the ground of the moon is when it is too blurred to see anything
local function eyepieces(t)
    local near, name = near_glass(t)
    for _, one in ipairs({"telescope_eye", "base_telescope_eye"}) do
        local glass = world.find(one)
        local mine = name and (one == "telescope_eye") == (name ~= "earth_on")
        if mine then
            local which = name == "earth_on" and "earth" or "moon"
            local now, line = sight(which, t - moment(name)), which == "moon" and shared.to_earth or HOME
            local wide, radius = math.tan(math.rad(now.zoom / 2)), which == "moon" and shared.moon_radius or 6371e3
            local change = 2 ^ (light_in(which, shared.moon_away) - (name == "earth_on" and 0.5 or NIGHT))
            glass.mesh.parameters = {
                bright = change * ease((near - 0.15) / (name == "moon_off" and 0.6 or 0.3)), wide = wide, size = radius / shared.moon_away, blur = now.blur, veil = now.veil, kind = name == "moon_off" and 2 or which == "moon" and 0 or 1, gray = LEFT,
                across = math.tan(math.rad(now.yaw)) * math.cos(math.asin(line[2])), above = -math.tan(math.rad(now.pitch)), to_x = line[1], to_y = line[2], to_z = line[3],
            }
        elseif lit_glass then
            glass.mesh.parameters = {bright = 0}
        end
    end
    lit_glass = name ~= nil
    return near, name
end

-- From a table with numbers at some moments of the film
local function between(list, c, u)
    for i = #list - 1, 1, -1 do
        local a, b = list[i], list[i + 1]
        local ta, tb = begin[a[1]] + a[2] * SECONDS[a[1]][2], begin[b[1]] + b[2] * SECONDS[b[1]][2]
        local t = begin[c] + u * SECONDS[c][2]
        if t >= ta then return a[3] + (b[3] - a[3]) * clamp((t - ta) / (tb - ta), 0, 1) end
    end
    return list[1][3]
end

local function hour(c, u, height)
    return c == number["Into the lake"] and height < shared.level and HOURS[#HOURS][3] or between(HOURS, c, u)
end

-- Brings what is needed here, and takes away what nobody sees any more
local function stream(t)
    for _, zone in ipairs(ZONES) do
        local function at(p) return begin[p[1]] + (shared.eye[p[2]] or p[2]) * SECONDS[p[1]][2] end
        local wanted = t >= at(zone.from) and t < at(zone.to) or zone.again and t >= at(zone.again)
        local here = world.find(zone.name)
        if wanted and not here then
            world.spawn(zone.name, {prefab = zone.prefab, parent = zone.parent or "earth"})
            zone.since = time.seconds
        elseif here and not wanted then
            here:destroy()
        end
    end
    -- The pools are dry at first, so more water comes until they are full
    local spring = world.find("woods_near/spring")
    if spring then spring.fluid_source.flow = time.seconds - ZONES[1].since < 10 and 84 or 30 end
    for i = 0, 3 do
        local fill = world.find("woods_near/fill_" .. i)
        if fill and time.seconds - ZONES[1].since > 5 then
            -- Some water seeps into the last pool all the time, so that what runs into the pond is not too thin to make ripples
            if i == 3 then fill.fluid_source.flow = 22 else fill:destroy() end
        end
    end
    -- The sounds of the night stay behind when the car drives off
    local quiet = clamp((t - begin[number["Into the car"]] - 9) / 8, 0, 1)
    if t >= moment("earth_on") then quiet = 1 - clamp((t - moment("earth_on") - 11) / 5, 0, 1) end
    local night = world.find("woods_near/sound_of_forest")
    if night then night.audio_source.volume = 0.5 * (1 - quiet) end
end

-- A hand follows the eyes a little later, and shakes with the steps
local function move_torch(x, y, z, yaw, pitch, feet, strong)
    if leap or not hand_yaw then hand_yaw, hand_pitch = yaw, pitch end
    hand_yaw = hand_yaw + around(yaw - hand_yaw) * 0.085
    hand_pitch = hand_pitch + (pitch - 3 - hand_pitch) * 0.085
    local t = time.seconds
    torch.transform.rotation = vec3(hand_pitch + 0.9 * feet * math.sin(walked * 4.2 + 0.6) + 0.35 * math.sin(t * 1.9), hand_yaw + 1.3 * feet * math.sin(walked * 2.1) + 0.4 * math.sin(t * 1.3), 0)
    local a = math.rad(yaw)
    torch.transform.position = vec3(x + 0.24 * math.cos(a), y - 0.30, z - 0.24 * math.sin(a))
    -- Who looks down at their feet sees the middle of the beam from two meters, and it would only be white there
    local low = 1 - 0.62 * ease((-pitch - 12) / 38)
    torch.light.intensity, spill.light.intensity = 42 * strong * low, 3 * strong
end

-- An engine with five gears, by the speed in meters per second
local GEARS = {7.5, 13, 19, 26, 60}
local function engine(pace)
    local gear = 1
    while gear < 5 and pace > GEARS[gear] do gear = gear + 1 end
    local least = gear == 1 and 0 or GEARS[gear - 1]
    local low = gear == 1 and 900 or 2000
    return low + (gear == 5 and 1800 or 3800 - low) * clamp((pace - least) / ((gear == 5 and 38 or GEARS[gear]) - least), 0, 1)
end

local function move_car(c, u, dt)
    local n = number["The drive"]
    local v = c < n and 0 or c > n and 1 or u
    local x, y, z, yaw, pitch = car_at(v)
    car.transform.position = vec3(x, y - LIFT[frame] - (frame == "moon" and 4e8 or 0), z)
    car.transform.rotation = vec3(pitch, yaw, 0)
    local pace, push, bend = motion(v)
    if c ~= n then pace, push, bend = 0, 0, 0 end
    local up, nod, lean = springs(v)
    body.transform.position, body.transform.rotation = vec3(0, up, 0), vec3(nod, 0, lean)
    -- Hands are never quite still
    local steer = math.deg(math.atan(2.55 * bend)) + clamp(pace / 20, 0, 1) * 0.12 * math.sin(time.seconds * 1.7)
    steering.transform.rotation = vec3(0, steer * 15, 0)
    for i, wheel in ipairs(wheels) do
        if i < 3 then wheel[1].transform.rotation = vec3(0, steer, 0) end
        wheel[2].transform.rotation = vec3(-math.deg(distance(v) / 0.335) % 360, 0, 0)
    end
    local open = 0
    if c == n - 1 then open = ease(u / 0.2) * ease((1 - u) / 0.18) elseif c == n + 1 then open = ease(u / 0.2) end
    door.transform.rotation = vec3(0, -62 * open, 0)
    -- The lamp in the roof stays on for a moment after the door has closed
    world.find("car_dome").light.intensity = c == n - 1 and 1.1 * ease(u / 0.08) * (1 - ease((u - 0.80) / 0.12)) or 0
    -- The engine starts when the door is closed, and runs until the car stands
    local runs = c == n - 1 and ease((u - 0.84) / 0.06) or c == n and 1 - ease((u - 0.995) / 0.005) or 0
    local lit = (c == n - 1 or c == n) and runs * (c == n and 1 - ease((u - 0.44) / 0.02) or 1) or 0
    for _, lamp in ipairs(lamps) do lamp.light.intensity = 380 * lit end
    glass.mesh.parameters = {on = lit}
    world.find("car_mirror_side").mesh.parameters = {way = distance(v), aside = 0.39, lift = 0.112}
    world.find("car_mirror_inside").mesh.parameters = {way = distance(v), aside = -0.55, lift = -0.15, inside = 1}
    rpm = (rpm or 0) + (engine(pace) * runs - (rpm or 0)) * (leap and 1 or math.min(1, dt * 6))
    gauges.mesh.parameters = {speed = pace * 3.6, rpm = rpm, night = runs * (c == n and 1 - 0.85 * ease((u - 0.3) / 0.25) or 1)}
    local function sound(name, loud, pitch_)
        local one = world.find("car_" .. name).audio_source
        one.volume, one.pitch = paused and 0 or loud, pitch_
    end
    -- It pulls while it speeds up, and uphill
    local pull = clamp(0.25 + push * 0.25 + pitch * 0.06, 0, 1)
    sound("engine_load", runs * 0.34 * pull, clamp(rpm / 4500, 0.2, 2))
    sound("engine_coast", runs * (0.20 - 0.10 * pull), clamp(rpm / 4500, 0.2, 2))
    sound("gravel", 0.13 * clamp(pace / 25, 0, 1), 0.6 + pace / 60)
    sound("wind", 0.30 * clamp(pace / 36, 0, 1) ^ 2, 0.8 + pace / 120)
end

local function move_ship(c, u, x, y, z, yaw, pitch)
    local board, base = number["The ship"], number["The moon base"]
    local pad, seat = shared.pad, shared.ship_seat
    local open = 1
    if c <= board or c >= base then
        if c >= base then pad = {0, frame == "moon" and 0 or -4e8, 0} end
        local low = frame == "orbit" and LIFT.orbit or 0
        ship.transform.position, ship.transform.rotation = vec3(pad[1], pad[2] - low, pad[3]), vec3(0, 0, 0)
        ship_yaw, ship_pitch = 0, 0
        if c == board then open = ease((1 - u) / 0.12) elseif c >= base then open = c > base and 1 or ease(u / 0.09) end
    else
        open = 0
        -- The ship turns to where the pilot looks, but slower. It starts and lands level
        local level = math.min(c == board + 1 and ease((u - 0.1) / 0.15) or 1, c == base - 1 and ease((0.93 - u) / 0.12) or 1)
        -- At the change from the Earth to the moon, up is suddenly down, and the ship must not notice
        if leap or (frame == "moon") ~= ship_at_moon then ship_yaw, ship_pitch = yaw, pitch end
        ship_at_moon = frame == "moon"
        local share = math.min(1, 0.03 * SPEEDS[speed])
        ship_yaw = ship_yaw + around(yaw - ship_yaw) * share
        ship_pitch = ship_pitch + (pitch - ship_pitch) * share
        -- Never so far behind that the pilot would look through the wall
        ship_yaw = yaw + clamp(around(ship_yaw - yaw), -38, 38) * level
        ship_pitch = pitch + clamp(ship_pitch - pitch, -16, 16)
        ship.transform.rotation = vec3(ship_pitch * level, ship_yaw, 0)
        ship.transform.position = vec3(0, 0, 0)
        ship.transform.position = vec3(x, y, z) - ship:to_world(vec3(seat[1], seat[2], seat[3]))
    end
    ramp.transform.rotation = vec3(0, 0, 25 - 113 * (1 - open))
    return open
end

-- What the ship shows on its screens, its engines, and the dust that they blow up
SCREENS = {horizon = 0, map = 1, engines = 2, body = 3, journey = 4, view = 5}
local function run_ship(t, c, u, height, pitch, yaw, open)
    local push, lift, cabin = between(PUSH, c, u), between(LIFT_UP, c, u), between(CABIN, c, u)
    local flying = c > number["The ship"] and c < number["The moon base"]
    world.find("ship_legs").transform.position = vec3(0, flying and 0.45 * math.min(ease((u - 0.1) / 0.1) + (c == number["Back over the forest"] and 0 or 1), c == number["Down to the base"] and ease((0.72 - u) / 0.1) or 1) or 0, 0)
    -- By day, the lamps and the screens have to stand against the sun
    local light = frame == "ground" and 1 - 0.6 * ease((height - 20000) / 100000) or 0.4
    world.find("ship_lamp").light.intensity = 9 * cabin * light
    world.find("ship_lights").mesh.parameters = {bright = 5 * cabin * light}
    world.find("ship_keys").mesh.parameters = {bright = 2.2 * light}
    world.find("ship_desk_light").light.intensity = 0.5 * light
    local lamps = c == number["Down to the base"] and ease((u - 0.55) / 0.1) or c == number["The moon base"] and 1 - ease(u / 0.13) or c == number["The ship"] and 0.5 or 0
    for _, side in ipairs({"left", "right"}) do world.find("ship_beam_" .. side).light.intensity = 900 * lamps * (c == number["The ship"] and 0 or 1) end
    world.find("ship_glow").mesh.parameters = {push = push, lift = lift, lamps = lamps}
    -- The screens of a parked ship stand still, so that the light probes around it can rest
    if c >= number["The moon base"] then
        t = begin[number["The moon base"]]
        height, yaw, pitch = select(2, place(t)), view(t)
    end
    local a, b = vec3(place(t - 0.1)), vec3(place(t + 0.1))
    local pace = (b - a):length() / 0.2
    local away = frame == "moon" and shared.moon_away - height or height
    -- Halfway, down is where the moon is
    local tilt = c == number["To the moon"] and pitch - 180 * ease((u - 0.4) / 0.55) or pitch
    for name, kind in pairs(SCREENS) do
        world.find("ship_" .. name).mesh.parameters = {
            kind = kind, tilt = tilt, way = -yaw, height = math.max(0, kind == 4 and away or height) / 1000, speed = flying and pace / 1000 or 0,
            east = a.x / 1000, south = a.z / 1000, push = push, lift = lift, bright = (kind == 5 and 1.6 or 1.1) * light, open = open,
        }
    end
    -- The ship goes through what keeps the air in the hangar
    local field = world.find("base_field")
    if field then
        local through = frame == "moon" and a.z > 21 and b.z <= 21
        if through and not (crossed and time.seconds - crossed < 1) and not paused then audio.play_once("sounds/base_field.ogg", {volume = 0.6}) end
        if through then crossed = time.seconds end
        field.mesh.parameters = {hit = crossed and clamp((time.seconds - crossed) / 2.2, 0, 1) or 0}
    end
    -- Dust on the ground, as long as the engines reach it
    local dust = world.find("ship_dust")
    local low = (c == number["The ship"] or c == number["Back over the forest"]) and clamp(1 - (height - shared.pad[2] - 2.4) / 18, 0, 1) or 0
    dust.particles.emitting = lift * low > 0.05 and not leap
    dust.particles.rate = 260 * lift * low
end

-- The jump into the lake, and what is heard and seen around the camera there. Height is that of the eyes
bubbling = 0 -- seconds
local function dive(c, x, z, height, pace, dt)
    local near = world.find("lake_near")
    local first, last = number["Out of the car"], number["To the house"]
    local below = near and c > first and c <= last and height < shared.level
    for i = 0, 1 do world.find("lake_rays_" .. i).mesh.visible = below and true or false end
    if near then
        local part = function(name) return world.find("lake_near/" .. name) end
        part("motes").swarm.count = below and 4500 or 0
        local quiet = paused and 0 or 1
        local function loud(name, volume)
            local one = part("sound_" .. name).audio_source
            one.volume = volume < one.volume and math.max(volume, one.volume - dt * 2.5) or math.min(volume, one.volume + dt * 1.2)
        end
        loud("below", below and 0.75 * quiet or 0)
        loud("shore", not below and 0.30 * quiet or 0)
        -- Only when the film goes through the surface, and not when somebody jumps to another chapter
        if was_below ~= nil and below ~= was_below and not leap and quiet > 0 then
            if below then
                audio.play_once("sounds/lake_dive.ogg", {volume = 0.9})
                bubbling = 1.3
            else
                audio.play_once("sounds/lake_up.ogg", {volume = 0.7})
            end
        end
        -- The bubbles of the jump. They come up where the camera will be soon, because it swims out of them quickly
        if bubbling > 0 and below and dt > 0 then
            local ahead = vec3(place(shared.time + 0.45))
            for name, rate in pairs({burst = 420, burst_fine = 1100}) do
                local one = part(name)
                one.transform.position = vec3(ahead.x, ahead.y - 0.5, ahead.z)
                one:emit(math.ceil(rate * dt * bubbling))
            end
            bubbling = bubbling - dt
        end
        -- Steps on the boards
        if c == number["Into the lake"] and x > 745 and height > shared.level + 2.2 and pace > 0.5 and not leap and quiet > 0 then
            local step = math.floor((walked or 0) * 4.2 / (2 * math.pi) + 0.25)
            if step ~= last_step then
                last_step = step
                audio.play_once("sounds/lake_step_" .. (step * 7 % 4 + 1) .. ".ogg", {volume = 0.55, pitch = 0.94 + 0.03 * (step * 3 % 5)})
            end
        end
    end
    if near then was_below = below else was_below = nil end
end

-- From the garden to the end. The sounds of the woods, the car, the lake, and the house are where those move
local function move_sounds(t, dt, c, u, height, pace)
    local loud, pitch = {}, {}
    for name, list in pairs(HEARD) do loud[name] = between(list, c, u) end
    local push, lift = between(PUSH, c, u), between(LIFT_UP, c, u)
    loud.ship_engine, pitch.ship_engine = 0.6 * push ^ 0.7, 0.75 + 0.35 * push
    loud.ship_lift, pitch.ship_lift = 0.55 * lift, 0.55 + 0.45 * lift
    -- Air gets thinner by the same share with every kilometer, and with it what it does to the ship
    local flying = c > number["The ship"] and frame ~= "moon"
    local wind = flying and clamp(pace / 140, 0, 1) * math.exp(-math.max(height, 0) / 9000) or 0
    loud.ship_air, pitch.ship_air = 0.6 * wind, 0.8 + 0.3 * wind
    for name, volume in pairs(loud) do
        local one = world.find("sound_" .. name).audio_source
        volume = paused and 0 or volume
        -- Softly also when the film jumps
        one.volume, one.pitch = one.volume + clamp(volume - one.volume, -0.04, 0.04), pitch[name] or 1
    end
    if leap or dt <= 0 then return end
    for _, one in ipairs(ONCE) do
        local at = begin[one[1]] + one[2] * SECONDS[one[1]][2]
        if t - dt < at and at <= t then audio.play_once("sounds/" .. one[3] .. ".ogg", {volume = one[4], pitch = one[5] or 1}) end
    end
    -- Steps in the garden, on the ramp and the floor of the ship, and in the base
    local name, ground, strong = SECONDS[c][1], nil, 0.5
    if name == "To the house" and u > 0.31 and u < 0.94 or name == "The ship" and u > 0.06 and u < 0.56 then ground = "grass"
    elseif name == "The ship" and u < 0.86 or name == "The moon base" and u > 0.026 and u < 0.25 then ground = "ship"
    elseif name == "The moon base" then
        -- The echo of the hall is in them, and there is less of it on the carpet of the last room
        ground, strong = "base", u < 0.745 and 0.5 or 0.25
    end
    local step = math.floor((walked or 0) * 4.2 / (2 * math.pi) * 2 + 0.25)
    if ground and pace > 0.4 and step ~= last_foot then
        audio.play_once("sounds/" .. ground .. "_step_" .. (step * 3 % 4 + 1) .. ".ogg", {volume = strong, pitch = 0.94 + 0.03 * (step * 3 % 5)})
    end
    last_foot = step
end

function show(t, dt)
    local c, u = chapter_at(t)
    local which, since = looking(t)
    change_frame(which == "moon" and "lens" or which == "earth" and "ground" or c >= number["Down to the base"] and "moon" or c >= number["The space station"] and "orbit" or c == number["Up into space"] and u > 0.75 and "orbit" or "ground")
    stream(t)
    local x, y, z = place(t)
    local yaw, pitch = view(t)
    local height = y
    y = far_out(y - LIFT[frame])
    -- Steps. They fade where the camera floats, swims, or sits
    local before = vec3(place(t - 0.15))
    local now = vec3(place(t))
    local pace = (now - before):length() / 0.15
    local name = SECONDS[c][1]
    local feet = (name == "The telescope" or name == "The woods" or name == "To the house" and u > 0.3 or name == "The house" or name == "Into the lake" and u < 0.7 or name == "The moon base") and clamp(pace / 1.4, 0, 1.6) or 0
    walked = (walked or 0) + pace * dt
    feet = feet * (1 - ease(near_glass(t) * 2))
    y = y + 0.022 * feet * math.sin(walked * 4.2)
    local body = {x, height, z} -- it stays at the telescope
    local near_it, glass = eyepieces(t)
    -- What is beside the glass gets dark while the eye comes close
    local hole = which and 0 or glass and GLASS + 1.7 * (1 - ease((near_it - 0.55) / 0.45)) or 3
    local zoom, far, lens = nil, nil, {on = 0, hole = hole, soft = 0.012 + 0.9 * (1 - ease((near_it - 0.55) / 0.45))}
    if which then
        local p
        p, yaw, pitch, zoom, far, lens = through(which, since)
        x, y, z = p.x, p.y, p.z
        height = y
    end
    if hole < 3 or had_hole then entity.film.parameters, had_hole = lens, hole < 3 end
    entity.transform.position, entity.transform.rotation = vec3(x, y, z), vec3(pitch, yaw, 0)
    entity.camera.fov = zoom or name == "The drive" and 62 + 10 * ease(u / 0.5) * ease((1 - u) / 0.15) or 62

    -- Black plates at both sides of the round picture. The lens bends its edge and blurs it, so it needs a little more than it shows
    for side, one in pairs({[-1] = "beside_left", [1] = "beside_right"}) do
        local plate = world.find(one)
        plate.mesh.visible = which ~= nil
        if which then
            -- Far away from the Earth, places are only exact to some meters, so there they stand farther from the eye
            local away = math.max(1, 0.02 * far)
            local high = 2 * away * math.tan(math.rad(zoom) / 2)
            plate.transform.position, plate.transform.scale = vec3(side * high * (0.52 + lens.blur + 1.5), 0, -away), vec3(3 * high, 3 * high, 0.001 * away)
        end
    end

    local stars = world.find("star_ball")
    -- On the way to the moon, these stars take over from those of the sky, and its sun goes out of sight, because the sky of the
    -- Earth ends with this chapter. The sun at the moon comes from the right, and the ball has its light already
    local leaving = name == "To the moon" and u or (frame == "moon" or frame == "lens") and 1 or 0
    stars.mesh.visible, stars.transform.position = leaving > 0.25, vec3(x, y, z)
    stars.mesh.parameters = {bright = ease((leaving - 0.25) / 0.25) * (which and 2 * ease(since / 1.5) or c >= number["The moon base"] and 0.4 or 0.7), turned = frame == "moon" and 0 or 1}
    local near = frame == "lens" and 1 or frame == "moon" and (c >= number["The moon base"] and 1 or ease(u * SECONDS[c][2] / 1.5)) or 0
    -- From the Earth, one looks at the base when the sun is on the side with the window. Who walks through the base sees the land
    -- from its window with long shadows that point toward them. The sun moves while the ship has landed, and only looks at a wall
    sun.transform.rotation = frame == "lens" and vec3(-22, -29, 0) or c >= number["The moon base"] and vec3(-15, -46, 0) or vec3(-24, 60, 0)
    sun.light.shadow_distance = frame == "lens" and 300 or 220
    -- While they dance, one of them has the camera in its hands
    for _, part in ipairs(RECORDER) do world.find("alien_left_recorder_" .. part).mesh.visible = which ~= "moon" end
    if which == "moon" then moon.transform.position = vec3(0, far < 4e6 and HIGH or -4e8, 0) end
    if (which == "earth") ~= from_moon then
        from_moon = which == "earth"
        for _, one in ipairs({"country", "region", "continent"}) do world.find(one).mesh.parameters = {towns = from_moon and 2.5 or 0, trees = one == "country" and shared.far_trees or nil} end
    end
    sun.light.intensity = 11 * near
    if which == "earth" then
        -- The flat maps are sharper than the ball, and take its place when they fill the whole lens. Then the eye goes through the clouds
        local below, white = world.find("earth_below"), 0.5 * ease((math.log(far) - math.log(4e5)) / math.log(10))
        below.mesh.visible = far > 1.5e7
        below.mesh.parameters = {globe = 1, latitude = 46, longitude = 4, clouds_ = 0.5, towns = 2.5}
        for _, one in ipairs({"country", "region", "continent"}) do world.find(one).mesh.visible = far <= 1.5e7 end
        for _, one in ipairs({"region", "continent"}) do world.find(one).mesh.parameters = {towns = 2.5, clouds_ = white} end
        local same = 1 - ease((math.log(far) - math.log(1.2e4)) / math.log(40))
        world.find("country").mesh.parameters = {towns = 2.5, clouds_ = white, trees = shared.far_trees, close_ = same}
        -- The real forest is a square of three kilometers. Woods that are only painted hide its edge
        local woods = world.find("woods_from_above")
        woods.mesh.visible, woods.mesh.parameters = far < 1.5e7 and far > 900, {towns = 2.5, clouds_ = white, over = 1, close_ = same, whole = ease((math.log(far) - math.log(7000)) / math.log(3))}
        -- Under the painted woods, the tops of real trees would show
        for _, tree in ipairs({"spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b"}) do world.find(tree .. "_far").mesh.visible = far < 2.2e4 end
        -- By moonlight, nobody sees much color. Here it is much brighter than the real one
        entity.film.saturation = 0.96 - 0.46 * ease((20000 - far) / 15000)
    end
    ball.mesh.parameters = {globe = 1, lit = near < 1 and 1 or 0, latitude = near > 0 and shared.moon_site[1] or 0, longitude = near > 0 and shared.moon_site[2] or 0}
    -- Close to the ground, the land with craters hides the ball. Light probes in the base would draw it again and again
    ball.mesh.visible = frame ~= "moon" or height > 5000
    move_car(c, u, dt)
    local open = move_ship(c, u, x, y, z, yaw, pitch)
    run_ship(t, c, u, height, pitch, yaw, open)
    dive(c, x, z, height, pace, dt)
    move_sounds(t, dt, c, u, height, pace)
    local sky = world.find("sky")
    if sky then
        sky.atmosphere.time = which and 2.6 or hour(c, u, height)
        sky.atmosphere.shadow_distance = which and 150 or between(SHADOWS, c, u)
        -- In a night of summer, the moon is so low that trees hide it. At the telescope, it is where that looks to, and at the
        -- end, it is behind whoever looks down from there
        local high = t < moment("moon_off") and -77.7 or which == "earth" and 87.6 or 0
        if high ~= moon_high or leap then
            moon_high = high
            sky.atmosphere.day, sky.atmosphere.north = high ~= 0 and 355 or 172, high
        end
        sky.atmosphere.clouds = which and (which == "earth" and far > 3000 and 0 or 0.06) or between(CLOUDS, c, u)
        -- From space, all the air of the Earth is in front of the land, which would hide it behind a blue veil
        local out = ease((height - 8000) / 90000)
        sky.atmosphere.haze, sky.atmosphere.air_before_land = 0.9 - 0.75 * out, 1 - 0.62 * out
        local left = name == "To the moon" and u or 0
        sky.atmosphere.stars, sky.atmosphere.moonlight = (1 + 5 * out) * (1 - ease((left - 0.25) / 0.25)), 4 * (1 - out)
        if which then sky.atmosphere.haze, sky.atmosphere.air_before_land, sky.atmosphere.moonlight = 0.3, 0.02 + 0.10 * ease((9.5 - math.log(far)) / 2), 5 * ease((7 - math.log(far) / math.log(10)) / 1.5) end
        sky.atmosphere.sunlight = 1 - ease((left - 0.5) / 0.45)
    end
    local now = not which and hour(c, u, height) > SUNRISE
    if now ~= day then
        day = now
        for _, one in ipairs(by_night) do one.mesh.visible = not day end
        for _, one in ipairs(by_day) do one.mesh.visible = day end
    end
    -- Down in the lake, nobody sees the forest, except through the round window above, where the view goes up steeply enough. Its
    -- shadows stay, because they fall on the water
    local now_deep = name == "Under water" and height < shared.level - 1.2 and pitch < 4
    if now_deep ~= deep then
        deep = now_deep
        for _, one in ipairs(forest) do one.mesh.visible = not deep end
    end
    local lit = which and 0 or name == "The telescope" and 1 - ease((u - 0.17) / 0.06) or name == "The woods" and ease(u / 0.05) or name == "Into the car" and (1 - 0.6 * ease(u / 0.25)) * (1 - ease((u - 0.55) / 0.15)) or name == "Under water" and 0.5 or name == "The house" and u < 0.94 and 0.5 * (shared.flicker or 1) or 0
    move_torch(x, y, z, yaw, pitch, feet, lit)
    -- In the house, it would shine through the walls. In the woods, nobody sees the difference, and it costs time
    spill.light.shadows = name == "The house"
    -- From more than 50 / falloff meters above it, the engine draws any fog as a wall
    world.find("fog").fog.density = which and (which == "earth" and 0.0012 * ease((280 - far) / 200) or 0) or between(MIST, c, u)
    local blue = which and 0 or between(MORNING, c, u)
    world.find("fog").fog.color = vec3(1 - 0.52 * blue, 1 - 0.20 * blue, 1)
    -- Most of the picture is black in space, which would make the rest too bright. So would the dark inside of the car by day
    -- On the way up, it becomes the one for space little by little
    local ground = 4 - 3.1 * ease(((shared.hour or 0) - 4.2) / 1.6)
    entity.auto_exposure.max = frame == "ground" and ground + (0.15 - ground) * ease((height - 5000) / 90000) or c >= number["The moon base"] and 1 - 0.5 * (c == #SECONDS and 1 or ease((u - 0.72) / 0.28)) or 0.15
    -- Through a telescope, somebody else has set the light. Nothing may get brighter and darker on the way down. While the eye
    -- comes closer, the light stays as it was, and the glass is brighter or darker by what will change
    local eyes, light = entity.auto_exposure, which and light_in(which, far) or nil
    if glass then
        local was = glass == "earth_on" and eyes.max or NIGHT
        local set = ease(near_it / 0.4)
        eyes.min, eyes.max = -3 + (was + 3) * set, eyes.max + (was - eyes.max) * set
    elseif light then
        eyes.min, eyes.max = light, light
    else
        eyes.min = -3
    end
    eyes.to_dark, eyes.to_bright = light and 0 or 2.5, light and 0 or 1
    -- The rooms of the house are dark, but by day one can see in them
    if name == "The house" then entity.auto_exposure.max = 0.1 + GLOOM * ease((1 - u) / 0.05) end
    -- The eye gets used to the dark below the roof of the porch, before the door
    if name == "To the house" then entity.auto_exposure.max = 0.1 + GLOOM * ease((u - 0.78) / 0.2) end
    -- It starts and ends in the dark
    entity.camera.exposure = math.max(-12, -12 * (1 - clamp(t / 2.5, 0, 1)) - 12 * clamp((t - shared.long + 2.5) / 2.5, 0, 1))
    shared.walked, shared.leap, shared.lens, shared.watched, shared.visited = walked, leap, which, which == "moon" and since or 0, which == "earth" and since or 0
    shared.chapter, shared.time, shared.hour, shared.frame, shared.place = c, t, hour(c, u, height), frame, body

    -- It belongs to the film, so it always shows. The other words are for whoever presses F1
    local said = t - moment("moon_off") + SAYS[2]
    local subtitle = world.find("subtitle").text
    subtitle.value = said >= 0 and said < SAYS[3] and SAYS[1] or ""
    subtitle.opacity = ease(said / 0.25) * ease((SAYS[3] - said) / 0.5)

    local title, small, keys = world.find("title"), world.find("clock"), world.find("keys")
    local h = shared.hour
    title.text.value = words and string.format("%d  %s", c, name) or ""
    small.text.value = words and string.format("%d:%02d of %d:%02d     day time %02d:%02d     %gx%s", t // 60, math.floor(t % 60), shared.long // 60, math.floor(shared.long % 60),
        math.floor(h), math.floor(h % 1 * 60), SPEEDS[speed], paused and "  paused" or "") or ""
    keys.text.value = words and time.seconds - asked < 9 and "Left and right: chapters     Up and down: speed     Space: pause     R: again     F1: words" or ""
end

-- To a second of the film. Tests use it too
function go(t)
    clock, leap = clamp(t, 0, shared.long), true
    world.cut()
end

function update(dt)
    plan()
    if input.pressed("quit") then world.quit() end
    if input.pressed("pause") then paused = not paused end
    if input.pressed("words") then words, asked = not words, time.seconds end
    if input.pressed("faster") then speed = math.min(#SPEEDS, speed + 1) end
    if input.pressed("slower") then speed = math.max(1, speed - 1) end
    local c = chapter_at(clock)
    if input.pressed("again") then go(0) end
    if input.pressed("next") and c < #SECONDS then go(begin[c + 1]) end
    -- As on a music player: first to the start of this chapter, then to the one before
    if input.pressed("back") then go(clock - begin[c] > 2 and begin[c] or begin[math.max(1, c - 1)]) end
    local gone = paused and 0 or dt * SPEEDS[speed]
    clock = math.min(shared.long, clock + gone)
    show(clock, gone)
    leap = false
    -- Whoever goes back or starts again in this time stays
    over = clock >= shared.long and not paused and (over or 0) + dt or 0
    shared.closes = over > 0 and math.max(0, CLOSES - over) or nil
    if over > 0 and words then
        world.find("keys").text.value = string.format("The end. Closes in %d s     R: again", math.ceil(shared.closes))
    end
    if over >= CLOSES then world.quit() end
end
