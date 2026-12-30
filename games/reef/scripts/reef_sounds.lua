-- Now and then, a fish grunts somewhere near.
function start() wait = 4 end

function update(dt)
    wait = wait - dt
    if wait > 0 or not shared.eye then return end
    wait = 3 + 8 * math.random()
    local a, r = math.random() * 6.283, 1.5 + 4 * math.random()
    audio.play_once("sounds/fish_" .. math.random(3) .. ".ogg", {volume = 0.10 + 0.14 * math.random(), pitch = 0.8 + 0.4 * math.random(), group = "reef",
        position = shared.eye + vec3(r * math.cos(a), -1, r * math.sin(a)), min_distance = 2, max_distance = 14, doppler = 0})
end
