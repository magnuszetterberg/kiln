-- A clownfish never leaves its anemone. It hovers between the arms, makes short trips, and dives in when the diver comes near.
function start()
    local mine = shared.guests and shared.guests[entity.name] or {}
    size, around, above = mine.size or 0.08, mine.around or 0.3, mine.above or 0.3
    local host = world.find(mine.home or "")
    home = host and host.transform.position or entity.transform.position
    position, yaw, beat, speed = entity.transform.position, math.random() * 360, math.random() * 6, 0.1
    brave, timer = 0.4 + 0.6 * math.random(), 0
    phase = math.random() * 100
    choose()
end

function choose()
    local a = math.random() * 6.283
    local r = around * math.sqrt(math.random()) * (math.random() < 0.25 and 1.6 or 0.9)
    spot = vec3(r * math.cos(a), above * (0.95 + 0.85 * brave * math.random()), r * math.sin(a))
    timer = 0.8 + 2.6 * math.random()
end

function update(dt)
    -- Nobody sees such a small fish from far away
    unspent = (unspent or 0) + dt
    if shared.eye and (shared.eye - home):length() > 13 and unspent < 0.25 then return end
    dt, unspent = math.min(unspent, 0.05), 0
    timer = timer - dt
    if timer < 0 then choose() end
    local fear = 0
    if shared.eye then fear = math.max(0, math.min(1, (1.9 - (shared.eye - home):length()) / 0.9)) end
    -- Deep between the arms when afraid, but still looking out
    local aim = home + spot * (1 - fear) + vec3(spot.x * 0.55, above * (0.85 + 0.25 * brave), spot.z * 0.55) * fear
    aim = aim + vec3(0.02 * math.sin(time.seconds * 1.7 + phase), 0.015 * math.sin(time.seconds * 2.3 + phase), 0.02 * math.cos(time.seconds * 1.3 + phase))
    local way = aim - position
    local far = way:length()
    local wanted = math.min(0.55 + 0.6 * fear, far * 2.2)
    speed = speed + (wanted - speed) * math.min(1, 5 * dt)
    if far > 0.001 then position = position + way * math.min(1, speed * dt / far) end
    -- Where it swims, or toward the diver when it hides
    local face = (fear > 0.5 and shared.eye) and shared.eye - position or way
    if far > 0.03 or fear > 0.5 then
        local wish = math.deg(math.atan(-face.x, -face.z))
        yaw = yaw + ((wish - yaw + 180) % 360 - 180) * math.min(1, 4 * dt)
    end
    beat = beat + dt * (9 + 26 * speed)
    entity.transform.position = position
    entity.transform.rotation = vec3(math.max(-25, math.min(25, way.y * 60)), yaw, 0)
    entity.mesh.parameters = {yaw = yaw, beat = beat, effort = 0.8 + speed, size = size, own = brave}
end
