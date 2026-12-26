-- The co-driver: reads the pace notes ahead of the car, and shows them.

local DISTANCES = {30, 40, 50, 60, 80, 100, 120, 150, 200, 250}

function start()
    queue, playing = {}, nil
    next_note = 1
    shared.notes = {upcoming = {}}
end

function begin(along)
    queue, playing = {}, nil
    next_note = 1
    for i, note in ipairs(shared.stage.notes) do
        if note[1] > along + 15 then
            next_note = i
            break
        end
    end
end

function say(line) table.insert(queue, "sounds/notes/" .. line .. ".wav") end

local function line_of(note)
    if note[3] == "" then return note[2] end
    return note[2] .. "_" .. note[3] .. (note[4] ~= "" and "_" .. note[4] or "")
end

local function read(note)
    say(line_of(note))
    local best
    for _, distance in ipairs(DISTANCES) do
        if note[5] >= distance * 0.93 then best = distance end
    end
    if best then say(tostring(best)) end
end

function update()
    if shared.game.paused then return end
    if (not playing or not audio.playing(playing)) and #queue > 0 then
        playing = table.remove(queue, 1)
        audio.play_once(playing, {group = "voice"})
    end
    local game, car, notes = shared.game, shared.car, shared.stage.notes
    local upcoming = {}
    if game.state == "race" or game.state == "countdown" then
        -- About four seconds ahead, and earlier when the words come quickly one after another.
        local ahead = math.max(45, car.speed * 3.9)
        local note = notes[next_note]
        if note and game.state == "race" and note[1] < game.to + 5 and note[1] - car.along < ahead and #queue < 3 then
            if note[1] - car.along > -5 then read(note) end
            next_note = next_note + 1
        end
        for i, item in ipairs(notes) do
            if item[1] > car.along - 6 and item[1] < game.to + 5 then
                table.insert(upcoming, {image = line_of({nil, item[2], item[3], ""}), extra = item[4],
                                        number = tonumber(item[2]) and item[2] or "", distance = math.max(0, item[1] - car.along)})
                if #upcoming == 3 then break end
            end
        end
    end
    shared.notes.upcoming = upcoming
end
