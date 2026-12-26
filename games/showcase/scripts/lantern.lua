-- A lantern that floats around the statues.

local on, strength = true, 3

function switch(value) on = value end

function update(dt)
    local angle = time.seconds * 0.7
    entity.transform.position = vec3(-12 + math.cos(angle) * 1.9, 1.75 + math.sin(angle * 2.3) * 0.25, -3.4 + math.sin(angle) * 1.0)
    strength = strength + ((on and 3 or 0) - strength) * math.min(1, dt * 6)
    -- A little flicker.
    entity.light.intensity = strength * (1 + 0.06 * math.sin(time.tick * 0.9) * math.sin(time.tick * 0.23))
    world.find(entity.name .. "_ball").mesh.visible = strength > 0.1
end
