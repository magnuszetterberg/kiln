-- Moves everybody and decides what hits. Each fighter is a plain table, so all rules are in one place.
-- Players and gang members only fill in `want`; what happens then is the same for both.

local GRAVITY = 13
local fight = {list = {}, count = 0}
shared.fight = fight
local moves, kinds = shared.moves, shared.kinds
local states = {}

local function animation(name) return "animations/" .. name .. ".animation.json" end

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function fight.play(f, name, fade)
    f.playing = name
    f.entity.animator.fade = fade or 0.07
    f.entity:animate(animation(name))
end

-- Like play, but goes on if it is already playing.
local function keep(f, name, fade)
    if f.playing ~= name then fight.play(f, name, fade or 0.12) end
end

function fight.set(f, state)
    f.state, f.time = state, 0
end

function fight.show(f, on)
    f.entity.mesh.max_distance = on and 0 or 0.001
    for _, name in ipairs({"bat", "pipe", "knife"}) do
        f.entity:child(name).mesh.max_distance = on and f.weapon == name and 0 or 0.001
    end
end

function fight.arm(f, weapon, uses)
    f.weapon, f.uses = weapon, uses or 9
    fight.show(f, true)
end

-- The weapon falls to the ground, unless it is used up.
function fight.disarm(f)
    if not f.weapon then return end
    if f.uses > 0 then shared.items.drop(f.weapon, f.x - f.dir * 0.5, f.z, f.uses) end
    f.weapon = nil
    fight.show(f, true)
end

function fight.add(kind, team, x, z, dir)
    fight.count = fight.count + 1
    local k = kinds[kind]
    local size = k.size or 1
    local yaw = -dir * 105
    local entity = world.spawn("fighter_" .. fight.count, {prefab = "prefabs/" .. kind .. ".prefab.json",
        transform = {position = {x, 0, z}, rotation = {0, yaw, 0}, scale = {size, size, size}}})
    local f = {entity = entity, kind = kind, numbers = k, team = team, x = x, y = 0, z = z, vx = 0, vy = 0, dir = dir, yaw = yaw,
               health = k.health, most = k.health, armor = k.armor or 0, hits_taken = 0, last_hit = -9, stop = 0, now = 0, safe = 0,
               want = {x = 0, z = 0}, chain = 0, chain_until = 0}
    table.insert(fight.list, f)
    fight.set(f, "stand")
    return f
end

function fight.remove(f)
    for i, other in ipairs(fight.list) do
        if other == f then table.remove(fight.list, i) break end
    end
    f.gone = true
    if f.entity.alive then f.entity:destroy() end
end

function fight.clear()
    for i = #fight.list, 1, -1 do fight.remove(fight.list[i]) end
end

-- Whether somebody can be hit at all.
local function open(f)
    return not f.gone and f.health > 0 and f.now >= f.safe and f.state ~= "fall" and f.state ~= "lie" and f.state ~= "getup" and
        not (f.move and f.move.safe)
end

local function let_go(f)
    local other = f.partner
    if not other then return end
    f.partner, other.partner = nil, nil
    if not other.gone and other.state == "held" then fight.set(other, "stand") end
    if not f.gone and f.state == "hold" then fight.set(f, "stand") end
end

function fight.knock_down(f, vx, vy)
    let_go(f)
    fight.disarm(f)
    f.vx, f.vy, f.move = vx, vy, nil
    if vx ~= 0 then f.dir = vx > 0 and -1 or 1 end  -- falls on the back
    fight.play(f, "fall")
    fight.set(f, "fall")
end

function fight.hurt(f, from, move, damage)
    local k = f.numbers
    f.health = math.max(0, f.health - damage)
    f.hits_taken = f.now - f.last_hit < 1.3 and f.hits_taken + 1 or 1
    f.last_hit = f.now
    local dir = from.x <= f.x and 1 or -1
    local heavy = move.down ~= nil or f.health == 0
    f.stop, from.stop = heavy and 7 or 4, heavy and 7 or 4
    shared.effects.hit(f, move, dir, heavy)
    shared.game.on_hit(from, f, damage)
    if f.health > 0 and f.armor > 0 then  -- bosses shrug off the first hits
        f.armor = f.armor - damage
        if f.armor > 0 then return end
        f.armor = k.armor
    end
    if f.health == 0 or move.down or f.y > 0 then
        local down = move.down or {3.5, 3.6}
        if move.around and math.abs(from.x - f.x) < 0.05 then dir = -f.dir end
        fight.knock_down(f, dir * down[1], down[2])
        return
    end
    if f.state == "held" then
        fight.play(f, "hurt_low", 0.04)
        return
    end
    let_go(f)
    f.dir, f.vx, f.move = -dir, dir * (move.push or 0), nil
    if f.hits_taken >= 4 and f.team == "gang" then
        f.hits_taken = 0
        keep(f, "dizzy")
        fight.set(f, "dizzy")
        return
    end
    f.stun = move.stun or 0.4
    fight.play(f, f.hits_taken % 2 == 0 and "hurt_low" or "hurt", 0.04)
    fight.set(f, "hurt")
