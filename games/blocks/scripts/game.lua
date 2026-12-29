-- Blocks. Fill whole rows with falling pieces of two to five blocks. Left and right move, up
-- rotates, down drops faster, space drops at once, and enter or the button restarts after a game
-- over. Other scripts and tests read the state from shared.blocks.

WIDTH, HEIGHT = 12, 16
REPEAT_DELAY, REPEAT_RATE = 10, 3 -- ticks before and between repeated moves while a key is held
LINE_POINTS = {100, 300, 600} -- no piece is more than three rows high

-- Cells are {x, y} in a square of the given size, with y up.
SHAPES = {
    pair = {size = 2, cells = {{0, 0}, {1, 0}}},
    bar = {size = 3, cells = {{0, 1}, {1, 1}, {2, 1}}},
    corner = {size = 2, cells = {{0, 0}, {1, 0}, {0, 1}}},
    slab = {size = 3, cells = {{0, 1}, {1, 1}, {2, 1}, {0, 2}, {1, 2}}},
    cup = {size = 3, cells = {{0, 1}, {1, 1}, {2, 1}, {0, 2}, {2, 2}}},
    stairs = {size = 3, cells = {{0, 2}, {0, 1}, {1, 1}, {1, 0}, {2, 0}}},
    hook = {size = 3, cells = {{0, 2}, {0, 1}, {0, 0}, {1, 0}, {2, 0}}},
}
NAMES = {"pair", "bar", "corner", "slab", "cup", "stairs", "hook"}

local function play(name) audio.play_once("sounds/" .. name .. ".wav") end

function show_state()
    for _, name in ipairs({"score", "lines", "level"}) do
        world.find(name .. "_value").text.value = tostring(state[name])
    end
    world.find("game_over").ui.visible = state.over
    world.find("game_over_score").text.value = "Score " .. state.score
end

function on_click(button)
    if button.name == "restart" then reset() end
end

function cell_position(x, y)
    return vec3(x - WIDTH / 2 - 0.5, y - 0.5, 0)
end

function spawn_block(shape, x, y)
    block_count = block_count + 1
    return world.spawn("block_" .. block_count, {
        transform = {position = cell_position(x, y), scale = {0.94, 0.94, 0.94}},
        mesh = {source = "cube", material = "materials/" .. shape .. ".material.json"},
    })
end

function fits(cells, at_x, at_y)
    for _, cell in ipairs(cells) do
        local x, y = at_x + cell[1], at_y + cell[2]
        if x < 1 or x > WIDTH or y < 1 or y > HEIGHT or grid[y][x] then return false end
    end
    return true
end

function show_piece()
    for i, cell in ipairs(piece.cells) do
        piece.blocks[i].transform.position = cell_position(piece.x + cell[1], piece.y + cell[2])
    end
end

-- Each shape comes once, in random order, before any of them comes again.
function next_shape()
    if #bag == 0 then
        for i, name in ipairs(NAMES) do bag[i] = name end
        for i = #bag, 2, -1 do
            local j = math.random(i)
            bag[i], bag[j] = bag[j], bag[i]
        end
    end
    return table.remove(bag)
end

function remove_piece()
    if not piece then return end
    for _, block in ipairs(piece.blocks) do block:destroy() end
    piece = nil
end

-- Replaces the current piece with a new one at the top.
function new_piece(shape)
    remove_piece()
    local x, y = (WIDTH - SHAPES[shape].size) // 2 + 1, HEIGHT - SHAPES[shape].size + 1
    if not fits(SHAPES[shape].cells, x, y) then
        state.over = true
        play("over")
        log("game over, score " .. state.score)
        return
    end
    piece = {shape = shape, cells = SHAPES[shape].cells, x = x, y = y, blocks = {}}
    for i, cell in ipairs(piece.cells) do
        piece.blocks[i] = spawn_block(shape, x + cell[1], y + cell[2])
    end
    fall_timer = 0
