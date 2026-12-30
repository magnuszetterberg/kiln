-- A fish that wanders around its home, keeps off the ground, and gets out of the way of the diver. Where it goes, and how
-- fast, comes from tools/make_scene.py in shared.swimmers, by the name of its entity.
function start()
    local mine = shared.swimmers and shared.swimmers[entity.name] or {}
    home = entity.transform.position
    size, reach, pace = mine.size or 0.15, mine.reach or 3, mine.pace or 0.35
    low, high, shy, still = mine.low or 0.3, mine.high or 1.8, mine.shy or 1.1, mine.still or 0
    own = mine.own or 0.5
    position, speed = home, pace
    yaw, pitch, beat = math.random() * 360, 0, math.random() * 6
    turn_speed, wait, look_again = 0, 0, math.random(1, 20)
    floor_, target = home.y - 1, home
    choose()
end

function choose()
    local a, r = math.random() * 6.283, reach * math.sqrt(math.random())
    local x, z = home.x + r * math.cos(a), home.z + r * math.sin(a)
    local hit = physics.raycast(vec3(x, -0.5, z), vec3(0, -1, 0), 40)
    local ground = hit and hit.point.y or home.y - 1
    target = vec3(x, math.min(ground + low + (high - low) * math.random(), -0.7), z)
    patience = 4 + math.random() * 8
end

local function shorter(a) return (a + 180) % 360 - 180 end

function update(dt)
    -- In the haze, half of the steps are enough
    unspent = (unspent or 0) + dt
    if shared.eye and (shared.eye - position):length() > 15 and unspent < 0.03 then return end
    dt, unspent = unspent, 0
    look_again = look_again - 1
    if look_again <= 0 then
        look_again = 12
        local ahead = position + entity:forward() * (0.35 + size)
        local hit = physics.raycast(ahead + vec3(0, 1.5, 0), vec3(0, -1, 0), 6)
        floor_ = hit and hit.point.y or position.y - 3
    end
    patience = patience - dt
    local way = target - position
    if way:length() < 0.25 + size or patience < 0 then
        if math.random() < still then wait = 1 + math.random() * 4 end
        choose()
        way = target - position
    end
    wait = math.max(wait - dt, 0)
    local wanted, fear = wait > 0 and pace * 0.12 or pace, 0
    local eye = shared.eye
    if eye then
        local gap = position - eye
        local far = gap:length()
        if far < shy + size then
            fear = 1 - far / (shy + size)
            way = way:normalized() * 0.3 + gap:normalized() * (1 + 2 * fear)
            wanted = pace * (1 + 3 * fear)
        end
    end
    if position.y < floor_ + low then way = way:normalized() + vec3(0, 1.2, 0) end
    way = way:normalized()
    local to_yaw = math.deg(math.atan(-way.x, -way.z))
    local to_pitch = math.max(-28, math.min(28, math.deg(math.asin(math.max(-1, math.min(1, way.y))))))
    local quick = 55 + 160 * fear
    local wish = math.max(-quick, math.min(quick, shorter(to_yaw - yaw) * 1.6))
    turn_speed = turn_speed + (wish - turn_speed) * math.min(1, 3 * dt)
    yaw = yaw + turn_speed * dt
    pitch = pitch + (to_pitch - pitch) * math.min(1, 1.5 * dt)
    speed = speed + (wanted - speed) * math.min(1, 2.2 * dt)
    local r, p = math.rad(yaw), math.rad(pitch)
    position = position + vec3(-math.sin(r) * math.cos(p), math.sin(p), -math.cos(r) * math.cos(p)) * (speed * dt)
    if position.y < floor_ + 0.12 + 0.2 * size then position = vec3(position.x, floor_ + 0.12 + 0.2 * size, position.z) end
    entity.transform.position = position
    entity.transform.rotation = vec3(pitch, yaw, -turn_speed * 0.12)
    local effort = 0.35 + 0.9 * math.min(1.4, speed / (pace + 0.01)) + math.abs(turn_speed) * 0.006
    beat = beat + dt * (3.0 + 7.5 * speed / (size * 3 + 0.2))
    entity.mesh.parameters = {yaw = yaw, beat = beat, effort = effort, size = size, own = own}
end
