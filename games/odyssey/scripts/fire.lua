-- Lets the light of a fire or a candle flicker. Waves that never repeat together look like a flame, and pure chance does not.
function start()
    full = entity.light.intensity
    own = entity.world_position.x * 7
end

function update()
    local t = time.seconds + own
    local wave = 0.5 * math.sin(t * 7.3) + 0.3 * math.sin(t * 12.7 + 1.3 * math.sin(t * 3.1)) + 0.2 * math.sin(t * 23.9)
    entity.light.intensity = full * (1 + 0.13 * wave + 0.07 * math.sin(t * 1.7))
end
