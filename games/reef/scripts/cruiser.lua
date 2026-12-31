-- The large ones swim around the reef on a closed way of their own, slowly, and higher or wider when the diver is in the way.
-- What each does comes from tools/make_scene.py in shared.cruisers.
local function radius(a) return 21 + 4.0 * math.sin(2 * a + 0.5) + 2.2 * math.sin(3 * a + 2.0) + 0.8 * math.sin(5 * a) end

function start()
    mine = shared.cruisers and shared.cruisers[entity.name] or {}
    at, beat, dodge, height = mine.at or 0, 0, 0, nil
    yaw, roll, pitch = nil, 0, 0
    phase, look_again, floor_ = math.random() * 9, 0, -10
end

local function spot(a)
    if mine.x then  -- not around the ring, but in the deep part
        local r = mine.wide + mine.weave * math.sin(a * mine.turns + phase)
        return mine.x + r * math.cos(a), mine.z + r * math.sin(a), r
    end
    local r = radius(a) + (mine.gap or 0) + (mine.weave or 1) * math.sin(a * (mine.turns or 5) + phase)
    return r * math.cos(a), r * math.sin(a), r
end

function update(dt)
    local way = mine.way or 1
    local x, z, r = spot(at)
    at = at + way * (mine.speed or 0.5) * dt / r
    look_again = look_again - 1
    if look_again <= 0 then
        look_again = 10
        local ax, az = spot(at + way * 1.6 / r)
        local a = physics.raycast(vec3(ax, -0.3, az), vec3(0, -1, 0), 60)
        local b = physics.raycast(vec3(x, -0.3, z), vec3(0, -1, 0), 60)
        floor_ = math.max(a and a.point.y or -10, b and b.point.y or -10)
    end
    local wave = 0.5 + 0.5 * math.sin(at * 7 + phase)
    local wish = math.max((mine.low or -6) + ((mine.high or -4) - (mine.low or -6)) * wave, floor_ + (mine.over or 1.0))
    if shared.eye then
        local gap = vec3(x, height or wish, z) - shared.eye
        if gap:length() < (mine.room or 2.5) then wish = math.max(wish, shared.eye.y + (mine.room or 2.5) * 0.65) end
    end
    wish = math.min(wish, mine.top or -1.0)
    height = height and height + (wish - height) * math.min(1, 0.5 * dt) or wish
    local position = vec3(x, height, z)
    local nx, nz = spot(at + way * 0.02)
    local to = math.deg(math.atan(-(nx - x), -(nz - z)))
    yaw = yaw or to
    local turn = ((to - yaw + 180) % 360 - 180) * math.min(1, 1.5 * dt)
    yaw = yaw + turn
    roll = roll + (math.max(-24, math.min(24, turn / math.max(dt, 0.001) * (mine.bank or 0.8))) - roll) * math.min(1, dt)
    pitch = pitch + (math.max(-18, math.min(18, (wish - height) * 9)) - pitch) * math.min(1, 0.8 * dt)
    -- A few strokes, then a glide
    local glide = 0.35 + 0.65 * math.max(0, math.min(1, 0.6 + 0.9 * math.sin(time.seconds * 0.35 + phase)))
    if not mine.glides then glide = 1 end
    beat = beat + dt * (mine.beat or 2) * (0.35 + 0.65 * glide)
    entity.transform.position = position
    entity.transform.rotation = vec3(pitch, yaw, roll)
    settings = settings or {size = entity.transform.scale.x}
    settings.yaw, settings.beat, settings.effort = yaw, beat, glide
    entity.mesh.parameters = settings
end
