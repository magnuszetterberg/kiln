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

function update(dt)
    -- It is quiet in the garden, so that the car can be heard.
    local outside = entity.parent:call("current") == "garden"
    if outside ~= was_outside and not stopped then audio.fade(entity, outside and 0.15 or 1, 1.2) end
    was_outside = outside
    level = level + ((audio.playing(entity) and 1 or 0) - level) * math.min(1, dt * 5)
    for i = 1, 8 do
        local beat = math.abs(math.sin(time.seconds * (2.2 + i * 0.37) + i)) * level * audio.group_volume("music")
        local bar = world.find("museum/bar_" .. i)
        bar.transform.scale = vec3(0.15, 0.06 + beat * 1.1, 0.15)
        bar.transform.position = vec3(bar.transform.position.x, bar.transform.scale.y / 2 - 0.9, 0)
    end
end
