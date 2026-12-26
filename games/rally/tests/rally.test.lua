local function car() return world.find("car") end

-- Drives with keys only, and decides ten times per second, as a decent player would.
local held = {}
local function hold(key, on)
    if held[key] == on then return end
    held[key] = on
    if on then press(key) else release(key) end
end

local function drive_to_the_finish(skill)
    held = {}
    for tick = 1, 60 * 400 do
        if tick % 6 == 0 then
            local state = shared.car
            local to = car():to_local(shared.track.at(state.along + 7 + state.speed * 0.62))
            local angle = math.deg(math.atan(to.x, -to.z))
            local wanted = shared.track.speed(state.along + state.speed * 0.25) * skill
            hold("a", angle < -3.5)
            hold("d", angle > 3.5)
            hold("w", state.speed < wanted)
            hold("s", state.speed > wanted + 4)
        end
        step()
        if shared.game.state == "finished" then return end
    end
end

local function start_race()
    step()
    click("button_race")
    step(270)
    expect(shared.game.state == "race", "the countdown should be over")
end

function test_a_stage_can_be_driven_with_keys()
    start_race()
    drive_to_the_finish(0.95)
    expect(shared.game.state == "finished", "stuck at " .. shared.car.along)
    expect(shared.game.result == "SILVER", "time " .. shared.game.time)
    expect(#shared.game.splits == 2 and shared.game.splits[1] < shared.game.splits[2])
    expect(saved.get("best_1") == shared.game.time)
    -- The next run has a ghost, which starts where the car starts.
    step(10)
    tap("enter")
    step(300)
    local ghost = world.find("ghost").transform.position
    expect((ghost - car().transform.position):length() < 40, "the ghost should be on the road")
    expect(ghost.y > 0)
end

function test_the_second_stage_can_be_driven()
    step()
    click("button_stage")
    click("button_race")
    step(270)
    drive_to_the_finish(0.9)
    expect(shared.game.state == "finished", "stuck at " .. shared.car.along)
end

function test_the_car_waits_for_the_start()
    step()
    click("button_race")
    press("w")
    step(200)
    expect(shared.game.state == "countdown")
    expect(math.abs(shared.car.along - shared.game.from) < 1.5, "moved to " .. shared.car.along)
    expect(shared.car.rpm > 4000, "the engine should rev")
end

function test_grass_is_slower_than_gravel()
    local function run(offset)
        local start, way = shared.track.at(600)
        car():call("place", 600)
        car().transform.position = car().transform.position + vec3(-way.z, 0, way.x) * offset
        press("w")
        step(150)
        release("w")
        return shared.car.speed
    end
    start_race()
    local gravel, grass = run(0), run(4.6)
    expect(grass < gravel * 0.93, grass .. " and " .. gravel)
end

function test_a_car_on_its_roof_comes_back()
    start_race()
    car().transform.position = car().transform.position + vec3(0, 1.5, 0)
    car().transform.rotation = vec3(0, 0, 180)
    step(200)
    expect(car():up().y > 0.9, "it should stand on its wheels")
    expect(math.abs(shared.car.off) < 1)
end

function test_the_codriver_reads_the_notes()
    start_race()
    press("w")
    local heard = false
    for _ = 1, 400 do
        step()
        heard = heard or audio.playing("sounds/notes/3_right.wav")
    end
    expect(heard, "the first corner is a three right")
end

function test_pause_holds_the_car()
    start_race()
    press("w")
    step(120)
    tap("escape")
    local before, time_before = car().transform.position, shared.game.time
    step(60)
    expect((car().transform.position - before):length() < 0.05)
    expect(shared.game.time == time_before)
    click("button_race")
    step(5)
    expect(shared.car.speed > 5, "it should keep its speed")
end
