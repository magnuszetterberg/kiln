-- Cascade. Build with blocks, and let water run over them. Each block, and each spout that water
-- comes out of, fills one cell of a grid. The left mouse button uses the tool that is chosen, the
-- right one turns the camera. Tests read the state with entity:call("state").

SIZE = 0.5 -- meters that a cell is wide
LOW, HIGH = {x = -5, y = 0, z = -4}, {x = 5, y = 6, z = 4} -- the cells inside the box of the water
MOST_BLOCKS = 200 -- the water looks at no more than 255 bodies
MOST_SPOUTS = 6
COLORS = {"sand", "clay", "slate", "chalk"}
TOOLS = {"move", "add", "spout", "remove"}
HINTS = {
    move = "Drag a block or a spout. The wheel lifts it",
    add = "Click where the new block goes",
    spout = "Click where the water comes from",
    remove = "Click a block or a spout to take it away",
}
BAR = 130 / 1080 -- the part of the screen that has the buttons, from the bottom

local function key(x, y, z) return x .. " " .. y .. " " .. z end
local function clamp(value, low, high) return math.max(low, math.min(high, value)) end
local function is_inside(c)
    return c.x >= LOW.x and c.x <= HIGH.x and c.y >= LOW.y and c.y <= HIGH.y and c.z >= LOW.z and c.z <= HIGH.z
end
local function middle(c) return vec3(c.x, c.y + 0.5, c.z) * SIZE end
local function cell_at(p)
    return {x = math.floor(p.x / SIZE + 0.5), y = math.floor(p.y / SIZE), z = math.floor(p.z / SIZE + 0.5)}
end

function start()
    cells, things = {}, {}
    made, waters, color = 0, 0, 0
    tool, held, lift = "move", nil, 0
    flow = 70
    yaw, pitch, away = 26, 22, 6
    target = vec3(0.1, 1.2, 0)
    seen = {yaw = yaw, pitch = pitch, away = away, target = target}
    for i = 0, MOST_BLOCKS - 1 do
        local entity = world.find("block_" .. i)
        if not entity then break end
        remember(entity, "block")
    end
    remember(world.find("spout"), "spout")
    choose("move")
    set_flow(flow)
    place_camera(1)
end