end

-- Everybody whom the move of a fighter reaches right now.
local function strike(f, move, already)
    local reach = move.reach * (f.numbers.size or 1)
    local landed = false
    for _, other in ipairs({table.unpack(fight.list)}) do
        local dx, dz = other.x - f.x, other.z - f.z
        local ahead = move.around and math.abs(dx) or dx * f.dir
        local depth = move.around and reach * 0.7 or 0.55
        if other.team ~= f.team and open(other) and ahead > -0.25 and ahead < reach and math.abs(dz) < depth and
            math.abs(other.y - f.y) < 1.5 and not (already and already[other]) then
            if already then already[other] = true end
            local power = f.numbers.power * (f.team == "gang" and shared.game.gang_power or 1)
            fight.hurt(other, f, move, math.floor(move.damage * power + 0.5))
            landed = true
        end
    end
    if shared.items.strike(f, reach, move.around) then landed = true end
    return landed
end

function fight.attack(f, name)
    local move = moves[name]
    f.move, f.move_name, f.next_hit, f.landed, f.again = move, name, 1, false, nil
    f.vx = move.lunge and f.dir * move.lunge or 0
    fight.play(f, move.animation or name, 0.04)
    fight.set(f, "attack")
    if name == "spin" and f.team == "hero" then
        f.health = math.max(1, f.health - 6)  -- the way out of a tight spot has a price
        audio.play_once("sounds/spin.wav", {group = "effects"})
    end
end

-- Buttons are remembered for a moment, so that pressing a little early counts.
local function take(f, ...)
    local want = f.want
    if not want.button or f.now - want.at > 0.2 then return nil end
    for _, name in ipairs({...}) do
        if want.button == name then
            want.button = nil
            return name
        end
    end
end

local function start_attack(f)
    if f.want.move then  -- the gang picks moves by name
        local name = f.want.move
        f.want.move = nil
        fight.attack(f, name)
        return true
    end
    local button = take(f, "punch", "kick", "jump", "special")
    if not button then return false end
    if button == "jump" then
        f.vy, f.y, f.kicked = 5.0, 0.01, nil
        f.vx = clamp(f.want.x, -1, 1) * f.numbers.speed * (f.running and 1.7 or 1.15)
        fight.play(f, "jump")
        fight.set(f, "jump")
        audio.play_once("sounds/jump.wav", {group = "effects", volume = 0.6})
    elseif button == "special" then
        fight.attack(f, "spin")
    elseif button == "punch" and not f.weapon and shared.items.near_weapon(f) then
        f.pick = shared.items.near_weapon(f)
        fight.play(f, "pickup")
        fight.set(f, "pickup")
    elseif button == "punch" and f.weapon then
        fight.attack(f, f.weapon == "knife" and "stab" or "swing")
    elseif f.running then
        fight.attack(f, "dash")
    elseif button == "punch" then
        fight.attack(f, f.now < f.chain_until and ({"cross", "upper"})[f.chain] or "jab")
    else
        fight.attack(f, f.now < f.chain_until and f.chain == 2 and "finish" or "kick")
    end
    return true
end

local function try_to_grab(f)
    if f.team ~= "hero" or f.weapon or f.running or math.abs(f.want.x) < 0.5 then return false end
    for _, other in ipairs(fight.list) do
        local dx = (other.x - f.x) * f.dir
        if other.team == "gang" and not other.numbers.boss and open(other) and other.y == 0 and not other.partner and
            (other.state == "stand" or other.state == "hurt" or other.state == "dizzy") and
            dx > 0 and dx < 0.72 and math.abs(other.z - f.z) < 0.30 then
            f.pressing = (f.pressing or 0) + 1
            if f.pressing < 9 then return false end
            f.pressing = nil
            f.partner, other.partner = other, f
            other.dir, other.move, other.vx = -f.dir, nil, 0
            fight.disarm(other)
            f.knees = 0
            fight.play(f, "hold")
            fight.play(other, "held")
            fight.set(f, "hold")
            fight.set(other, "held")
            audio.play_once("sounds/grab.wav", {group = "effects"})
            return true
        end
    end
    f.pressing = nil
    return false
end

