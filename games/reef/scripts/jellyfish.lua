-- A jellyfish rises a little with every beat of its bell, and sinks between them.
function start()
    home, size = entity.transform.position, entity.transform.scale.x
    phase, beat = math.random() * 100, math.random() * 6
    pace = 1.5 + math.random() * 0.7
    settings = {size = size}
end

function update(dt)
    local before = beat
    beat = beat + dt * pace * (1 + 0.35 * math.sin(beat))
    local t = time.seconds
    local lift = 0.055 * math.sin(beat - 0.9) * size
    entity.transform.position = home + vec3(1.1 * math.sin(t * 0.05 + phase), 0.5 * math.sin(t * 0.07 + phase * 2) + lift, 1.1 * math.cos(t * 0.043 + phase))
    entity.transform.rotation = vec3(9 * math.sin(t * 0.21 + phase), 0, 9 * math.cos(t * 0.17 + phase))
    settings.beat = beat
    entity.mesh.parameters = settings
end
