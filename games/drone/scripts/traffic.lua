-- Cars that drive over the bridge in six lanes.
local LANES = {1.7, 5.0, 8.0}

function start()
    cars = {}
    for i = 1, 90 do
        local way = i % 2 == 0 and 1 or -1
        local lane = i % 3 + 1
        cars[i] = {way = way, side = LANES[lane], speed = 25 - lane * 2.5 + math.random() * 1.5,
                   along = math.random(),
                   entity = world.spawn("car_" .. i, {
                       transform = {position = vec3(0, -500, 0)},
                       mesh = {source = "meshes/car.glb", max_distance = 1800},
                       collider = {size = vec3(1.8, 1.5, 4.4)},
                       rigid_body = {type = "kinematic"}})}
    end
end

function update(dt)
    local road = shared.road
    if not length then
        length = #road - 1
        for i, car in ipairs(cars) do car.along = 1 + car.along * (length - 1.01) end
    end
    for _, car in ipairs(cars) do
        car.along = car.along + car.way * car.speed * dt / 15.24
        if car.along >= length + 0.99 then car.along = 1 elseif car.along < 1 then car.along = length + 0.98 end
        local i = math.floor(car.along)
        local a, b = road[i], road[i + 1]
        local ahead = (b - a) * car.way
        local flat = vec3(ahead.x, 0, ahead.z):normalized()
        -- Drive on the right.
        car.entity.transform.position = a + (b - a) * (car.along - i) + vec3(-flat.z, 0, flat.x) * car.side
        car.entity.transform.rotation = vec3(0, math.deg(math.atan(-flat.x, -flat.z)), 0)
    end
end
