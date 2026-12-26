-- The main menu, which is also the pause menu.

local HELP = "KEYBOARD   W S up and down   A D turn   ARROWS fly   C view   M mode   R restart\n" ..
    "GAMEPAD    left stick up, down, turn   right stick fly   Y view   X mode   B restart   START pause"

local function label(name, value) world.find("button_" .. name).text.value = value end

function start()
    page = "main"
    show("main")
end

-- Shows the page "main" or "pause", or nothing.
function show(which)
    page = which
    entity.ui.visible = which ~= nil
    if not which then return end
    label("race", which == "pause" and "RESUME" or "RACE")
    label("quit", which == "pause" and "MAIN MENU" or "QUIT")
    world.find("title").text.value = which == "pause" and "PAUSED" or "GOLDEN GATE"
    world.find("subtitle").text.value = which == "pause" and "GOLDEN GATE DRONE" or "DRONE SIMULATOR"
    world.find("help").text.value = HELP
end

function update()
    if not page then return end
    label("view", "VIEW: " .. (world.find("camera"):call("current") == "fpv" and "FIRST PERSON" or "CHASE"))
    label("flying", "MODE: " .. (world.find("drone"):call("is_acro") and "ACRO" or "EASY"))
end

function on_click(button)
    local game = world.find("game")
    audio.play_once("sounds/beep.wav", {group = "effects", volume = 0.4, pitch = 1.5})
    if button.name == "button_race" then
        if page == "pause" then game:call("pause", false) else game:call("race") end
    elseif button.name == "button_fly" then
        game:call("free_flight")
    elseif button.name == "button_view" then
        world.find("camera"):call("toggle")
    elseif button.name == "button_flying" then
        world.find("drone"):call("toggle_mode")
    elseif page == "pause" then
        game:call("back_to_menu")
    else
        world.quit()
    end
end
