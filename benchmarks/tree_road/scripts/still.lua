-- For switches.py: the camera stands still, and the distances where trees change grow by half, from second 1 to 4.
function start()
    tick, all = 0, {}
    for _, maker in ipairs({"sculta", "treegen"}) do
        for _, side in ipairs({"left", "right"}) do
            for _, kind in ipairs({"spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b"}) do
                for _, last in ipairs({"_close", "_close_leaf", "_near", "_near_leaf", "_mid", "_mid_leaf", "_far"}) do
                    local one = world.find(side .. "_" .. maker .. "_" .. kind .. last)
                    if one then table.insert(all, {one, one.mesh.min_distance, one.mesh.max_distance}) end
                end
            end
        end
    end
    entity.transform.position = PLACE
    entity:look_at(AIM)
end

function update(dt)
    tick = tick + 1
    local grow = 1 + 0.5 * math.max(0, math.min(1, (tick - 60) / 180))
    for _, one in ipairs(all) do
        one[1].mesh.min_distance = one[2] * grow
        one[1].mesh.max_distance = one[3] * grow
    end
end
