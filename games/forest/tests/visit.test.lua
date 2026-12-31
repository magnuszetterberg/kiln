-- The film shows each of its places without a camera inside of a stone or under the ground
function test_film()
    local camera = world.find("camera")
    step(1)
    local before, front
    for tick = 1, 60 * 70 do
        step(1)
        local p, f = camera.world_position, camera:forward()
        if before and (p - before):length() < 0.2 then
            expect((p - before):length() * 60 < 0.35, "the film moves too fast to be calm")
            expect(math.deg(math.acos(math.min(1, f:dot(front)))) * 60 < 12, "the film turns too fast to be calm")
        end
        before, front = p, f
        if tick % 30 == 0 then
            local hit = physics.raycast(p + vec3(0, 3, 0), vec3(0, -1, 0), 20)
            expect(hit and hit.point.y < p.y + 2.9, "no ground below the camera")
            local below = physics.raycast(p, vec3(0, -1, 0), 20)
            expect(below and (p.y - below.point.y) > 0.25, "the camera is too close to the ground at " .. tostring(p))
        end
    end
    expect(not shared.walking, "nobody pressed a key")
end

local x = 400
-- Walks to a place, and turns with the mouse as a player does
local function go_to(to, seconds)
    local camera, walker = world.find("camera"), world.find("walker")
    for tick = 1, seconds * 60 do
        local p = walker.world_position
        local way = vec3(to.x - p.x, 0, to.z - p.z)
        if way:length() < 0.35 then return true end
        local f = camera:forward()
        local turn = math.deg(math.atan(-way.x, -way.z)) - math.deg(math.atan(-f.x, -f.z))
        turn = (turn + 180) % 360 - 180
        x = x - math.max(-20, math.min(20, turn / 0.12 * 0.2))
        move_mouse(x, 300)
        step(1)
        local hit = physics.raycast(camera.world_position, vec3(0, -1, 0), 4)
        expect(hit, "fell through the ground at " .. tostring(p))
        expect(camera.world_position.y - hit.point.y < 2.4, "floats at " .. tostring(p))
    end
    return false
end

-- From the pond over the bridge, past the fire, and up to the cottage
function test_path()
    step(1)
    move_mouse(x, 300)
    step(1)
    press("w")
    step(2)
    expect(shared.walking, "a key did not start the walk")
    for _, p in ipairs({{-1.2, 2.9}, {0.4, 2.75}, {1.9, 2.4}, {2.0, 0.6}, {2.8, -3.0}, {2.4, -7.0}, {0, -10.5}, {-4, -12}}) do
        expect(go_to(vec3(p[1], 0, p[2]), 14), "the path is blocked before " .. p[1] .. ", " .. p[2])
    end
    release("w")
    step(30)
    tap("c")
    step(5)
    expect(not shared.walking, "C did not bring the film back")
end

-- Nobody leaves the forest, wherever they run
function test_edge()
    step(1)
    move_mouse(x, 300)
    step(1)
    press("w") press("shift")
    for _, p in ipairs({{-40, 5}, {-20, 40}, {40, 30}, {40, -10}}) do
        go_to(vec3(p[1], 0, p[2]), 14)
        local at = world.find("walker").world_position
        expect(math.sqrt(at.x * at.x + (at.z + 2) * (at.z + 2)) < 22, "left the forest at " .. tostring(at))
    end
    release("w") release("shift")
end

-- Tests cannot see the water, but nothing may close or open its way: a ball that rolls down the bed of the stream must stay in it
function test_bed()
    step(1)
    for z = -6.2, 4.4, 0.2 do
        local best
        for side = -1.5, 1.5, 0.1 do
            local hit = physics.raycast(vec3(side, 6, z), vec3(0, -1, 0), 10)
            if hit and (not best or hit.point.y < best) then best = hit.point.y end
        end
        expect(best and best > -0.7 and best < 3, "no bed at " .. z)
    end
    expect(world.find("spring").fluid_source.flow > 20, "the spring is dry")
end
