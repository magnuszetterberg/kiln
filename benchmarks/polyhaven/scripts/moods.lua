-- Buttons for the time of the day and the weather, which combine freely. The keys 1 to 3 and 4 to 6 do the
-- same, space walks, and H hides the buttons.

local seconds = 2.5
local time_of_day, weather, passed = 1, 1, seconds
local changing = {}

local function mark(group, count, chosen)
    for number = 1, count do
        local button = world.find(group .. "_" .. number)
        local on = number == chosen
        button.ui.color = on and vec3(0.75, 0.42, 0.08) or vec3(0.02, 0.022, 0.03)
        button.button.hover_color = on and vec3(0.85, 0.5, 0.12) or vec3(0.12, 0.13, 0.16)
    end
end

local function show(new_time, new_weather)
    mark("time", 3, new_time)
    mark("weather", 3, new_weather)
    if new_time == time_of_day and new_weather == weather then return end
    time_of_day, weather, passed, changing = new_time, new_weather, 0, {}
    for _, value in ipairs(shared.moods[time_of_day][weather]) do
        local thing = world.find(value[1])
        table.insert(changing, {thing = thing, component = value[2], field = value[3], from = thing[value[2]][value[3]], to = value[4]})
    end
end

local function walk()
    shared.walking = not shared.walking
    mark("camera", 1, shared.walking and 1 or 0)
    world.find("camera_1").text.value = shared.walking and "Stop" or "Walk"
end

function start() mark("time", 3, 1) mark("weather", 3, 1) end

function on_click(button)
    local group, number = button.name:match("(%a+)_(%d)")
    if group == "time" then show(tonumber(number), weather) end
    if group == "weather" then show(time_of_day, tonumber(number)) end
    if group == "camera" then walk() end
end

function update(dt)
    for number = 1, 3 do
        if input.pressed(tostring(number)) then show(number, weather) end
        if input.pressed(tostring(number + 3)) then show(time_of_day, number) end
    end
    if input.pressed("space") then walk() end
    if input.pressed("h") then entity.ui.visible = not entity.ui.visible end

    if passed >= seconds then return end
    local before = passed / seconds
    passed = math.min(passed + dt, seconds)
    local t = passed / seconds
    local share = t * t * (3 - 2 * t)
    for _, change in ipairs(changing) do
        local part = change.thing[change.component]
        if type(change.to) == "string" then
            -- Materials cannot fade, so they change halfway.
            if before < 0.5 and t >= 0.5 then part[change.field] = change.to end
        elseif change.field == "count" then
            part.count = math.floor(change.from + (change.to - change.from) * share)
        else
            part[change.field] = change.from + (change.to - change.from) * share
        end
    end
end
