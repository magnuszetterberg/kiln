-- Counts the crates that reach the bin, empties it, shows on the screen who moves each robot, and picks
-- what the window shows: keys 1 to 4 choose a view, and 0 lets the views take turns again.

local BIN = {7.45, 8.75, -3.3, -1.5} -- the bin on the floor: lowest and highest x, then z
local MOST = 4 -- crates that stay in the bin
local TURN = 14 -- seconds that a view stays while they take turns
local VIEWS = {
    {from = vec3(1, 9.5, 9.6), at = vec3(1, 0, 0.4)}, -- the whole depot
    {from = vec3(-2.3, 1.8, 1.7), at = vec3(0, 0.8, -1.2)}, -- the arm
    {follow = "rover", back = 2.6, up = 1.5}, -- behind the rover
    {follow = "drone", back = 1.6, up = 0.7}, -- behind the drone
}

function start()
    delivered, in_bin, told = 0, {}, -1
    camera, view, chosen, eye = world.find("camera"), 1, false, nil
end

-- Follows a robot from behind without copying each of its turns.
local function show(dt)
    for i = 1, #VIEWS do
        if input.pressed(tostring(i)) then view, chosen, eye = i, true, nil world.cut() end
    end
    if input.pressed("0") then chosen = false end
    local turn = math.floor(time.seconds / TURN) % #VIEWS + 1
    if not chosen and turn ~= view then
        view, eye = turn, nil
        world.cut()
    end
    local now = VIEWS[view]
    local robot = now.follow and world.find(now.follow)
    if now.follow and not robot then now = VIEWS[1] end
    local from, at = now.from, now.at
    if robot then
        local ahead = robot:forward()
        at = robot.world_position + vec3(0, 0.4, 0)
        from = at - vec3(ahead.x, 0, ahead.z):normalized() * now.back + vec3(0, now.up, 0)
    end
    eye = eye and eye + (from - eye) * math.min(1, 3 * dt) or from
    camera.transform.position = eye
    camera:look_at(at)
end

function count() return delivered end

local function inside(crate)
    local at = crate.world_position
    return at.x > BIN[1] and at.x < BIN[2] and at.z > BIN[3] and at.z < BIN[4] and at.y < 0.8
end

function update(dt)
    show(dt)
    for _, crate in pairs(shared.crates or {}) do
        if crate.alive and not in_bin[crate.name] and inside(crate) then
            delivered = delivered + 1
            in_bin[crate.name] = delivered
        end
    end
    for name, number in pairs(in_bin) do
        if number <= delivered - MOST then
            world.find(name):destroy()
            in_bin[name] = nil
        end
    end
    local rover, arm, drone = world.find("rover"), world.find("arm"), world.find("drone")
    local own = {drive = "on its lap", turn = "on its lap", dock = "waits for a crate", bin = "tips its crate", driven = "driven by another node"}
    local air = {rest = "on its pad", up = "takes off", round = "on its round", home = "on its round", down = "lands", flown = "flown by another node"}
    local arm_does = arm:call("by_hand") and "moved by another node" or arm:call("busy") and "moves a crate" or "waits"
    world.find("hud").text.value = (ros.active() and "ROS 2 node /kiln" or "ROS 2 is off: start with --ros")
        .. "\nCrates delivered: " .. delivered
        .. "\nRover " .. (rover and own[rover:call("doing_what")] or "is gone")
        .. "\nArm " .. arm_does
        .. "\nDrone " .. (drone and air[drone:call("doing_what")] or "is gone")
        .. "\nViews: keys 1 to 4, and 0 for all in turn"
    if ros.active() and time.seconds - told >= 1 then
        told = time.seconds
        ros.publish("depot/delivered", "std_msgs/msg/Int32", {data = delivered})
    end
end
