-- A crab walks sideways along the ground for a moment, then stands and picks at things. It flees from the diver.
function start()
    home = entity.transform.position
    size = entity.transform.scale.x
    position, yaw, beat, walk, side = home, math.random() * 360, 0, 0, 1
    rest = math.random() * 5
    up = vec3(0, 1, 0)
end

local function ground(p)
    local hit = physics.raycast(p + vec3(0, 0.8, 0), vec3(0, -1, 0), 3)
    if hit then return hit.point, hit.normal end
end

function update(dt)
    local gap = shared.eye and (shared.eye - position) or vec3(99, 0, 0)
    local afraid = gap:length() < 1.9
    if afraid and walk <= 0 then
        -- Sideways is away
        yaw = math.deg(math.atan(gap.x, gap.z)) + 90
        side, walk, rest = 1, 0.7, 0
    elseif walk <= 0 then
        rest = rest - dt
        if rest < 0 then
            walk, rest = 0.5 + 1.6 * math.random(), 2 + 6 * math.random()
            side = math.random() < 0.5 and 1 or -1
            local back = home - position
            if back:length() > 0.9 then yaw, side = math.deg(math.atan(-back.z, back.x)), 1 else yaw = yaw + math.random(-50, 50) end
        end
    end
    local effort = 0.12
    if walk > 0 then
        walk = walk - dt
        local speed = (afraid and 0.55 or 0.16) * size
        local r = math.rad(yaw)
        local next_ = position + vec3(math.cos(r), 0, -math.sin(r)) * (side * speed * dt)
        local place, normal = ground(next_)
        if place and math.abs(place.y - position.y) < 0.08 then position, up = place, up + (normal - up) * math.min(1, 6 * dt) else walk = 0 end
        beat = beat + dt * (afraid and 34 or 15)
        effort = 1
    end
    entity.transform.position = position
    entity.transform.rotation = vec3(math.deg(math.atan(up.z, up.y)) * math.cos(math.rad(yaw)) + math.deg(math.atan(up.x, up.y)) * math.sin(math.rad(yaw)), yaw, 0)
    settings = settings or {}
    settings.yaw, settings.beat, settings.effort, settings.size = yaw, beat, effort, size
    entity.mesh.parameters = settings
end
