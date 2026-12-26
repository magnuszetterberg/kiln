-- Neon lights only shine near the camera, which saves time, and some of them flicker.
function start()
    list = {}
    for i = 0, 60 do
        local light = world.find("glow_" .. i)
        if not light then break end
        table.insert(list, {light = light.light, x = light.transform.position.x, power = light.light.intensity, bad = i % 7 == 3})
    end
end

function update()
    local x = world.find("camera").transform.position.x
    for _, item in ipairs(list) do
        local power = math.abs(item.x - x) < 17 and item.power or 0
        if item.bad and math.random() < 0.06 then item.off = time.tick + math.random(2, 9) end
        if item.off and time.tick < item.off then power = power * 0.15 end
        item.light.intensity = power
    end
end
