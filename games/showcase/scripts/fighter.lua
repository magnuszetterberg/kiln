-- Stands, walks, runs, and shows some moves.

local MOVES = {jab = "forearm_r", kick = "shin_r", spin = "shin_r"}

local function clip(name) return "animations/" .. name .. ".animation.json" end

function start() pace, busy = 0, nil end

-- 0 stands, 1 walks, and 2 runs.
function set_pace(value)
    pace = value
    if not busy then go_on() end
end

function go_on()
    local animator = entity.animator
    if pace < 0.05 then
        animator.animation, animator.blend_animation, animator.blend, animator.speed = clip("idle"), "", 0, 1
    elseif pace < 1 then
        animator.animation, animator.blend_animation, animator.blend, animator.speed = clip("idle"), clip("walk"), pace, 1
    else
        animator.animation, animator.blend_animation, animator.blend, animator.speed = clip("walk"), clip("run"), pace - 1, 1
    end
end

function move(name)
    busy = name
    local animator = entity.animator
    animator.blend_animation, animator.blend, animator.speed = "", 0, 1
    entity:animate(clip(name))
    audio.play_once("sounds/whoosh.wav", {position = entity.world_position, volume = 0.6, group = "effects"})
end

function update()
    if busy and entity:animation_time() > 0.04 then
        local trail = world.find("museum/trail")
        trail.transform.position = entity:bone_position(MOVES[busy])
        trail:emit(2)
    end
end

function on_animation_event(name)
    if name == "hit" then
        world.find("museum/trail"):emit(30)
        audio.play_once("sounds/punch.wav", {position = entity.world_position, volume = 0.7, group = "effects"})
    elseif name == "step" then
        audio.play_once("sounds/step.wav", {position = entity.world_position, volume = 0.25, group = "effects"})
    end
end

function on_animation_end()
    busy = nil
    go_on()
end
