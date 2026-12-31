-- A player can leave the ring, swim down the slope past all three cliffs, and is not pulled back while looking around there.
local x = 400
local function steer(diver, way)
    local f = diver:forward()
    local to = math.deg(math.atan(-way.x, -way.z)) - math.deg(math.atan(-f.x, -f.z))
    to = (to + 180) % 360 - 180
    x = x - math.max(-25, math.min(25, to / 0.055 * 0.2))
    move_mouse(x, 300)
end

function test_dive()
    local diver = world.find("diver")
    step(1)
    diver:call("go", 3.75)
    step(2)
    move_mouse(x, 300)
    step(1)
    press("w") press("ctrl") press("shift")
    local way, low, fast, before = vec3(math.cos(3.75), 0, math.sin(3.75)), 99, 0, nil
    local deepest, ticks = 0, 0
    for tick = 1, 60 * 75 do
        steer(diver, way)
        step(1)
        ticks = tick
        local p = diver.world_position
        if before and tick > 30 then fast = math.max(fast, (p - before):length() * 60) end
        before, deepest = p, math.min(deepest, p.y)
        if tick % 15 == 0 then
            local hit = physics.raycast(p + vec3(0, 0.2, 0), vec3(0, -1, 0), 60)
            expect(hit, "below the ground at " .. tostring(p))
            low = math.min(low, p.y - hit.point.y)
        end
        if p.y < -34 then break end
    end
    release("w") release("ctrl") release("shift")
    log(string.format("%.1f m deep after %.0f s, lowest %.2f m above the ground, at most %.1f m/s", -deepest, ticks / 60, low, fast))
    expect(deepest < -34, "the slope does not go down far enough")
    expect(low > 0.2, "scrapes along the ground")
    expect(world.find("torch").light.intensity > 10, "the torch did not come on in the dark")
    step(180)
    local rest = diver.world_position
    step(60 * 20)
    expect((diver.world_position - rest):length() < 3, "taken away while looking around")
    tap("f")
    step(60)
    expect(world.find("torch").light.intensity < 1, "the torch stays on")
end

-- Nobody leaves the map, wherever they swim
function test_edge()
    local diver = world.find("diver")
    step(1)
    for _, a in ipairs({0.6, 2.4, 3.9, 5.4}) do
        diver:call("go", a)
        step(2)
        move_mouse(x, 300)
        step(1)
        press("w") press("shift")
        local way = vec3(math.cos(a), 0, math.sin(a))
        for tick = 1, 60 * 50 do
            steer(diver, way)
            step(1)
            if tick % 15 == 0 then
                local p = diver.world_position
                expect(physics.raycast(p + vec3(0, 0.1, 0), vec3(0, -1, 0), 60), "below the ground at " .. tostring(p))
            end
        end
        release("w") release("shift")
        local p = diver.world_position
        local out = math.sqrt(p.x ^ 2 + p.z ^ 2)
        log(string.format("%.1f: %.0f m from the middle, %.1f m deep", a, out, -p.y))
        expect(out < 104, "left the map")
    end
end
