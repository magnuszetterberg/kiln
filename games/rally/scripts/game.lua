-- The rules: menu, stages, times, and the ghost of the best run.

STAGES = {
    {name = "STORSKOGEN", from = 16, to = 4640, gold = 158, silver = 176, bronze = 210},
    {name = "RED BARN", from = 4700, to = 9480, gold = 162, silver = 180, bronze = 212},
    {name = "THE LONG ONE", from = 16, to = 9480, gold = 330, silver = 365, bronze = 430},
}
local TIMES = {
    {name = "DAY", image = "day.hdr", sky = 1, color = {1, 1, 1}, fog = 0.0003, lamps = 0},
    {name = "EVENING", image = "dusk.hdr", sky = 0.6, color = {1, 0.86, 0.78}, fog = 0.0008, lamps = 0.25},
    {name = "NIGHT", image = "dusk.hdr", sky = 0.035, color = {0.55, 0.7, 1}, fog = 0.0008, lamps = 1},
}
local GHOST_STEP = 6 -- ticks between recorded places

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

function start()
    shared.game = {state = "menu", paused = false, time = 0, message = "", note = "", message_time = 0,
                   stage = saved.get("stage") or 1, daytime = saved.get("daytime") or 1, splits = {}}
    game = shared.game
    first = true
end

function say(message, seconds, note, color)
    game.message, game.message_time, game.note = message, seconds, note or ""
    game.message_color = color or vec3(1, 1, 1)
end

local function voice(line) world.find("codriver"):call("say", line) end
local function car() return world.find("car") end

local function put_arch(name, along)
    local position, direction = shared.track.at(along)
    local arch = world.find(name)
    arch.transform.position = position
    arch.transform.rotation = vec3(0, math.deg(math.atan(-direction.x, -direction.z)), 0)
end

local function set_stage()
    local stage = STAGES[game.stage]
    game.name, game.from, game.to = stage.name, stage.from, stage.to
    game.best = saved.get("best_" .. game.stage)
    game.best_splits = saved.get("splits_" .. game.stage)
    put_arch("arch_start", stage.from + 9)
    put_arch("arch_split_1", stage.from + (stage.to - stage.from) / 3)
    put_arch("arch_split_2", stage.from + (stage.to - stage.from) * 2 / 3)
    put_arch("arch_finish", stage.to)
end

local function set_daytime()
    local look = TIMES[game.daytime]
    game.daytime_name = look.name
    local sky = world.find("sky").environment
    sky.image, sky.intensity, sky.color = look.image, look.sky, vec3(table.unpack(look.color))
    world.find("haze").fog.density = look.fog
    for _, name in ipairs({"lamp_left", "lamp_right"}) do
        car():child(name).light.intensity = 15000 * look.lamps
    end
    car():child("lights").mesh.max_distance = look.lamps > 0 and 0 or 0.001
    world.find("camera").camera.exposure = look.name == "NIGHT" and 0.6 or 0
end

function next_stage()
    game.stage = game.stage % #STAGES + 1
    saved.set("stage", game.stage)
    set_stage()
end

function next_daytime()
    game.daytime = game.daytime % #TIMES + 1
    saved.set("daytime", game.daytime)
    set_daytime()
end

local function hide_ghost() world.find("ghost").transform.position = vec3(0, -300, 0) end

function race()
    set_stage()
    game.state, game.paused, game.time, game.split = "countdown", false, 0, 1
    game.splits, game.message, game.message_time, game.note, game.result = {}, "", 0, "", nil
    count, counted = 4.2, 5
    record = {}
    ghost = saved.get("ghost_" .. game.stage)
    hide_ghost()
    car():call("place", game.from)
    car():call("set_control", "ready")
    world.find("camera"):call("cut")
    world.find("codriver"):call("begin", game.from)
    world.find("menu"):call("show", nil)
    world.find("hud").ui.visible = true
    audio.stop(world.find("music"), 1.5)
    voice("ready")
end

function back_to_menu()
    game.state, game.paused = "menu", false
    game.message, game.note = "", ""
    hide_ghost()
    world.find("hud").ui.visible = false
    car():call("place", game.from)
    car():call("set_control", "auto")
    world.find("camera"):call("cut")
    world.find("menu"):call("show", "main")
    if not audio.playing(world.find("music")) then audio.play(world.find("music"), 1) end
end

function pause(on)
    game.paused = on
    world.find("hud").ui.visible = not on
    world.find("menu"):call("show", on and "pause" or nil)
end

local function difference(seconds)
    return string.format("%s%.2f", seconds < 0 and "-" or "+", math.abs(seconds))
end

