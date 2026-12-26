local function game() return world.find("game") end
local function drone() return world.find("drone") end

local function clamp(value) return math.max(-1, math.min(1, value)) end

local function fly()
    step()
    click("button_fly")
    press("w")
    step(60)
    release("w")
    step(150)
end

-- Steers toward the next gate with the sticks of a gamepad, as a careful player would.
local function steer_to_gate()
    local number = shared.game.next
    local gate = world.find(string.format("gate_%02d", number))
    local place, velocity = drone().world_position, drone():velocity()
    local way = gate:to_local(place)
    -- Line up in front of the hoop first, then go through its middle.
    local off = math.sqrt(way.x * way.x + way.y * way.y)
    local lead = math.min(40, off * 1.4)
    local aim = gate:to_world(vec3(0, 0, way.z > 2 and math.min(way.z - 1, lead) or -8))
    if way.z > 2 and off < 4 then aim = gate:to_world(vec3(0, 0, -8)) end
    if way.z <= 2 and off > 5 then aim = gate:to_world(vec3(0, 0, 30)) end
    local to = aim - place
    local wanted = to:normalized() * math.min(24, 4 + to:length() * 0.7)
    local heading = math.rad(drone():call("get_heading"))
    local ahead = vec3(-math.sin(heading), 0, -math.cos(heading))
    local side = vec3(math.cos(heading), 0, -math.sin(heading))
    local turn = math.atan(to:dot(side), to:dot(ahead))
    set_axis("pad1_right_y", clamp(wanted:dot(ahead) / 31))
    set_axis("pad1_right_x", clamp(wanted:dot(side) / 22))
    set_axis("pad1_left_y", clamp(wanted.y / (wanted.y > 0 and 13 or 11)))
    set_axis("pad1_left_x", clamp(turn * 1.5))
end

function test_every_gate_can_be_reached()
    step()
    click("button_race")
    local last, since = 0, 0
    for tick = 1, 60 * 420 do
        if shared.game.state == "finished" then break end
        if shared.game.state == "race" then steer_to_gate() end
        step()
        since = since + 1
        if shared.game.next ~= last then last, since = shared.game.next, 0 end
        if since > 60 * 60 then break end
    end
    expect(shared.game.state == "finished", "stuck at gate " .. shared.game.next)
    expect(shared.drone.crashes == 0, shared.drone.crashes .. " crashes")
    expect(saved.get("best") == shared.game.time)
    log("time", shared.game.time)
end

function test_it_holds_its_place_without_input()
    fly()
    local before = drone().world_position
    step(300)
    expect((drone().world_position - before):length() < 2, "it should hover")
    expect(before.y > 10)
end

function test_it_flies_forward_and_stops()
    fly()
    local before, ahead = drone().world_position, drone():forward()
    press("up")
    step(180)
    expect(shared.drone.speed > 24, "speed " .. shared.drone.speed)
    expect((drone().world_position - before):normalized():dot(ahead) > 0.95)
    release("up")
    step(240)
    expect(shared.drone.speed < 2, "speed " .. shared.drone.speed)
end

function test_acro_does_not_level_itself()
    step()
    click("button_flying")
    fly()
    drone():call("place", vec3(400, 150, 0), 0, true)
    press("right")
    step(12)
    release("right")
    step(30)
    local lean = drone():up().y
    expect(lean < 0.95, "it should lean")
    step(30)
    expect(math.abs(drone():up().y - lean) < 0.05, "it should keep leaning")
end

function test_the_sea_ends_a_flight_and_it_comes_back()
    fly()
    drone():call("place", vec3(400, 6, 0), 0, true)
    step(90)
    press("s")
    step(90)
    release("s")
    expect(shared.drone.crashes == 1, "crashes " .. shared.drone.crashes)
    step(180)
    expect(shared.drone.state == "flying")
    expect(drone().world_position.y > 2)
end

function test_hitting_the_bridge_at_speed_is_a_crash()
    fly()
    -- The south tower stands right in the way.
    drone():call("place", vec3(140, 60, 636), 90, true)
    press("up")
    for _ = 1, 400 do
        step()
        if shared.drone.crashes > 0 then break end
    end
    expect(shared.drone.crashes == 1)
end

function test_pause_holds_everything()
    fly()
    press("up")
    step(60)
    tap("escape")
    expect(shared.game.paused and world.find("menu").ui.visible)
    local before = drone().world_position
    step(60)
    expect((drone().world_position - before):length() < 0.01)
    click("button_race")
    expect(not shared.game.paused)
    step(5)
    expect(shared.drone.speed > 10, "it should keep its speed")
end
