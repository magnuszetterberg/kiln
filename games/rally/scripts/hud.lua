-- Speed, time, pace notes, and progress.

local function set(name, value)
    local text = world.find(name).text
    if text.value ~= value then text.value = value end
end

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

local function show_note(slot, note)
    local box = world.find("note_" .. slot).ui
    box.visible = note ~= nil
    if not note then return end
    local picture = world.find("note_image_" .. slot).image
    local file = "images/" .. note.image .. ".png"
    if picture.source ~= file then picture.source = file end
    set("note_number_" .. slot, note.number)
    set("note_text_" .. slot, slot == 1 and note.extra:upper() or "")
    set("note_distance_" .. slot, string.format("%d m", math.floor(note.distance / 5) * 5))
end

function update()
    local car, game = shared.car, shared.game
    if not entity.ui.visible then return end
    set("speed", string.format("%d", math.floor(math.abs(car.speed) * 3.6 + 0.5)))
    set("gear", car.gear < 0 and "R" or car.gear == 0 and "N" or tostring(car.gear))
    needle = (needle or 0) + (car.rpm - (needle or 0)) * 0.35
    world.find("needle").image.rotation = -120 + math.min(needle, 9000) / 9000 * 240
    set("clock", clock(game.time))
    set("best", game.best and "BEST " .. clock(game.best) or game.name)
    set("message", game.message)
    set("message_note", game.note)
    world.find("message").text.color = game.message_color or vec3(1, 1, 1)
    local share = math.max(0, math.min(1, (car.along - game.from) / (game.to - game.from)))
    world.find("progress_dot").ui.y = -math.floor(share * 300)
    set("left", string.format("%.1f km", math.max(0, game.to - car.along) / 1000))
    for slot = 1, 3 do show_note(slot, shared.notes.upcoming[slot]) end
end
