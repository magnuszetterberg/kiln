-- The film plays by itself, so these watch it. Beats and ticks are counted as in scripts/director.lua.

local LEAD, BEAT = 300, 30

local function go_to(beat) step(math.max(0, LEAD + math.floor(beat * BEAT + 0.5) - time.tick)) end
local function camera() return world.find("camera") end

function test_the_line_opens_and_is_gone_at_the_end()
    step(2)
    go_to(4)
    expect(world.find("cover").ui.opacity == 1, "the film began too early")
    go_to(10)
    expect(world.find("cover").ui.opacity < 0.01)
    expect(math.abs(camera().compare.split - 0.5) < 0.01)
    go_to(125)
    expect(camera().compare.split == 0, "the picture is still split")
end

function test_only_the_place_of_the_shot_has_its_lamps_on()
    step(2)
    go_to(34)
    expect(world.find("court_glow_00").light.intensity > 0)
    expect(world.find("alley_glow_000").light.intensity == 0)
    go_to(41)
    expect(world.find("court_glow_00").light.intensity == 0)
    expect(world.find("alley_glow_000").light.intensity > 0)
end

function test_boats_float_on_the_waves()
    step(2)
    go_to(17)
    local boat = world.find("coast_float_0")
    local before = boat.transform.position.y
    step(45)
    expect(boat.transform.position.y ~= before, "the boat stands still")
    expect(math.abs(boat.transform.position.y - water.height(boat.transform.position)) < 0.3, "it is not on the water")
end

function test_every_decal_is_on_the_wall_when_the_film_goes_on()
    step(2)
    go_to(39.9)
    step(5)
    local shown = 0
    for i = 1, #shared.decals do
        if world.find(("alley_decal_%02d"):format(i - 1)).decal.opacity > 0 then shown = shown + 1 end
    end
    expect(shown == 1, shown .. " decals are there at the start")
    go_to(47)
    for i = 1, #shared.decals do expect(world.find(("alley_decal_%02d"):format(i - 1)).decal.opacity == 1, "decal " .. i .. " is missing") end
end

function test_space_starts_again()
    step(2)
    go_to(20)
    tap("space")
    step(5)
    expect(world.find("cover").ui.opacity == 1, "it did not begin again")
end
