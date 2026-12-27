-- Flies from a hangar on Earth into a base on the moon without a cut, at true scale.
--
-- Positions in the engine have 32 bits, which is a step of 32 meters at the distance of the moon.
-- So there are two frames: at first, the hangar is at the origin. Halfway, in empty space, the
-- origin moves to the base, whose up points to Earth.

local WAY = 384400000
local SWITCH = 80 -- seconds
local END = 108.4
local LATER = SWITCH - 51.6

-- The way around the space station: when, how far from its middle, and from which side to which, in
-- degrees.
local STATION = vec3(0, 400000, -14000)
local AROUND = {from = 55, to = 68, away = 88, first = 25, last = 265, low = 9, high = 36}

-- Seconds, x, height, z, and the turn and tilt of the camera in degrees.
local EARTH = {
    {0, 0, 1.8, 27, 0, 0}, {4, 0.3, 2.1, 17, 24, -2}, {8, -0.3, 2.2, 3, -24, -2}, {11.5, 0, 2.2, -12, 10, 0},
    {14.5, 0, 2.2, -29, 0, 1}, {17, 0, 3.4, -60, 0, 0}, {20.5, 0, 6, -210, 8, -2}, {24, 4, 11, -560, -8, -3},
    {28, 20, 22, -1350, 0, -5}, {31.5, 30, 70, -2100, 0, -8}, {34.5, 20, 420, -2800, 0, -14}, {38, 0, 2600, -3900, 0, -20},
    {42, 0, 14000, -5600, 0, -24}, {46, 0, 60000, -8000, 0, -24}, {50, 0, 200000, -11000, 0, -26}, {AROUND.from, 0, 400000, -13900, 0, 0},
}
local AWAY = {
    {AROUND.to, 0, 400000, 0, 0, 0}, {70.5, 0, 401200, STATION.z, 0, -86}, {73, 0, 2500000, STATION.z, 0, -84},
    {75.5, 0, 16000000, STATION.z, 0, -88}, {77.5, 0, 45000000, STATION.z, 0, -60}, {79, 0, 90000000, STATION.z, 0, 60}, {SWITCH, 0, 130000000, STATION.z, 0, 96},
}
local MOON = {
    {51.6, 0, WAY - 130000000, 3500, 0, -84}, {53.5, 0, 40000000, 3500, 0, -86}, {56.5, 0, 3500000, 3500, 0, -80}, {59.5, 0, 200000, 3600, 0, -50},
    {62, 0, 14000, 3300, 0, -28}, {64.5, 0, 900, 1900, 0, -20}, {67, 0, 60, 620, 0, -6}, {69, 0, 9, 190, 0, -1},
    {71, 0, 2.2, 56, 0, 0}, {72.5, 0, 1.7, 30, 0, 0}, {75, 0.2, 1.7, 14, 20, -3}, {77.5, -0.2, 1.7, -4, -20, -3}, {80, 0, 1.7, -22, 0, 0},
}
for _, key in ipairs(MOON) do key[1] = key[1] + LATER end

