-- Shows the flight data.

local NAMES = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"}

local function set(name, value)
    local text = world.find(name).text
    if text.value ~= value then text.value = value end
end

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

local function show_target(place)
    local mark, label, pointer = world.find("target_mark").ui, world.find("target_text").ui, world.find("pointer").ui
    mark.visible, label.visible, pointer.visible = place ~= nil, place ~= nil, false
    if not place then return end
    world.find("target").transform.position = place
    local camera = world.find("camera")
    local seen = camera:to_local(place)
    set("target_text", string.format("%d m", math.floor((place - world.find("drone").world_position):length())))
    -- Point the way if the gate is outside of the picture.
    local half = math.tan(math.rad(camera.camera.fov / 2))
    local inside = seen.z < 0 and math.abs(seen.y / seen.z) < half * 0.9 and math.abs(seen.x / seen.z) < half * 1.6
    if not inside then
        mark.visible, label.visible, pointer.visible = false, false, true
        local angle = math.atan(seen.x, seen.y)
        pointer.x, pointer.y = math.sin(angle) * 270, -math.cos(angle) * 230
        world.find("pointer").image.rotation = math.deg(angle)
    end
end

function update()
    local drone, game = shared.drone, shared.game
    if not entity.ui.visible or not drone.heading then return end
    local body = world.find("drone")
    set("speed", string.format("%d", math.floor(drone.speed * 3.6 + 0.5)))
    set("height", string.format("%d", math.floor(body.world_position.y + 0.5)))
    set("climb", string.format("%+.1f M/S", drone.climb))
    set("heading", string.format("%03d %s", math.floor(drone.heading) % 360,
                                 NAMES[math.floor(drone.heading / 45 + 0.5) % 8 + 1]))
    -- Voltage sags while the motors pull hard.
    local volts = 13.6 + 3.2 * drone.battery - math.max(0, drone.thrust - 1) * 0.25
    set("battery", string.format("%.1fV  %d%%", volts, math.ceil(drone.battery * 100)))
    world.find("battery").text.color = drone.battery < 0.2 and vec3(1, 0.15, 0.05) or vec3(0.9, 0.95, 1)
    set("mode", body:call("is_acro") and "ACRO" or "EASY")

    local fpv = shared.camera.view == "fpv" and drone.state ~= "crashed"
    world.find("horizon").ui.visible, world.find("cross").ui.visible = fpv, fpv
    if fpv then
        world.find("horizon").image.rotation = math.deg(math.asin(math.max(-1, math.min(1, body:right().y))))
    end

    local racing = game.state == "race" or game.state == "countdown" or game.state == "finished"
    set("clock", racing and clock(game.time) or "")
    set("best", racing and game.best and "BEST " .. clock(game.best) or "")
    set("gates", racing and string.format("%d/%d", game.next - 1, game.count) or "")
    set("gates_note", racing and "GATES" or "")
    set("message", game.message)
    set("message_note", game.note)
    set("keys", "C view   M mode   R restart   ESC pause")
    show_target(world.find("game"):call("next_gate"))
end
