-- Runs the whole film: which place is on, where the camera is, where the line is, and every cut.
-- Everything is counted in half bars of the music. A person plays it, so they are not all as long as each other:
-- shared.marks has the second in which each begins, and every cut is on the note that is struck there.

local LEAD = 300 -- Ticks in the dark at the start, in which every place is drawn once so that no cut has to wait for it
local LAST = 72.5

local shots, cues, chapters = {}, {}, {}
local here, shot_now, cue_next = nil, 0, 1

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
local function shot(beat, set, camera) shots[#shots + 1] = {at = beat, set = set, camera = camera} end
local function cue(beat, act) cues[#cues + 1] = {at = beat, act = act} end
-- What each side has, for the text at the line
local function chapter(beat, before, now) chapters[#chapters + 1] = {at = beat, texts = {before, now}} end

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
        if beat < 7 then hour = mix(8.5, 15.5, part(beat, 4, 7))
        elseif beat < 10 then hour = mix(18.4, 20.25, part(beat, 7, 10))
        elseif beat < 12 then hour = 9.2
        elseif beat < 14 then hour = 17.6
        elseif beat < 64 then hour = AIR.time
        else hour = 19.5 + 1.5 * part(beat, 64, LAST) end
        if sky.atmosphere then sky.atmosphere.time = hour end
        float_all()
    end,
    court = function(beat)
        for i, at in ipairs(shared.court) do
            local turn = math.rad(at[3] + at[4] * beat * 40)
            local spot = place("court", at[1] + 1.25 * math.sin(turn), 0, at[2] + 1.25 * math.cos(turn))
            lamps[i].transform.position = spot + vec3(0, 1.65, 0)
            for _, one in ipairs(glows[i]) do one.transform.position = spot + vec3(0, 1.4, 0) end
        end
    end,
    alley = function(beat)
        local since = beat - 24
        for i, one in ipairs(decals) do
            local over = since - shared.decals[i]
            one.decal.opacity = ease(part(over, 0, 0.3))
        end
    end,
    shader = function(beat)
        local up = mix(-0.15, 1.55, 0.5 - 0.5 * math.cos((beat - 50) * math.pi / 3))
        change.mesh.parameters = {height = up}
        local turn = beat * 36
        for _, one in ipairs(turning) do one.transform.rotation = vec3(0, 180 + 24 * math.sin(math.rad(turn)), 0) end
    end,
}

-- The shots --------------------------------------------------------------------------------------------------
-- A camera function gets the half bars since the cut, and 0 to 1 over the length of the shot. It returns the
-- position, the point that it looks at, the field of view, and if they are not the usual ones, the f-stop,
-- the distance that is in focus, the tilt, and stops of exposure.

-- 0-4: the line
shot(0, "coast", function(t, u) return place("coast", 150, 14, 120), place("coast", 10, 24, -50), 40 end)

chapter(4, "Static sky image", "Dynamic sky and clouds")
shot(4, "coast", function(t, u) return place("coast", mix(118, 104, u), mix(9, 12, u), mix(74, 66, u)), place("coast", 4, mix(38, 44, u), -52), 58 end)
shot(7, "coast", function(t, u) return place("coast", mix(84, 78, u), 24, mix(26, 18, u)), place("coast", mix(12, 6, u), 44, -48), 56, nil, nil, nil, 0, 2.0 * ease(part(u, 0.3, 1)) end)

chapter(10, "Flat water", "Simulated waves")
shot(10, "coast", function(t, u) return place("coast", mix(82, 78, u), 2.6, mix(78, 74, u)), place("coast", 62, 1.8, 52), 46 end)
shot(12, "coast", function(t, u) return place("coast", mix(112, 104, u), mix(5.0, 3.4, u), mix(122, 116, u)), place("coast", 78, 2.0, 40), 40 end)
shot(14, "coast", function(t, u) return place("coast", mix(82, 76, u), mix(6, 8, u), mix(74, 76, u)), place("coast", 69, 0.4, 61), 46 end)

chapter(16, "Fixed exposure", "Auto exposure")
shot(16, "coast", function(t, u)
    local p = shared.tunnel
    -- From deep inside to the open end
    local x = mix(40, 0.6, ease(u * 0.94 + 0.03))
    return vec3(p[1] + x, p[2] + 1.75, p[3] + 0.2 * math.sin(t * 3)), vec3(p[1] - 148, mix(p[2] + 1.75, 24, ease(part(u, 0.4, 0.9))), p[3] - 6), 58, nil, nil, nil, 2.2, -2.2
end)

chapter(20, "5 lights cast shadows", "100 lights cast shadows")
shot(20, "court", function(t, u) return place("court", mix(9, 5, u), mix(8.4, 6.6, u), mix(11, 8.6, u)), place("court", 0.6, 0.2, 0.2), 46 end)
shot(22, "court", function(t, u) return place("court", mix(-3, -0.6, u), mix(4.4, 5.0, u), mix(7.4, 6.0, u)), place("court", mix(-0.5, 0, u), 0.2, 0.4), 50 end)

chapter(24, "No decals", "Decals")
shot(24, "alley", function(t, u) return place("alley", mix(2.3, 1.9, u), 1.75, mix(-0.4, -1.6, u)), place("alley", -2.2, 1.25, -8.0), 60 end)
shot(26, "alley", function(t, u) return place("alley", mix(-2.6, -2.2, u), 1.8, mix(-4.6, -5.6, u)), place("alley", 4.4, 1.45, -8.8), 60 end)
shot(28, "alley", function(t, u) return place("alley", mix(1.9, 2.1, u), 1.62, mix(-4.0, -8.6, u)), place("alley", 4.4, 1.55, mix(-6.4, -11.0, u)), 52 end)

chapter(30, "Basic paint", "Clear-coat paint")
shot(30, "car", function(t, u) return place("car", mix(-3.6, -2.7, u), mix(1.25, 1.05, u), mix(3.5, 3.9, u)), place("car", 0, 0.62, 0.1), 36 end)
chapter(32, "Basic metal", "Brushed metal")
shot(32, "steel", function(t, u) return place("steel", mix(-0.5, 0.5, u), mix(1.7, 1.5, u), 3.7), place("steel", 0, 1.1, 0), 34 end)
chapter(34, "Basic fabric", "Velvet")
shot(34, "cloth", function(t, u) return place("cloth", mix(0.5, -0.4, u), 1.5, 3.4), place("cloth", 0, 0.86, 0), 32 end)
chapter(36, "Basic skin", "Subsurface scattering")
shot(36, "skin", function(t, u) return place("skin", mix(-0.18, 0.12, u), 1.76, -2.05), place("skin", 0, 1.68, 0), 30 end)

chapter(38, "Transparent glass", "Refractive glass")
shot(38, "glass", function(t, u) return place("glass", mix(-0.7, 0.7, u), mix(1.5, 1.7, u), 4.6), place("glass", 0, 1.5, 0), 38 end)
shot(40, "glass", function(t, u) return place("glass", mix(0.55, -0.45, u), mix(1.75, 1.6, u), 2.75), place("glass", mix(0.05, -0.05, u), 1.56, 0), 38 end)

chapter(42, "Bounced light in one room", "Bounced light in every room")
shot(42, "rooms", function(t, u) return place("rooms", mix(0.35, -0.35, u), 1.75, mix(3.6, -14.5, u)), place("rooms", 0, 1.75, mix(-16, -34, u)), 66 end)

chapter(46, "No LOD or culling", "LOD and culling")
shot(46, "hall", function(t, u) return place("hall", mix(-3.0, 2.4, u), mix(1.9, 2.3, u), mix(-6.5, -8.5, u)), place("hall", mix(1.0, 0.0, u), 1.6, -30), 56 end)
shot(48, "hall", function(t, u) return place("hall", mix(-12, -9, u), mix(6.0, 7.6, u), mix(-2, -5, u)), place("hall", mix(4, 2, u), 0.5, -36), 54 end)

chapter(50, "Standard materials", "Custom shaders")
shot(50, "shader", function(t, u) return place("shader", mix(-0.7, 0.4, u), mix(1.9, 1.75, u), 4.6), place("shader", 0, 1.75, 0), 36 end)
shot(52, "shader", function(t, u) return place("shader", mix(-2.1, -1.5, u), 1.85, 2.35), place("shader", -1.1, 1.75, 0), 34 end)
shot(54, "shader", function(t, u) return place("shader", mix(1.9, 1.3, u), 1.8, 2.3), place("shader", 1.12, 1.76, 0), 34 end)

chapter(56, "4,000 particles", "1,000,000 particles")
shot(56, "dust", function(t, u) local a = mix(0.5, 0.0, u) return place("dust", 8.4 * math.sin(a), mix(3.6, 3.0, u), 8.4 * math.cos(a)), place("dust", 0, 1.7, 0), 50 end)
shot(58, "dust", function(t, u) local a = mix(0.1, -0.3, u) return place("dust", 7.6 * math.sin(a), mix(1.0, 2.2, u), 7.6 * math.cos(a)), place("dust", 0, 2.0, 0), 58 end)
shot(60, "dust", function(t, u) local a = mix(-0.8, -0.4, u) return place("dust", 6.4 * math.sin(a), mix(4.6, 4.0, u), 6.4 * math.cos(a)), place("dust", 0, 1.2, 0), 52 end)

chapter(62, "No sharpening", "Sharpening")
shot(62, "coast", function(t, u) return place("coast", mix(35, 34, u), 41.0, mix(-31, -32, u)), place("coast", 22, 40.8, -44), 34 end)

-- 64 to the end: the line leaves
chapter(64)
shot(64, "coast", function(t, u) return place("coast", mix(112, 92, ease(u)), mix(4.5, 11, ease(u)), mix(96, 72, ease(u))), place("coast", mix(20, 14, u), mix(20, 26, u), -46), 48, nil, nil, nil, 0, mix(0.2, 2.2, u) end)

-- Where the line is, as a share of the width
local LINE = {{0, 0.5}, {7, 0.5}, {9, 0.42}, {11, 0.5}, {12, 0.5}, {14, 0.44}, {16, 0.5}, {20, 0.5}, {22, 0.42}, {24, 0.34}, {28, 0.34}, {30, 0.5}, {38, 0.5},
              {39.5, 0.42}, {41.5, 0.55}, {42, 0.5}, {50.8, 0.5}, {51.6, 0.28}, {52.2, 0.28}, {53.2, 0.5}, {56, 0.5}, {58, 0.44}, {60, 0.5}, {62, 0.5}, {63.5, 0.56}, {66.5, 0}}

-- What happens, and when --------------------------------------------------------------------------------------
cue(56, function() swarm_old.particles.emitting = true end)
cue(60, function()
    burst.swarm.start = time.seconds
    burst_old:emit(4000)
end)
cue(62, function() swarm_old.particles.emitting = false end)

-- Words in the middle: {from, to, large, small}
local WORDS = {
    {0.4, 2.7, "KILN", "Before and after"},
    {67, 70.9, "KILN", "Rendered in real time"},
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
    local function wobble(k) return drift(clock, k) * sway end
    position = position + vec3(wobble(1), wobble(2), wobble(3)) * 0.5
    target = target + vec3(wobble(4), wobble(5), wobble(6))
    local ahead = (target - position):normalized()
    local right = ahead:cross(vec3(0, 1, 0)):normalized()
    local up = right:cross(ahead)
    local angle = math.rad((tilt or 0) + drift(clock, 9) * 0.3)
    entity.transform.position = position
    entity:look_at(target, up * math.cos(angle) + right * math.sin(angle))
    for _, lens in ipairs({entity.camera, camera_old.camera}) do
        lens.fov = fov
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
    plates = {find("plate_left"), find("plate_right")}
    values, costs = {find("value_left"), find("value_right")}, {find("cost_left"), find("cost_right")}
    table.sort(cues, function(a, b) return a.at < b.at end)
    ready = true
end

-- The plates touch the line, one on each side, so both texts begin there
local WIDTH, HEIGHT = 1920, 1080
local function draw_texts(beat, now)
    local seen = 0
    if now and now.texts[1] then
        -- The numbers are averages, which begin anew after a cut
        seen = ease(part(beat, now.at + 0.25, now.at + 0.6))
        for i, side in ipairs({"left", "right"}) do
            values[i].text.value = now.texts[i]
            costs[i].text.value = "{" .. side .. "_ms} ms"
        end
        if here == "hall" then
            costs[1].text.value = "{left_triangles} triangles    {left_ms} ms"
            costs[2].text.value = "{right_ms} ms    {right_triangles} triangles"
        end
    end
    local line = WIDTH * entity.compare.split
    plates[1].ui.x, plates[2].ui.x = line - WIDTH, line
    for i = 1, 2 do
        plates[i].ui.opacity = 0.65 * seen
        values[i].text.opacity, costs[i].text.opacity = seen, seen
    end

    local large, line, shown = "", "", 0
    for _, entry in ipairs(WORDS) do
        if beat >= entry[1] and beat < entry[2] then
            large, line = entry[3], entry[4]
            shown = ease(math.min(1, (beat - entry[1]) / 0.6, (entry[2] - beat) / 0.6))
        end
    end
    big.text.value, small.text.value = large, line
    big.text.opacity, small.text.opacity = shown, shown
end

-- How many half bars of the music have gone by
local function count(seconds)
    local marks = shared.marks
    for i = 2, #marks do
        if seconds < marks[i] or i == #marks then return i - 2 + (seconds - marks[i - 1]) / (marks[i] - marks[i - 1]) end
    end
end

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
                if RUN[set] then RUN[set](35) end
                film(one, one.at, one.at + 1)
                break
            end
        end
        return
    end

    if tick == LEAD then audio.play(find("music")) end
    local beat = count((tick - LEAD) / 60)
    local fresh = false
    while shot_now < #shots and shots[shot_now + 1].at <= math.max(beat, 0) + 1e-6 do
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
        local same = now.at == 16 or now.at == 62
        if sky_old.atmosphere and not same then sky_old:remove("atmosphere") end
        if same and not sky_old.atmosphere then sky_old:add("atmosphere", AIR) end
        if here == "coast" then sky_old.environment.intensity = same and 1 or 0.36 end
        light_up(now.at == 16)
        if now.at == 16 then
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
    entity.compare.split = along(LINE, beat)
    entity.compare.left_draws_all = here == "hall"

    cover.ui.color = vec3(0, 0, 0)
    cover.ui.opacity = beat < 10 and 1 - ease(part(beat, 3.4, 4.6)) or ease(part(beat, 70.6, LAST - 0.5))
    -- Before there is anything to divide, there is only the line
    bar.ui.opacity = beat < 4.6 and ease(part(beat, 2.6, 3.0)) or 0
    bar.ui.height = HEIGHT * ease(part(beat, 2.6, 3.9))
    draw_texts(beat, current)
    if beat > LAST then world.quit() end
end