end

function move(dx, dy)
    if not fits(piece.cells, piece.x + dx, piece.y + dy) then return false end
    piece.x, piece.y = piece.x + dx, piece.y + dy
    show_piece()
    return true
end

function rotate()
    local turned = {}
    for i, cell in ipairs(piece.cells) do
        turned[i] = {cell[2], SHAPES[piece.shape].size - 1 - cell[1]}
    end
    -- Next to a wall, try moving over to make room.
    for _, shift in ipairs({0, -1, 1, -2, 2}) do
        if fits(turned, piece.x + shift, piece.y) then
            piece.cells, piece.x = turned, piece.x + shift
            show_piece()
            play("turn")
            return
        end
    end
end

function row_is_full(y)
    for x = 1, WIDTH do
        if not grid[y][x] then return false end
    end
    return true
end

function clear_full_rows()
    local cleared = 0
    for y = HEIGHT, 1, -1 do
        if row_is_full(y) then
            for x = 1, WIDTH do grid[y][x]:destroy() end
            table.remove(grid, y)
            grid[HEIGHT] = {}
            cleared = cleared + 1
        end
    end
    if cleared == 0 then return end
    for y = 1, HEIGHT do
        for x, block in pairs(grid[y]) do block.transform.position = cell_position(x, y) end
    end
    state.score = state.score + LINE_POINTS[cleared] * (state.level + 1)
    state.lines = state.lines + cleared
    play(state.lines // 10 > state.level and "level" or cleared == 3 and "three_lines" or "lines")
    state.level = state.lines // 10
    log("lines " .. state.lines .. ", score " .. state.score)
end

function lock_piece()
    for i, cell in ipairs(piece.cells) do
        grid[piece.y + cell[2]][piece.x + cell[1]] = piece.blocks[i]
    end
    piece = nil
    clear_full_rows()
    new_piece(next_shape())
    show_state()
end

function reset()
    remove_piece()
    for _, row in ipairs(grid or {}) do
        for _, block in pairs(row) do block:destroy() end
    end
    grid = {}
    for y = 1, HEIGHT do grid[y] = {} end
    bag = {}
    held = {left = 0, right = 0}
    state = {score = 0, lines = 0, level = 0, over = false}
    shared.blocks = state
    new_piece(next_shape())
    show_state()
end

function start()
    block_count = 0
    reset()
end

-- True on the first tick a key is held, and then repeatedly after a delay.
function repeats(key)
    held[key] = input.down(key) and held[key] + 1 or 0
    return held[key] == 1
        or held[key] > REPEAT_DELAY and (held[key] - REPEAT_DELAY) % REPEAT_RATE == 0
end

function update()
    if state.over then
        if input.pressed("enter") then reset() end
        return
    end
    if repeats("left") and move(-1, 0) then play("move") end
    if repeats("right") and move(1, 0) then play("move") end
    if input.pressed("up") then rotate() end
    if input.pressed("space") then
        while move(0, -1) do state.score = state.score + 2 end
        play("drop")
        lock_piece()
        return
    end
    fall_timer = fall_timer + 1
    local ticks_per_row = input.down("down") and 2 or math.max(4, 48 - state.level * 5)
    if fall_timer >= ticks_per_row then
        fall_timer = 0
        if not move(0, -1) then
            play("lock")
            lock_piece()
        end
    end
end

-- For tests and other scripts: which columns and rows the current piece covers.
function piece_bounds()
    local left, right, bottom, top = WIDTH, 1, HEIGHT, 1
    for _, cell in ipairs(piece.cells) do
        left, right = math.min(left, piece.x + cell[1]), math.max(right, piece.x + cell[1])
        bottom, top = math.min(bottom, piece.y + cell[2]), math.max(top, piece.y + cell[2])
    end
    return left, right, bottom, top
end

function filled(x, y) return grid[y][x] ~= nil end
