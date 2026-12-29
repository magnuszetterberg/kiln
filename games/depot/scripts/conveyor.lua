-- Brings crates to the arm, and stands still while one waits at the end, or while another node moves the arm.

local SPEED = 0.35 -- meters per second
local FIRST, LAST = -4.7, -1.95 -- where a crate appears, and where it waits, along the conveyor
local TOP = 0.7 -- height of the rollers
local GAP = 1.2 -- least distance between two crates
local MOST = 3 -- crates on the conveyor at a time
local ROLLER_RADIUS = 0.035

function start()
    shared.crates = {} -- every crate in the hall, by name
    shared.waiting = nil -- the crate at the end, once it lies still
    made, turned, running = 0, 0, true
    told, told_at = nil, -1
    rollers = {}
    while world.find(entity.name .. "/roller_" .. #rollers + 1) do rollers[#rollers + 1] = entity:child("roller_" .. #rollers + 1) end
end

-- Whether the rollers carry it, and not the arm.
local function on_rollers(crate)
    local at = entity:to_local(crate.world_position)
    return math.abs(at.x) < 0.3 and at.z < LAST + 0.1 and math.abs(at.y - TOP - 0.15) < 0.08 and crate.joint == nil
end

function update(dt)
    local count, newest, ahead = 0, LAST, nil
    for name, crate in pairs(shared.crates) do
        if not crate.alive then
            shared.crates[name] = nil
        elseif on_rollers(crate) then
            local z = entity:to_local(crate.world_position).z
            count, newest = count + 1, math.min(newest, z)
            if z >= LAST - 0.01 then ahead = crate end
        end
    end
    -- A node that lifts the crate at the end may put it back, so its place stays free.
    local arm = world.find("arm")
    running = ahead == nil and not (arm and arm:call("by_hand"))
    shared.waiting = ahead
    for _, crate in pairs(shared.crates) do
        if on_rollers(crate) then
            crate:set_velocity(vec3(0, crate:velocity().y, running and SPEED or 0))
            crate:set_angular_velocity(vec3(0, 0, 0))
        end
    end
    if running and count < MOST and newest - FIRST >= GAP then
        made = made + 1
        local name = "crate_" .. made
        shared.crates[name] = world.spawn(name, {prefab = "prefabs/crate.prefab.json", transform = {position = entity:to_world(vec3(0, TOP + 0.16, FIRST))}})
    end
    if running then
        turned = (turned + SPEED / ROLLER_RADIUS * dt * 180 / math.pi) % 360
        for _, roller in ipairs(rollers) do roller.transform.rotation = vec3(0, turned, 90) end
    end
    -- Other nodes hear when it starts or stops, and once a second in between.
    if ros.active() and (running ~= told or time.seconds - told_at >= 1) then
        told, told_at = running, time.seconds
        ros.publish("conveyor/running", "std_msgs/msg/Bool", {data = running})
    end
end
