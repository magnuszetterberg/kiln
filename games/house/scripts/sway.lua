-- Hangs from its origin and swings a little, as if somebody just left
function start()
    turn = entity.transform.rotation
end

function update(dt)
    local t = time.seconds
    local wide = 3.2 + 1.8 * math.sin(t * 0.13)
    entity.transform.rotation = vec3(turn.x + wide * math.sin(t * 1.95), turn.y, turn.z + 0.5 * math.sin(t * 1.3))
end
