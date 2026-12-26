-- Players that only use keys, and look at the street ten times per second.

local KEYS = {{left = "a", right = "d", up = "w", down = "s", punch = "f", kick = "g", jump = "h", special = "r"},
              {left = "left", right = "right", up = "up", down = "down", punch = "j", kick = "k", jump = "l", special = "i"}}
local held
local dice = 1

-- Not math.random, which would change what the game does.
local function chance()
    dice = dice * 16807 % 2147483647
    return dice / 2147483647
end

local function hold(key, on)
    if held[key] == on then return end
    held[key] = on
    if on then press(key) else release(key) end
end

local function push(key)
    press(key)
    held[key] = "tapped"
end

local function let_go_of_taps()
    for key, how in pairs(held) do
        if how == "tapped" then
            release(key)
            held[key] = false
        end
    end
end

local function gang()
    local list = {}
    for _, f in ipairs(shared.fight.list) do
        if f.team == "gang" and f.health > 0 then table.insert(list, f) end
    end
    return list
end

local function play_as(player)
    local keys, f = KEYS[player], shared.game.heroes[player]
    local x, z = 0, 0
    if f then
        local best, near
        near = 0
        for _, other in ipairs(gang()) do
            local gap = math.abs(other.x - f.x) + math.abs(other.z - f.z)
            if other.state ~= "lie" and other.state ~= "fall" and (not best or gap < best.gap) then best = {f = other, gap = gap} end
            if gap < 1.3 and other.state ~= "lie" then near = near + 1 end
        end
        if not best then
            x = shared.game.go and 1 or 0
            z = f.z < -1 and 0.6 or f.z > 1 and -0.6 or 0
        else
            local other = best.f
            local dx, dz = other.x - f.x, other.z - f.z
            if near >= 3 and f.health > 40 then
                push(keys.special)
            elseif math.abs(dz) > 0.25 then
                z = dz
                x = math.abs(dx) > 1.2 and dx or 0
            elseif math.abs(dx) > 0.95 then
                x = dx
            elseif dx * f.dir < 0 then
                x = dx  -- turn around
            else
                push(chance() < 0.8 and keys.punch or keys.kick)
            end
        end
    end
    hold(keys.right, x > 0.1)
    hold(keys.left, x < -0.1)
    hold(keys.down, z > 0.1)
    hold(keys.up, z < -0.1)
end

-- Plays until the game is no longer running.
local function play(players, limit)
    held, dice = {}, 1
    for tick = 1, limit * 60 do
        if tick % 6 == 0 then
            for player = 1, players do play_as(player) end
        elseif tick % 6 == 2 then
            let_go_of_taps()
        end
        step()
        if shared.game.state ~= "play" then return tick / 60 end
    end
    return limit
end

local function report(took)
    local g = shared.game
    log(g.state, "wave", g.wave, "seconds", math.floor(took), "score", g.score[1], g.score[2], "lives", g.lives[1], g.lives[2])
end

function test_one_player_can_win()
    step(2)
    shared.game.difficulty = 1
    click("button_one")
    local took = play(1, 900)
    report(took)
    expect(shared.game.state == "win")
end

function test_two_players_can_win()
    step(2)
    click("button_two")
    local took = play(2, 900)
    report(took)
    expect(shared.game.state == "win")
end

-- Starts a game with nothing but the heroes and one opponent, who does not move.
local function duel(kind, players, gap)
    step(2)
    click(players == 2 and "button_two" or "button_one")
    step(100)
    shared.items.clear()
    local hero = shared.game.heroes[1]
    hero.x, hero.z = -3, 0
    local other = shared.fight.add(kind, "none", hero.x + (gap or 1), 0, -1)
    other.team = "gang"
    shared.enemies.think = function() end
    step()
    return hero, other
end

function test_three_punches_knock_down()
    local hero, spike = duel("rocko")
    tap("f")
    step(18)
    expect(spike.health < spike.most and spike.state == "hurt", spike.state)
    tap("f")
    step(20)
    tap("f")
    step(16)
    expect(hero.move_name == "upper", hero.move_name)
    expect(spike.state == "fall" or spike.state == "lie", spike.state)
    expect(shared.game.score[1] > 0)
    step(180)
    expect(spike.state == "stand", "should be up again")
end

function test_grab_and_throw()
    local hero, spike = duel("spike", 1, 0.9)
    press("d")
    step(40)
    release("d")
    step()
    expect(hero.state == "hold" and spike.state == "held", hero.state .. " " .. spike.state)
    tap("f")
    step(25)
    expect(spike.health < spike.most and hero.state == "hold", "a knee should not let go")
    tap("g")
    step(30)
    expect(spike.x < hero.x and spike.state == "fall", "should fly to the other side")
    step(40)
    expect(hero.dir == -1 and hero.state == "stand")
end

function test_a_bat_can_be_picked_up_and_wears_out()
    local hero, crusher = duel("crusher", 1, 1.3)
    shared.items.drop("bat", hero.x, 0, 2)
    step(60)
    tap("f")
    step(25)
    expect(hero.weapon == "bat")
    for i = 1, 2 do
        crusher.x, crusher.health = hero.x + 1.3, 200
        shared.fight.set(crusher, "stand")
        tap("f")
        step(40)
        expect(crusher.health < 200, "swing " .. i)
    end
    expect(hero.weapon == nil and #shared.items.list == 0, "used up")
end

function test_boxes_break_and_food_heals()
    local hero = duel("spike", 1, 4)
    shared.items.solid("crate", hero.x + 0.9, 0, "burger")
    hero.health = 30
    tap("g")
    step(60)
    expect(#shared.items.list == 1)
    press("d")
    step(50)
    release("d")
    expect(hero.health == 65, hero.health)
end

function test_players_do_not_hit_each_other()
    local one = duel("spike", 2, 5)
    local two = shared.game.heroes[2]
    two.x, two.z = one.x + 0.9, 0
    two.safe = 0
    tap("f")
    step(20)
    expect(two.health == two.most)
    press("right")
    step(30)
    release("right")
    expect(two.x > one.x + 1.5, "the arrows should move the second player")
end

function test_the_second_player_can_join_later()
    duel("spike", 1, 5)
    tap("f2")
    step(60)
    expect(shared.game.players == 2 and shared.game.heroes[2].kind == "maya")
end

function test_continue_and_game_over()
    local hero = duel("spike", 1, 5)
    for i = 1, 3 do
        hero.health = 0
        shared.fight.knock_down(hero, 1, 1)
        step(200)
        hero = shared.game.heroes[1]
    end
    expect(shared.game.state == "continue")
    tap("f")
    step(60)
    expect(shared.game.state == "play" and shared.game.continues == 2 and shared.game.lives[1] == 3)
    shared.game.continues, shared.game.lives[1] = 0, 1
    hero = shared.game.heroes[1]
    hero.health = 0
    shared.fight.knock_down(hero, 1, 1)
    step(200)
    expect(shared.game.state == "over")
    step(300)
    expect(shared.game.state == "menu" and world.find("menu").ui.visible)
end

function test_pause()
    duel("spike", 1, 5)
    tap("escape")
    local before = shared.game.time
    step(30)
    expect(shared.game.paused and shared.game.time == before and world.find("menu").ui.visible)
    click("button_one")
    step(30)
    expect(shared.game.time > before)
end