-- What each place needs, and when. The camera sees none of it earlier or later.
local STREAM = {
    {name = "hangar", from = 0, to = 36}, {name = "country", from = 9, to = SWITCH}, {name = "land", from = 9, to = 73},
    {name = "orbit", from = 44, to = SWITCH}, {name = "moon_ball", from = 44, to = 199}, {name = "moon", from = 54 + LATER, to = 199},
    {name = "base", from = 63 + LATER, to = 199},
}
local function curve(keys, t, column, bend)
    local i = 1
    while i < #keys - 1 and t >= keys[i + 1][1] do i = i + 1 end
    local function value(k) return bend and math.log(1 + keys[k][column] / 5) or keys[k][column] end
    local function slope(k)
        if k == 1 or k == #keys then return 0 end
        local before = (value(k) - value(k - 1)) / (keys[k][1] - keys[k - 1][1])
        local after = (value(k + 1) - value(k)) / (keys[k + 1][1] - keys[k][1])
        if before * after <= 0 then return 0 end
        return 2 * before * after / (before + after) -- never goes past a key
    end
    local wide = keys[i + 1][1] - keys[i][1]
    local s = math.max(0, math.min(1, (t - keys[i][1]) / wide))
    local a, b = value(i), value(i + 1)
    if t >= keys[#keys][1] then return keys[#keys][column] end
    local result = a + (3 * (b - a) - wide * (2 * slope(i) + slope(i + 1))) * s * s
        + wide * slope(i) * s + (2 * (a - b) + wide * (slope(i) + slope(i + 1))) * s * s * s
    return bend and 5 * (math.exp(result) - 1) or result
end

-- Where the camera is on its way around the station, and how it has to turn to see it.
local function around(t)
    local s = math.max(0, math.min(1, (t - AROUND.from) / (AROUND.to - AROUND.from)))
    s = s * s * (3 - 2 * s)
    local side = math.rad(AROUND.first + (AROUND.last - AROUND.first) * s)
    local up = math.rad(AROUND.low + (AROUND.high - AROUND.low) * s)
    local offset = vec3(math.sin(side) * math.cos(up), math.sin(up), math.cos(side) * math.cos(up)) * AROUND.away
    return STATION + offset, math.deg(side), -math.deg(up)
end

-- The ways to and from the station end where the way around it does.
local function join(key, t)
    local place, turn, tilt = around(t)
    if turn > 180 then turn = turn - 360 end
    key[2], key[3], key[4], key[5], key[6] = place.x, place.y, place.z, turn, tilt
end
join(EARTH[#EARTH], AROUND.from)
join(AWAY[1], AROUND.to)

function start()
    mode = world.find("mode_burst") and "burst" or world.find("mode_spread") and "spread" or "resident"
    switched = false
    waiting = {}
    -- For a look at one part of the flight, also with another speed.
    local place = world.find("begin") and world.find("begin").transform.position or vec3(0, 1, 0)
    begin, speed = place.x, place.y
end

-- To the frame of the moon: half a turn around X.
local function over(entity)
    local p, r = entity.transform.position, entity.transform.rotation
    entity.transform.position = vec3(p.x, WAY - p.y, -p.z)
    entity.transform.rotation = vec3(r.x > 90 and r.x - 180 or r.x + 180, r.y, r.z)
end

local function stream(t)
    if mode == "resident" then return end
    for _, place in ipairs(STREAM) do
        if not place.here and not place.gone and t >= place.from and t < place.to then
            place.here = true
            if mode == "burst" or place.name == "moon_ball" then
                world.spawn(place.name, {prefab = "zones/" .. place.name .. ".prefab.json"})
            else
                world.spawn(place.name, {transform = {}})
                for _, part in ipairs(shared.zones[place.name]) do waiting[#waiting + 1] = {place.name, part} end
            end
        elseif place.here and t >= place.to then
            place.here, place.gone = false, true
            world.find(place.name):destroy()
        end
    end
    -- What was asked for before the first picture comes at once, then one thing in every second tick.
    local count = time.tick == 0 and #waiting or time.tick % 2 == 0 and 1 or 0
    for _ = 1, math.min(count, #waiting) do
        local parent, part = table.unpack(table.remove(waiting, 1))
        if world.find(parent) then
            local parts = {parent = parent}
            for key, value in pairs(part.parts) do parts[key] = value end
            world.spawn(part.name, parts)
        end
    end
end

local function open(name, from, t)
    local door = world.find(name)
    if not door then return end
    home = home or {}
    home[name] = home[name] or door.transform.position
    door.transform.position = home[name] + vec3(0, math.max(0, math.min(1, (t - from) / 1.6)) * 6.4, 0)
end

function update(dt)
    local t = begin + time.tick / 60 * speed
    stream(t)
    local prefix = mode ~= "spread" and {hangar = "hangar/", base = "base/"} or {hangar = "", base = ""}
    if t > 12 and t < 15 then open(prefix.hangar .. "hangar_door", 12, t) end
    if t > 69.8 + LATER and t < 73 + LATER then open(prefix.base .. "base_door", 69.8 + LATER, t) end
    local keys = t < AROUND.from and EARTH or t < SWITCH and AWAY or MOON
    if t >= SWITCH and not switched then
        switched = true
        for _, name in ipairs(mode == "resident" and {"hangar", "country", "land", "orbit", "moon", "base", "moon_ball"} or {"moon_ball"}) do
            local place = world.find(name)
            if place then over(place) end
        end
        -- The air belongs to the frame of Earth. From here on, there are only stars and one sun.
        world.find("air"):destroy()
        world.spawn("stars", {environment = {image = "maps/stars.hdr", intensity = 0.02, sun = false, occlusion_radius = 1}})
        world.spawn("sun", {transform = {rotation = {-24, 120, 0}}, light = {type = "directional", intensity = 5.5, shadow_distance = 220}})
        world.cut()
    end
    if t >= AROUND.from and t < AROUND.to then
        local place, turn, tilt = around(t)
        entity.transform.position, entity.transform.rotation = place, vec3(tilt, turn, 0)
    else
        entity.transform.position = vec3(curve(keys, t, 2), curve(keys, t, 3, true), curve(keys, t, 4))
        entity.transform.rotation = vec3(curve(keys, t, 6), curve(keys, t, 5), 0)
    end
end