function remember(entity, kind)
    local thing = {entity = entity, kind = kind, cell = cell_at(entity.transform.position)}
    things[#things + 1] = thing
    cells[key(thing.cell.x, thing.cell.y, thing.cell.z)] = thing
    return thing
end

function count(kind)
    local n = 0
    for _, thing in ipairs(things) do
        if thing.kind == kind then n = n + 1 end
    end
    return n
end

function thing_at(x, y, z) return cells[key(x, y, z)] end

-- What a line meets first, and the free cell in front of it. Walks from cell to cell.
function look(origin, direction, ignored)
    local names = {"x", "y", "z"}
    local from = {x = origin.x / SIZE + 0.5, y = origin.y / SIZE, z = origin.z / SIZE + 0.5}
    local at, step, next_, each = {}, {}, {}, {}
    for _, n in ipairs(names) do
        local d = direction[n]
        at[n] = math.floor(from[n])
        step[n] = d > 0 and 1 or -1
        each[n] = math.abs(d) > 1e-9 and 1 / math.abs(d) or math.huge
        local rest = d > 0 and at[n] + 1 - from[n] or from[n] - at[n]
        next_[n] = each[n] < math.huge and rest * each[n] or math.huge
    end
    local before
    for _ = 1, 400 do
        if at.y < 0 then return nil, before end
        local here = {x = at.x, y = at.y, z = at.z}
        local thing = is_inside(here) and thing_at(at.x, at.y, at.z)
        if thing and thing ~= ignored then return thing, before end
        before = is_inside(here) and here or nil
        local n = "x"
        if next_.y < next_[n] then n = "y" end
        if next_.z < next_[n] then n = "z" end
        if next_[n] == math.huge then break end
        at[n] = at[n] + step[n]
        next_[n] = next_[n] + each[n]
    end
end

function add_block(c)
    if count("block") >= MOST_BLOCKS or not is_inside(c) or thing_at(c.x, c.y, c.z) then return end
    made, color = made + 1, color % #COLORS + 1
    play("place")
    return remember(world.spawn("added_" .. made, {
        transform = {position = middle(c), scale = vec3(SIZE, SIZE, SIZE)},
        mesh = {source = "meshes/block.glb", material = "materials/" .. COLORS[color] .. ".material.json"},
        collider = {},
    }), "block")
end

function add_spout(c)
    if count("spout") >= MOST_SPOUTS or not is_inside(c) or thing_at(c.x, c.y, c.z) then return end
    made = made + 1
    play("place")
    local thing = remember(world.spawn("added_" .. made, {
        transform = {position = middle(c), scale = vec3(SIZE, SIZE, SIZE)},
        mesh = {source = "meshes/spout.glb", material = "materials/spout.material.json"},
    }), "spout")
    world.spawn("added_" .. made .. "_water", {
        parent = thing.entity,
        transform = {rotation = vec3(-90, 0, 0)},
        fluid_source = {flow = flow, radius = 0.13},
    })
    set_flow(flow)
    return thing
end

function remove(thing)
    cells[key(thing.cell.x, thing.cell.y, thing.cell.z)] = nil
    for i, other in ipairs(things) do
        if other == thing then table.remove(things, i) break end
    end
    thing.entity:destroy()
    play("remove")
    if thing.kind == "spout" then set_flow(flow) end
end

function move(thing, c)
    if not is_inside(c) or thing_at(c.x, c.y, c.z) then return false end
    cells[key(thing.cell.x, thing.cell.y, thing.cell.z)] = nil
    thing.cell = c
    cells[key(c.x, c.y, c.z)] = thing
    return true
end

-- A new body of water starts empty.
function clear_water()
    local old = world.find(waters == 0 and "water" or "water_" .. waters)
    local fluid = {}
    for _, field in ipairs({"size", "detail", "count", "color", "clarity", "foam"}) do fluid[field] = old.fluid[field] end
    waters = waters + 1
    world.spawn("water_" .. waters, {transform = {position = old.transform.position}, fluid = fluid})
    old:destroy()
end

function set_flow(liters)
    flow = liters
    for _, thing in ipairs(things) do
        if thing.kind == "spout" then
            local source = world.find(thing.entity.name .. "_water")
            source.fluid_source.flow = flow
        end
    end
    world.find("flow").slider.value = flow
    world.find("flow_text").text.value = string.format("%d liters a second", math.floor(flow + 0.5))
    audio.fade(world.find("sound"), clamp(count("spout") * flow / 150, 0, 1) ^ 0.5 * 0.7, 0.8)
end

function choose(name)
    tool = name
    for _, other in ipairs(TOOLS) do
        world.find("tool_" .. other).ui.color = other == name and vec3(0.05, 0.3, 0.55) or vec3(0.03, 0.035, 0.04)
    end
    world.find("hint").text.value = HINTS[name]
    world.find("outline").mesh.material = "materials/outline_" .. (name == "remove" and "red" or name == "spout" and "blue" or "white") .. ".material.json"
end

function on_click(button)
    local name = button.name
    if name:sub(1, 5) == "tool_" then choose(name:sub(6)) end
    if name == "clear" then clear_water() end
    if name == "again" then world.load_scene("scenes/main.scene.json") end
end

function on_change(element)
    if element.name == "flow" then set_flow(element.slider.value) end
end

function play(name) audio.play_once("sounds/" .. name .. ".wav", {volume = 0.5}) end

function state()
    return {tool = tool, blocks = count("block"), spouts = count("spout"), held = held and held.entity.name, flow = flow}
end

-- Where the mouse is, from -1 to 1 on both sides of the middle, by the height of the screen.
function mouse_place()
    local origin, direction = input.mouse_ray()
    if not origin then return 0, 0 end
    local camera = world.find("camera")
    local reach = math.tan(math.rad(camera.camera.fov / 2)) * direction:dot(camera:forward())
    return direction:dot(camera:right()) / reach, direction:dot(camera:up()) / reach
end

-- Follows what the player wants to see, a part of the way each tick.
function place_camera(share)
    seen.yaw = seen.yaw + (yaw - seen.yaw) * share
    seen.pitch = seen.pitch + (pitch - seen.pitch) * share
    seen.away = seen.away + (away - seen.away) * share
    seen.target = seen.target + (target - seen.target) * share
    local a, b = math.rad(seen.yaw), math.rad(seen.pitch)
    local side = vec3(math.sin(a) * math.cos(b), math.sin(b), math.cos(a) * math.cos(b))
    local camera = world.find("camera")
    camera.transform.position = seen.target + side * seen.away
    camera:look_at(seen.target)
end

function move_camera(dt, x, y)
    if input.pressed("mouse_right") then turning = {x = x, y = y} end
    if not input.down("mouse_right") then turning = nil end
    if turning then
        yaw = yaw - (x - turning.x) * 110
        pitch = clamp(pitch - (y - turning.y) * 80, 3, 85)
        turning = {x = x, y = y}
    end
    if not held then away = clamp(away * 0.9 ^ input.value("wheel"), 1.5, 12) end
    local side = input.value("d") - input.value("a")
    local on = input.value("w") - input.value("s")
    local a = math.rad(yaw)
    local go = vec3(math.cos(a), 0, -math.sin(a)) * side + vec3(-math.sin(a), 0, -math.cos(a)) * on
    target = target + go * 2 * dt
    target = vec3(clamp(target.x, -3, 3), target.y, clamp(target.z, -3, 3))
    place_camera(1 - math.exp(-14 * dt))
end

function update(dt)
    for i, name in ipairs(TOOLS) do
        if input.pressed(tostring(i)) then choose(name) end
    end
    if input.pressed("c") then clear_water() end
    if input.pressed("r") then world.load_scene("scenes/main.scene.json") return end

    local x, y = mouse_place()
    local on_buttons = y < -1 + 2 * BAR
    local origin, direction = input.mouse_ray()
    local pointed, free = look(origin, direction, held)
    local clicked = input.pressed("mouse_left") and not on_buttons
    if clicked and tool == "move" and pointed then
        held, lift = pointed, 0
        -- It stays where it is until the mouse points at something else.
        grabbed = {x = x, y = y}
    elseif clicked and tool == "add" and free then
        add_block(free)
    elseif clicked and tool == "spout" and free then
        add_spout(free)
    elseif clicked and tool == "remove" and pointed then
        remove(pointed)
        pointed = nil
    end
    if held and not input.down("mouse_left") then
        held = nil
        play("place")
    end
    if held then
        local wheel = input.value("wheel")
        if wheel ~= 0 then lift = lift + (wheel > 0 and 1 or -1) end
        if grabbed and math.abs(x - grabbed.x) + math.abs(y - grabbed.y) > 0.02 then grabbed = nil end
        local to = grabbed and {x = held.cell.x, y = held.cell.y + lift, z = held.cell.z} or free
        if to then
            if grabbed then lift = 0 else to = {x = to.x, y = to.y + lift, z = to.z} end
            to.y = clamp(to.y, LOW.y, HIGH.y)
            move(held, to)
        end
    end
    -- Things glide to their cells, so that they push the water instead of appearing in it.
    for _, thing in ipairs(things) do
        local way = middle(thing.cell) - thing.entity.transform.position
        local far = way:length()
        if far > 0.0005 then
            local step = math.min(far, math.max(far * 12, 0.2) * dt, 5 * dt)
            thing.entity.transform.position = thing.entity.transform.position + way * (step / far)
        elseif far > 0 then
            thing.entity.transform.position = middle(thing.cell)
        end
    end

    local outline, at = world.find("outline"), nil
    if not on_buttons and not turning then
        if held then at = held.entity.transform.position
        elseif tool == "move" or tool == "remove" then at = pointed and pointed.entity.transform.position
        else at = free and middle(free) end
    end
    outline.transform.position = at or vec3(0, -50, 0)
    move_camera(dt, x, y)
end
