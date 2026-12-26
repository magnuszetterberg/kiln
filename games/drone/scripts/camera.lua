-- Follows the drone, sits on it, or flies around the bridge behind the menu.

local SHOTS = { -- where the camera starts, where it goes, and what it looks at
    {vec3(520, 60, 420), vec3(360, 95, 60), vec3(-10, 95, -60)},
    {vec3(-330, 14, 560), vec3(-160, 20, 330), vec3(40, 120, 560)},
    {vec3(-600, 260, -900), vec3(-480, 215, -1010), vec3(20, 60, 100)},
    {vec3(75, 235, 760), vec3(70, 232, 690), vec3(-90, 110, -625)},
}
local SHOT_TIME = 12

function start()
    view = saved.get("view") or "chase"
    shot, shot_time = 1, 0
    position = nil
    shared.camera = {view = view}
end

function toggle()
    view = view == "chase" and "fpv" or "chase"
    saved.set("view", view)
    position = nil
    return view
end

function current() return view end

-- After a jump, so that the camera does not fly across the map.
function cut() position = nil end

local function show_drone(drone, visible)
    shared.camera.on_board = not visible
    drone.mesh.max_distance = visible and 0 or 0.001
    for i = 1, 4 do
        drone:child("prop_" .. i).mesh.max_distance = visible and 60 or 0.001
    end
end

function update(dt)
    local drone, game = world.find("drone"), shared.game
    local camera = entity.camera
    shared.camera.view = view
    if game.state == "menu" then
        shot_time = shot_time + dt
        if shot_time > SHOT_TIME then shot, shot_time = shot % #SHOTS + 1, 0 end
        local from, to, at = table.unpack(SHOTS[shot])
        entity.transform.position = from + (to - from) * (shot_time / SHOT_TIME)
        entity:look_at(at)
        camera.fov = 48
        show_drone(drone, true)
        position = nil
        return
    end
    if game.paused then return end

    -- Physics moves the drone after this, so aim for where it will be.
    local velocity = drone:velocity()
    local place = drone.world_position + velocity * dt
    local crashed = shared.drone.state == "crashed"
    local forward = drone:forward()
    show_drone(drone, view == "chase" or crashed)

    if view == "fpv" and not crashed then
        local up = drone:up()
        local angle = math.rad(drone:call("is_acro") and 28 or 0)
        local ahead = forward * math.cos(angle) + up * math.sin(angle)
        if not drone:call("is_acro") then
            -- A gimbal takes away most of the lean.
            local flat = vec3(forward.x, 0, forward.z):normalized()
            ahead = (flat + vec3(0, forward.y * 0.25 - 0.06, 0)):normalized()
            up = (vec3(0, 1, 0) * 3 + up):normalized()
        end
        entity.transform.position = place + drone:up() * 0.05 + forward * 0.1
        entity:look_at(entity.transform.position + ahead, up)
        camera.fov = 92
        return
    end

    local flat = vec3(forward.x, 0, forward.z)
    if flat:length() < 0.2 or crashed then flat = direction or vec3(0, 0, -1) end
    flat = flat:normalized()
    direction = position and ((direction or flat) + (flat - (direction or flat)) * math.min(1, dt * 7)):normalized() or flat
    local wanted = -direction * 1.45 + vec3(0, 0.5, 0)
    offset = position and offset + (wanted - offset) * math.min(1, dt * 9) or wanted
    -- Lag a little behind changes of speed.
    drift = position and drift + (velocity - drift) * math.min(1, dt * 5) or velocity
    local lag = (velocity - drift) * 0.05
    if lag:length() > 0.8 then lag = lag:normalized() * 0.8 end
    position = place + offset - lag
    local hit = physics.raycast(place, position - place, (position - place):length() + 0.2, drone)
    if hit then position = hit.point + hit.normal * 0.15 end
    if position.y < 0.3 then position = vec3(position.x, 0.3, position.z) end
    entity.transform.position = position
    entity:look_at(place + direction * 1.5 + vec3(0, 0.12, 0))
    camera.fov = 68 + math.min(22, velocity:length() * 0.55)
end
