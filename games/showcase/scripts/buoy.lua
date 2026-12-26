-- Rides on the waves of the lake, and leans with them.

local place = entity.transform.position

function update()
    entity.transform.position = vec3(place.x, water.height(place), place.z)
    local up = water.normal(place)
    entity.transform.rotation = vec3(math.deg(math.asin(up.z)), 0, -math.deg(math.asin(up.x)))
end
