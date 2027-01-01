-- What happens in the house while the film walks through it. tools/make_world.py writes the moments into shared.haunt, as
-- shares of the chapter, so they stay right when the tempo changes. Everything follows the clock of the film, and sounds only
-- play when it runs over their moment, not when somebody jumps to another chapter.
local OPEN, BACK = 78, 96 -- degrees of the front door and the back door
local before, last_step

local function part(name) -- what is in the rooms comes in parts of its own, see ZONES in film.lua
    return world.find("house_near/" .. name) or world.find("house_down/" .. name) or world.find("house_up/" .. name)
end
local function clamp(v) return math.max(0, math.min(1, v)) end
local function smooth(v) v = clamp(v) return v * v * (3 - 2 * v) end

function start()
    chair = part("chair_dining_1").transform.position
    lamps = {}
    for i, name in ipairs({"living", "dining", "kitchen", "hall", "child", "landing"}) do
        local one = part("lamp_" .. name)
        lamps[i] = {one, one.transform.rotation}
    end
    front = world.find("house_door_front")
    tilt = front.transform.rotation
    back = world.find("house_door_back")
    back_tilt = back.transform.rotation
end

-- How bright the torch is: it fails for a moment when the door falls shut, and again when somebody stands in the corridor
local function torch(since_slam, since_ghost)
    local function dark(t, times)
        for _, one in ipairs(times) do
            if t > one[1] and t < one[2] then return one[3] end
        end
        return 1
    end
    return dark(since_slam, {{0, 0.07, 0.15}, {0.07, 0.16, 0.8}, {0.16, 0.30, 0.05}, {0.30, 0.38, 0.6}, {0.38, 0.46, 0.1}}) *
        dark(since_ghost, {{0.55, 0.62, 0.3}, {0.62, 0.72, 1}, {0.72, 0.80, 0.1}, {0.80, 0.98, 0.9}, {0.98, 1.62, 0}, {1.62, 1.68, 0.5}, {1.68, 1.78, 0}})
end

function update(dt)
    local number, t = 0, shared.time
    if not t or not shared.haunt then return end
    for i, c in ipairs(shared.chapters) do if c.name == "The house" then number = i end end
    local from = shared.begin[number]
    local long = shared.begin[number + 1] - from
    local function since(name) return t - from - shared.haunt[name] * long end
    local inside = shared.chapter == number
    local after = shared.chapter > number

    -- The sound of the slam has 1.28 s of hinges before the blow
    local slam = since("slam")
    -- Both hang crooked while they are open. Shut, daylight would come in along their edges
    local open = 1 - clamp((slam + 1.2) / 1.2) ^ 2.2
    front.transform.rotation = vec3(tilt.x * open, OPEN * open, tilt.z * open)
    -- The back door hides the ship, until it opens by itself
    open = smooth(since("back") / 2.2)
    back.transform.rotation = vec3(back_tilt.x * open, -BACK * open, back_tilt.z * open)
    -- The chair moves by itself, while somebody looks
    local pull = smooth(since("chair") / 1.05)
    part("chair_dining_1").transform.position = vec3(chair.x + 0.30 * pull, chair.y, chair.z + 0.30 * pull)
    -- The lamps swing since the door fell shut, and slowly come to rest
    for i, lamp in ipairs(lamps) do
        local wide = slam > 0 and 7.5 * math.exp(-slam / 26) * clamp(slam / 0.4) or 0
        lamp[1].transform.rotation = vec3(lamp[2].x + wide * math.sin(slam * 2.3 + i), lamp[2].y, lamp[2].z + 0.6 * wide * math.sin(slam * 2.1 + 2 * i))
    end
    -- Somebody stands at the end of the corridor until the torch fails. Later she looks out of the window after the ship
    local ghost = part("ghost")
    local seen = since("ghost")
    if seen < 1.3 then
        ghost.mesh.visible = inside and seen > -6
        ghost.transform.position, ghost.transform.rotation = vec3(0.95, 2.86, -4.15), vec3(0, -90, 0)
    else
        ghost.mesh.visible = after or since("out") > 0
        ghost.transform.position, ghost.transform.rotation = vec3(6.1, 2.86, -7.95), vec3(0, 0, 0)
    end
    shared.flicker = inside and torch(slam, seen) or 1

    part("dust").swarm.count = inside and since("slam") > -3 and since("out") < 0 and 6000 or 0
    local air = part("sound_air")
    local loud = inside and since("slam") > -3 and since("out") < 0.4 and 0.8 or 0
    air.audio_source.volume = air.audio_source.volume + math.max(-dt * 0.9, math.min(dt * 0.6, loud - air.audio_source.volume))

    if before and t > before and t - before < 0.3 and not shared.leap and inside then
        local function passed(name, offset) local s = since(name) - offset return s >= 0 and s < t - before end
        if passed("slam", -1.28) then audio.play(part("sound_slam")) end
        if passed("music", 0) then audio.play(part("sound_music")) end
        if passed("chair", 0) then audio.play(part("sound_chair")) end
        if passed("above", 0) then audio.play(part("sound_above")) end
        if passed("back", 0) then audio.play_once("sounds/house_creak.ogg", {volume = 0.7}) end
        if passed("ghost", 0.62) then audio.play_once("sounds/house_sting.ogg", {volume = 0.8}) end
        -- Every second step, or so, a board creaks: those sounds are 1, 3, and 5
        local step = math.floor((shared.walked or 0) * 4.2 / (2 * math.pi) * 2 + 0.25)
        if step ~= last_step and since("out") < 0 then
            audio.play_once("sounds/house_step_" .. (step * 5 % 6 + 1) .. ".ogg", {volume = 0.5, pitch = 0.93 + 0.03 * (step * 3 % 6)})
        end
        last_step = step
    elseif shared.leap then
        for _, name in ipairs({"slam", "music", "chair", "above"}) do audio.stop(part("sound_" .. name)) end
    end
    before = t
end