local function split()
    local old = game.best_splits and game.best_splits[game.split]
    game.splits[game.split] = game.time
    if old then
        local better = game.time <= old
        say(difference(game.time - old), 2.5, "SPLIT " .. game.split, better and vec3(0.2, 1, 0.25) or vec3(1, 0.25, 0.15))
    else
        say(clock(game.time), 2.5, "SPLIT " .. game.split)
    end
    audio.play_once("sounds/split.wav", {group = "effects"})
    game.split = game.split + 1
end

local function finish()
    game.state = "finished"
    car():call("set_control", "auto")
    local stage = STAGES[game.stage]
    local medal = game.time <= stage.gold and "GOLD" or game.time <= stage.silver and "SILVER"
        or game.time <= stage.bronze and "BRONZE" or "FINISHED"
    local record_time = not game.best or game.time < game.best
    game.result = medal
    local note = clock(game.time)
    if game.best then note = note .. "   " .. difference(game.time - game.best) end
    if record_time then
        note = note .. "   NEW RECORD"
        saved.set("best_" .. game.stage, game.time)
        saved.set("splits_" .. game.stage, game.splits)
        saved.set("ghost_" .. game.stage, record)
        game.best = game.time
    end
    say(medal, 600, note .. "\nEnter or A to drive again   Escape for the menu")
    audio.play_once("sounds/go.wav", {group = "effects"})
    voice("finish")
    voice(record_time and "good" or "done")
end

local function round(value) return math.floor(value * 100 + 0.5) / 100 end

local function show_ghost()
    if not ghost then return end
    local at = game.time * 60 / GHOST_STEP
    local i = math.floor(at)
    local a, b = ghost[i + 1], ghost[i + 2]
    if not a or not b then return hide_ghost() end
    local t = at - i
    local rotation = {}
    for k = 4, 6 do
        local turn = (b[k] - a[k] + 180) % 360 - 180
        rotation[k - 3] = a[k] + turn * t
    end
    local entity = world.find("ghost")
    entity.transform.position = vec3(a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t)
    entity.transform.rotation = vec3(table.unpack(rotation))
end

local function recover(line)
    car():call("place", math.max(game.from, math.min(shared.car.along, game.to - 20)))
    world.find("camera"):call("cut")
    if line then voice(line) end
end

function update(dt)
    if first then
        first = false
        set_stage()
        set_daytime()
        car():call("place", game.from)
    end
    if input.pressed("pause") and game.state ~= "menu" then
        if game.state == "finished" then return back_to_menu() end
        pause(not game.paused)
    end
    if game.paused then return end
    if game.message_time > 0 then
        game.message_time = game.message_time - dt
        if game.message_time <= 0 then game.message, game.note = "", "" end
    end
    local state = shared.car
    if game.state == "menu" then
        -- The car drives by itself behind the menu.
        if state.along > shared.track.length - 60 or state.rolled > 2 or math.abs(state.off) > 25 then
            car():call("place", state.along > 5000 and 20 or state.along + 30)
        end
        return
    end
    if input.pressed("view") then world.find("camera"):call("toggle") end

    if game.state == "countdown" then
        count = count - dt
        local number = math.ceil(count)
        if number < counted then
            counted = number
            if number > 0 and number <= 3 then
                say(tostring(number), 1.1)
                voice(({"one", "two", "three"})[number])
                audio.play_once("sounds/beep.wav", {group = "effects", volume = 0.6})
            elseif number == 0 then
                say("GO!", 1.1, "", vec3(0.2, 1, 0.25))
                audio.play_once("sounds/go.wav", {group = "effects", volume = 0.7})
                voice("go")
                game.state = "race"
                car():call("set_control", "player")
            end
        end
    elseif game.state == "race" then
        if (time.tick % GHOST_STEP) == (first_tick or time.tick) % GHOST_STEP or #record == 0 then
            if #record == 0 then first_tick = time.tick end
            local p, r = car().transform.position, car().transform.rotation
            table.insert(record, {round(p.x), round(p.y - 0.55), round(p.z), round(r.x), round(r.y), round(r.z)})
        end
        show_ghost()
        game.time = game.time + dt
        local third = (game.to - game.from) / 3
        if game.split <= 2 and state.along >= game.from + third * game.split then split() end
        if state.along >= game.to then return finish() end
        if input.pressed("restart") then return race() end
        if input.pressed("recover") then recover() end
        if state.rolled > 2.2 or math.abs(state.off) > 32 then recover("again") end
        if state.jump > 0 then
            if state.jump > 0.55 and game.message_time <= 0 then say(string.format("JUMP  %.1f s", state.jump), 1.4) end
            state.jump = 0
        end
    elseif game.state == "finished" then
        if state.along > shared.track.length - 25 or state.along > game.to + 220 then car():call("set_control", "hold") end
        if input.pressed("enter") or input.pressed("pad1_a") then race() end
    end
end
