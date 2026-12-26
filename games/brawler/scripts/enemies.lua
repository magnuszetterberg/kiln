-- What the gang does. Only a few attack at once, and the others circle around, which keeps it fair.

local enemies = {}
shared.enemies = enemies

local function nearest_hero(f)
    local best, best_gap
    for _, other in ipairs(shared.fight.list) do
        if other.team == "hero" and other.health > 0 then
            local gap = math.abs(other.x - f.x) + math.abs(other.z - f.z) * 0.7
            if f.target == other then gap = gap * 0.7 end  -- does not change its mind all the time
            if not best or gap < best_gap then best, best_gap = other, gap end
        end
    end
    return best
end

local function attackers()
    local count = 0
    for _, f in ipairs(shared.fight.list) do
        if f.team == "gang" and f.plan == "attack" and f.health > 0 then count = count + 1 end
    end
    return count
end

local function choose(f)
    local attacks = f.numbers.attacks
    local dice = math.random()
    local pick = attacks[dice < 0.5 and 1 or dice < 0.8 and math.min(2, #attacks) or math.random(#attacks)]
    if f.weapon and math.random() < 0.8 then pick = {f.weapon == "knife" and "stab" or "swing"} end
    return pick
end

local function go(f, x, z)
    local dx, dz = x - f.x, z - f.z
    local gap = math.sqrt(dx * dx + dz * dz)
    if gap < 0.12 then
        f.want.x, f.want.z = 0, 0
        return true
    end
    local pace = math.min(1, gap * 2)
    f.want.x, f.want.z = dx / gap * pace, dz / gap * pace
    return false
end

function enemies.think(f, dt)
    local want = f.want
    want.x, want.z, want.face, want.run = 0, 0, nil, nil
    if f.health <= 0 then return end
    local hero = nearest_hero(f)
    f.target = hero
    if not hero then return end
    f.wait = (f.wait or 0.4 + math.random() * 0.8) - dt
    if not f.inside then
        go(f, shared.game.lock or hero.x, f.z)
        return
    end
    if f.state == "attack" and f.combo and #f.combo > 0 and f.landed and f.time > f.move.length - dt * 1.5 then
        want.move = table.remove(f.combo, 1)
        return
    end
    if f.state ~= "stand" then
        if f.state ~= "attack" and f.plan == "attack" then f.plan, f.wait = "circle", 0.5 + math.random() end
        return
    end
    if f.plan == "attack" and f.struck then  -- done: step back
        f.struck, f.plan, f.combo = nil, "circle", nil
        f.wait = (0.7 + math.random() * 1.3) * shared.game.gang_patience * (f.numbers.boss and 0.6 or 1)
    end
    want.face = hero.x > f.x and 1 or -1
    if not f.plan then f.plan, f.slot = "circle", math.random() * 2 - 1 end
    f.side = f.x < hero.x and -1 or 1
    -- No room between the hero and the edge of the screen: come from the other side.
    if shared.game.lock and math.abs(hero.x + f.side * 0.9 - shared.game.lock) > 5 then f.side = -f.side end
    if f.plan == "circle" then
        local far = 2.1 + 0.8 * math.abs(f.slot)
        local z = math.max(-3.4, math.min(1.9, hero.z + f.slot * 1.9))
        if go(f, hero.x + f.side * far, z) and math.random() < dt then f.slot = math.random() * 2 - 1 end
        if f.wait <= 0 and hero.state ~= "lie" and hero.state ~= "getup" and attackers() < shared.game.most_attackers then
            f.plan, f.pick, f.ready = "attack", choose(f), nil
        end
        return
    end
    local first = shared.moves[f.pick[1]]
    local reach = first.reach * (f.numbers.size or 1) * (first.around and 0.68 or (first.lunge or 0) > 3 and 1.7 or 0.85)
    local dx, dz = math.abs(hero.x - f.x), math.abs(hero.z - f.z)
    if hero.state == "lie" or hero.state == "getup" then
        f.plan, f.wait = "circle", 0.4 + math.random()
    elseif dx < reach and dz < 0.28 then
        f.ready = (f.ready or shared.game.gang_warning * (0.6 + math.random() * 0.8)) - dt
        if f.ready <= 0 then
            f.combo = {table.unpack(f.pick)}
            want.move = table.remove(f.combo, 1)
            f.struck, f.ready = true, nil
        end
    else
        go(f, hero.x + f.side * reach * 0.85, hero.z)
    end
end
