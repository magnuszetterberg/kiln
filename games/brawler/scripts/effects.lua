-- Sparks, words, dust, light, and shaking when something hits.

local effects = {shaking = 0, words = {}}
shared.effects = effects
local next_word = 0
local flash = 0

function effects.shake(strength) effects.shaking = math.max(effects.shaking, strength) end

function effects.spark(x, y, z, count)
    local spark = world.find("spark")
    spark.transform.position = vec3(x, y, z)
    spark:emit(count)
    world.find("flash").transform.position = vec3(x, y, z + 0.5)
    flash = 1
end

function effects.dust(x, z, count)
    local dust = world.find("dust")
    dust.transform.position = vec3(x, 0.1, z)
    dust:emit(count)
end

function effects.word(x, y, z, text, color)
    next_word = next_word % 5 + 1
    effects.words[next_word] = {x = x, y = y, z = z, left = 0.75}
    local label = world.find("word_" .. next_word .. "_text")
    label.text.value = text
    label.text.color = vec3(color[1], color[2], color[3])
end

function effects.hit(f, move, dir, heavy)
    local size = f.numbers.size or 1
    effects.spark(f.x - dir * 0.18, (f.y + (move.sound == "kick" and 1.05 or 1.40)) * size, f.z + 0.25, heavy and 26 or 12)
    audio.play_once("sounds/" .. (move.sound or "punch") .. ".wav", {group = "effects", pitch = 0.92 + math.random() * 0.16})
    if heavy then
        effects.shake(0.05)
        if move.word then effects.word(f.x, 2.15 * size, f.z, shared.words[math.random(#shared.words)], {1, 0.75, 0.1}) end
    end
end

function effects.quake(f)
    effects.shake(0.16)
    effects.dust(f.x + f.dir * 0.8, f.z, 30)
    audio.play_once("sounds/slam.wav", {group = "effects"})
end

function effects.update(dt)
    effects.shaking = effects.shaking > 0.002 and effects.shaking * (1 - 9 * dt) or 0
    flash = math.max(0, flash - dt * 9)
    world.find("flash").light.intensity = flash * 24
    for i = 1, 5 do
        local word = effects.words[i]
        local label = world.find("word_" .. i .. "_text")
        label.ui.visible = word ~= nil
        if word then
            word.left = word.left - dt
            word.y = word.y + dt * 0.7
            world.find("word_" .. i).transform.position = vec3(word.x, word.y, word.z)
            label.text.size = 34 + 26 * math.max(0, word.left - 0.55) / 0.2
            label.text.opacity = math.max(0, math.min(1, word.left * 4))
            if word.left <= 0 then effects.words[i] = nil end
        end
    end
end
