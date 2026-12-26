-- The film plays by itself, so these watch it. Beats and ticks are counted as in scripts/director.lua.

local LEAD, BEAT = 170, 24

local function go_to(beat) step(math.max(0, LEAD + math.floor(beat * BEAT + 0.5) - time.tick)) end

local function list(pattern, count)
    local found = {}
    for i = 0, count - 1 do found[#found + 1] = assert(world.find(pattern:format(i)), pattern) end
    return found
end

local function lying(things)
    local count = 0
    for _, one in ipairs(things) do
        if one:up().y < 0.9 then count = count + 1 end
    end
    return count
end

local function moved(things, places)
    local count = 0
    for i, one in ipairs(things) do
        if (one.world_position - places[i]):length() > 0.5 then count = count + 1 end
    end
    return count
end

local function places_of(things)
    local places = {}
    for i, one in ipairs(things) do places[i] = one.world_position end
    return places
end

function test_dominoes_wait_for_the_ball_and_end_before_the_next_set()
    step(2)
    local dominoes = list("bench_domino_%02d", shared.dominoes)
    go_to(31)
    expect(lying(dominoes) == 0, "fell too early: " .. lying(dominoes))
    go_to(44)
    expect(lying(dominoes) == #dominoes, lying(dominoes) .. " of " .. #dominoes .. " fell")
end

function test_wires_of_the_cradle_go_from_the_rails_to_the_balls()
    step(2)
    for i = 0, 4 do
        local ball = world.find("works_drop_" .. i).world_position
        for name, side in pairs({a = -1, b = 1}) do
            local wire = world.find("works_string_" .. i .. "_" .. name)
            local half = wire:up() * (wire.transform.scale.y / 2)
            local top, bottom = wire.world_position + half, wire.world_position - half
            expect(math.abs(top.z - ball.z - side * 1.1) < 0.02 and math.abs(top.y - 3.4) < 0.02, "a wire does not start at its rail")
            expect((bottom - ball):length() < 0.32, "a wire does not end at its ball")
        end
    end
end

function test_glass_stairs_and_slabs_move_when_the_film_shows_them()
    step(2)
    local pane, balls = list("glass_piece_0_%02d", #shared.pieces), list("flood_ball_%03d", shared.flood)
    local slabs = list("desert_slab_%02d", 13)
    local pane_places, ball_places = places_of(pane), places_of(balls)
    go_to(63.5)
    expect(moved(pane, pane_places) == 0, "the glass broke too early")
    go_to(72)
    expect(moved(pane, pane_places) > #pane * 0.7, "pieces that fell: " .. moved(pane, pane_places))
    go_to(100)
    expect(moved(balls, ball_places) == #balls, "balls that fell: " .. moved(balls, ball_places))
    expect(lying(slabs) == 0, "a slab fell too early")
    go_to(150)
    expect(lying(slabs) == #slabs, "slabs that fell: " .. lying(slabs))
end

function test_it_ends_in_the_dark()
    step(2)
    go_to(168)
    expect(world.find("line").text.value ~= "", "the last words are missing")
    expect(world.find("dark").ui.opacity < 0.01)
    go_to(174)
    expect(world.find("dark").ui.opacity == 1)
end

function test_space_starts_again()
    step(2)
    go_to(10)
    local first = world.find("bench_ball").world_position
    tap("space")
    step(LEAD + 10 * BEAT)
    expect((world.find("bench_ball").world_position - first):length() < 0.05, "it is not the same again")
end
