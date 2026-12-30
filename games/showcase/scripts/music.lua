-- The stage: music that can be paused, and bars that move with it.

function start() stopped, level = true, 0 end

function begin()
    stopped, paused = false, false
    audio.play(entity, 1.5)
end

function toggle_pause()
    if stopped then return begin() end
    paused = not paused
    if paused then audio.pause(entity) else audio.resume(entity) end
    world.find("museum/pause").text.value = paused and "Play" or "Pause"
end

local function change_sound()
    local radio, water = world.find("museum/use_radio").toggle.on, world.find("museum/use_water").toggle.on
    local music = world.find("museum/music_effect").audio_effect
    music.low_pass = radio and 3500 or 20000
    music.high_pass = radio and 450 or 0
    music.distortion = radio and 0.35 or 0
    local everything = world.find("museum/water_effect").audio_effect
    everything.low_pass = water and 400 or 20000
    everything.reverb = water and 0.3 or 0
end

function update(dt)
    -- It is quiet in the garden, so that the car can be heard.
    local outside = entity.parent:call("current") == "garden"
    if outside ~= was_outside and not stopped then audio.fade(entity, outside and 0.15 or 1, 1.2) end
    was_outside = outside
    change_sound()
    level = level + ((audio.playing(entity) and 1 or 0) - level) * math.min(1, dt * 5)
    for i = 1, 8 do
        local beat = math.abs(math.sin(time.seconds * (2.2 + i * 0.37) + i)) * level * audio.group_volume("music")
        local bar = world.find("museum/bar_" .. i)
        bar.transform.scale = vec3(0.15, 0.06 + beat * 1.1, 0.15)
        bar.transform.position = vec3(bar.transform.position.x, bar.transform.scale.y / 2 - 0.9, 0)
    end
end
