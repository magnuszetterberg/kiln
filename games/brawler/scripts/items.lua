-- Things on the street: weapons to pick up, food, money, and barrels and boxes that break.

local items = {list = {}, count = 0}
shared.items = items
local WEAPONS = {bat = true, pipe = true, knife = true}
local solids = {}
local pieces = {}

local function spawn(kind, x, y, z)
    items.count = items.count + 1
    return world.spawn("item_" .. items.count, {transform = {position = {x, y, z}}, mesh = {source = "meshes/" .. kind .. ".glb"}})
end

function items.clear()
    for _, item in ipairs(items.list) do item.entity:destroy() end
    for _, solid in ipairs(solids) do solid.entity:destroy() end
    for _, piece in ipairs(pieces) do piece.entity:destroy() end
    items.list, solids, pieces = {}, {}, {}
end

function items.drop(kind, x, z, uses)
    local item = {entity = spawn(kind, x, 0.8, z), kind = kind, x = x, y = 0.8, z = z, vy = 2.5, uses = uses, age = 0}
    if WEAPONS[kind] then item.entity.transform.rotation = vec3(0, 35, 90) end
    table.insert(items.list, item)
    return item
end

function items.solid(kind, x, z, loot)
    table.insert(solids, {entity = spawn(kind, x, 0, z), kind = kind, x = x, z = z, hits = kind == "barrel" and 2 or 1, loot = loot})
end

local function shatter(solid)
    local wood = solid.kind == "crate"
    for i = 1, 9 do
        items.count = items.count + 1
        local entity = world.spawn("item_" .. items.count, {
            transform = {position = {solid.x + (math.random() - 0.5) * 0.5, 0.2 + math.random() * 0.6, solid.z + (math.random() - 0.5) * 0.5},
                         rotation = {math.random() * 360, math.random() * 360, 0}, scale = wood and {0.10, 0.03, 0.5} or {0.32, 0.02, 0.36}},
            mesh = {source = "cube", material = wood and "materials/plank.material.json" or "materials/drum.material.json"},
            rigid_body = {mass = 1}, collider = {}})
        entity:set_velocity(vec3((math.random() - 0.5) * 6, 2 + math.random() * 3.5, (math.random() - 0.3) * 4))
        table.insert(pieces, {entity = entity, left = 1.6 + math.random()})
    end
    audio.play_once("sounds/break.wav", {group = "effects", pitch = wood and 1.1 or 0.8})
    shared.effects.dust(solid.x, solid.z, 14)
    if solid.loot then items.drop(solid.loot, solid.x, solid.z) end
end

-- Whether an attack hit something that breaks.
function items.strike(f, reach, around)
    local hit = false
    for i = #solids, 1, -1 do
        local solid = solids[i]
        local dx = solid.x - f.x
        local ahead = around and math.abs(dx) or dx * f.dir
        if f.team == "hero" and ahead > -0.2 and ahead < reach + 0.15 and math.abs(solid.z - f.z) < 0.65 then
            hit = true
            solid.hits = solid.hits - 1
            f.stop = 4
            shared.effects.spark(solid.x - f.dir * 0.3, 0.8, solid.z + 0.3, 10)
            if solid.hits <= 0 then
                table.remove(solids, i)
                shatter(solid)
                solid.entity:destroy()
                shared.game.add_score(f, 50)
            else
                audio.play_once("sounds/clang.wav", {group = "effects", volume = 0.7})
            end
        end
    end
    return hit
end

function items.near_weapon(f)
    for _, item in ipairs(items.list) do
        if WEAPONS[item.kind] and item.y == 0 and math.abs(item.x - f.x) < 0.85 and math.abs(item.z - f.z) < 0.5 then return item end
    end
end

local function remove(item)
    for i, other in ipairs(items.list) do
        if other == item then
            table.remove(items.list, i)
            item.entity:destroy()
            return true
        end
    end
    return false  -- the other player was faster
end

function items.take(f, item)
    if not remove(item) then return end
    if WEAPONS[item.kind] then
        shared.fight.arm(f, item.kind, item.uses)
        audio.play_once("sounds/grab.wav", {group = "effects"})
    elseif item.kind == "cash" then
        shared.game.add_score(f, 500)
        audio.play_once("sounds/cash.wav", {group = "effects"})
        shared.effects.word(f.x, 2.1, f.z, "+500", {1, 0.85, 0.2})
    else
        local gain = item.kind == "kit" and 70 or 35
        f.health = math.min(f.most, f.health + gain)
        audio.play_once("sounds/eat.wav", {group = "effects"})
        shared.effects.word(f.x, 2.1, f.z, "+" .. gain, {0.3, 1, 0.4})
    end
end

function items.update(dt)
    for _, item in ipairs({table.unpack(items.list)}) do
        item.age = item.age + dt
        if item.y > 0 then
            item.vy = item.vy - 12 * dt
            item.y = math.max(0, item.y + item.vy * dt)
        end
        local weapon = WEAPONS[item.kind]
        item.entity.transform.position = vec3(item.x, item.y + (weapon and 0.05 or 0.03 + 0.04 * math.sin(item.age * 4)), item.z)
        if not weapon then
            item.entity.transform.rotation = vec3(0, item.age * 80, 0)
            for _, f in ipairs(shared.fight.list) do
                local useful = item.kind == "cash" or f.health < f.most
                if f.team == "hero" and useful and item.age > 0.5 and f.state == "stand" and math.abs(item.x - f.x) < 0.6 and math.abs(item.z - f.z) < 0.45 then
                    items.take(f, item)
                    break
                end
            end
        end
    end
    -- Nobody walks through barrels.
    for _, solid in ipairs(solids) do
        for _, f in ipairs(shared.fight.list) do
            local dx, dz = f.x - solid.x, f.z - solid.z
            local gap = math.sqrt(dx * dx + dz * dz)
            if f.y < 0.5 and gap < 0.55 and gap > 0.01 then
                f.x, f.z = solid.x + dx / gap * 0.55, solid.z + dz / gap * 0.55
            end
        end
    end
    for i = #pieces, 1, -1 do
        local piece = pieces[i]
        piece.left = piece.left - dt
        if piece.left < 0 then
            piece.entity:destroy()
            table.remove(pieces, i)
        end
    end
end
