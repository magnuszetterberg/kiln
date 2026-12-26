-- The order of things: menu, waves, continues, and the end. This is the only script with an update that matters.

local game = {state = "menu", paused = false, heroes = {}, players = 1, difficulty = 2, first = "rico", score = {0, 0}, lives = {3, 3}}
shared.game = game

local LEVELS = {
    {name = "EASY", power = 0.6, warning = 0.42, patience = 1.4, attackers = 1},
    {name = "NORMAL", power = 0.85, warning = 0.28, patience = 1.0, attackers = 2},
    {name = "HARD", power = 1.15, warning = 0.16, patience = 0.65, attackers = 3},
}
-- X is where the camera stops. Later is who comes when only one is left, and extra who joins against two players.
local WAVES = {
    {x = 3, gang = {"spike", "spike"}, later = {"spike"}, extra = {"spike"}, stage = "STAGE 1", title = "NEON STREET"},
    {x = 15, gang = {"spike", "vex", "spike"}, later = {"spike:bat"}, extra = {"spike"}},
    {x = 26, gang = {"rocko", "spike", "spike"}, later = {"vex"}, extra = {"spike"}},
    {x = 38, gang = {"vex", "vex", "spike:pipe"}, later = {"rocko"}, extra = {"spike", "vex"}, stage = "STAGE 2", title = "VIPER TURF"},
    {x = 49, gang = {"crusher", "spike"}, later = {"spike"}, extra = {"vex"}, boss = "crusher"},
    {x = 60, gang = {"rocko", "vex:knife", "spike"}, later = {"spike", "spike"}, extra = {"rocko"}, stage = "STAGE 3", title = "THE DOCKS"},
    {x = 72, gang = {"rocko:pipe", "vex:knife", "vex"}, later = {"rocko", "spike:bat"}, extra = {"vex", "spike"}},
    {x = 81, gang = {"rocko", "spike:bat", "vex"}, later = {"vex:knife", "spike:pipe"}, extra = {"rocko"}},
    {x = 91, gang = {"baron"}, later = {}, extra = {}, boss = "baron", stage = "FINAL STAGE", title = "THE VIPER CLUB"},
}
local THINGS = {{"crate", 5.6, -2.6, "burger"}, {"barrel", 12.6, -3.3, "bat"}, {"crate", 17.6, 1.6, "cash"}, {"barrel", 22, -3.2, "burger"},
                {"crate", 28.6, -3.2, "pipe"}, {"crate", 29.4, -2.7, "cash"}, {"barrel", 41, -3.0, "burger"}, {"crate", 46, 1.7, "kit"},
                {"barrel", 52.4, -3.2, "bat"}, {"crate", 58, -3.0, "cash"}, {"barrel", 64, 1.8, "burger"}, {"crate", 69, -3.1, "pipe"},
                {"barrel", 74.4, -3.2, "burger"}, {"barrel", 75.1, -2.7, "cash"}, {"crate", 84, -3.0, "kit"}, {"crate", 85, 1.7, "cash"},
                {"barrel", 95, -3.2, "burger"}}
local PARKED = {{-11.6, -6.4}, {30.9, 36.1}}  -- cars at the curb

local function hud(name, ...) world.find("hud"):call(name, ...) end

local function say(name) audio.play_once("sounds/say_" .. name .. ".wav", {group = "voice"}) end

local music
local function play_music(name)
    if music == name then return end
    if music then audio.stop(world.find("music_" .. music), 1) end
    audio.play(world.find("music_" .. name), 1)
    music = name
end

function start()
    game.difficulty = saved.get("difficulty") or 2
    game.best = saved.get("best") or 0
    game.starting = true  -- the other scripts are not ready yet
end

local function level()
    local l = LEVELS[game.difficulty]
    game.gang_power, game.gang_warning, game.gang_patience = l.power, l.warning, l.patience
    game.most_attackers = l.attackers + (game.players == 2 and 1 or 0)
end

function difficulty_name() return LEVELS[game.difficulty].name end

function next_difficulty()
    game.difficulty = game.difficulty % #LEVELS + 1
    saved.set("difficulty", game.difficulty)
end

function next_hero() game.first = game.first == "rico" and "maya" or "rico" end

function show_menu()
    shared.fight.clear()
    shared.items.clear()
    game.state, game.paused, game.heroes, game.boss, game.enemy, game.go = "menu", false, {}, nil, nil, false
    game.lock, game.combo = nil, {{}, {}}
    -- The heroes and the gang stand behind the menu.
    for i, who in ipairs({{"rico", 15.1, 0.9, 1, "idle"}, {"maya", 16.0, -0.4, 1, "idle"}, {"rocko", 18.6, -0.5, -1, "idle"},
                          {"vex", 19.7, 0.5, -1, "idle"}, {"spike", 17.8, 0.8, -1, "taunt"}}) do
        local f = shared.fight.add(who[1], "none", who[2], who[3], who[4])
        shared.fight.set(f, "pose")
        shared.fight.play(f, who[5])
        f.repeats = who[5] == "taunt"
    end
    world.find("menu"):call("show", "main")
    play_music("menu")
