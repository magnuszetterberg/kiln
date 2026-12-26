-- Runs the whole film: which set is on, where the camera is, when things happen, and every cut.
-- Everything is counted in beats of the music. A beat is 24 ticks, so a cut on a beat is exact.

local BEAT = 24
local VISIBLE = 16 / 9 / 2.39 -- share of the height of a 16:9 picture between the bars
local LEAD = 170 -- Ticks in the dark at the start, in which every set is drawn once so that no cut has to wait for it
local LAST = 175

local shots, cues = {}, {}
local here, shot_now, cue_next = nil, 0, 1
local shake, flash, black = 0, 0, 1

-- Small helpers ----------------------------------------------------------------------------------------------
local function clamp(x, a, b) return math.max(a, math.min(b, x)) end
local function mix(a, b, u) return a + (b - a) * u end
local function ease(u) u = clamp(u, 0, 1) return u * u * (3 - 2 * u) end
local function out(u) u = clamp(u, 0, 1) return 1 - (1 - u) ^ 3 end
local function part(x, a, b) return clamp((x - a) / (b - a), 0, 1) end

-- The value at x of a line through points {x, value}
local function along(points, x)
    if x <= points[1][1] then return points[1][2] end
    for i = 2, #points do
        if x <= points[i][1] then
            local a, b = points[i - 1], points[i]
            return mix(a[2], b[2], (x - a[1]) / (b[1] - a[1]))
        end
    end
    return points[#points][2]
end

local function shot(beat, set, camera, more) shots[#shots + 1] = {at = beat, set = set, camera = camera, more = more or {}} end
local function cue(beat, act) cues[#cues + 1] = {at = beat, act = act} end
local function find(name) return (assert(world.find(name), name)) end
local function place(set, x, y, z) return vec3(shared.sets[set] + x, y, z) end
local function hear(name, volume, pitch) audio.play_once("sounds/" .. name .. ".wav", {volume = volume, pitch = pitch or 1, group = "effects"}) end
local function jolt(amount, light)
    shake = math.max(shake, amount)
    flash = math.max(flash, light or 0)
end

-- How each set looks -----------------------------------------------------------------------------------------
local LOOKS = {
    studio = {sky = "studio_small_09", light = 0.05, turn = 95, exposure = 0.3, ao = 0.8, film = {contrast = 1.12, saturation = 0.9, streaks = 0.45, vignette = 0.45, shadows = {0.95, 0.98, 1.08}}},
    bench = {sky = "machine_shop_01", light = 0.75, turn = 40, exposure = 0.35, ao = 0.7, haze = {0.004, 2.2}, film = {saturation = 1.1, highlights = {1.05, 1.0, 0.92}, shadows = {0.95, 1.0, 1.06}}},
    works = {sky = "workshop", light = 0.55, turn = 200, exposure = 0.35, ao = 0.15, film = {saturation = 1.08, highlights = {1.02, 1.0, 0.95}, shadows = {0.92, 1.0, 1.08}, streaks = 0.3}},
    glass = {sky = "small_hangar_01", light = 0.62, turn = 70, exposure = 0.3, ao = 0.8, haze = {0.003, 2.2}, film = {contrast = 1.22, saturation = 1.0, shadows = {0.92, 1.0, 1.08}, streaks = 0.35}},
    forge = {sky = "burnt_warehouse", light = 0.20, turn = 120, exposure = 0.35, ao = 0.9, film = {contrast = 1.15, saturation = 1.1, streaks = 0.5, vignette = 0.45, shadows = {0.9, 1.0, 1.12}}},
    wall = {sky = "machine_shop_02", light = 0.45, turn = 100, exposure = 0.3, ao = 0.9, haze = {0.003, 2.0}, film = {contrast = 1.22, saturation = 0.92, highlights = {1.05, 1.0, 0.93}}},
    flood = {sky = "monochrome_studio_02", light = 0.42, turn = 20, exposure = 0.2, ao = 0.9, film = {contrast = 1.12, saturation = 1.1, streaks = 0.3}},
    neon = {sky = "shanghai_bund", light = 0.22, turn = 0, exposure = 0.7, ao = 0.8, haze = {0.006, 0}, film = {contrast = 1.12, saturation = 1.15, streaks = 0.7, vignette = 0.45}},
    sea = {air = {time = 19.35, clouds = 0.45, wind = 90, haze = 1.6}, light = 1, exposure = 0.9, ao = 0, film = {contrast = 1.1, saturation = 1.1, streaks = 0.4}},
    desert = {air = {time = 17.6, clouds = 0.40, wind = 220, haze = 2.0, north = 200, shadow_distance = 260}, light = 1, exposure = 0.5, ao = 4, haze = {0.0011, 0}, film = {contrast = 1.12, saturation = 1.05, highlights = {1.05, 1.0, 0.94}, shadows = {0.95, 0.99, 1.06}}},
}
local ORDER = {"studio", "bench", "works", "glass", "forge", "wall", "flood", "neon", "sea", "desert"}
local PLAIN = vec3(1, 1, 1)

local function color(values) return values and vec3(values[1], values[2], values[3]) or PLAIN end

local function show(set, on)
    for _, thing in ipairs(members[set]) do
        if thing.mesh then thing.entity.mesh.visible = on end
        if thing.light then thing.entity.light.intensity = on and thing.light or 0 end
        if thing.swarm then thing.entity.swarm.count = on and thing.swarm or 0 end
        if thing.decal then thing.entity.decal.opacity = on and 1 or 0 end
        -- Farther down than the camera sees
        if thing.water then thing.entity.transform.position = place(set, 0, on and 0 or -20000, 0) end
    end
end

local function enter(set)
    if here == set then return end
    if here then show(here, false) end
    here = set
    show(set, true)
    local look = LOOKS[set]
    local heaven, fog, film = find("sky"), find("air").fog, entity.film
    local sky = heaven.environment
    if heaven.atmosphere then heaven:remove("atmosphere") end
    if look.air then
        heaven:add("atmosphere", look.air)
    else
        sky.image = "skies/" .. look.sky .. ".hdr"
        sky.rotation = look.turn
    end
    sky.intensity = look.light
    sky.occlusion_radius = look.ao
    fog.density = look.haze and look.haze[1] or 0
    fog.shafts = look.haze and look.haze[2] or 0
    entity.camera.exposure = look.exposure
    film.contrast = look.film.contrast or 1.08
    film.saturation = look.film.saturation or 1.05
    film.streaks = look.film.streaks or 0.2
    film.vignette = look.film.vignette or 0.35
    film.shadows = color(look.film.shadows)
    film.highlights = color(look.film.highlights)
end

-- What moves by itself ---------------------------------------------------------------------------------------
local function spin_gears(beat)
    -- One tooth of the big gears passes with every quarter beat, with a stop in between like a clock
    local steps = beat * 2
    local whole = math.floor(steps)
    local turn = (whole + out((steps - whole) * 1.7)) * 7.5
    local function after(turned, teeth, next_teeth, angle) return angle + 180 + 180 / next_teeth - (turned - angle) * teeth / next_teeth end
    local small_1, small_2 = after(turn, 48, 16, 0), after(turn, 48, 16, 135)
    for i, angle in ipairs({turn, small_1, after(small_1, 16, 48, 45), small_2, after(small_2, 16, 48, 90)}) do
        gears[i].transform.rotation = vec3(90, 0, angle % 360)
    end
end

local function swing_cradle(beat)
    local half = beat / 2
    local side, angle = math.floor(half) % 2, 34 * math.sin(math.pi * (half % 1))
    for i = 1, 5 do swings[i].transform.rotation = vec3(0, 0, 0) end
    if side == 0 then swings[1].transform.rotation = vec3(0, 0, -angle) else swings[5].transform.rotation = vec3(0, 0, angle) end
end

local slams = {72, 74, 76, 78, 137, 139, 141.5, 144}
local function press(beat)
    local count, before, after = 0, -100, 1000
    for i, at in ipairs(slams) do
        if at <= beat then count, before = i, at else after = math.min(after, at) end
    end
    local tall = ({[0] = 0.62, 0.50, 0.41, 0.34, 0.28, 0.25, 0.23, 0.21, 0.20})[count]
    local wide = 0.72 * math.sqrt(0.62 / tall)
    local up = count == 0 and 2.0 or 2.0 * ease((beat - before - 0.12) / 1.0)
    local fall = part(beat, after - 0.42, after)
    local lift = up * (1 - fall ^ 2.6)
    ram.transform.position = place("forge", 0, 1.2 + tall + lift, 0)
    billet.transform.position = place("forge", 0, 1.2 + tall / 2, 0)
    billet.transform.scale = vec3(wide, tall, wide)
    heat.light.intensity = (45 + 130 * math.exp(-(beat - before) * 2.2)) * (0.94 + 0.06 * math.sin(beat * 31))
end

local function slam(beat, strong)
    cue(beat, function()
        swarm_now = swarm_now % 2 + 1
        swarms[swarm_now].swarm.start = time.seconds
        sparks:emit(strong and 500 or 300)
        smoke:emit(10)
        hear("clang", 0.55)
        jolt(0.9, 0.10)
    end)
end

-- The ball on the rail: slow first, then faster and faster, so that it meets the first domino on beat 32
local function rail_ball(beat)
    local rail = shared.rail
    local u = part(beat, 16, 32)
    local at = 1 + (0.5 * u + 0.5 * u * u) * (rail_end - 1)
    local i = math.floor(at)
    local a, b = rail[i], rail[math.min(i + 1, #rail)]
    local f = at - i
    local x = mix(a[1], b[1], f) + (beat > 32 and 0.42 * (1 - math.exp(-(beat - 32) * 3)) or 0)
    return place("bench", x, mix(a[2], b[2], f), mix(a[3], b[3], f))
end

-- Glass ------------------------------------------------------------------------------------------------------
local GLASS_BALL = {{61.5, 5.2}, {62, 3.3}, {64, 0.42}, {65.9, -1.5}, {66.6, -3.6}, {68, -8.58}, {69.3, -10.6}, {70, -17.58}, {72, -21.5}, {73, -40},
                    {139.4, 72}, {140, 60.42}, {141, 58.0}, {142, 30}}

local function shatter(pane, seed)
    local ball_x, ball_y = 0, 0
    for i, piece in ipairs(panes[pane]) do
        local at = shared.pieces[i]
        local dx, dy = at[1] - ball_x, at[2] - ball_y
        local d = math.sqrt(dx * dx + dy * dy)
        local push = math.exp(-(d / 0.62) ^ 2)
        local r1, r2, r3 = math.random(), math.random(), math.random()
        local round = d > 0.01 and 1 / d or 0
        local outward = (5.5 * math.exp(-d / 0.8) + 0.5) * (0.6 + 0.8 * r1)
        piece.rigid_body.type = "dynamic"
        piece:set_velocity(vec3(dx * round * outward, dy * round * outward + 0.6 * r2, -(24 * push * (0.55 + 0.6 * r3) + 5.0 * math.exp(-d / 1.1) + 0.5 * r1)))
        local wild = 3 + 16 * math.exp(-d / 0.7)
        piece:set_angular_velocity(vec3((r1 - 0.5) * wild * 2, (r2 - 0.5) * wild * 2, (r3 - 0.5) * wild))
    end
    hear("glass", 0.75, 0.94 + 0.05 * seed)
    jolt(0.7, 0.16)
end

-- What each set does while it is on
local RUN = {
    studio = function(beat, dt)
        letters.mesh.visible = beat > 146
        -- They come out of the kiln, and cool down
        local heat = beat > 146 and 0.8 * (1 - ease(part(beat, 153, 165))) or 0
        letters.mesh.parameters = {heat = heat}
        glow.light.intensity = 60 * heat ^ 1.5
        if beat < 120 then
            strip.transform.position = place("studio", mix(-5, 5, part(beat, 0, 8)), 3.1, 1.6)
            strip:look_at(place("studio", 0, 0.5, 0))
        else
            strip.transform.position = place("studio", mix(-7, 7, part(beat, 152, 170)), 2.6, 3.4)
            strip:look_at(place("studio", 0, 1.2, 0))
        end
        if beat >= 146 then
            -- It lands on beat 152, and bounces twice
            local y = 2.0
            if beat < 152 then
                y = 2.0 + 9.5 * (1 - part(beat, 147.5, 152) ^ 2)
            else
                local after = beat - 152
                if after < 1.2 then y = 2.0 + 0.62 * (1 - ((after - 0.6) / 0.6) ^ 2)
                elseif after < 1.9 then y = 2.0 + 0.16 * (1 - ((after - 1.55) / 0.35) ^ 2) end
            end
            studio_ball.transform.position = place("studio", -0.34, y, 0)
        end
    end,
    bench = function(beat, dt)
        bench_ball.transform.position = rail_ball(beat)
        while lead <= #dominoes and dominoes[lead]:up().y < 0.975 do
            lead = lead + 1
            if lead == #dominoes then log("the last domino fell on beat", beat) end
            if lead % 2 == 0 then hear("domino", 0.5, 0.9 + 0.5 * lead / #dominoes) end
        end
    end,
    works = function(beat, dt)
        spin_gears(beat)
        swing_cradle(beat)
    end,
    glass = function(beat, dt)
        glass_ball.transform.position = place("glass", 0, 2.1, along(GLASS_BALL, beat))
    end,
    forge = function(beat, dt) press(beat) end,
    wall = function(beat, dt)
        wall_z = wall_z - 24 * dt
        wall_ball.transform.position = place("wall", 0, 2.6, math.max(wall_z, -40))
    end,
    neon = function(beat, dt)
        -- It passes two gates with every beat
        neon_z = beat < 136.4 and -(beat - 124) * 28 or -(beat - 142) * 28 - 60
        neon_ball.transform.position = place("neon", 0, 0.8, neon_z)
        -- It does not turn: nobody can see that of a mirror, but the blur would follow its surface
        spray.transform.position = place("neon", 0, 0.12, neon_z + 0.5)
        local pulse = 0.55 + 0.75 * math.exp(-(beat % 1) * 4)
        for i, lamp in ipairs(neon_lamps) do lamp.entity.light.intensity = lamp.light * pulse end
    end,
    sea = function(beat, dt)
        -- Heavy, so it follows the waves late
        local wave = water.height(place("sea", 0, 0, 0))
        float = float and float + (wave - float) * math.min(1, dt * 2.2) or wave
        sea_ball.transform.position = place("sea", 0, float + 0.55, 0)
    end,
    desert = function(beat, dt)
        -- Hours go by while the slabs fall
        local sky = find("sky")
        if sky.atmosphere then sky.atmosphere.time = along({{108, 17.0}, {112, 17.7}, {124, 19.55}, {136, 18.6}, {150, 19.2}}, beat) end
        desert_z = math.max(desert_z - 24 * dt, 7.6)
        desert_ball.transform.position = place("desert", 0, 7, desert_z)
        wake.transform.position = place("desert", 0, 1, desert_z + 3)
        for i, slab in ipairs(slabs) do
            if not fallen[i] and slab:up().y < 0.42 then
                fallen[i] = true
                dust[i]:emit(70)
                hear("slab", 0.7, 0.85 + 0.02 * i)
                jolt(0.8)
            end
        end
    end,
}

-- The shots --------------------------------------------------------------------------------------------------
-- A camera function gets the seconds since the cut, and 0 to 1 over the length of the shot. It returns the
-- position, the point that it looks at, the field of view, the f-stop, and if they are not the usual ones,
-- the distance that is in focus and the tilt.

-- 0-16: one ball
shot(0, "studio", function(t, u) return place("studio", mix(-0.30, 0.30, u), 0.62, 1.55), place("studio", 0.12, 0.56, 0), 24, 0.35, 1.10 end)
shot(4, "studio", function(t, u) return place("studio", mix(1.9, 1.5, u), 0.10, mix(3.0, 2.6, u)), place("studio", 0, 0.42, 0), 22, 0.35 end)
shot(8, "bench", function(t, u)
    return place("bench", mix(-11.5, -10.2, ease(u)), mix(3.2, 4.4, ease(u)), mix(6.6, 5.4, u)), place("bench", -1.5, 2.7, -1), 36, 1.4, mix(5, 10.5, ease(u))
end)
shot(12, "bench", function(t, u) return place("bench", mix(-4.6, -4.95, u), 4.95, mix(-0.2, -0.65, u)), place("bench", -5.9, 4.78, -2), 30, 0.5, mix(3.2, 1.75, ease(u * 2)) end)

-- 16-32: the rail
shot(16, "bench", function(t, u, beat) local b = rail_ball(beat) return b + vec3(0.9, 0.35, 1.7), b + vec3(0.35, 0, 0), 34, 0.7 end)
shot(19, "bench", function(t, u, beat) return place("bench", 0.3, 9.2, 0.6), place("bench", 0.2, 2, -0.2), 40, 1.0, 5.4, mix(0, 25, u) end, {clear = true})
shot(21, "bench", function(t, u, beat)
    local b, a = rail_ball(beat), rail_ball(beat + 0.55)
    return a + vec3(0, 0.34, 0), b, 48, 0.5
end)
shot(23, "bench", function(t, u, beat) local b = rail_ball(beat) return place("bench", 5.0, 1.0, 3.6), b, 24, 0.7, nil, -4 end)
shot(25, "bench", function(t, u, beat)
    local b, a = rail_ball(beat), rail_ball(beat - 0.42)
    return a + vec3(0, 0.42, 0), rail_ball(beat + 0.25), 52, 0.8, (b - a):length()
end)
shot(27, "bench", function(t, u, beat) return place("bench", -0.2, 1.5, 0.2), rail_ball(beat), 40, 0.7 end)
shot(29, "bench", function(t, u, beat) local b = rail_ball(beat) return b + vec3(-1.6, 0.55, 1.1), b + vec3(0.8, -0.1, 0), 44, 0.7, nil, 5 end)
shot(31, "bench", function(t, u, beat) return place("bench", 7.6, 0.55, 3.6), place("bench", 6.2, 0.5, 1.6), 34, 0.5 end)

-- 32-44: dominoes
-- A place next to the row: ahead of the last fallen domino along the row, to its side, and above the table
local function beside(ahead, side, up)
    local i = clamp(lead + ahead, 2, #dominoes)
    local along_row = (domino_places[i] - domino_places[i - 1]):normalized()
    return domino_places[i] + vec3(-along_row.z, 0, along_row.x) * side + vec3(0, up, 0)
end
local function front(ahead)
    local i = clamp(lead + (ahead or 0), 1, #dominoes)
    return domino_places[i]
end
shot(32, "bench", function(t, u) return place("bench", 6.9, 0.75, 3.5), place("bench", mix(6.3, 7.2, u), 0.5, 1.6), 36, 0.6 end)
shot(33.5, "bench", function(t, u) follow = mix(0, 1, 1) return smooth(front(2) + vec3(-0.6, 0.9, 2.4), 7), smooth_look(front(1), 9), 40, 0.7 end)
shot(37, "bench", function(t, u) return place("bench", 15, 11.0, 6.5), place("bench", 15.5, 0, 4.0), 42, 1.0, nil, mix(-12, 14, u) end, {clear = true})
shot(39, "bench", function(t, u) return smooth(beside(3, -1.9, 0.30), 8), smooth_look(front(1) + vec3(0, 0.05, 0), 10), 42, 0.45 end)
shot(41.5, "bench", function(t, u) return beside(200, -0.9, 0.12) + vec3(1.9, 0, 0), beside(200, 0, 0.0), 36, 0.4, mix(3.6, 2.1, u) end)

-- 44-56: clockwork and cradle
shot(44, "works", function(t, u) return place("works", 1.6, 2.9, 2.6), place("works", 1.75, 2.95, 0), 38, 0.45, 2.35 end)
shot(45, "works", function(t, u) return place("works", -2.4, 5.0, 2.8), place("works", -2.6, 4.9, 0.2), 40, 0.5, nil, 20 end)
shot(46, "works", function(t, u) return place("works", mix(4.4, 3.4, u), mix(1.2, 1.7, u), 6.4), place("works", 0.5, 4.2, 0), 46, 0.9 end)
shot(48, "works", function(t, u) return place("works", mix(-3.8, -3.3, u), 1.5, 17.4), place("works", 0, 1.35, 14), 34, 0.6 end)
shot(50, "works", function(t, u) return place("works", -1.02, 1.24, 15.1), place("works", -0.85, 1.12, 14), 30, 0.3, 0.86 end)
shot(51, "works", function(t, u) return place("works", 3.7, 1.2, 14.25), place("works", 0, 1.15, 14), 30, 0.4, 2.7 end)
shot(52, "works", function(t, u) return place("works", mix(0.8, 1.4, u), 4.6, 1.9), place("works", 1.3, 3.3, 0), 44, 0.45, nil, -18 end)
shot(53, "works", function(t, u) return place("works", 0.3, 0.55, 16.6), place("works", 0.1, 1.35, 14), 36, 0.45 end)
shot(54, "works", function(t, u) return place("works", -1.0, 2.95, 1.7), place("works", -1.0, 2.95, 0), 40, 0.5, nil, mix(0, 40, u) end)
shot(55, "works", function(t, u) return place("works", 1.8, 1.25, 15.0), place("works", 0.9, 1.1, 14), 34, 0.35 end)

-- 56-64: faster
shot(56, "forge", function(t, u) return place("forge", 3.2, mix(1.3, 1.6, u), 3.8), place("forge", 0, 2.0, 0), 38, 0.6 end)
shot(57, "works", function(t, u) return place("works", 4.0, 5.0, 2.6), place("works", 4.2, 5.0, 0), 38, 0.5, nil, -25 end)
shot(57.5, "forge", function(t, u) return place("forge", -0.9, 4.6, 2.9), place("forge", 0, 2.2, 0), 42, 0.6 end)
shot(58, "wall", function(t, u) return place("wall", 3.6, 0.8, 5.6), place("wall", 0, 2.4, 0), 44, 1.0 end)
shot(58.5, "works", function(t, u) return place("works", -0.4, 1.2, 15.3), place("works", -0.7, 1.1, 14), 34, 0.35 end)
shot(59, "flood", function(t, u) return place("flood", 1.5, 6.5, 0.5), place("flood", 0, 13.5, -8.5), 42, 1.2 end)
shot(59.5, "neon", function(t, u) return place("neon", 0.6, 0.5, 8), place("neon", 0, 2.5, -20), 40, 1.4 end)
shot(60, "forge", function(t, u) return place("forge", 1.9, 1.5, 1.5), place("forge", 0, 1.5, 0), 34, 0.5 end)
shot(60.25, "works", function(t, u) return place("works", 1.7, 3.0, 1.9), place("works", 1.7, 2.95, 0), 36, 0.4 end)
shot(60.5, "desert", function(t, u) return place("desert", 16, 2, 26), place("desert", 0, 9, 0), 44, 8 end)
shot(60.75, "wall", function(t, u) return place("wall", 0, 2.4, 4.2), place("wall", 0, 2.4, 0), 40, 0.8 end)
shot(61, "works", function(t, u) return place("works", -1.6, 1.15, 14.75), place("works", -1.0, 1.1, 14), 34, 0.3 end)
shot(61.25, "forge", function(t, u) return place("forge", 0.4, 1.35, 2.7), place("forge", 0, 1.7, 0), 34, 0.5 end)
shot(61.5, "glass", function(t, u) return place("glass", 2.9, 2.0, 5.2), place("glass", 0, 2.1, 3.6), 36, 0.6 end)
shot(62, "glass", function(t, u, beat) local z = along(GLASS_BALL, beat) return place("glass", 1.25, 2.25, z + 1.9), place("glass", 0, 2.1, z - 0.35), 38, 0.45, 2.15 end)

-- 64-72: glass
shot(64, "glass", function(t, u) return place("glass", mix(0.9, 1.15, u), 1.75, mix(-3.5, -3.9, u)), place("glass", 0, 2.15, 0), 50, 0.9, 3.0 end)
shot(66, "glass", function(t, u, beat) return place("glass", mix(3.5, 3.3, u), 1.5, mix(-1.2, -2.8, u)), place("glass", 0, 2.0, mix(-1.2, -3.4, u)), 48, 0.8, 3.5, 6 end)
shot(68, "glass", function(t, u) return place("glass", -1.7, 0.45, -12.0), place("glass", 0, 2.3, -9.2), 54, 0.9, 3.2, -8 end)
shot(70, "glass", function(t, u) return place("glass", 0.45, 2.35, mix(-22.2, -23.4, u)), place("glass", 0, 2.1, -18), 44, 0.7, mix(4.2, 2.6, u) end)

-- 72-80: the press
shot(72, "forge", function(t, u) return place("forge", 3.0, 1.55, 3.1), place("forge", 0, 1.75, 0), 42, 0.7 end)
shot(74, "forge", function(t, u) return place("forge", -5.4, mix(0.5, 0.8, u), 6.4), place("forge", 0, 2.8, 0), 44, 1.2, nil, 4 end)
shot(76, "forge", function(t, u) return place("forge", 0.9, 1.42, 1.75), place("forge", 0, 1.38, 0), 38, 0.5 end)
shot(78, "forge", function(t, u) return place("forge", mix(2.2, 0.8, u), 6.2, 4.8), place("forge", 0, 1.4, 0), 44, 1.0, nil, -10 end)

-- 80-88: the wall
shot(80, "wall", function(t, u) return place("wall", 1.6, 1.2, mix(-7.6, -8.4, u)), place("wall", 0, 2.6, 0), 50, 1.2, 7.4 end)
shot(82, "wall", function(t, u) return place("wall", mix(6.6, 5.6, u), 1.3, mix(-1.5, -3.6, u)), place("wall", 0, 2.4, -1.6), 48, 1.0 end)
shot(84, "wall", function(t, u) return place("wall", -2.6, 0.35, -5.4), place("wall", 0.2, 2.2, -0.5), 56, 1.0, nil, -7 end)
shot(86, "wall", function(t, u) return place("wall", mix(-1.5, 1.5, ease(u)), 5.8, 8.2), place("wall", 0, 1.6, -1.5), 44, 1.4 end)

-- 88-104: the flood, and then nothing moves but the camera
shot(88, "flood", function(t, u) return place("flood", 0.5, 4.6, -2.0), place("flood", 0, 11.5, -8.6), 56, 1.4 end)
shot(90, "flood", function(t, u) return place("flood", 10.5, 6.2, 4.5), place("flood", 0, 3.6, -5), 46, 1.4 end)
shot(92, "flood", function(t, u) return place("flood", -2.6, 0.55, 8.6), place("flood", 0, 2.9, -3), 46, 1.0, 8 end)
shot(94, "flood", function(t, u) return place("flood", mix(3.4, 3.0, u), 1.9, 6.6), place("flood", 0, 2.7, -2), 48, 0.9, 6.0, 5 end)
shot(96, "flood", function(t, u)
    local a = mix(0.42, -0.55, ease(u * 0.9 + 0.05))
    return place("flood", 8.8 * math.sin(a), mix(1.5, 3.4, ease(u)), -1.5 + 8.4 * math.cos(a)), place("flood", 0, 2.6, -1.8), 44, 0.8, 5.6
end)
shot(100, "flood", function(t, u) return place("flood", mix(-2.4, 1.6, u), mix(4.4, 3.7, u), mix(2.6, 1.6, u)), place("flood", mix(0.6, 1.0, u), 3.0, -3.4), 42, 0.5, mix(3.0, 4.2, ease(u)) end)

-- 104-112: calm
-- A place over the sea, with the camera in a boat that the waves lift a little
local function afloat(x, up, z)
    local at = place("sea", x, 0, z)
    return at + vec3(0, 0.5 * water.height(at) + up, 0)
end
shot(104, "sea", function(t, u) return afloat(mix(-1.8, 1.2, u), mix(1.3, 1.7, u), 10.5), place("sea", 0, 1.5, 0), 40, 2.0 end)
shot(108, "desert", function(t, u) return place("desert", mix(52, 44, ease(u)), mix(7, 10, u), mix(74, 66, u)), place("desert", 0, 7, mix(28, 14, u)), 44, 16 end)

-- 112-124: the giants
shot(112, "desert", function(t, u) return place("desert", 19, 1.6, mix(-14, -18, u)), place("desert", 0, 10, 2), 58, 11, nil, -5 end)
shot(114.5, "desert", function(t, u) return place("desert", mix(-34, -30, u), 13, mix(10, -8, u)), place("desert", 0, 7, mix(-10, -28, u)), 48, 16 end)
shot(117, "desert", function(t, u) return place("desert", 13, 1.4, mix(-92, -96, u)), place("desert", -1, 9, -52), 56, 11, nil, 4 end)
shot(119.5, "desert", function(t, u) return place("desert", mix(30, 24, u), 30, mix(-20, -40, u)), place("desert", 0, 2, mix(-40, -66, u)), 50, 16, nil, 10 end)
shot(122, "desert", function(t, u) return place("desert", -11, 1.8, -118), place("desert", 0, 8, -96), 54, 11 end)

-- 124-136: neon
shot(124, "neon", function(t, u) return place("neon", 0.9, 1.5, neon_z + 4.6), place("neon", 0, 1.2, neon_z - 6), 58, 1.6, 4.8 end)
shot(126, "neon", function(t, u) return place("neon", -0.9, 0.42, neon_z - 4.2), place("neon", 0, 1.0, neon_z), 52, 1.0, 4.0, 5 end)
shot(128, "neon", function(t, u) return place("neon", 2.4, 0.7, neon_z + mix(-1.5, 1.2, u)), place("neon", 0, 0.9, neon_z - 0.4), 52, 1.0, 2.0 end)
shot(129, "neon", function(t, u) return place("neon", 0.2, 4.2, neon_z + 5.0), place("neon", 0, 0.5, neon_z - 5), 58, 2.0, 7.5, mix(-15, 15, u) end)
shot(130, "neon", function(t, u) return place("neon", 1.7, 0.6, -28 * 7.2), place("neon", 0, 1.0, neon_z), 40, 1.4, 14 end)
shot(131, "neon", function(t, u) return place("neon", -2.2, 1.0, neon_z - 2.6), place("neon", 0, 0.9, neon_z), 54, 1.0, 2.8, -9 end)
shot(132, "neon", function(t, u) return place("neon", 0, 1.0, neon_z + mix(3.4, 2.5, u)), place("neon", 0, 1.3, neon_z - 9), mix(72, 60, u), 2.0, 3 end)
shot(133, "neon", function(t, u) return place("neon", 1.25, 1.1, neon_z - 1.6), place("neon", 0, 0.85, neon_z), 40, 0.5, 1.45 end)
shot(134, "neon", function(t, u) return place("neon", -0.8, 0.35, neon_z - mix(3.4, 6.5, u)), place("neon", 0, 1.3, neon_z + 1), 56, 1.4, 4 end)
shot(135, "neon", function(t, u) return place("neon", 1.0, 2.6, neon_z + mix(4, 9, u)), place("neon", 0, 1.2, neon_z - 8), 56, 2.0, 7, 8 end)

-- 136-148: everything at once
shot(136, "sea", function(t, u) return afloat(mix(-3.4, -2.6, u), 1.4, mix(4.6, 4.0, u)), place("sea", 0.2, 1.2, 0), 52, 1.0, nil, 8 end)
shot(137, "forge", function(t, u) return place("forge", 2.5, 1.35, -2.6), place("forge", 0, 1.6, 0), 42, 0.7 end)
shot(137.5, "works", function(t, u) return place("works", 2.8, 2.2, 2.0), place("works", 2.2, 2.9, 0), 42, 0.45, nil, 25 end)
shot(138, "desert", function(t, u) return place("desert", -26, 3, -20), place("desert", 0, 6, -44), 50, 16 end)
shot(138.5, "works", function(t, u) return place("works", -3.4, 1.3, 14.4), place("works", 0, 1.2, 14), 30, 0.4, 2.4 end)
shot(139, "forge", function(t, u) return place("forge", -2.0, 1.9, 2.4), place("forge", 0, 1.6, 0), 42, 0.7, nil, 8 end)
shot(139.5, "glass", function(t, u) return place("glass", -0.7, 1.8, 56.2), place("glass", 0, 2.15, 60), 46, 0.8, 3.4 end)
shot(141, "flood", function(t, u) return place("flood", 1.2, 0.4, 5.2), place("flood", 0, 0.8, 2.0), 46, 0.8 end)
shot(141.5, "forge", function(t, u) return place("forge", 1.2, 1.4, 2.1), place("forge", 0, 1.4, 0), 40, 0.5 end)
shot(142, "neon", function(t, u) return place("neon", -0.8, 0.4, neon_z - 4.0), place("neon", 0, 1.0, neon_z), 54, 1.0, 3.8 end)
shot(143, "flood", function(t, u) return place("flood", mix(-4.2, -3.6, u), 0.7, 7.6), place("flood", -1.0, 0.6, 3.5), 46, 0.7, nil, -6 end)
shot(144, "forge", function(t, u) return place("forge", 0, 1.5, 4.2), place("forge", 0, 1.9, 0), 40, 0.7 end)
shot(144.5, "works", function(t, u) return place("works", 1.7, 3.0, 2.2), place("works", 1.7, 2.95, 0), 36, 0.4, nil, 10 end)
shot(145, "wall", function(t, u) return place("wall", 3.0, 0.5, -5.6), place("wall", 0, 1.8, 0), 50, 1.0 end)
shot(145.25, "sea", function(t, u) return afloat(3.0, 1.6, 6.5), place("sea", 0, 1.2, 0), 44, 1.4 end)
shot(145.5, "neon", function(t, u) return place("neon", 0, 1.1, neon_z + 3), place("neon", 0, 1.2, neon_z - 8), 66, 2.0, 3 end)
shot(146, "bench", function(t, u) return place("bench", 4.6, 1.8, 4.2), place("bench", 0, 2.3, 0), 40, 0.8 end)
shot(146.25, "flood", function(t, u) return place("flood", -1.0, 1.0, 5.0), place("flood", 0, 0.6, 2.0), 40, 0.6 end)
shot(146.5, "desert", function(t, u) return place("desert", 15, 3, 30), place("desert", 0, 7, 7), 46, 11 end)
shot(146.75, "works", function(t, u) return place("works", -1.4, 1.15, 14.8), place("works", -1.0, 1.1, 14), 34, 0.3 end)
shot(147, "glass", function(t, u) return place("glass", 2.0, 0.4, 56.5), place("glass", 0, 0.8, 58.5), 44, 0.6 end)
shot(147.25, "forge", function(t, u) return place("forge", 1.7, 1.5, 1.5), place("forge", 0, 1.5, 0), 32, 0.5 end)
shot(147.5, "neon", function(t, u) return place("neon", 1.2, 1.1, neon_z - 1.6), place("neon", 0, 0.85, neon_z), 40, 0.5, 1.4 end)

-- 148 to the end: the dot on the i
shot(148, "studio", function(t, u)
    local b = studio_ball.transform.position
    return b + vec3(mix(1.0, 0.7, u), mix(-0.7, 0.55, ease(u)), mix(2.3, 1.7, u)), b, 32, 0.4
end)
shot(151, "studio", function(t, u) return place("studio", 0.75, 2.15, 2.7), place("studio", -0.3, 1.9, 0), 40, 0.5, 2.9 end)
shot(152, "studio", function(t, u) return place("studio", mix(0.9, -0.5, ease(u)), mix(0.75, 1.15, ease(u)), mix(8.6, 11.0, ease(u))), place("studio", 0, 1.0, 0), 34, 1.4 end)

-- What happens, and when --------------------------------------------------------------------------------------
cue(0, function() audio.play(find("music")) end)
cue(15.9, function() hear("clack", 0.6, 0.8) end)
cue(16, function() rolling = true audio.play_once("sounds/roll.wav", {volume = 0.30, pitch = 0.8, group = "effects"}) end)
cue(24, function() audio.play_once("sounds/roll.wav", {volume = 0.34, pitch = 1.15, group = "effects"}) end)
for _, beat in ipairs({19, 21, 23, 25, 27, 29, 31, 37, 39, 57, 58, 59, 126, 128, 130, 132, 134}) do
    cue(beat - 0.25, function() hear("pass", 0.24, 0.9 + math.random() * 0.4) end)
end
cue(32, function() hear("clack", 0.8, 0.7) jolt(0.4) end)
for beat = 48, 55 do
    if beat % 2 == 0 then cue(beat, function() hear("clack", 0.65, 1.0) end) end
end
for beat = 44, 47, 0.5 do cue(beat, function() hear("clack", 0.20, 0.55) end) end
cue(64, function() shatter(1, 0) end)
cue(68, function() shatter(2, 1) end)
cue(70, function() shatter(3, 2) end)
for i, beat in ipairs(slams) do slam(beat, i <= 4) end
cue(78, function() wall_z = 1.15 + 24 * 0.8 end) -- It starts its run while the picture is still elsewhere
cue(80, function()
    wall_dust:emit(130)
    grit:emit(300)
    rubble.swarm.start = time.seconds
    hear("crash", 0.9)
    jolt(1.4, 0.18)
end)
cue(84, function() wall_dust:emit(40) end)
cue(86, function()
    for _, ball in ipairs(flood) do
        ball.rigid_body.type = "dynamic"
        ball:set_velocity(vec3(math.random() - 0.5, -3 - math.random(), 1.2 + math.random() * 1.6))
    end
end)
cue(89.6, function() audio.play_once("sounds/pour.wav", {volume = 0.55, group = "effects"}) end)
cue(96, function() jolt(0.25, 0.25) end)
cue(108, function() desert_z = 8.2 + 24 * 1.6 end)
cue(110, function() wake.particles.emitting = true end)
cue(112, function() hear("slab", 0.8, 1.3) jolt(1.2, 0.12) end)
cue(116, function() wake.particles.emitting = false end)
cue(124, function() spray.particles.emitting = true jolt(0.5, 0.2) end)
cue(136, function() jolt(1.0, 0.15) end)
cue(140, function() shatter(4, 1.5) end)
cue(143, function() jolt(0.7, 0.12) end)
cue(152, function() hear("land", 0.9) jolt(1.6, 0.30) end)
cue(153.2, function() hear("clack", 0.4, 0.8) end)
cue(153.9, function() hear("clack", 0.25, 0.85) end)

-- How fast time goes, by beat. The music and the cuts do not follow it
local SPEED = {{61.4, 1}, {61.5, 0.45}, {62, 0.10}, {65.8, 0.10}, {66.5, 0.30}, {68, 0.45}, {68.1, 0.16}, {69.3, 0.16}, {69.6, 0.8}, {70, 0.8}, {70.1, 0.13}, {71.8, 0.13}, {72, 1},
               {80, 1}, {80.1, 0.42}, {81.8, 0.20}, {83.9, 0.20}, {84, 0.8}, {88, 1}, {88.1, 1.15}, {93.4, 1.15}, {96, 0.0}, {104, 0.0}, {104.1, 1}, {112, 1}, {113, 1.7}, {124, 1.7}, {124.1, 1},
               {140, 1}, {140.05, 0.14}, {141, 0.14}, {141.05, 1}}

-- Words, by beat: {from, to, text, small text}
local WORDS = {
    {4.5, 7.6, "", "ONE BALL"},
    {12.5, 15.6, "", "ONE CHAIN REACTION"},
    {56, 57.5, "PHYSICS", ""}, {58, 59.5, "LIGHTING", ""}, {60, 61.5, "SOUND", ""}, {62.4, 63.95, "IN REAL TIME", ""},
    {97, 103, "", "NO PRE-RENDERED FOOTAGE"},
    {105, 107.6, "", "60 FRAMES PER SECOND"},
    {155, 161.5, "", "A 3D GAME ENGINE FOR AI AGENTS"},
    {162.5, 169, "", "ALL FOOTAGE CAPTURED IN-ENGINE"},
}

-- The camera is held by hand: it never stands completely still
local function drift(t, k) return math.sin(t * 1.7 + k * 2.1) * 0.5 + math.sin(t * 2.9 + k * 4.7) * 0.3 + math.sin(t * 5.3 + k) * 0.12 end

function smooth(target, rate)
    if fresh or not followed then followed = target end
    followed = followed + (target - followed) * (1 - math.exp(-rate / 60))
    return followed
end

function smooth_look(target, rate)
    if fresh or not looked then looked = target end
    looked = looked + (target - looked) * (1 - math.exp(-rate / 60))
    return looked
end

local function film(shot, beat, until_beat)
    local t = (beat - shot.at) * 0.4
    local u = clamp((beat - shot.at) / (until_beat - shot.at), 0, 1)
    local position, target, fov, stop, focus, tilt = shot.camera(t, u, beat)
    local distance = (target - position):length()
    local clock = time.tick / 60
    local sway = distance * 0.0035
    local jerk = shake * shake * distance * 0.03
    local function wobble(k) return drift(clock, k) * sway + (math.sin(clock * 71 + k * 5) + math.sin(clock * 113 + k * 3)) * 0.5 * jerk end
    position = position + vec3(wobble(1), wobble(2), wobble(3)) * 0.5
    target = target + vec3(wobble(4), wobble(5), wobble(6))
    local ahead = (target - position):normalized()
    local right = ahead:cross(vec3(0, 1, 0)):normalized()
    local up = right:cross(ahead)
    local angle = math.rad((tilt or 0) + drift(clock, 9) * 0.4 + shake * shake * math.sin(clock * 83) * 1.2)
    entity.transform.position = position
    entity:look_at(target, up * math.cos(angle) + right * math.sin(angle))
    -- Angles and f-stops are those of a picture without bars above and below
    entity.camera.fov = math.deg(2 * math.atan(math.tan(math.rad(fov + shake * 1.5) / 2) * VISIBLE))
    entity.camera.f_stop = stop / VISIBLE
    entity.camera.focus = math.max(focus or distance, 0.05)
end

local function prepare()
    members = {}
    for set, names in pairs(shared.members) do
        members[set] = {}
        for _, name in ipairs(names) do
            local one = find(name)
            members[set][#members[set] + 1] = {entity = one, mesh = one.mesh ~= nil, light = one.light and one.light.intensity,
                                                  swarm = one.swarm and one.swarm.count, decal = one.decal ~= nil, water = one.water ~= nil}
        end
        show(set, false)
    end
    local function list(pattern, first, last)
        local found = {}
        for i = first, last do found[#found + 1] = find(pattern:format(i)) end
        return found
    end
    gears, swings = list("works_gear_%d", 0, 4), list("works_swing_%d", 0, 4)
    dominoes, slabs, dust = list("bench_domino_%02d", 0, shared.dominoes - 1), list("desert_slab_%02d", 0, 12), list("desert_dust_%02d", 0, 12)
    flood = list("flood_ball_%03d", 0, shared.flood - 1)
    panes = {}
    for p = 0, 3 do panes[p + 1] = list("glass_piece_" .. p .. "_%02d", 0, #shared.pieces - 1) end
    domino_places = {}
    for i, one in ipairs(dominoes) do domino_places[i] = one.transform.position end
    neon_lamps = {}
    for _, one in ipairs(members.neon) do
        if one.light then neon_lamps[#neon_lamps + 1] = one end
    end
    ram, billet, heat, sparks, smoke = find("forge_ram"), find("forge_billet"), find("forge_heat"), find("forge_sparks"), find("forge_smoke")
    studio_ball, bench_ball, glass_ball, wall_ball = find("studio_ball"), find("bench_ball"), find("glass_ball"), find("wall_ball")
    neon_ball, sea_ball, desert_ball = find("neon_ball"), find("sea_ball"), find("desert_ball")
    letters, glow = find("studio_letters"), find("studio_glow")
    swarms, swarm_now, rubble = {find("forge_swarm_0"), find("forge_swarm_1")}, 1, find("wall_swarm")
    strip, wake, spray, wall_dust, grit = find("studio_strip"), find("desert_wake"), find("neon_spray"), find("wall_dust"), find("wall_grit")
    lead, fallen, wall_z, desert_z, neon_z = 1, {}, 30, 90, 0
    word, line, cover = find("word"), find("line"), find("dark")
    rail_end = #shared.rail
    for i, p in ipairs(shared.rail) do
        if p[1] > 6.6 - 0.07 - 0.25 then rail_end = i break end
    end
    table.sort(cues, function(a, b) return a.at < b.at end)
    ready = true
end

function update(dt)
    if input.pressed("quit") then world.quit() end
    if input.pressed("again") then world.load_scene("scenes/main.scene.json") return end
    if not ready then prepare() started = time.tick end
    local tick = time.tick - started

    if tick < LEAD then
        -- In the dark: visit every set
        local set = ORDER[math.floor(tick / 8) % #ORDER + 1]
        if here ~= set then
            enter(set)
            world.cut()
        end
        for _, one in ipairs(shots) do
            if one.set == set then
                fresh = true
                run_quietly(set, one.at)
                film(one, one.at, one.at + 1)
                break
            end
        end
        return
    end

    local beat = (tick - LEAD) / BEAT
    time.scale = along(SPEED, beat)

    -- The cut: the last shot that has begun
    fresh = false
    while shot_now < #shots and shots[shot_now + 1].at <= beat + 1e-6 do
        shot_now = shot_now + 1
        fresh = true
    end
    local now = shots[shot_now]
    if fresh then
        enter(now.set)
        local haze = LOOKS[here].haze
        find("air").fog.density = haze and not now.more.clear and haze[1] or 0
        world.cut()
    end
    while cue_next <= #cues and cues[cue_next].at <= beat + 1e-6 do
        cues[cue_next].act()
        cue_next = cue_next + 1
    end
    if RUN[now.set] then RUN[now.set](beat, dt) end
    if now.set ~= "wall" and beat >= 78 and beat < 80 then RUN.wall(beat, dt) end
    film(now, beat, shots[shot_now + 1] and shots[shot_now + 1].at or 176)

    shake = shake * 0.90
    flash = flash * 0.80
    black = beat < 2 and 1 - ease(beat / 2) or beat > 169 and ease((beat - 169) / 3) or 0
    if beat >= 151.5 and beat < 152 then black = 1 end
    if black > flash then
        cover.ui.color = vec3(0, 0, 0)
        cover.ui.opacity = black
    else
        cover.ui.color = vec3(1, 1, 1)
        cover.ui.opacity = flash
    end

    local big, small, fade = "", "", 1
    for _, entry in ipairs(WORDS) do
        if beat >= entry[1] and beat < entry[2] then
            big, small = entry[3], entry[4]
            fade = math.min(1, (beat - entry[1]) / 0.5, (entry[2] - beat) / 0.5)
        end
    end
    word.text.value = big
    line.text.value = small
    line.text.opacity = fade
    if beat > LAST then world.quit() end
end

-- Puts the moving things of a set in their places, without anything happening
function run_quietly(set, beat)
    if RUN[set] and set ~= "wall" and set ~= "desert" then RUN[set](beat, 0) end
end
