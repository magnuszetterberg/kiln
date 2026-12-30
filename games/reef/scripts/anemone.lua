-- Pulls its arms in when the diver comes close, and spreads them again some time after.
CLOSE, FAR = 0.9, 1.7

function start()
    open, wait, last = 1, 0, -1
    settings = {}
    for name, value in pairs(entity.mesh.parameters) do settings[name] = value end
    middle = entity.transform.position + vec3(0, 0.25, 0)
    shared.open = shared.open or {}
    shared.open[entity.name] = 1
end

function update(dt)
    local gap = shared.eye and (shared.eye - middle):length() or 99
    -- The closer, the more of it closes. A slow diver sees it happen
    local wish = math.max(0, math.min(1, (gap - CLOSE) / (FAR - CLOSE)))
    if wish < open - 0.02 then
        open = math.max(wish, open - dt * 1.6)
        wait = 2.5
    else
        wait = math.max(0, wait - dt)
        if wait == 0 then open = math.min(wish, open + dt * 0.16) end
    end
    if math.abs(open - last) > 0.002 then
        last = open
        settings.open = open
        entity.mesh.parameters = settings
        shared.open[entity.name] = open
    end
end
