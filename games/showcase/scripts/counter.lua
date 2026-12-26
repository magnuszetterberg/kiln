-- Counts the things in the corner, and lights up when one comes in.

function start() flash = 0 end

function on_collision(other) flash = 1 end

function update(dt)
    local count = 0
    for _, other in ipairs(physics.overlap(entity.world_position, 0.8)) do
        -- Parts of the crane have joints, and only pass by.
        if other.rigid_body and other.rigid_body.type == "dynamic" and not other.joint then count = count + 1 end
    end
    flash = math.max(0, flash - dt * 2)
    local label = world.find(entity.name .. "_label")
    label.ui.visible = entity.parent:call("current") == "physics"
    label.text.value = count == 1 and "1 object" or count .. " objects"
    label.text.color = vec3(1, 1 - 0.5 * flash, 1 - 0.9 * flash)
end
