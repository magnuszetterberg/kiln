-- A sailboat that turns slowly, leans in the wind, and rides the waves.
function start()
    home, angle = entity.transform.position, math.rad(entity.transform.rotation.y)
    turn, phase = (math.random() < 0.5 and -1 or 1) * 0.02, math.random() * 6
end

function update(dt)
    angle = angle + turn * dt
    local place = entity.transform.position + vec3(-math.sin(angle), 0, -math.cos(angle)) * (3 * dt)
    entity.transform.position = vec3(place.x, math.sin(time.seconds * 0.9 + phase) * 0.12, place.z)
    entity.transform.rotation = vec3(math.sin(time.seconds * 0.7 + phase) * 1.5, math.deg(angle), 9 + math.sin(time.seconds * 0.5 + phase) * 4)
end
