local function game() return world.find("game") end

-- Drops a shape with its left edge at the given column.
local function drop(shape, column)
    game():call("new_piece", shape)
    for _ = 1, 20 do
        local left = game():call("piece_bounds")
        if left == column then break end
        tap(left > column and "left" or "right")
    end
    expect(game():call("piece_bounds") == column, "could not reach column " .. column)
    tap("space")
end

function test_walls_stop_the_piece()
    step()
    game():call("new_piece", "corner")
    tap("left", 12)
    expect(game():call("piece_bounds") == 1)
    tap("right", 12)
    local _, right = game():call("piece_bounds")
    expect(right == 12)
end

function test_pieces_fall_and_down_is_faster()
    step()
    game():call("new_piece", "cup")
    local _, _, before = game():call("piece_bounds")
    step(48)
    local _, _, after = game():call("piece_bounds")
    expect(after == before - 1, "gravity should move one row in 48 ticks")
    press("down")
    step(20)
    local _, _, fast = game():call("piece_bounds")
    expect(fast == after - 10, "down should move one row every 2 ticks")
end

function test_rotation_works_against_a_wall()
    step()
    game():call("new_piece", "bar")
    tap("up")
    local left, right, bottom, top = game():call("piece_bounds")
    expect(left == right and top - bottom == 2, "the piece should stand upright")
    tap("left", 12)
    tap("up")
    left, right = game():call("piece_bounds")
    expect(left == 1 and right == 3, "the piece should shift away from the wall")
end

function test_a_full_row_is_cleared()
    step()
    for column = 1, 7, 3 do drop("bar", column) end
    expect(shared.blocks.lines == 0)
    drop("slab", 10)
    expect(shared.blocks.lines == 1)
    expect(shared.blocks.score >= 100)
    expect(game():call("filled", 10, 1) and game():call("filled", 11, 1), "the rest should fall")
    expect(not game():call("filled", 1, 1) and not game():call("filled", 10, 2))
end

function test_three_rows_at_once_score_most()
    step()
    for column = 1, 12 do
        game():call("new_piece", "bar")
        tap("up")
        tap("left", 12)
        tap("right", column - 1)
        tap("space")
    end
    expect(shared.blocks.lines == 3 and shared.blocks.score >= 600)
    expect(audio.playing("sounds/three_lines.wav"))
end

function test_every_piece_turns_back_to_where_it_was()
    step()
    for _, shape in ipairs({"pair", "bar", "corner", "slab", "cup", "stairs", "hook"}) do
        game():call("new_piece", shape)
        local left, right, bottom, top = game():call("piece_bounds")
        tap("up", 4)
        local left_after, right_after, bottom_after, top_after = game():call("piece_bounds")
        expect(left == left_after and right == right_after, shape .. " moved sideways")
        expect(bottom == bottom_after and top == top_after, shape .. " moved up or down")
    end
end

function test_the_screen_shows_the_score()
    step()
    for column = 1, 10, 3 do drop("bar", column) end
    expect(world.find("lines_value").text.value == "1")
    expect(world.find("score_value").text.value == tostring(shared.blocks.score))
end

function test_the_button_restarts()
    step()
    expect(not world.find("game_over").ui.visible)
    for _ = 1, 40 do tap("space") end
    expect(world.find("game_over").ui.visible)
    click("restart")
    expect(not world.find("game_over").ui.visible and not shared.blocks.over)
end

function test_game_over_and_restart()
    step()
    for _ = 1, 12 do tap("space") end
    for _ = 1, 30 do tap("space") end
    expect(shared.blocks.over, "stacking in the middle should end the game")
    tap("enter")
    expect(not shared.blocks.over and shared.blocks.score == 0)
    expect(not game():call("filled", 5, 1), "the board should be empty")
end

function test_things_can_be_heard()
    step()
    game():call("new_piece", "cup")
    tap("left")
    expect(audio.playing("sounds/move.wav"))
    tap("left", 12)
    step(10)
    tap("left")
    expect(not audio.playing("sounds/move.wav"), "a piece at the wall makes no sound")
    tap("up")
    expect(audio.playing("sounds/turn.wav"))
    drop("bar", 1)
    expect(audio.playing("sounds/drop.wav") and not audio.playing("sounds/lines.wav"))
end
