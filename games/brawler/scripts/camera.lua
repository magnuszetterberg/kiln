-- Follows the place that the game chooses, and shakes with heavy hits.

local x, close = 24, 0

local function game_time() return time.tick / 60 end

function jump_to(value) x = value end

function update(dt)
    local game, effects = shared.game, shared.effects
    if game.state == "menu" then
        x = 15.6 + math.sin(game_time() * 0.25) * 0.6
        entity.transform.position = vec3(x, 1.75, 9.0)
        entity.transform.rotation = vec3(-2, math.sin(game_time() * 0.2) * 2, 0)
        return
    end
    x = game.camera_x
    world.find("rain").transform.position = vec3(x, 8.5, 1)
    close = close + ((game.state == "win" and 1 or 0) - close) * dt * 1.5
    local shake = effects.shaking
    entity.transform.position = vec3(x + (math.random() - 0.5) * shake, 2.55 - close * 0.7 + (math.random() - 0.5) * shake, 10.4 - close * 3.2)
    entity.transform.rotation = vec3(-3.9 + close * 2, 0, 0)
end
