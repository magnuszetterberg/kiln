-- A container ship that keeps passing below the bridge.
function update(dt)
    local place = entity.transform.position
    local x = place.x - 8.5 * dt
    if x < -2950 then x = 2950 end
    entity.transform.position = vec3(x, math.sin(time.seconds * 0.4) * 0.2, place.z)
end