function states.stand(f, dt)
    if start_attack(f) then return end
    local want = f.want
    local moving = math.abs(want.x) + math.abs(want.z) > 0.15
    f.running = want.run and math.abs(want.x) > 0.3
    if moving then
        if try_to_grab(f) then return end
        local speed = f.numbers.speed * (f.running and 1.85 or 1)
        f.x = f.x + want.x * speed * dt
        f.z = f.z + want.z * speed * 0.72 * dt
        if math.abs(want.x) > 0.1 and not want.face then f.dir = want.x > 0 and 1 or -1 end
        keep(f, f.running and "run" or "walk")
        f.steps = (f.steps or 0) + dt * (f.running and 4.5 or 3.2)
        if f.steps >= 1 then
            f.steps = 0
            audio.play_once("sounds/step.wav", {group = "effects", volume = f.running and 0.35 or 0.16, pitch = 0.9 + math.random() * 0.2})
        end
    else
        keep(f, "idle")
    end
    if want.face then f.dir = want.face end
end

function states.attack(f, dt)
    local move = f.move
    f.x = f.x + f.vx * dt
    f.vx = f.vx * (1 - 5 * dt)
    local due = move.hits[f.next_hit]
    if due and f.time >= due then
        f.next_hit = f.next_hit + 1
        if move.quake then
            shared.effects.quake(f)
        end
        if strike(f, move) then
            f.landed = true
            if f.weapon and (f.move_name == "swing" or f.move_name == "stab") then
                f.uses = f.uses - 1
                if f.uses <= 0 then fight.disarm(f) end
            end
        elseif f.next_hit == 2 then
            audio.play_once("sounds/whoosh.wav", {group = "effects", volume = 0.5, pitch = 0.9 + math.random() * 0.3})
        end
    end
    if f.time < move.length then return end
    f.move = nil
    if f.landed and f.move_name == "jab" then f.chain, f.chain_until = 1, f.now + 0.4
    elseif f.landed and f.move_name == "cross" then f.chain, f.chain_until = 2, f.now + 0.4
    else f.chain_until = 0 end
    fight.set(f, "stand")
    f.playing = nil
end

function states.jump(f, dt)
    f.x = f.x + f.vx * dt
    f.z = f.z + f.want.z * 1.2 * dt
    f.vy = f.vy - GRAVITY * dt
    f.y = f.y + f.vy * dt
    if not f.kicked and take(f, "kick", "punch") then
        f.kicked = {}
        f.vx = f.vx + f.dir * 1.6
        fight.play(f, "jumpkick", 0.05)
    end
    if f.kicked then strike(f, moves.jumpkick, f.kicked) end
    if f.y <= 0 then
        f.y, f.vy, f.vx = 0, 0, 0
        shared.effects.dust(f.x, f.z, 4)
        fight.set(f, "stand")
    end
end

function states.hurt(f, dt)
    f.x = f.x + f.vx * dt
    f.vx = f.vx * (1 - 6 * dt)
    if f.time >= f.stun then fight.set(f, "stand") end
end

function states.dizzy(f)
    if f.time >= 1.5 then fight.set(f, "stand") end
end

function states.fall(f, dt)
    f.x = f.x + f.vx * dt
    f.vy = f.vy - GRAVITY * dt
    f.y = f.y + f.vy * dt
    if f.thrown then  -- a flying body takes others down
        for _, other in ipairs({table.unpack(fight.list)}) do
            if other ~= f and other.team == f.team and open(other) and math.abs(other.x - f.x) < 0.7 and math.abs(other.z - f.z) < 0.6 then
                fight.hurt(other, f, {down = {3, 3}, sound = "heavy"}, 10)
                f.stop = 0
            end
        end
    end
    if f.y <= 0 and f.vy < 0 then
        f.y = 0
        if f.thrown and f.health > 0 then
            f.health = math.max(0, f.health - f.thrown)
            f.thrown = nil
        end
        f.thrown = nil
        audio.play_once("sounds/fall.wav", {group = "effects", volume = 0.9, pitch = 0.9 + math.random() * 0.2})
        shared.effects.dust(f.x, f.z, 9)
        shared.effects.shake(0.035)
        fight.set(f, "lie")
    end
end

function states.lie(f, dt)
    f.x = f.x + f.vx * dt
    f.vx = f.vx * (1 - 8 * dt)
    if f.time > 0.3 then keep(f, "lie", 0.2) end
    if f.health > 0 then
        if f.time > 0.55 then
            fight.play(f, "getup")
            fight.set(f, "getup")
        end
    elseif f.time > 0.7 then
        fight.show(f, math.floor(f.time * 14) % 2 == 0)
        if f.time > 1.5 then
            fight.show(f, false)
            shared.game.on_defeat(f)
        end
    end
