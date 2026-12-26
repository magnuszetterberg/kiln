-- Crates to throw around, marbles that jump, and a plate that keeps spinning.

local CENTER = vec3(6.1, 0.2, -3.3)
local things, held, reach, made = {}, nil, 0, 0

local function add(kind, position)
    made = made + 1
    local thing = world.spawn(kind .. "_" .. made, {prefab = "prefabs/" .. kind .. ".prefab.json", transform = {position = position}})
    table.insert(things, thing)
    return thing
end

function stack()
    for _, thing in ipairs(things) do
        if thing.alive then thing:destroy() end
    end
    things, held = {}, nil
    for row = 0, 2 do
        for i = 0, 2 - row do add("crate", CENTER + vec3((i - (2 - row) / 2) * 0.86, row * 0.745, 0)) end
    end
    for i = 1, 3 do add("marble", CENTER + vec3(-0.6 + i * 0.3, 3.2 + i * 0.4, 0.9)) end
end

function shake()
    for _, thing in ipairs(things) do
        if thing.alive then
            thing:push(vec3(0, thing.rigid_body.mass * (2.5 + math.random()), 0))
            thing:spin(vec3(math.random() - 0.5, math.random() - 0.5, math.random() - 0.5) * thing.rigid_body.mass * 0.6)
        end
    end
end

function start()
    stack()
    top = world.find("museum/top")
    pusher = world.find("museum/pusher")
end

local function let_go()
    if held and held.alive then held:remove("light") end
    held = nil
end

-- The mouse holds a thing at the distance where it was grabbed.
local function drag()
    if world.find("museum"):call("current") ~= "physics" then return let_go() end
    local origin, direction = input.mouse_ray()
    if input.pressed("grab") and input.mouse() > 354 then
        local hit = physics.raycast(origin, direction, 30)
        if hit and hit.entity.rigid_body and hit.entity.rigid_body.type == "dynamic" then
            held, reach = hit.entity, hit.distance
            grip = held:to_local(hit.point)
            held:add("light", {type = "point", intensity = 1.5, range = 3, color = {1, 0.7, 0.3}, shadows = false})
        end
    end
    if held and (input.released("grab") or not held.alive) then let_go() end
    if held then
        -- Shift pulls it closer.
        if input.down("shift") then reach = math.max(2, reach - 4 * time.dt) end
        local way = origin + direction * reach - held:to_world(grip)
        local speed = way * 9
        if speed:length() > 9 then speed = speed:normalized() * 9 end
        held:set_velocity(speed)
        held:set_angular_velocity(held:angular_velocity() * 0.9)
    end
end

function update()
    drag()
    -- Glides back and forth, and pushes whatever is in the way.
    pusher.transform.position = vec3(4.0 + 0.55 * math.sin(time.seconds * 0.8), 0.46, -3.2)
    -- Loses little speed by itself, and gets a new turn when it is slow.
    if top:angular_velocity():length() < 2 then top:spin(vec3(0.05, 1.4, 0.1)) end
    if top:velocity():dot(vec3(0, 1, 0)) < -0.5 then top:push(vec3(0, 0.6, 0)) end
    for i = #things, 1, -1 do
        local thing = things[i]
        if not thing.alive or thing.world_position.y < -3 then
            if thing.alive then thing:destroy() end
            table.remove(things, i)
        end
    end
end
