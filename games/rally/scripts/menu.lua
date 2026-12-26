-- The main menu, which is also the pause menu.

local HELP = "KEYBOARD   W S A D or ARROWS drive   SPACE handbrake   R back on the road   C view   B look back\n" ..
    "GAMEPAD    triggers and left stick   A handbrake   Y back on the road   X view   START pause"

local function label(name, value) world.find("button_" .. name).text.value = value end

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

function start() show("main") end

function show(which)
    page = which
    entity.ui.visible = which ~= nil
    if not which then return end
    local paused = which == "pause"
    label("race", paused and "RESUME" or "DRIVE")
    label("stage", "")
    label("quit", paused and "MAIN MENU" or "QUIT")
    world.find("button_stage").ui.visible = not paused
    world.find("button_restart").ui.visible = paused
    world.find("title").text.value = paused and "PAUSED" or "GRAVEL"
    world.find("help").text.value = HELP
end

function update()
    if not page then return end
    local game = shared.game
    label("stage", "STAGE:  " .. (game.name or ""))
    label("daytime", "TIME:  " .. (game.daytime_name or ""))
    label("view", "VIEW:  " .. world.find("camera"):call("current"):upper())
    local info = game.name and string.format("%s   %.1f km", game.name, (game.to - game.from) / 1000) or ""
    if game.best then info = info .. "   best " .. clock(game.best) end
    world.find("info").text.value = info
end

function on_click(button)
    local game = world.find("game")
    audio.play_once("sounds/click.wav", {group = "effects"})
    if button.name == "button_race" then
        if page == "pause" then game:call("pause", false) else game:call("race") end
    elseif button.name == "button_restart" then
        game:call("race")
    elseif button.name == "button_stage" then
        game:call("next_stage")
    elseif button.name == "button_daytime" then
        game:call("next_daytime")
    elseif button.name == "button_view" then
        world.find("camera"):call("toggle")
    elseif page == "pause" then
        game:call("back_to_menu")
    else
        world.quit()
    end
end
