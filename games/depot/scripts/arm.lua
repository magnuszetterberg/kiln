-- A UR10e that takes the crate at the end of the conveyor and puts it on the rover.
-- Another ROS 2 node takes over by sending to arm/joint_command or arm/suction, and the arm goes back to
-- its own work a few seconds after the last message.

local JOINTS = {"shoulder_link", "upper_arm_link", "forearm_link", "wrist_1_link", "wrist_2_link", "wrist_3_link"}
local HOME = {-10, -90, 90, -90, -90, -10} -- degrees: folded, with the tool pointing down
local D1, A2, A3, D4, D5, D6 = 0.1807, 0.6127, 0.57155, 0.17415, 0.11985, 0.11655 -- sizes of the UR10e, in meters
local CUP = 0.06 -- length of the suction cup
local CRATE = 0.3 -- size of a crate
local ABOVE = 0.28 -- how far above a crate the arm moves sideways
local FASTEST = 75 -- degrees per second of the fastest joint
local REACH = 0.05 -- how close the cup has to be to hold a crate
local HANDS_OFF = 4 -- seconds that the arm waits after the last message from another node
local DOCK_REACH = 1.2 -- farthest that the arm can put a crate down, from its base

-- Joint angles that hold the tool flange at a place, pointing straight down. The place is in the axes of ROS,
-- seen from the base of the arm: x ahead, y left, z up. Nil if it is out of reach.
local function angles(x, y, z)
    local far = math.sqrt(x * x + y * y)
    if far <= D4 then return nil end
    local turn = math.atan(y, x) - math.asin(D4 / far)
    if turn > math.rad(170) then turn = turn - 2 * math.pi end -- one way around for all places, away from the rover's lane
    local out, up = math.sqrt(far * far - D4 * D4) - D5, z + D6 - D1
    local cosine = (out * out + up * up - A2 * A2 - A3 * A3) / (2 * A2 * A3)
    if math.abs(cosine) > 1 then return nil end
    local elbow = -math.acos(cosine)
    local lift = math.atan(up, out) - math.atan(A3 * math.sin(elbow), A2 + A3 * math.cos(elbow))
    local result = {turn, -lift, -elbow, lift + elbow - math.pi / 2, -math.pi / 2, turn}
    for i = 1, 6 do result[i] = math.deg(result[i]) end
    return result
end

-- The same for a place in the world, where the cup should end.
function angles_at(place)
    local at = entity:to_local(place)
    return angles(-at.z, -at.x, at.y + CUP)
end

function start()
    joints = {}
    for i, name in ipairs(JOINTS) do joints[i] = entity:child(name) end
    tool, wrist = entity:child("tool0"), entity:child("wrist_3_link")
    -- The arm is stretched out where the scene begins, and folds up first.
    pose = {0, 0, 0, 0, 0, 0}
    from, to, clock, seconds = pose, pose, 0, 0
    steps, held, other_node = {{pose = HOME, slower = 1}}, nil, -100
    ros.subscribe("arm/joint_command", "sensor_msgs/msg/JointState", function() another_node_moves() end)
    ros.subscribe("arm/suction", "std_msgs/msg/Bool", function(message)
        another_node_moves()
        if message.data then grab() else let_go() end
    end)
end

function cup_tip() return tool:to_world(vec3(0, CUP, 0)) end

-- Holds the crate that the cup touches, as a suction cup does.
function grab()
    if held then return true end
    local tip = cup_tip()
    for _, crate in pairs(shared.crates or {}) do
        if crate.alive and (crate.world_position + vec3(0, CRATE / 2, 0) - tip):length() < REACH then
            crate:add("joint", {type = "fixed", to = wrist.name})
            held = crate
            return true
        end
    end
    return false
end

function let_go()
    if held and held.alive then held:remove("joint") end
    held = nil
end

function another_node_moves() other_node = time.seconds end
function busy() return #steps > 0 or clock < seconds end
function by_hand() return time.seconds - other_node < HANDS_OFF end
function holding() return held end

local function move(target, slower)
    table.insert(steps, {pose = target, slower = slower or 1})
end
local function act(what, wait)
    table.insert(steps, {act = what, wait = wait})
end

-- Plans one crate: over it, down, hold, up, over the rover, down, let go, up, home.
local function plan(crate, bed)
    local pick = crate.world_position + vec3(0, CRATE / 2, 0)
    local place = bed + vec3(0, CRATE + 0.01, 0)
    local over_pick, at_pick = angles_at(pick + vec3(0, ABOVE, 0)), angles_at(pick)
    local over_place, at_place = angles_at(place + vec3(0, ABOVE, 0)), angles_at(place)
    if not (over_pick and at_pick and over_place and at_place) then return end
    move(over_pick)
    move(at_pick, 2)
    act(grab, 0.25)
    move(over_pick, 1.5)
    move(over_place)
    move(at_place, 2)
    act(let_go, 0.25)
    move(over_place, 1.5)
    move(HOME)
end

local function next_step()
    local step = table.remove(steps, 1)
    from, clock = pose, 0
    if step.pose then
        to = step.pose
        local most = 0
        for i = 1, 6 do most = math.max(most, math.abs(to[i] - from[i])) end
        seconds = math.max(0.4, most / FASTEST * step.slower)
    else
        if step.act() == false then steps = {} move(HOME) end -- nothing to hold: start over
        to, seconds = pose, step.wait
    end
end

function update(dt)
    if by_hand() then
        -- The other node moves the motors. Afterwards, go home from wherever it left them.
        steps, clock, seconds = {}, 0, 0
        pose = {}
        for i = 1, 6 do pose[i] = joints[i].joint.target end
        from, to, resume = pose, pose, true
        return
    end
    if resume then
        resume = false
        let_go()
        move(HOME)
    end
    if clock >= seconds then
        if #steps == 0 then
            local rover = world.find("rover")
            local bed = rover and rover:call("ready_for_a_crate")
            if shared.waiting and bed and (bed - entity.world_position):length() < DOCK_REACH + 0.4 then plan(shared.waiting, bed) end
        end
        if #steps > 0 then next_step() end
    end
    clock = math.min(clock + dt, seconds)
    local share = seconds > 0 and clock / seconds or 1
    share = share * share * (3 - 2 * share) -- starts and stops gently
    pose = {}
    for i = 1, 6 do
        pose[i] = from[i] + (to[i] - from[i]) * share
        joints[i].joint.target = pose[i]
    end
end
