-- Goes the way of walk.lua while the button in moods.lua is on, again and again.

local function curve(keys, t, column)
    if t >= keys[#keys][1] then return keys[#keys][column] end
    local i = 1
    while i < #keys - 1 and t >= keys[i + 1][1] do i = i + 1 end
    local function slope(k)
        if k == 1 or k == #keys then return 0 end
        local before = (keys[k][column] - keys[k - 1][column]) / (keys[k][1] - keys[k - 1][1])
        local after = (keys[k + 1][column] - keys[k][column]) / (keys[k + 1][1] - keys[k][1])
        if before * after <= 0 then return 0 end
        return 2 * before * after / (before + after) -- never goes past a key
    end
    local wide = keys[i + 1][1] - keys[i][1]
    local s = (t - keys[i][1]) / wide
    local a, b = keys[i][column], keys[i + 1][column]
    return a + (3 * (b - a) - wide * (2 * slope(i) + slope(i + 1))) * s * s
        + wide * slope(i) * s + (2 * (a - b) + wide * (slope(i) + slope(i + 1))) * s * s * s
end

local t = 0

function update(dt)
    local way = shared.way
    if shared.walking then t = (t + dt) % way[#way][1] end
    entity.transform.position = vec3(curve(way, t, 2), curve(way, t, 3), curve(way, t, 4))
    entity.transform.rotation = vec3(curve(way, t, 6), curve(way, t, 5), 0)
end
