-- Follows the car, sits on its bonnet, or films it from beside the road.

local VIEWS = {"chase", "far", "bonnet"}
local GAP = 105 -- meters of road for each camera beside it

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function start()
    view = saved.get("view") or "chase"
    shake = 0
end

function toggle()
    for i, name in ipairs(VIEWS) do
        if name == view then
            view = VIEWS[i % #VIEWS + 1]
            break
        end
    end
    saved.set("view", view)
    direction = nil
    return view
end

function current() return view end
function cut() direction, spot = nil, nil end

local function beside_the_road(car, dt)
    local number = math.floor((shared.car.along + 40) / GAP)
    if number ~= spot then
        spot = number
        local at = clamp(number * GAP + 12, 0, shared.track.length)
        local place, way = shared.track.at(at)
        local side = number % 2 == 0 and 1 or -1
        local off = 4.2 + number % 3 * 0.4
        place = place + vec3(-way.z, 0, way.x) * (side * off)
        local ground = physics.raycast(place + vec3(0, 12, 0), vec3(0, -1, 0), 40)
        stand = (ground and ground.point or place) + vec3(0, 0.7 + number % 4 * 0.75, 0)
        aim = nil
    end
    local target = car.world_position + car:velocity() * dt + vec3(0, 0.3, 0)
    aim = aim and aim + (target - aim) * math.min(1, dt * 14) or target
    entity.transform.position = stand
    entity:look_at(aim)
    entity.camera.fov = clamp(560 / math.max(6, (aim - stand):length()), 13, 58)
end

function update(dt)
    local car = world.find("car")
    local camera = entity.camera
    if shared.game.state == "menu" or shared.game.state == "finished" then
        direction = nil
        return beside_the_road(car, dt)
    end
    if shared.game.paused then return end
    spot = nil

    -- Physics moves the car after this, so aim for where it will be.
    local velocity = car:velocity()
    local place = car.world_position + velocity * dt
    local forward, up = car:forward(), car:up()
    local speed = velocity:length()
    if shared.car.hit then
        shake = math.min(0.5, shake + shared.car.hit * 0.02)
        shared.car.hit = nil
    end
    shake = shake * (1 - math.min(1, dt * 6))
    local rumble = shared.car.air == 0 and speed * 0.00028 or 0
    local tremble = vec3(math.random() - 0.5, math.random() - 0.5, math.random() - 0.5) * (shake + rumble)
    local back = input.down("look_back") and -1 or 1

    if view == "bonnet" then
        entity.transform.position = place + up * 0.62 + forward * (back > 0 and 0.42 or -1.1) + tremble * 0.6
        entity:look_at(entity.transform.position + forward * back - up * (0.03 * back), up)
        camera.fov = 72 + math.min(14, speed * 0.3)
        return
    end
    -- Look where the car goes more than where its nose points, so that slides can be seen.
    local flat = vec3(forward.x, 0, forward.z):normalized()
    if speed > 5 and velocity:dot(forward) > 0 then
        flat = (flat + vec3(velocity.x, 0, velocity.z):normalized() * 0.8):normalized()
    end
    direction = direction and (direction + (flat - direction) * math.min(1, dt * 5.5)):normalized() or flat
    height = height and height + (place.y - height) * math.min(1, dt * 11) or place.y
    if math.abs(height - place.y) > 1.2 then height = place.y + clamp(height - place.y, -1.2, 1.2) end
    local distance, lift = 4.7, 1.55
    if view == "far" then distance, lift = 7.4, 2.5 end
    distance = distance + math.min(1.1, speed * 0.022)
    local anchor = vec3(place.x, height, place.z)
    local position = anchor - direction * (distance * back) + vec3(0, lift, 0)
    local ground = physics.raycast(position + vec3(0, 3, 0), vec3(0, -1, 0), 6, car)
    if ground and ground.entity.name == "land" and position.y < ground.point.y + 0.6 then
        position = vec3(position.x, ground.point.y + 0.6, position.z)
    end
    entity.transform.position = position + tremble
    entity:look_at(anchor + direction * (2.6 * back) + vec3(0, 0.55, 0) + tremble * 0.5)
    camera.fov = 60 + math.min(18, speed * 0.42)
end
