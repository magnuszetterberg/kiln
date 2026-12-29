-- Every test starts with the depot as it is when the game begins, and without ROS 2: the robots do their own work.

local JOINTS = {"shoulder_link", "upper_arm_link", "forearm_link", "wrist_1_link", "wrist_2_link", "wrist_3_link"}

local function seconds(n) step(math.floor(n * 60)) end

-- Runs until the condition holds, and says whether it did in time.
local function wait_for(condition, most_seconds)
    for _ = 1, most_seconds * 60 do
        if condition() then return true end
        step(1)
    end
    return condition()
end

local function delivered() return world.find("depot"):call("count") end

function test_the_conveyor_stops_while_a_crate_waits_at_its_end()
    step(1)
    -- The arm has nowhere to put a crate without the rover.
    world.find("rover"):destroy()
    expect(wait_for(function() return shared.waiting end, 12), "no crate reached the end")
    local first = shared.waiting
    seconds(8)
    expect(shared.waiting == first, "the crate at the end left")
    expect(first:velocity():length() < 0.01, "the crate at the end still moves")
    local count = 0
    for _, crate in pairs(shared.crates) do
        count = count + 1
        expect(crate == first or (crate.world_position - first.world_position):length() > 0.6, "two crates touch")
    end
    expect(count >= 2 and count <= 3, "there are " .. count .. " crates")
end

function test_the_conveyor_keeps_the_end_free_while_another_node_moves_the_arm()
    step(1)
    world.find("rover"):destroy()
    expect(wait_for(function() return shared.waiting end, 12), "no crate reached the end")
    local first, arm = shared.waiting, world.find("arm")
    local place = first.world_position
    -- What a node does that lifts the crate away and holds it: the next crate must not take its place.
    for i = 1, 600 do
        arm:call("another_node_moves")
        first.transform.position = place + vec3(0, 0.8, 0)
        first:set_velocity(vec3(0, 0, 0))
        step(1)
    end
    for _, crate in pairs(shared.crates) do
        expect(crate == first or (crate.world_position - place):length() > 0.6, "another crate took its place")
    end
end

function test_the_arm_reaches_the_place_that_it_aims_for()
    step(1)
    local arm = world.find("arm")
    for _, place in ipairs({vec3(0, 1.0, -1.95), vec3(0.1, 0.75, 0.05), vec3(-0.9, 1.2, -1.3)}) do
        local pose = arm:call("angles_at", place)
        expect(pose, "out of reach")
        for _ = 1, 240 do
            arm:call("another_node_moves")
            for i, name in ipairs(JOINTS) do arm:child(name).joint.target = pose[i] end
            step(1)
        end
        local off = (arm:call("cup_tip") - place):length()
        expect(off < 0.01, "the cup is " .. off .. " m from its place")
    end
end

function test_the_arm_puts_a_crate_on_the_rover()
    step(1)
    local rover = world.find("rover")
    expect(wait_for(function() return rover:call("cargo") end, 25), "no crate on the rover")
    local crate = rover:call("cargo")
    expect(wait_for(function() return not world.find("arm"):call("busy") end, 6), "the arm did not finish")
    local at = rover:child("bed"):to_local(crate.world_position)
    expect(math.abs(at.x) < 0.08 and math.abs(at.z) < 0.08, "the crate is not in the middle of the bed")
    expect(crate.joint == nil, "the arm still holds the crate")
end

function test_the_rover_brings_crate_after_crate_to_the_bin()
    step(1)
    local rover, gate = world.find("rover"), world.find("gate")
    local through_closed_gate = false
    local function watch()
        local x = rover.world_position.x
        if math.abs(x - 3.5) < 0.6 and not gate:call("open") then through_closed_gate = true end
        return delivered() >= 1
    end
    expect(wait_for(watch, 60), "no crate reached the bin")
    expect(not through_closed_gate, "the rover drove into the closed gate")
    expect(wait_for(function() return delivered() >= 2 end, 75), "the second crate did not reach the bin")
    expect(rover:child("bed"):joint_state().position > -45, "the bed is stuck")
    local up = rover:up()
    expect(up.y > 0.99, "the rover does not stand level")
end

function test_the_gate_is_closed_while_the_rover_is_away()
    step(30)
    local gate = world.find("gate")
    expect(not gate:call("open") and gate:joint_state().position < 0.05, "the gate is open at the start")
    expect(wait_for(function() return gate:call("open") end, 40), "the gate never opened")
    expect(wait_for(function() return gate:joint_state().position < 0.05 end, 15), "the gate did not close again")
end

function test_the_drone_flies_its_round_and_lands_on_its_pad()
    step(1)
    local drone = world.find("drone")
    local pad = drone.world_position
    local highest, farthest = 0, 0
    local function watch()
        local at = drone.world_position
        highest, farthest = math.max(highest, at.y), math.max(farthest, at.x)
        return highest > 2 and drone:call("doing_what") == "rest"
    end
    expect(wait_for(watch, 60), "the drone did not come back")
    expect(highest > 2.8 and highest < 3.2, "it flew at " .. highest .. " m")
    expect(farthest > 7, "it did not reach the second hall")
    expect((drone.world_position - pad):length() < 0.05, "it landed beside its pad")
end

function test_the_robots_wait_while_another_node_moves_them_and_go_on_afterwards()
    seconds(3)
    local rover, arm = world.find("rover"), world.find("arm")
    local from = rover.world_position
    -- What a node on another computer does to them, without ROS 2.
    for _ = 1, 600 do
        rover:call("another_node_drives")
        arm:call("another_node_moves")
        rover:set_velocity(vec3(0, 0, 0))
        rover:set_angular_velocity(vec3(0, 0.5, 0))
        step(1)
    end
    expect(rover:call("doing_what") == "driven" and arm:call("by_hand"))
    expect(rover:call("cargo") == nil, "the arm moved a crate by itself")
    expect((rover.world_position - from):length() < 0.1, "the rover drove its lap anyway")
    expect(wait_for(function() return delivered() >= 1 end, 80), "they did not go on afterwards")
end
