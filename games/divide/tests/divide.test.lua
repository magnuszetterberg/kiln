-- The film plays by itself, so these watch it. Half bars and ticks are counted as in scripts/director.lua.

local LEAD = 300

local function go_to(beat)
    local whole = math.floor(beat)
    local from, to = shared.marks[whole + 1], shared.marks[whole + 2]
    step(math.max(0, LEAD + math.ceil((from + (to - from) * (beat - whole)) * 60) - time.tick))
end
local function camera() return world.find("camera") end

function test_the_line_opens_and_is_gone_at_the_end()
    step(2)
    go_to(3)
    expect(world.find("cover").ui.opacity == 1, "the film began too early")
    go_to(5)
    expect(world.find("cover").ui.opacity < 0.01)
    expect(math.abs(camera().compare.split - 0.5) < 0.01)
    go_to(67.5)
    expect(camera().compare.split == 0, "the picture is still split")
end

function test_the_texts_begin_at_the_line()
    step(2)
    go_to(9)
    local line = 1920 * camera().compare.split
    expect(line < 900, "the line did not move")
    expect(math.abs(world.find("plate_left").ui.x + 1920 - line) < 0.01, "the left plate does not end at the line")
    expect(math.abs(world.find("plate_right").ui.x - line) < 0.01, "the right plate does not begin at the line")
    expect(world.find("value_left").text.value == "Static sky image")
    expect(world.find("value_left").text.opacity == 1, "the text cannot be seen")
end

function test_only_the_place_of_the_shot_has_its_lamps_on()
    step(2)
    go_to(21)
    expect(world.find("court_glow_00").light.intensity > 0)
    expect(world.find("alley_glow_000").light.intensity == 0)
    go_to(25)
    expect(world.find("court_glow_00").light.intensity == 0)
    expect(world.find("alley_glow_000").light.intensity > 0)
end

function test_boats_float_on_the_waves()
    step(2)
    go_to(11)
    local boat = world.find("coast_float_0")
    local before = boat.transform.position.y
    step(45)
    expect(boat.transform.position.y ~= before, "the boat stands still")
    expect(math.abs(boat.transform.position.y - water.height(boat.transform.position)) < 0.3, "it is not on the water")
end

function test_every_decal_is_on_the_wall_when_the_film_goes_on()
    step(2)
    go_to(24)
    step(2)
    local hidden = 0
    for i = 1, #shared.decals do
        if world.find(("alley_decal_%02d"):format(i - 1)).decal.opacity == 0 then hidden = hidden + 1 end
    end
    expect(hidden >= #shared.decals - 1, "decals are there at the start")
    go_to(29.9)
    for i = 1, #shared.decals do expect(world.find(("alley_decal_%02d"):format(i - 1)).decal.opacity == 1, "decal " .. i .. " is missing") end
end

function test_space_starts_again()
    step(2)
    go_to(8)
    tap("space")
    step(5)
    expect(world.find("cover").ui.opacity == 1, "it did not begin again")
end