end

local function kind_of(player)
    if player == 1 then return game.first end
    return game.first == "rico" and "maya" or "rico"
end

local function enter(player, x)
    local f = shared.fight.add(kind_of(player), "hero", x, player == 1 and -0.6 or 0.7, 1)
    f.player, f.safe = player, 1.5
    game.heroes[player] = f
    return f
end

function begin(players)
    shared.fight.clear()
    shared.items.clear()
    game.players, game.state, game.wave, game.lock, game.go = players, "play", 0, nil, true
    game.score, game.lives, game.combo, game.continues = {0, 0}, {3, 3}, {{}, {}}, 3
    game.waiting, game.time, game.boss, game.enemy, game.scene_time = {}, 0, nil, nil, 0
    game.heroes = {}
    level()
    for player = 1, players do enter(player, -4 - player) end
    for _, thing in ipairs(THINGS) do shared.items.solid(thing[1], thing[2], thing[3], thing[4]) end
    game.camera_x = -3
    world.find("camera"):call("jump_to", -3)
    world.find("menu"):call("show", nil)
    play_music("street")
    say("ready")
    hud("banner", "CLEAN UP THE STREET", "THE VIPERS TOOK YOUR NEIGHBORHOOD. TAKE IT BACK.")
end

local function living_gang()
    local count = 0
    for _, f in ipairs(shared.fight.list) do
        if f.team == "gang" then count = count + 1 end
    end
    return count
end

local function send(name, i)
    local kind, weapon = name:match("^(%a+):?(%a*)$")
    local side = i % 2 == 0 and -1 or 1
    if shared.kinds[kind].boss then side = 1 end
    if game.lock < 5 then side = 1 end
    local f = shared.fight.add(kind, "gang", game.lock + side * (7.4 + (i % 3) * 0.6), -2.6 + (i * 1.7) % 4.2, -side)
    if game.players == 2 then
        f.health = math.floor(f.health * 1.25)
        f.most = f.health
    end
    if weapon ~= "" then shared.fight.arm(f, weapon) end
    if f.numbers.boss then
        game.boss = f
        say("boss")
        play_music("boss")
    end
    return f
end

local function next_wave()
    game.wave = game.wave + 1
    local wave = WAVES[game.wave]
    game.lock, game.go = wave.x, false
    game.waiting = {table.unpack(wave.later)}
    for i, name in ipairs(wave.gang) do send(name, i) end
    if game.players == 2 then
        for i, name in ipairs(wave.extra) do send(name, i + 5) end
    end
    if wave.stage then hud("banner", wave.stage, wave.title) end
end

function game.add_score(f, points)
    local player = f.player
    if player then game.score[player] = game.score[player] + points end
end

function game.on_hit(from, f, damage)
    if f.team == "gang" then
        f.last_hero = from.team == "hero" and from or from.last_hero
        game.enemy, game.enemy_until = f, game.time + 3
        if from.player then
            local combo = game.combo[from.player]
            combo.hits = (combo.until_time or 0) > game.time and combo.hits + 1 or 1
            combo.until_time = game.time + 1.4
            game.add_score(from, damage * 5 * math.min(combo.hits, 10))
        end
        -- The Baron calls for help twice.
        if f.kind == "baron" then
            local share = f.health / f.most
            local step = share < 0.33 and 2 or share < 0.66 and 1 or 0
            if step > (f.calls or 0) and f.health > 0 then
                f.calls = step
                local help = step == 1 and {"spike", "vex"} or {"rocko:pipe", "vex:knife"}
                for i, name in ipairs(help) do table.insert(game.waiting, name) end
                game.call_now = true
                hud("banner", "", "VIPERS! GET THEM!")
            end
        end
    end
end

function game.on_defeat(f)
    if f.team == "gang" then
        if f.last_hero then game.add_score(f.last_hero, f.numbers.score) end
        if f == game.boss then
            game.boss = nil
            if f.kind == "baron" then
                for _, other in ipairs(shared.fight.list) do  -- the others give up
                    if other.team == "gang" and other ~= f and other.health > 0 then
                        other.health = 0
                        shared.fight.knock_down(other, -other.dir * 3, 3)
                    end
                end
            else
                play_music("street")
            end
        elseif f.numbers.score >= 500 and math.random() < 0.5 then
            shared.items.drop("burger", f.x, f.z)
        elseif math.random() < 0.2 then
            shared.items.drop("cash", f.x, f.z)
        end
        shared.fight.remove(f)
        return
    end
    local player = f.player
    if not player then return end
    game.lives[player] = game.lives[player] - 1
    shared.fight.remove(f)
    game.heroes[player] = nil
    if game.lives[player] > 0 then
        local back = enter(player, f.x)
        back.y, back.vy, back.safe = 4, 0, 2.5
        shared.fight.play(back, "jump")
        shared.fight.set(back, "jump")
    elseif not next(game.heroes) then
        if game.continues > 0 then
            game.state, game.countdown = "continue", 9.99
            say("continue")
        else
            game_over()
        end
    end
end

