-- A bot walks through the house with the same keys as a player. Places are in the coordinates of tools/plan.py: x is east,
-- y is north, and z is up. In Kiln that is (x, z, -y).
local EYE_TO_FEET = 1.10
local UPPER, ATTIC, PORCH, PATIO = 2.86, 5.70, -0.10, -0.54

local function feet()
    local p = world.find("player").transform.position
    return p.x, -p.z, p.y - EYE_TO_FEET
end

-- Walks to a place in a straight line. floor is how high the feet should be there
local function walk(x, y, floor, what)
    local player = world.find("player")
    press("w")
    for _ = 1, 900 do
        local px, py = feet()
        local dx, dy = x - px, y - py
        if dx * dx + dy * dy < 0.06 * 0.06 then
            release("w")
            step(12)
            local _, _, z = feet()
            expect(math.abs(z - floor) < 0.09, string.format("%s: the feet are at %.2f instead of %.2f", what, z, floor))
            return
        end
        player:call("face", math.deg(math.atan(-dx, dy)))
        step(1)
    end
    local px, py, z = feet()
    expect(false, string.format("%s: stuck at %.2f, %.2f, %.2f on the way to %.2f, %.2f", what, px, py, z, x, y))
end

local function path(floor, what, places)
    for _, p in ipairs(places) do walk(p[1], p[2], p[3] or floor, what) end
end

local function into_the_hall()
    step(30)
    path(PORCH, "porch", {{6.05, -1.0}})
    path(0, "front door", {{6.05, 0.5}, {6.4, 1.6}})
end

local function up_the_main_stair()
    path(0, "foot of the stair", {{7.05, 0.66}})
    path(UPPER, "main stair", {{8.35, 0.66, 0.572}, {8.35, 4.17}, {7.3, 4.17}})
end

function test_every_door_on_the_ground_floor()
    into_the_hall()
    path(0, "living room", {{5.3, 2.97}, {4.1, 2.97}, {3.95, 4.1}})
    path(0, "dining room", {{3.97, 5.3}, {4.1, 7.02}})
    path(0, "door between dining room and kitchen", {{5.6, 7.02}})
    path(0, "kitchen door", {{5.85, 5.4}, {5.85, 4.1}})
    path(0, "toilet", {{7.3, 4.14}, {8.32, 4.1}, {7.3, 4.14}})
    path(0, "back in the kitchen", {{5.85, 4.1}, {5.85, 5.4}, {5.55, 7.6}})
    path(PATIO, "patio", {{5.52, 9.8}, {7.2, 10.6}})
end

function test_every_door_upstairs()
    into_the_hall()
    up_the_main_stair()
    path(UPPER, "child's bedroom", {{6.65, 4.2}, {6.65, 5.4}, {6.65, 4.2}})
    path(UPPER, "bathroom", {{3.92, 4.15}, {3.92, 5.4}, {3.92, 4.15}})
    path(UPPER, "main bedroom", {{3.92, 2.9}, {3.92, 4.15}})
    path(UPPER, "small bedroom", {{1.05, 4.15}, {1.05, 5.4}, {1.05, 4.15}})
end

function test_from_the_porch_to_the_attic_and_out_to_the_patio()
    into_the_hall()
    up_the_main_stair()
    path(UPPER, "foot of the attic stair", {{6.7, 2.4}, {6.4, 0.65}, {5.3, 0.62}})
    path(ATTIC, "attic stair", {{5.21, 0.98, UPPER}, {5.21, 4.1}})
    path(ATTIC, "attic", {{1.3, 4.2}, {5.2, 4.2}, {7.4, 5.2}, {5.21, 4.2}})
    path(UPPER, "down the attic stair", {{5.21, 0.95}, {5.3, 0.62}, {6.4, 0.65}, {6.7, 2.4}, {7.3, 4.17}})
    path(0, "down the main stair", {{8.35, 4.17, UPPER}, {8.35, 0.66, 0.572}, {7.0, 0.66}, {5.87, 3.9}})
    path(0, "back door", {{5.85, 5.4}, {5.55, 7.6}})
    path(PATIO, "patio", {{5.52, 9.8}})
end

function test_the_house_keeps_the_player_in()
    into_the_hall()
    -- Straight at a wall, a window, and the railing: none of them lets the body through
    for _, try in ipairs({{6.9, 1.6, 0}, {6.9, 1.6, 180}, {5.3, 1.2, 90}}) do
        path(0, "hall", {{try[1], try[2]}})
        world.find("player"):call("face", try[3])
        press("w")
        step(240)
        release("w")
        local x, y, z = feet()
        expect(x > 4.8 and x < 8.8 and y > 0.2 and y < 4.6 and math.abs(z) < 0.1, string.format("left the hall at %.2f, %.2f, %.2f", x, y, z))
    end
end

function test_the_flashlight_can_be_switched_off()
    local light = world.find("flashlight_spot").light
    expect(light.intensity > 0)
    tap("f")
    expect(light.intensity == 0)
    tap("f")
    expect(light.intensity > 0)
end
