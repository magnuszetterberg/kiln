-- The camera drives along the road. Whoever presses a key to move flies freely from there.
-- 1, 2, and 3 choose which trees stand where, and B switches the billboards on and off. H lifts the drive above the trees.
-- M shows in orange what is a billboard.
local SPEED, EYES = 14, 1.9
local KINDS = {"spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b"}
local NAMES = {"Sculta on the left, TreeGen on the right", "Sculta on both sides", "TreeGen on both sides"}

-- Must match road() in layout.py
local function road(z) return 62 * math.sin(z / 150) + 24 * math.sin(z / 57 + 1) end

local function ground(x, z)
    local hit = physics.raycast(vec3(x, 200, z), vec3(0, -1, 0), 400)
    return hit and hit.point.y or 0
end

function start()
    flying, yaw, pitch, way = false, 0, 0, 900
    high, marked = 0, 0
    chosen, far = 1, world.find("left_sculta_spruce_a_far") ~= nil
    edge = far and world.find("left_sculta_spruce_a_far").mesh.min_distance or 0
    show()
    drive(0)
end

-- Which trees are seen. Also for tests and measurements
function show()
    for _, maker in ipairs({"sculta", "treegen"}) do
        for _, side in ipairs({"left", "right"}) do
            local seen = chosen == 2 and maker == "sculta" or chosen == 3 and maker == "treegen" or chosen == 1 and (maker == "sculta") == (side == "left")
            for _, kind in ipairs(KINDS) do
                local name = side .. "_" .. maker .. "_" .. kind
                for _, last in ipairs({"_close", "_close_leaf", "_near", "_near_leaf", "_mid", "_mid_leaf", "_mid_shadow", "_mid_leaf_shadow", "_far"}) do
                    local one = world.find(name .. last)
                    if one then
                        one.mesh.visible = seen and (last ~= "_far" or far)
                        if last == "_far" then one.mesh.parameters = {marked = marked} end
                        if last == "_mid" or last == "_mid_leaf" then one.mesh.max_distance = far and edge or 0 end
                    end
                end
            end
        end
    end
    told = time.seconds
    world.find("words").text.value = NAMES[chosen] .. (far and ", billboards far away" or ", no billboards")
end

function drive(dt)
    -- Toward -Z, so that the left side is toward -X
    way = way - SPEED * dt
    if way < -900 then way = 900; world.cut() end
    local ahead = way - 9
    local x, z = road(way) + 1.6, way
    -- The height is that of the land beside the road, softened along the way
    local y = 0
    for i = -2, 2 do y = y + ground(road(z + i * 5), z + i * 5) / 5 end
    entity.transform.position = vec3(x, y + 0.5 + EYES + high, z)
    entity:look_at(vec3(road(ahead) + 1.2, y + 0.5 + EYES + 0.5 + high * 0.96, ahead))
end

function fly(dt)
    yaw = yaw - input.value("look_x") * 110 * dt
    pitch = math.max(-85, math.min(85, pitch + input.value("look_y") * 80 * dt))
    entity.transform.rotation = vec3(pitch, yaw, 0)
    local wish = entity:forward() * input.value("ahead") + entity:right() * input.value("side") + vec3(0, 1, 0) * input.value("rise")
    local p = entity.transform.position + wish * ((input.down("fast") and 60 or 9) * dt)
    p = vec3(math.max(-1000, math.min(1000, p.x)), p.y, math.max(-1000, math.min(1000, p.z)))
    entity.transform.position = vec3(p.x, math.max(p.y, ground(p.x, p.z) + EYES), p.z)
end

function update(dt)
    local x, y = input.mouse()
    local dx, dy = last_x and x - last_x or 0, last_y and y - last_y or 0
    last_x, last_y = x, y
    for i, name in ipairs({"both", "only_sculta", "only_treegen"}) do
        if input.pressed(name) then chosen = i; show() end
    end
    if input.pressed("lift") then high = 45 - high end
    if input.pressed("mark") then marked = 1 - marked; show() end
    if input.pressed("billboards") and edge > 0 then far = not far; show() end
    if not flying and (math.abs(input.value("ahead")) > 0.3 or math.abs(input.value("side")) > 0.3) then
        flying = true
        local f = entity:forward()
        yaw, pitch = math.deg(math.atan(-f.x, -f.z)), math.deg(math.asin(f.y))
    elseif flying and input.pressed("film") then
        flying = false
        world.cut()
    end
    if flying then
        yaw, pitch = yaw - dx * 0.12, math.max(-85, math.min(85, pitch - dy * 0.12))
        fly(dt)
    else
        drive(dt)
    end
    world.find("words").text.opacity = math.max(0, math.min(1, (6 - (time.seconds - told)) / 1.5))
end
