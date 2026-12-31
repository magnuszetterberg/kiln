local function state() return world.find("game"):call("state") end
local function thing_at(x, y, z) return world.find("game"):call("thing_at", x, y, z) end

-- Moves the mouse to where a place in the world is on the screen.
local function point_at(place)
    local width, height = 1920, 1080
    local camera = world.find("camera")
    local p = camera:to_local(place)
    local reach = math.tan(math.rad(camera.camera.fov / 2)) * -p.z
    move_mouse(width / 2 + p.x / reach * height / 2, height / 2 - p.y / reach * height / 2)
    step(2)
end

local function click_at(place)
    point_at(place)
    tap("mouse_left")
end

function test_a_block_is_put_on_the_side_that_is_clicked()
    step(5)
    local before = state().blocks
    tap("2")
    expect(state().tool == "add")
    click_at(vec3(0, 0.5, 1.05)) -- the top of the rim in front
    expect(state().blocks == before + 1, "there should be one more block")
    expect(thing_at(0, 1, 2), "it should be on top of the rim")
end

function test_a_block_is_removed()
    step(5)
    local before = state().blocks
    tap("4")
    click_at(vec3(0, 0.25, 1.25))
    expect(state().blocks == before - 1)
    expect(not thing_at(0, 0, 2))
end

function test_a_block_follows_the_mouse_and_glides()
    step(5)
    local block = thing_at(0, 0, 2).entity
    point_at(vec3(0, 0.5, 1.05))
    press("mouse_left")
    step(2)
    expect(state().held == block.name, "it should be held")
    expect((block.world_position - vec3(0, 0.25, 1)):length() < 0.001, "a click alone should not move it")
    point_at(vec3(1.5, 0.0, 1.9))
    local way = (block.world_position - vec3(0, 0.25, 1)):length()
    expect(way > 0.01 and way < 0.5, "it should be on its way, but moved " .. way)
    step(90)
    release("mouse_left")
    step(2)
    expect(not state().held)
    expect(thing_at(3, 0, 4), "it should be where the mouse was")
    expect((block.world_position - vec3(1.5, 0.25, 2)):length() < 0.001)
end

function test_more_water_can_come_out()
    step(5)
    tap("3")
    click_at(vec3(-1, 1.0, 0.45)) -- the top of the pool's side
    expect(state().spouts == 2, "there should be a second spout")
    local source = world.find(thing_at(-2, 2, 1).entity.name .. "_water")
    expect(source.fluid_source.flow == state().flow)
    tap("c")
    expect(world.find("water_1") and not world.find("water"), "the water should be new")
end

function test_buttons_do_not_reach_the_blocks_behind()
    step(5)
    local before = state().blocks
    click("tool_remove")
    expect(state().tool == "remove")
    click("tool_remove")
    expect(state().blocks == before)
end

function test_starting_again_brings_all_blocks_back()
    step(5)
    local before = state().blocks
    tap("4")
    click_at(vec3(0, 0.25, 1.25))
    tap("r")
    step(3)
    expect(state().blocks == before)
end
