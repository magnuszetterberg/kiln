-- The tour goes all the way around by itself, slowly and smoothly, close to its sights, and never into the ground. In four parts,
-- which can run side by side: kiln test test_tour_1
local function quarter(n)
    local diver = world.find("diver")
    local from, long = n * math.pi / 2, math.pi / 2 + 0.05
    step(1)
    diver:call("go", from)
    step(1)
    local seen, last, low, fast, turn, around = {}, from, 99, 0, 0, 0
    local before, front
    for tick = 1, 60 * 60 * 4 do
        step(1)
        local t, p = shared.tour, diver.world_position
        around = around + (t.at - last + math.pi) % (2 * math.pi) - math.pi
        last = t.at
        for _, s in ipairs(shared.sights) do
            local a = (s.at - from) % (2 * math.pi)
            if a > 0.15 and a < math.pi / 2 - 0.1 then seen[s.name] = math.min(seen[s.name] or 99, (p - s.position):length()) end
        end
        local f = diver:forward()
        if before and tick > 60 then
            fast = math.max(fast, (p - before):length() * 60)
            turn = math.max(turn, math.deg(math.acos(math.min(1, f:dot(front)))) * 60)
        end
        before, front = p, f
        if tick % 20 == 0 then
            local hit = physics.raycast(p, vec3(0, -1, 0), 14)
            if hit then low = math.min(low, p.y - hit.point.y) end
        end
        if around > long then break end
    end
    log(string.format("%.0f s, lowest %.2f m above the ground, at most %.2f m/s and %.0f degrees/s", time.seconds, low, fast, turn))
    for name, gap in pairs(seen) do log(string.format("%s: %.2f m", name, gap)) end
    expect(around > long, "the tour got stuck")
    for name, gap in pairs(seen) do expect(gap < 2.9, name .. " was never close") end
    expect(low > 0.3, "the diver scrapes along the ground")
    expect(fast < 1.4, "too fast to be calm")
    expect(turn < 32, "turns too quickly to be calm")
end

function test_tour_1() quarter(0) end
function test_tour_2() quarter(1) end
function test_tour_3() quarter(2) end
function test_tour_4() quarter(3) end