function game_over()
    game.state, game.scene_time = "over", 0
    hud("banner", "GAME OVER", "")
    say("over")
    keep_best()
end

function keep_best()
    local most = math.max(game.score[1], game.score[2])
    if most > game.best then
        game.best = most
        saved.set("best", most)
    end
end

local function victory()
    game.state, game.scene_time = "win", 0
    for _, f in pairs(game.heroes) do
        shared.fight.disarm(f)
        shared.fight.play(f, "win")
        shared.fight.set(f, "pose")
        f.dir = 1
    end
    play_music("menu")
    say("win")
    hud("banner", "THE STREET IS YOURS", "SCORE  " .. game.score[1] .. (game.players == 2 and "  +  " .. game.score[2] or ""))
    keep_best()
end

-- Nobody leaves the street, and heroes stay on the screen.
function game.limit(f)
    if f.team == "none" then return end
    local back = -3.75
    for _, car in ipairs(PARKED) do
        if f.x > car[1] and f.x < car[2] then back = -1.75 end
    end
    f.z = math.max(back, math.min(2.1, f.z))
    if f.team == "hero" then
        local camera = game.camera_x
        f.x = math.max(camera - 4.9, math.min(camera + 4.9, f.x))
    elseif game.lock then  -- the gang walks in from outside, and then stays too
        f.inside = f.inside or math.abs(f.x - game.lock) < 4.6
        if f.inside then f.x = math.max(game.lock - 5, math.min(game.lock + 5, f.x)) end
    end
end

function pause(on)
    if game.state == "menu" then return end
    game.paused = on
    for _, f in ipairs(shared.fight.list) do f.entity.animator.speed = on and 0 or 1 end
    world.find("menu"):call("show", on and "pause" or nil)
    audio.set_group_volume("music", on and 0.2 or 0.5)
end

function join()
    game.players = 2
    level()
    game.lives[2], game.score[2] = 3, 0
    local f = enter(2, game.camera_x - 3)
    f.y, f.vy = 4, 0
    shared.fight.play(f, "jump")
    shared.fight.set(f, "jump")
end

local function play(dt)
    if game.wave < #WAVES and not game.lock then
        if game.camera_x >= WAVES[game.wave + 1].x - 0.05 then next_wave() end
    elseif game.lock then
        local left = living_gang()
        if #game.waiting > 0 and (left <= 1 or game.call_now) then
            for i, name in ipairs(game.waiting) do send(name, i) end
            game.waiting, game.call_now = {}, nil
        elseif left == 0 then
            if game.wave == #WAVES then
                victory()
                return
            end
            game.lock, game.go = nil, true
            say("go")
        end
    end
    -- The camera follows the heroes to the right, but never back.
    local sum, count, last = 0, 0, 1e9
    for _, f in pairs(game.heroes) do sum, count, last = sum + f.x, count + 1, math.min(last, f.x) end
    if count > 0 then
        local goal = math.min(sum / count + 1.2, last + 4.7)
        local stop = game.lock or WAVES[game.wave + 1].x
        goal = math.min(goal, stop)
        if goal > game.camera_x then
            game.camera_x = math.min(goal, game.camera_x + math.max(0.4, (goal - game.camera_x) * 4) * dt)
        end
    end
end

function update(dt)
    if game.starting then
        game.starting = nil
        show_menu()
    end
    if input.pressed("pause") and game.state == "play" then pause(not game.paused) end
    if input.pressed("mute") then
        game.muted = not game.muted
        audio.set_group_volume("music", game.muted and 0 or 0.5)
    end
    if game.paused then return end
    game.time = (game.time or 0) + dt
    if game.state == "menu" then
        for _, f in ipairs(shared.fight.list) do
            if f.repeats and f.time > 2.6 then
                f.time = 0
                shared.fight.play(f, "taunt")
            end
        end
    else
        for _, f in ipairs(shared.fight.list) do
            if f.team == "hero" then shared.players.think(f, game.players)
            elseif f.team == "gang" then shared.enemies.think(f, dt) end
        end
        if game.state == "play" and game.players == 1 and input.pressed("join") then join() end
    end
    shared.fight.update(dt)
    shared.items.update(dt)
    shared.effects.update(dt)
    if game.state == "play" then
        play(dt)
    elseif game.state == "continue" then
        game.countdown = game.countdown - dt
        local yes = false
        for player = 1, game.players do yes = yes or shared.players.pressed(player, game.players, "punch") end
        if yes then
            game.continues, game.state, game.score, game.lives = game.continues - 1, "play", {0, 0}, {3, 3}
            for player = 1, game.players do
                local f = enter(player, game.camera_x - 2 + player)
                f.y, f.vy, f.safe = 4 + player, 0, 3
                shared.fight.play(f, "jump")
                shared.fight.set(f, "jump")
            end
        elseif game.countdown <= 0 then
            game_over()
        end
    else
        game.scene_time = game.scene_time and game.scene_time + dt or 0
        if game.state == "over" and game.scene_time > 5 or game.state == "win" and game.scene_time > 14 then show_menu() end
    end
end