end

function states.getup(f)
    if f.time < 0.72 then return end
    f.safe = f.now + (f.team == "hero" and 0.9 or 0.25)
    fight.set(f, "stand")
end

function states.pickup(f)
    if f.pick and f.time >= 0.14 then
        shared.items.take(f, f.pick)
        f.pick = nil
    end
    if f.time >= 0.32 then fight.set(f, "stand") end
end

function states.hold(f)
    local other = f.partner
    if not other or other.gone or other.state ~= "held" then
        f.partner = nil
        fight.set(f, "stand")
        return
    end
    other.x, other.z = f.x + f.dir * 0.62, f.z - 0.02
    if f.act == "knee" then
        if f.time >= 0.14 and not f.landed then
            f.landed = true
            f.knees = f.knees + 1
            local last = f.knees >= 3
            fight.hurt(other, f, last and {down = {4.5, 3.6}, sound = "heavy", word = true} or moves.knee, math.floor(9 * f.numbers.power))
        end
        if f.time >= 0.36 then
            f.act = nil
            fight.set(f, f.partner and "hold" or "stand")
            if f.partner then fight.play(f, "hold") end
        end
        return
    elseif f.act == "throw" then
        if f.time >= 0.26 then
            f.partner, other.partner = nil, nil
            other.x = f.x - f.dir * 0.5
            fight.knock_down(other, -f.dir * 7.5, 3.2)
            other.thrown, other.last_hero = 18, f
            shared.game.on_hit(f, other, 18)
            audio.play_once("sounds/throw.wav", {group = "effects"})
            f.act = nil
            fight.set(f, "after_throw")
        end
        return
    end
    local button = take(f, "punch", "kick", "jump", "special")
    local away = f.want.x * f.dir < -0.5
    if button == "special" then
        let_go(f)
        fight.attack(f, "spin")
    elseif button == "kick" or button == "jump" or (button == "punch" and away) then
        f.act = "throw"
        fight.play(f, "throw", 0.05)
        fight.set(f, "hold")
    elseif button == "punch" then
        f.act, f.landed = "knee", false
        fight.play(f, "knee", 0.04)
        fight.set(f, "hold")
    end
    if not f.act and f.time > 1.8 then
        let_go(f)
        if other.health > 0 then other.x = other.x + f.dir * 0.3 end
    end
end

function states.after_throw(f)
    if f.time < 0.29 then return end
    -- The animation turned around, so the fighter now looks the other way.
    f.dir, f.yaw = -f.dir, f.yaw + 180
    f.entity.animator.fade = 0
    f.playing = nil
    fight.play(f, "idle", 0)
    fight.set(f, "stand")
end

function states.held() end

function states.pose() end  -- the game shows an animation

local function keep_apart(dt)
    local list = fight.list
    for i = 1, #list do
        for j = i + 1, #list do
            local a, b = list[i], list[j]
            if a.state ~= "fall" and b.state ~= "fall" and a.state ~= "lie" and b.state ~= "lie" and a.y == 0 and b.y == 0 and a.partner ~= b then
                local dx, dz = b.x - a.x, (b.z - a.z) * 1.6
                local gap = math.sqrt(dx * dx + dz * dz)
                local least = a.team ~= b.team and 0.60 or 0.75
                if gap < least then
                    if gap < 0.01 then dx, gap = 0.01, 0.01 end
                    local push = (least - gap) * math.min(1, 9 * dt) / gap
                    a.x, a.z = a.x - dx * push * 0.5, a.z - dz * push * 0.4
                    b.x, b.z = b.x + dx * push * 0.5, b.z + dz * push * 0.4
                end
            end
        end
    end
end

function fight.update(dt)
    for _, f in ipairs({table.unpack(fight.list)}) do
        f.now = f.now + dt
        if f.stop > 0 then
            f.stop = f.stop - 1
            f.entity.animator.speed = 0
        else
            f.entity.animator.speed = 1
            f.time = f.time + dt
            states[f.state](f, dt)
        end
    end
    keep_apart(dt)
    for _, f in ipairs(fight.list) do
        shared.game.limit(f)
        local want = -f.dir * 105
        local turn = (want - f.yaw + 180) % 360 - 180
        f.yaw = f.yaw + clamp(turn, -1100 * dt, 1100 * dt)
        f.entity.transform.position = vec3(f.x, f.y, f.z)
        f.entity.transform.rotation = vec3(0, f.yaw, 0)
        if f.team == "hero" and f.health > 0 and f.state ~= "fall" and f.state ~= "lie" then
            fight.show(f, f.now >= f.safe or math.floor(f.now * 15) % 2 == 0)
        end
    end
end
