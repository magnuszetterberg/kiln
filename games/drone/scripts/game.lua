-- The rules: menu, race through the gates, and free flight.

local COUNT = 22
local MEDALS = {{"GOLD", 160}, {"SILVER", 195}, {"BRONZE", 240}}
local GATE_RADIUS = 5.7

local function gate_name(number) return string.format("gate_%02d", number) end

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

function start()
    local drone = world.find("drone")
    shared.game = {state = "menu", paused = false, controls = false, time = 0, next = 1, count = COUNT,
                   pad = drone.transform.position, pad_yaw = drone.transform.rotation.y,
                   best = saved.get("best"), message = "", note = "", message_time = 0}
    game = shared.game
    places = {}
    for i = 1, COUNT do places[i] = world.find(gate_name(i)).transform.position end
    show_gates(false)
end

function say(message, seconds, note)
    game.message, game.message_time, game.note = message, seconds, note or ""
end

function show_gates(visible)
    for i = 1, COUNT do
        local gate = world.find(gate_name(i))
        gate.transform.position = visible and places[i] or places[i] - vec3(0, 2000, 0)
        gate:child("light").mesh.material = "materials/gate_later.material.json"
    end
end

local function light(number, look)
    world.find(gate_name(number)):child("light").mesh.material = "materials/gate_" .. look .. ".material.json"
end

local function begin(state)
    game.state, game.paused = state, false
    game.time, game.next, game.checkpoint = 0, 1, nil
    game.message, game.message_time, game.note = "", 0, ""
    world.find("menu"):call("show", nil)
    world.find("hud").ui.visible = true
    world.find("drone"):call("place", game.pad, game.pad_yaw, false)
    world.find("drone"):call("recharge")
    world.find("camera"):call("cut")
    audio.fade(world.find("music"), 0.25, 2)
end

function race()
    show_gates(true)
    begin("countdown")
    light(1, "next")
    game.controls = false
    countdown = 3.6
    counted = 4
    before = nil
end

function free_flight()
    show_gates(false)
    begin("fly")
    game.controls = true
    say("FREE FLIGHT", 3, "Push the throttle up to take off")
end

function back_to_menu()
    show_gates(false)
    game.state, game.paused, game.controls = "menu", false, false
    world.find("hud").ui.visible = false
    world.find("drone"):call("place", game.pad, game.pad_yaw, false)
    world.find("menu"):call("show", "main")
    audio.fade(world.find("music"), 0.9, 1)
end

function pause(on)
    game.paused = on
    world.find("hud").ui.visible = not on
    world.find("menu"):call("show", on and "pause" or nil)
end

local function finish()
    game.state = "finished"
    audio.play_once("sounds/finish.wav", {group = "effects"})
    local medal = "FINISHED"
    for i = #MEDALS, 1, -1 do
        if game.time <= MEDALS[i][2] then medal = MEDALS[i][1] end
    end
    local note = clock(game.time)
    if not game.best or game.time < game.best then
        note = note .. "   NEW BEST TIME"
        game.best = game.time
        saved.set("best", game.time)
    end
    say(medal, 60, note .. "\nEnter or A to race again")
end

local function pass_gate()
    light(game.next, "done")
    local here = places[game.next]
    game.next = game.next + 1
    if game.next > COUNT then return finish() end
    audio.play_once("sounds/gate.wav", {group = "effects", pitch = 1 + game.next * 0.012})
    light(game.next, "next")
    local way = places[game.next] - here
    game.checkpoint = here
    game.checkpoint_yaw = math.deg(math.atan(-way.x, -way.z))
    say(clock(game.time), 1.2)
end

local function check_gate()
    local gate = world.find(gate_name(game.next))
    local position = world.find("drone").world_position
    local now = gate:to_local(position)
    if before and before.gate == game.next and before.place.z * now.z <= 0
        and (now - before.place):length() < 6 then
        -- Where the way of this tick crosses the plane of the hoop.
        local share = before.place.z / (before.place.z - now.z + 1e-9)
        local x = before.place.x + (now.x - before.place.x) * share
        local y = before.place.y + (now.y - before.place.y) * share
        if x * x + y * y < GATE_RADIUS * GATE_RADIUS then
            pass_gate()
            before = nil
            return
        end
    end
    before = {gate = game.next, place = now}
end

function update(dt)
    if input.pressed("pause") and game.state ~= "menu" then
        if game.state == "finished" then return back_to_menu() end
        pause(not game.paused)
    end
    if game.state == "menu" or game.paused then return end

    if input.pressed("view") then say(world.find("camera"):call("toggle") == "fpv" and "FIRST PERSON" or "CHASE", 1) end
    if input.pressed("mode") then
        local acro = world.find("drone"):call("toggle_mode")
        say(acro and "ACRO" or "EASY", 1.6, acro and "You steer how fast it turns. It does not level itself" or "It levels itself and holds its place")
    end
    if input.pressed("reset") then return game.state == "fly" and free_flight() or race() end
    if game.message_time > 0 then
        game.message_time = game.message_time - dt
        if game.message_time <= 0 then game.message, game.note = "", "" end
    end

    if game.state == "countdown" then
        countdown = countdown - dt
        local number = math.ceil(countdown)
        if number < counted then
            counted = number
            if number > 0 then
                say(tostring(number), 1.1)
                audio.play_once("sounds/beep.wav", {group = "effects"})
            else
                say("GO", 1)
                audio.play_once("sounds/go.wav", {group = "effects"})
                game.state, game.controls = "race", true
                world.find("drone"):call("place", game.pad + vec3(0, 0.1, 0), game.pad_yaw, true)
            end
        end
    elseif game.state == "race" then
        game.time = game.time + dt
        check_gate()
    elseif game.state == "finished" and (input.pressed("enter") or input.pressed("pad1_a")) then
        race()
    end
end

function next_gate()
    if game.state ~= "race" and game.state ~= "countdown" then return nil end
    return places[game.next]
end
