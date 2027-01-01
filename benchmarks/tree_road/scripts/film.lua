-- Shows the flight that film.py has calculated. The words say what the next tree is made of at each moment.
local KINDS = {"spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b"}
-- Must match make.py
local CLOSE, NEAR, FAR = 12, 32, 110

local function mark(amount)
    for _, kind in ipairs(KINDS) do
        world.find("left_sculta_" .. kind .. "_far").mesh.parameters = {marked = amount}
        world.find("right_treegen_" .. kind .. "_far").mesh.parameters = {marked = amount}
    end
end

function start()
    tick, orange = 0, 0
    words = world.find("words")
    update(0)
end

function update(dt)
    tick = math.min(tick + 1, #WAY)
    local row = WAY[tick]
    local place = vec3(row[1], row[2], row[3])
    entity.transform.position = place
    entity:look_at(vec3(row[4], row[5], row[6]))
    local now = tick / 60
    local amount = math.max(0, math.min(1, (now - MARKED[1]) * 2, (MARKED[2] - now) * 2))
    if amount ~= orange then
        orange = amount
        mark(orange)
    end
    local tree = TREES[row[7]]
    local away = (place - vec3(tree.x, tree.y, tree.z)):length()
    local fine = tree.name:sub(1, 7) == "TreeGen"
    local what = away > FAR and "billboard" or away > NEAR and "simple mesh" or fine and away > CLOSE and "detailed mesh" or "full mesh"
    words.text.opacity = 1
    words.text.value = orange > 0 and "Everything orange is a billboard" or string.format("%s    %.0f m to the trunk    %s", tree.name, away, what)
end
