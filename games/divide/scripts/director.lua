-- Runs the whole film: which place is on, where the camera is, where the line is, and every cut.
-- Everything is counted in beats of the music. A beat is 30 ticks, so a cut on a beat is exact.

local BEAT = 30
local LEAD = 300 -- Ticks in the dark at the start, in which every place is drawn once so that no cut has to wait for it
local LAST = 138

local shots, cues, chapters = {}, {}, {}
local here, shot_now, cue_next = nil, 0, 1
local shake, flash = 0, 0

-- Small helpers ----------------------------------------------------------------------------------------------
local function clamp(x, a, b) return math.max(a, math.min(b, x)) end
local function mix(a, b, u) return a + (b - a) * u end
local function ease(u) u = clamp(u, 0, 1) return u * u * (3 - 2 * u) end
local function part(x, a, b) return clamp((x - a) / (b - a), 0, 1) end

-- The value at x of a smooth line through points {x, value}
local function along(points, x)
    if x <= points[1][1] then return points[1][2] end
    for i = 2, #points do
        if x <= points[i][1] then
            local a, b = points[i - 1], points[i]
            return mix(a[2], b[2], ease((x - a[1]) / (b[1] - a[1])))
        end
    end
    return points[#points][2]
end

local function find(name) return (assert(world.find(name), name)) end
local function place(set, x, y, z) return vec3(shared.sets[set] + x, y, z) end
local function hear(name, volume, pitch) audio.play_once("sounds/" .. name .. ".wav", {volume = volume, pitch = pitch or 1, group = "effects"}) end
local function jolt(amount, light)
    shake = math.max(shake, amount)
    flash = math.max(flash, light or 0)
end
local function shot(beat, set, camera) shots[#shots + 1] = {at = beat, set = set, camera = camera} end
local function cue(beat, act) cues[#cues + 1] = {at = beat, act = act} end
-- The line is at the points {beats since the start, share of the width}, and leans by the angles
local function chapter(beat, title, line, lean) chapters[#chapters + 1] = {at = beat, title = title, line = line, lean = lean or {{0, 0}}} end

-- How each place looks ---------------------------------------------------------------------------------------
-- The same light almost everywhere, or the light that bounces in the rooms would begin anew after each cut
local DIM = {0.011, 0.013, 0.019}
local STUDIO = {ambient = DIM, exposure = 0.2}
local LOOKS = {
    coast = {exposure = 0.0},
    car = STUDIO,
    steel = STUDIO,
    cloth = STUDIO,
    skin = STUDIO,
    glass = STUDIO,
    alley = {ambient = DIM, exposure = 1.0, haze = 0.006},
    court = {ambient = DIM, exposure = 0.9, haze = 0.004},
    rooms = {ambient = DIM, exposure = 0.25},
    hall = {ambient = {0.11, 0.14, 0.19}, exposure = 0.35, haze = 0.004},
    shader = {ambient = DIM, exposure = 0.3},
    dust = {ambient = DIM, exposure = 0.2},
}
local AIR = {time = 10.5, day = 160, latitude = 48, clouds = 0.42, wind = 60, wind_direction = 20, shadow_distance = 260, haze = 1.2}
local ORDER = {"coast", "car", "steel", "cloth", "skin", "glass", "court", "alley", "hall", "shader", "dust", "rooms"}

-- The light in the rooms is on all the time, or its bounces would have to begin anew when the film gets there
local ALWAYS = {rooms = true}
local function show(set, on)
    if ALWAYS[set] then return end
    for _, thing in ipairs(members[set]) do
        if thing.mesh then thing.entity.mesh.visible = on end
        if thing.light then thing.entity.light.intensity = on and thing.light or 0 end
    end
end

-- A picture has room for 4 boxes of light probes. The tunnel gets one while the film is in it, and the rooms
-- have theirs the rest of the time, so that their light is there when the film arrives
local function light_up(tunnel)
    if tunnel == (tunnel_light.light_probes ~= nil) then return end
    if tunnel then
        for _, one in ipairs(room_lights) do one:remove("light_probes") end
        tunnel_light:add("light_probes", {size = vec3(62, 5, 6), spacing = 1.7})
    else
        tunnel_light:remove("light_probes")
        for _, one in ipairs(room_lights) do one:add("light_probes", {size = vec3(9, 4.2, 9), spacing = 1.1}) end
    end
end

local function enter(set)
    if here == set then return end
    if here then show(here, false) end
    if here == "coast" then sky:remove("atmosphere") end
    here = set
    show(set, true)
    local look = LOOKS[set]
    if set == "coast" then
        sky:add("atmosphere", AIR)
        sky.environment.color = vec3(1, 1, 1)
        sky_old.environment.color = vec3(1, 1, 1)
        sky_old.environment.image = "skies/dusk.hdr"
        sky_old.environment.rotation = 60
    else
        local ambient = vec3(look.ambient[1], look.ambient[2], look.ambient[3])
        sky_old.environment.image = ""
        sky_old.environment.intensity = 1
        sky.environment.color = ambient
        sky_old.environment.color = ambient
    end
    fog.fog.density = look.haze or 0
end

-- What each place does while it is on ------------------------------------------------------------------------
local function float_all()
    for i, one in ipairs(floats) do
        local at = shared.floats[i]
        local spot = place("coast", at[1], 0, at[2])
        local y = water.height(spot) or 0
        local up = water.normal(spot) or vec3(0, 1, 0)
        -- Larger things follow the waves less
        up = (up + vec3(0, at[4] * 0.12, 0)):normalized()
        local turn = math.rad(at[3])
        one.transform.position = vec3(spot.x, y, spot.z)
        one:look_at(one.transform.position + vec3(math.sin(turn), 0, math.cos(turn)), up)
    end
end

local hour = 15
local RUN = {
    coast = function(beat)
        if beat < 12 then hour = mix(8.5, 15.5, part(beat, 8, 12))
        elseif beat < 16 then hour = mix(18.5, 20.25, part(beat, 12, 16))
        elseif beat < 20 then hour = 9.2
        elseif beat < 22 then hour = 17.6
        elseif beat < 104 then hour = AIR.time
        elseif beat < 105 then hour = 17.6
        elseif beat < 110 then hour = 18.6
        elseif beat < 120 then hour = 9.2
        else hour = 19.6 + 1.5 * part(beat, 120, 138) end
        if sky.atmosphere then sky.atmosphere.time = hour end
        float_all()
    end,
    court = function(beat)
        for i, at in ipairs(shared.court) do
            local turn = math.rad(at[3] + at[4] * beat * 24)
            local spot = place("court", at[1] + 1.25 * math.sin(turn), 0, at[2] + 1.25 * math.cos(turn))
            lamps[i].transform.position = spot + vec3(0, 1.65, 0)
            for _, one in ipairs(glows[i]) do one.transform.position = spot + vec3(0, 1.4, 0) end
        end
    end,
    alley = function(beat)
        local since = beat - 40
        for i, one in ipairs(decals) do
            local over = since - shared.decals[i]
            one.decal.opacity = (beat > 60 or over >= 0) and 1 or 0
            -- It lands on the wall: large at first, and then as large as it is
            local size = 1 + 0.5 * math.exp(-math.max(over, 0) * 9)
            one.transform.scale = vec3(size, size, 1)
        end
    end,
    shader = function(beat)
        local up = beat < 100 and mix(-0.15, 1.55, 0.5 - 0.5 * math.cos((beat - 80) * math.pi / 4)) or 0.6
        change.mesh.parameters = {height = up}
        local turn = beat * 14
        for _, one in ipairs(turning) do one.transform.rotation = vec3(0, 180 + 24 * math.sin(math.rad(turn)), 0) end
    end,
}

-- The shots --------------------------------------------------------------------------------------------------
-- A camera function gets the beats since the cut, and 0 to 1 over the length of the shot. It returns the
-- position, the point that it looks at, the field of view, and if they are not the usual ones, the f-stop,
-- the distance that is in focus, the tilt, and stops of exposure.

-- 0-8: the line
shot(0, "coast", function(t, u) return place("coast", 150, 14, 120), place("coast", 10, 24, -50), 40 end)

chapter(8, "SKY, TIME OF DAY, AND CLOUDS", {{0, 0.5}, {4, 0.5}, {5.5, 0.34}, {8, 0.62}})
shot(8, "coast", function(t, u) return place("coast", mix(118, 104, u), mix(9, 12, u), mix(74, 66, u)), place("coast", 4, mix(38, 44, u), -52), 58 end)
shot(12, "coast", function(t, u) return place("coast", mix(84, 78, u), 24, mix(26, 18, u)), place("coast", mix(12, 6, u), 44, -48), 56, nil, nil, nil, 0, 2.0 * ease(part(u, 0.3, 1)) end)

chapter(16, "WATER WITH REAL WAVES", {{0, 0.62}, {2, 0.45}, {4, 0.55}, {6, 0.42}, {8, 0.5}}, {{0, 0}, {4, -6}, {8, 0}})
shot(16, "coast", function(t, u) return place("coast", mix(82, 78, u), 2.6, mix(78, 74, u)), place("coast", 62, 1.8, 52), 46 end)
shot(20, "coast", function(t, u) return place("coast", mix(112, 104, u), mix(5.0, 3.4, u), mix(122, 116, u)), place("coast", 78, 2.0, 40), 40 end)
shot(22, "coast", function(t, u) return place("coast", mix(82, 76, u), mix(6, 8, u), mix(74, 76, u)), place("coast", 69, 0.4, 61), 46 end)

chapter(24, "EYES THAT GET USED TO THE LIGHT", {{0, 0.5}, {8, 0.5}}, {{0, 0}, {8, 0}})
shot(24, "coast", function(t, u)
    local p = shared.tunnel
    -- From deep inside to the open end
    local x = mix(40, 0.6, ease(u * 0.94 + 0.03))
    return vec3(p[1] + x, p[2] + 1.75, p[3] + 0.2 * math.sin(t * 2.4)), vec3(p[1] - 148, mix(p[2] + 1.75, 24, ease(part(u, 0.4, 0.9))), p[3] - 6), 58, nil, nil, nil, 2.2, -2.2
end)

chapter(32, "SHADOWS FROM 100 LAMPS", {{0, 0.5}, {3, 0.36}, {6, 0.64}, {8, 0.5}}, {{0, 0}, {4, 5}, {8, 0}})
shot(32, "court", function(t, u) return place("court", mix(9, 5, u), mix(8.4, 6.6, u), mix(11, 8.6, u)), place("court", 0.6, 0.2, 0.2), 46 end)
shot(36, "court", function(t, u) return place("court", mix(-3, -0.6, u), mix(4.4, 5.0, u), mix(7.4, 6.0, u)), place("court", mix(-0.5, 0, u), 0.2, 0.4), 50 end)

chapter(40, "DECALS", {{0, 0.30}, {4, 0.24}, {8, 0.36}}, {{0, -5}, {8, 5}})
shot(40, "alley", function(t, u) return place("alley", mix(2.3, 1.9, u), 1.75, mix(-0.4, -1.6, u)), place("alley", -2.2, 1.25, -8.0), 60 end)
shot(42, "alley", function(t, u) return place("alley", mix(-2.6, -2.2, u), 1.8, mix(-4.6, -5.6, u)), place("alley", 4.4, 1.45, -8.8), 60 end)
shot(44, "alley", function(t, u) return place("alley", mix(1.9, 2.1, u), 1.62, mix(-4.0, -8.6, u)), place("alley", 4.4, 1.55, mix(-6.4, -11.0, u)), 52 end)
shot(46, "alley", function(t, u) return place("alley", 1.4, mix(2.6, 3.0, u), mix(-0.6, 0.6, u)), place("alley", 0.4, 0.5, -10), 58 end)

chapter(48, "CAR PAINT", {{0, 0.5}, {2, 0.44}})
shot(48, "car", function(t, u) return place("car", mix(-3.6, -2.7, u), mix(1.25, 1.05, u), mix(3.5, 3.9, u)), place("car", 0, 0.62, 0.1), 36 end)
chapter(50, "BRUSHED METAL", {{0, 0.44}, {2, 0.55}})
shot(50, "steel", function(t, u) return place("steel", mix(-0.5, 0.5, u), mix(1.7, 1.5, u), 3.7), place("steel", 0, 1.1, 0), 34 end)
chapter(52, "CLOTH", {{0, 0.55}, {2, 0.45}})
shot(52, "cloth", function(t, u) return place("cloth", mix(0.5, -0.4, u), 1.5, 3.4), place("cloth", 0, 0.86, 0), 32 end)
chapter(54, "SKIN", {{0, 0.45}, {2, 0.53}})
shot(54, "skin", function(t, u) return place("skin", mix(-0.18, 0.12, u), 1.76, -2.05), place("skin", 0, 1.68, 0), 30 end)

chapter(56, "GLASS THAT BENDS LIGHT", {{0, 0.30}, {3, 0.62}, {5.5, 0.40}, {8, 0.55}}, {{0, 8}, {4, -8}, {8, 6}})
shot(56, "glass", function(t, u) return place("glass", mix(-0.7, 0.7, u), mix(1.5, 1.7, u), 4.6), place("glass", 0, 1.5, 0), 38 end)
shot(60, "glass", function(t, u) return place("glass", mix(0.55, -0.45, u), mix(1.75, 1.6, u), 2.75), place("glass", mix(0.05, -0.05, u), 1.56, 0), 38 end)

chapter(64, "LIGHT THAT BOUNCES IN EVERY ROOM", {{0, 0.5}, {4, 0.5}, {6, 0.38}, {8, 0.58}})
shot(64, "rooms", function(t, u) return place("rooms", mix(0.35, -0.35, u), 1.75, mix(3.6, -14.5, u)), place("rooms", 0, 1.75, mix(-16, -34, u)), 66 end)

chapter(72, "NOTHING DRAWN THAT NOBODY SEES", {{0, 0.5}, {8, 0.5}})
shot(72, "hall", function(t, u) return place("hall", mix(-3.0, 2.4, u), mix(1.9, 2.3, u), mix(-6.5, -8.5, u)), place("hall", mix(1.0, 0.0, u), 1.6, -30), 56 end)
shot(76, "hall", function(t, u) return place("hall", mix(-12, -9, u), mix(6.0, 7.6, u), mix(-2, -5, u)), place("hall", mix(4, 2, u), 0.5, -36), 54 end)

chapter(80, "SHADERS OF YOUR OWN", {{0, 0.5}, {2, 0.18}, {4, 0.18}, {5.5, 0.55}, {6, 0.62}, {8, 0.28}}, {{0, 0}, {4, 10}, {8, -6}})
shot(80, "shader", function(t, u) return place("shader", mix(-0.7, 0.4, u), mix(1.9, 1.75, u), 4.6), place("shader", 0, 1.75, 0), 36 end)
shot(84, "shader", function(t, u) return place("shader", mix(-2.1, -1.5, u), 1.85, 2.35), place("shader", -1.1, 1.75, 0), 34 end)
shot(86, "shader", function(t, u) return place("shader", mix(1.9, 1.3, u), 1.8, 2.3), place("shader", 1.12, 1.76, 0), 34 end)

chapter(88, "A MILLION PARTICLES", {{0, 0.5}, {3, 0.42}, {8, 0.56}, {12, 0.30}}, {{0, 0}, {6, 8}, {12, -8}})
shot(88, "dust", function(t, u) local a = mix(0.5, 0.0, u) return place("dust", 8.4 * math.sin(a), mix(3.6, 3.0, u), 8.4 * math.cos(a)), place("dust", 0, 1.7, 0), 50 end)
shot(92, "dust", function(t, u) local a = mix(0.1, -0.3, u) return place("dust", 7.6 * math.sin(a), mix(1.0, 2.2, u), 7.6 * math.cos(a)), place("dust", 0, 2.0, 0), 58 end)
shot(96, "dust", function(t, u) local a = mix(-0.8, -0.4, u) return place("dust", 6.4 * math.sin(a), mix(4.6, 4.0, u), 6.4 * math.cos(a)), place("dust", 0, 1.2, 0), 52 end)

chapter(100, "SHARPER, WITH A THIRD OF THE PIXELS", {{0, 0.4}, {4, 0.6}})
shot(100, "coast", function(t, u) return place("coast", mix(35, 34, u), 41.0, mix(-31, -32, u)), place("coast", 22, 40.8, -44), 34 end)

-- 104-120: everything at once, and the line goes over all of it
chapter(104, "", {{0, 0.6}, {4, 0.35}, {8, 0.7}, {12, 0.25}, {15.5, 0.12}, {16, 0.0}}, {{0, 0}, {2, 25}, {5, -25}, {8, 30}, {12, -30}, {15, 0}})
shot(104, "coast", function(t, u) return place("coast", 78, 1.9, 77), place("coast", 60, 2.2, 45), 44 end)
shot(105, "car", function(t, u) return place("car", mix(-1.9, -1.5, u), 0.8, 3.2), place("car", -0.4, 0.62, 0.8), 40 end)
shot(106, "court", function(t, u) return place("court", mix(-8, -7.4, u), 4.2, 9), place("court", -1, 0.6, 0), 52 end)
shot(107, "dust", function(t, u) return place("dust", mix(4.0, 3.6, u), 1.2, 5.4), place("dust", 0, 2.1, 0), 54 end)
shot(108, "glass", function(t, u) return place("glass", -0.8, 1.7, mix(2.6, 2.4, u)), place("glass", 0, 1.6, 0), 40 end)
shot(109, "coast", function(t, u) return place("coast", mix(60, 57, u), 34, mix(0, -4, u)), place("coast", 22, 34, -44), 46 end)
shot(110, "shader", function(t, u) return place("shader", mix(-0.4, -0.7, u), 1.9, 2.7), place("shader", -1.15, 1.75, 0), 38 end)
shot(111, "rooms", function(t, u) return place("rooms", 0.3, 1.8, mix(-6, -8, u)), place("rooms", 0, 1.75, -28), 64 end)
shot(112, "skin", function(t, u) return place("skin", 0.2, 1.74, -1.75), place("skin", 0, 1.7, 0), 30 end)
shot(112.5, "cloth", function(t, u) return place("cloth", 0.6, 1.3, 2.9), place("cloth", 0, 0.9, 0), 32 end)
shot(113, "steel", function(t, u) return place("steel", -0.2, 1.9, 3.0), place("steel", 0, 1.3, 0), 34 end)
shot(113.5, "hall", function(t, u) return place("hall", 3, 2.1, -8), place("hall", 0, 1.6, -30), 54 end)
shot(114, "alley", function(t, u) return place("alley", 2.0, 1.7, mix(-4.5, -5.5, u)), place("alley", 4.4, 1.5, -8.2), 58 end)
shot(114.5, "shader", function(t, u) return place("shader", 0.7, 1.7, 2.4), place("shader", 1.15, 1.75, 0), 36 end)
shot(115, "coast", function(t, u) return place("coast", 84, 3.0, 72), place("coast", 66, 2, 40), 46 end)
shot(115.5, "glass", function(t, u) return place("glass", 1.3, 1.6, 2.3), place("glass", 1.7, 1.3, 0), 40 end)
shot(116, "dust", function(t, u) return place("dust", mix(-7, -6, u), mix(2.6, 3.4, u), mix(4.6, 5.2, u)), place("dust", 0, 1.8, 0), 54 end)
shot(118, "alley", function(t, u) return place("alley", 0, mix(2.4, 2.8, u), mix(2.0, 5.5, u)), place("alley", 0, 1.6, -22), 60 end)

-- 120 to the end: no line anymore
chapter(120, "", {{0, 0}})
shot(120, "coast", function(t, u) return place("coast", mix(112, 92, ease(u)), mix(4.5, 11, ease(u)), mix(96, 72, ease(u))), place("coast", mix(20, 14, u), mix(20, 26, u), -46), 48, nil, nil, nil, 0, mix(0.2, 2.2, u) end)

-- What happens, and when --------------------------------------------------------------------------------------
cue(0, function() audio.play(find("music")) end)
cue(8, function() hear("open", 0.8) jolt(0.6, 0.35) end)
for beat = 16, 100, 8 do
    if beat < 96 then cue(beat - 0.5, function() hear("sweep", 0.45, 0.9 + math.random() * 0.2) end) end
end
cue(99.5, function() hear("sweep", 0.45) end)
cue(104, function() hear("open", 0.7, 1.1) jolt(0.8, 0.3) end)
cue(88, function() swarm_old.particles.emitting = true end)
cue(96, function()
    burst.swarm.start = time.seconds
    burst_old:emit(4000)
    hear("burst", 0.9)
    jolt(1.3, 0.2)
end)
cue(107, function() burst.swarm.start = time.seconds burst_old:emit(4000) end)
cue(116, function() burst.swarm.start = time.seconds - 0.6 burst_old:emit(4000) jolt(0.6, 0.1) end)
cue(100, function() swarm_old.particles.emitting = false end)
cue(120, function() hear("open", 0.9, 0.7) jolt(1.0, 0.5) end)

-- Words, by beat: {from, to, text, small text}
local WORDS = {
    {1.5, 4.5, "", "EVERY ENGINE HAS GAPS"},
    {5, 7.7, "", "THESE ONES ARE CLOSED"},
    {122, 129, "KILN", "THE GAPS ARE CLOSED"},
    {129.5, 136, "", "BOTH SIDES DRAWN LIVE. NOTHING EDITED."},
}

-- The camera is held by hand: it never stands completely still
local function drift(t, k) return math.sin(t * 1.7 + k * 2.1) * 0.5 + math.sin(t * 2.9 + k * 4.7) * 0.3 + math.sin(t * 5.3 + k) * 0.12 end

local function film(shot, beat, until_beat)
    local t = beat - shot.at
    local u = clamp(t / (until_beat - shot.at), 0, 1)
    local position, target, fov, stop, focus, tilt, brighter, now_brighter = shot.camera(t, u, beat)
    local distance = (target - position):length()
    local clock = time.tick / 60
    local sway = math.min(distance, 12) * 0.0022
    local jerk = shake * shake * math.min(distance, 12) * 0.03
    local function wobble(k) return drift(clock, k) * sway + (math.sin(clock * 71 + k * 5) + math.sin(clock * 113 + k * 3)) * 0.5 * jerk end
    position = position + vec3(wobble(1), wobble(2), wobble(3)) * 0.5
    target = target + vec3(wobble(4), wobble(5), wobble(6))
    local ahead = (target - position):normalized()
    local right = ahead:cross(vec3(0, 1, 0)):normalized()
    local up = right:cross(ahead)
    local angle = math.rad((tilt or 0) + drift(clock, 9) * 0.3)
    entity.transform.position = position
    entity:look_at(target, up * math.cos(angle) + right * math.sin(angle))
    for _, lens in ipairs({entity.camera, camera_old.camera}) do
        lens.fov = fov + shake * 1.5
        lens.f_stop = stop or 0
        lens.focus = math.max(focus or distance, 0.05)
        lens.exposure = LOOKS[shot.set].exposure + (brighter or 0)
    end
    -- At night the camera is opened further. The sky of the past knows no night
    entity.camera.exposure = entity.camera.exposure + (now_brighter or 0)
end


local function prepare()
    members = {}
    for set, names in pairs(shared.members) do
        members[set] = {}
        for _, name in ipairs(names) do
            local one = find(name)
            members[set][#members[set] + 1] = {entity = one, mesh = one.mesh ~= nil, light = one.light and one.light.intensity}
        end
        show(set, false)
    end
    camera_old, sky, sky_old, fog = find("camera_old"), find("sky"), find("sky_old"), find("fog")
    floats, decals = {}, {}
    for i = 1, #shared.floats do floats[i] = find("coast_float_" .. (i - 1)) end
    for i = 1, #shared.decals do decals[i] = find(("alley_decal_%02d"):format(i - 1)) end
    tunnel_light = find("coast_tunnel_light")
    room_lights = {find("rooms_probes_old")}
    for i = 0, 3 do room_lights[i + 2] = find("rooms_probes_" .. i) end
    lamps, glows = {}, {}
    for i = 1, #shared.court do
        lamps[i] = find(("court_lamp_%02d"):format(i - 1))
        glows[i] = {find(("court_glow_%02d"):format(i - 1)), world.find(("court_glow_%02d_old"):format(i - 1))}
    end
    change = find("shader_change")
    turning = {change, find("shader_change_old"), find("shader_liquid"), find("shader_liquid_old")}
    burst, burst_old, swarm_old = find("dust_burst"), find("dust_burst_old"), find("dust_swarm_old")
    cover, bar, big, small = find("cover"), find("bar"), find("big"), find("small")
    number, title = find("number"), find("title")
    words, costs = {find("word_left"), find("word_right")}, {find("cost_left"), find("cost_right")}
    table.sort(cues, function(a, b) return a.at < b.at end)
    ready = true
end

local function draw_titles(beat, now)
    local on = beat >= 8 and beat < 120
    local since = now and beat - now.at or 0
    for i, side in ipairs({"left", "right"}) do
        -- A side without room for its word does not have one
        local room = i == 1 and entity.compare.split or 1 - entity.compare.split
        local seen = on and ease(part(room, 0.12, 0.2)) or 0
        words[i].text.opacity = seen
        -- The numbers are averages, which begin anew after a cut in the hall
        costs[i].text.opacity = here == "hall" and since < 0.8 and 0 or 0.9 * seen
        costs[i].text.value = here == "hall" and beat < 80 and ("{" .. side .. "_triangles} TRIANGLES   {" .. side .. "_ms} MS") or "{" .. side .. "_ms} MS"
    end
    local fade = now and now.title ~= "" and math.min(1, since / 0.25) or 0
    number.text.value = now and now.number and now.number .. " / 13" or ""
    title.text.value = now and now.title or ""
    title.text.opacity, number.text.opacity = fade, fade
    title.ui.x = 68 - 40 * (1 - ease(since / 0.5))

    local word, line, seen = "", "", 1
    for _, entry in ipairs(WORDS) do
        if beat >= entry[1] and beat < entry[2] then
            word, line = entry[3], entry[4]
            seen = math.min(1, (beat - entry[1]) / 0.5, (entry[2] - beat) / 0.5)
        end
    end
    big.text.value, small.text.value = word, line
    big.text.opacity, small.text.opacity = seen, seen
    small.ui.y = beat < 100 and 0 or 130
end

-- What a person would say of each chapter, counted. The finishes are one gap, and so are the two ways to draw less
local NUMBERS = {[8] = "01", [16] = "02", [24] = "03", [32] = "04", [40] = "05", [48] = "06", [50] = "06", [52] = "06", [54] = "06", [56] = "07", [64] = "08",
    [72] = "09 + 10", [80] = "11", [88] = "12", [100] = "13"}
for _, one in ipairs(chapters) do one.number = NUMBERS[one.at] end

function update(dt)
    if input.pressed("quit") then world.quit() end
    if input.pressed("again") then world.load_scene("scenes/main.scene.json") return end
    if not ready then prepare() started = time.tick end
    local tick = time.tick - started

    if tick < LEAD then
        -- In the dark: visit every place, and stay in the rooms until the light has settled there
        local visit = math.floor(tick / 10)
        local set = ORDER[math.min(visit + 1, #ORDER)]
        if here ~= set then
            enter(set)
            world.cut()
        end
        entity.compare.split = 0.5
        for _, one in ipairs(shots) do
            if one.set == set and one.at > 0 then
                if RUN[set] then RUN[set](70) end
                film(one, one.at, one.at + 1)
                break
            end
        end
        return
    end

    local beat = (tick - LEAD) / BEAT
    local fresh = false
    while shot_now < #shots and shots[shot_now + 1].at <= beat + 1e-6 do
        shot_now = shot_now + 1
        fresh = true
    end
    local now = shots[shot_now]
    if fresh then
        enter(now.set)
        world.cut()
        -- Only a camera on the way from the dark into the light needs eyes
        if entity.auto_exposure then entity:remove("auto_exposure") end
        -- Both sides have the same sky where the film shows only what the camera does
        local same = now.at == 24 or now.at == 100
        if sky_old.atmosphere and not same then sky_old:remove("atmosphere") end
        if same and not sky_old.atmosphere then sky_old:add("atmosphere", AIR) end
        if here == "coast" then sky_old.environment.intensity = same and 1 or 0.36 end
        light_up(now.at == 24)
        if now.at == 24 then
            entity:add("auto_exposure", {strength = 0.85, to_bright = 0.3, min = -8, max = 5})
        end
    end
    while cue_next <= #cues and cues[cue_next].at <= beat + 1e-6 do
        cues[cue_next].act()
        cue_next = cue_next + 1
    end
    if RUN[now.set] then RUN[now.set](beat, dt) end
    film(now, beat, shots[shot_now + 1] and shots[shot_now + 1].at or LAST)

    local current
    for _, one in ipairs(chapters) do
        if one.at <= beat + 1e-6 then current = one end
    end
    if current then
        entity.compare.split = along(current.line, beat - current.at)
        entity.compare.angle = along(current.lean, beat - current.at)
        entity.compare.left_draws_all = here == "hall"
    end

    shake = shake * 0.90
    flash = flash * 0.82
    local black = beat < 8 and 1 or beat > 135 and ease((beat - 135) / 2) or 0
    cover.ui.color = black > flash and vec3(0, 0, 0) or vec3(1, 1, 1)
    cover.ui.opacity = math.max(black, flash)
    -- Before there is anything to divide, there is only the line
    bar.ui.opacity = beat < 8 and ease(part(beat, 0.5, 1.5)) or 0
    bar.ui.height = 1080 * ease(part(beat, 4.6, 7.8)) + 60 * ease(part(beat, 0.5, 1.5)) * (1 - ease(part(beat, 4.6, 7.8)))
    bar.ui.y = beat < 4.6 and 90 or 90 * (1 - ease(part(beat, 4.6, 7.0)))
    draw_titles(beat, current)
    if beat > LAST then world.quit() end
end
