-- A cube that turns on a corner.

local size = 0.5

function set_size(value) size = value end

function update()
    local turn = time.seconds * 40
    entity.transform.rotation = vec3(turn, turn * 0.7, 0)
    entity.transform.scale = vec3(size, size, size)
    entity.transform.position = vec3(-6, 3.2 + 0.12 * math.sin(time.seconds * 1.3), -2.2)
end
