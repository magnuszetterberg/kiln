-- Health, scores, words in the middle, and the arrow.

local banner_left = 0

local function game_time() return time.tick / 60 end

local function show(name, on) world.find(name).ui.visible = on end

function banner(title, subtitle)
    world.find("banner_title").text.value = title
    world.find("banner_subtitle").text.value = subtitle
    banner_left = 3.2
end

local function bar(name, share, most)
    local fill = world.find(name)
    fill.ui.visible = share > 0
    fill.ui.width = math.max(1, most * share)
end

function update(dt)
    local game = shared.game
    if not game then return end
    local on = game.state ~= "menu"
    show("hud", on)
    if not on or game.paused then return end
    for player = 1, 2 do
        local f, name = game.heroes[player], "p" .. player
        local here = player <= game.players
        show(name, here)
        if here then
            local kind = f and f.kind or (player == 1 and game.first or (game.first == "rico" and "maya" or "rico"))
            shown = shown or {}
            local real = f and f.health / f.most or 0
            shown[player] = math.max(real, (shown[player] or real) - dt * 0.5)
            bar(name .. "_health", real, 300)
            bar(name .. "_lost", shown[player], 300)
            world.find(name .. "_face").image.source = "images/face_" .. kind .. ".png"
            world.find(name .. "_name").text.value = shared.kinds[kind].title
            world.find(name .. "_lives").text.value = "x" .. math.max(0, game.lives[player])
            world.find(name .. "_score").text.value = string.format("%06d", game.score[player])
            local combo = game.combo[player]
            local hot = combo.hits and combo.hits >= 3 and combo.until_time > game.time
            show(name .. "_combo", hot or false)
            if hot then world.find(name .. "_combo").text.value = combo.hits .. " HITS!" end
        end
    end
    show("join", game.players == 1 and game.state == "play" and game_time() % 1.2 < 0.8)
    local enemy = game.enemy
    local fresh = enemy and game.enemy_until > game.time and not enemy.numbers.boss
    show("enemy", fresh or false)
    if fresh then
        bar("enemy_health", enemy.health / enemy.most, 200)
        world.find("enemy_name").text.value = enemy.numbers.title
        world.find("enemy_face").image.source = "images/face_" .. enemy.kind .. ".png"
    end
    local boss = game.boss
    show("boss", boss ~= nil)
    if boss then
        bar("boss_health", boss.health / boss.most, 560)
        world.find("boss_name").text.value = boss.numbers.title
    end
    show("go", game.go and game.state == "play" and game_time() % 0.7 < 0.45)
    banner_left = banner_left - dt
    local stay = game.state == "over" or game.state == "win"
    show("banner", (banner_left > 0 or stay) and game.state ~= "continue")
    show("continue", game.state == "continue")
    if game.state == "continue" then
        world.find("continue_count").text.value = tostring(math.max(0, math.floor(game.countdown)))
    end
end
