-- Gone in a blink when something comes close, and out again only after a while. Worms in tubes, and eels in the sand.
function start()
    open, wait, last = 1, 0, -1
    settings = {}
    for name, value in pairs(entity.mesh.parameters) do settings[name] = value end
    middle = entity.world_position
end

function update(dt)
    local gap = shared.eye and (shared.eye - middle):length() or 99
    if gap < 1.2 + 0.5 * entity.transform.scale.x then wait = 3 + 2 * math.random() end
    wait = math.max(0, wait - dt)
    if wait > 0 then open = math.max(0, open - dt * 7) else open = math.min(1, open + dt * 0.35) end
    if open ~= last then
        last = open
        settings.open = open
        entity.mesh.parameters = settings
    end
end
