-- The main menu, which is also the pause menu.

local HELP = "Punch three times for a combo, or punch, punch, kick.   Tap twice to run.   Walk into someone to grab, then punch or kick."

local function find(name) return world.find("button_" .. name) end

function show(which)
    page = which
    entity.ui.visible = which ~= nil
    world.find("menu_shade").ui.visible = which ~= nil
    if not which then return end
    local paused = which == "pause"
    find("one").text.value = paused and "RESUME" or "1 PLAYER"
    find("two").text.value = paused and "START OVER" or "2 PLAYERS  CO-OP"
    find("quit").text.value = paused and "MAIN MENU" or "QUIT"
    find("hero").ui.visible = not paused
    find("difficulty").ui.visible = not paused
    world.find("title").text.value = paused and "PAUSED" or "NEON FISTS"
    world.find("help").text.value = HELP
end

function start() show("main") end

function update()
    if not page then return end
    local game = shared.game
    find("hero").text.value = "PLAYER 1:  " .. (game.first == "rico" and "RICO" or "MAYA")
    find("difficulty").text.value = "LEVEL:  " .. world.find("game"):call("difficulty_name")
    world.find("best").text.value = game.best and game.best > 0 and "BEST  " .. string.format("%06d", game.best) or ""
end

function on_click(button)
    local game = world.find("game")
    audio.play_once("sounds/click.wav", {group = "effects"})
    local paused = page == "pause"
    if button.name == "button_one" then
        if paused then game:call("pause", false) else game:call("begin", 1) end
    elseif button.name == "button_two" then
        if paused then
            game:call("pause", false)
            game:call("begin", shared.game.players)
        else
            game:call("begin", 2)
        end
    elseif button.name == "button_hero" then
        game:call("next_hero")
    elseif button.name == "button_difficulty" then
        game:call("next_difficulty")
    elseif paused then
        game:call("pause", false)
        game:call("show_menu")
    else
        world.quit()
    end
end
