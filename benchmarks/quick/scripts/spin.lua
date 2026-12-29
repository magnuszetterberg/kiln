-- Turns without end, so that the shadow maps have to be drawn again in every frame.

function update(dt)
    entity.transform.rotation = vec3(0, time.seconds * 40, 0)
end
