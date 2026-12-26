-- Guides visitors: moves the camera, and shows the text and the controls of each exhibit.

local EXHIBITS = {
    {name = "materials", title = "Materials", eye = vec3(-18.6, 1.75, 1.6), target = vec3(-18.6, 1.7, -4.2),
     about = "Every ball is the same mesh. Only its .material.json file is different: color, roughness, metal, images, and finish."},
    {name = "lights", title = "Lights", eye = vec3(-12.7, 1.7, 2.6), target = vec3(-12.7, 1.35, -3.6),
     about = "A window, a lamp, and a lantern shine on white plaster. Light also bounces from wall to wall."},
    {name = "glass", title = "Glass and holes", eye = vec3(-6.6, 1.8, 3.0), target = vec3(-6.6, 1.65, -3.0),
     about = "Glass bends what is behind it, and the holes in the metal let light and shadows through. The ghost and the drawing are shaders."},
    {name = "fighter", title = "Characters", eye = vec3(-0.5, 1.6, 1.6), target = vec3(-0.5, 1.35, -2.4),
     about = "One mesh with bones. Walking blends into running, and a blow makes sparks where the fist is."},
    {name = "physics", title = "Physics", eye = vec3(5.1, 3.0, 3.6), target = vec3(5.2, 0.9, -3.2),
     about = "Drag a crate or the ball of the crane with the mouse, and throw it. Shift pulls it closer, and F slows down time. The sensor on the right counts what lies in it."},
    {name = "particles", title = "Particles", eye = vec3(11.3, 1.8, 3.2), target = vec3(11.3, 1.7, -3.0),
     about = "Fire, smoke that light falls on, and leaves with a picture of their own. The GPU alone moves the swarm on the right."},
    {name = "sound", title = "Sound", eye = vec3(17.3, 1.6, 2.6), target = vec3(17.3, 1.2, -3.6),
     about = "The music comes from the stage. Walk to another exhibit, and it gets quieter on that side."},
    {name = "garden", title = "The garden", eye = vec3(-13, 3.4, 8.5), target = vec3(2, 0.0, 32),
     about = "A landscape from an image, 260 trees, a lake with waves, a flag, and a car that drives by itself. The hour changes the whole sky."},
}
local TOUR_SECONDS = 11
local ROW = 48 -- pixels from one exhibit to the next in the list

local function part(name) return entity:child(name) end

function start()
    here = shared.exhibit or 1
    eye, target = EXHIBITS[here].eye, EXHIBITS[here].target
    zoom, touring, arrived = 1, false, time.seconds
    local evening = world.find("evening") ~= nil
    part("moon").light.intensity = evening and 0.4 or 0
    part("evening").text.value = evening and "Day" or "Evening"
    -- The sky of the evening is an image, which stays as it is.
    part("hour").ui.visible, part("hour_text").ui.visible = not evening, not evening
    for i, exhibit in ipairs(EXHIBITS) do
        world.spawn("exhibit_" .. i, {prefab = "styles/button.prefab.json", parent = part("list"), text = {value = i .. "  " .. exhibit.title}})
    end
    world.find("exhibit_1").button.selected = true
    part("visitor").text.value = saved.get("visitor") or ""
    part("volume").slider.value = saved.get("volume") or audio.group_volume("music")
    audio.set_group_volume("music", part("volume").slider.value)
    greet()
    show(here)
end

function greet()
    local name = part("visitor").text.value
    local keys = input.connected(1) and "Shoulder buttons" or "Q and E"
    part("message").text.value = name == "" and keys .. ", or the list: another exhibit" or "Welcome, " .. name .. "!"
end

function show(number)
    here = (number - 1) % #EXHIBITS + 1
    shared.exhibit, zoom, arrived = here, 1, time.seconds
    local exhibit = EXHIBITS[here]
    part("title").text.value, part("about").text.value = exhibit.title, exhibit.about
    for i, other in ipairs(EXHIBITS) do
        part("controls_" .. other.name).ui.visible = i == here
        local row = world.find("exhibit_" .. i)
        row.ui.color = i == here and vec3(0.35, 0.19, 0.045) or vec3(0.045, 0.05, 0.06)
    end
    -- The current one stays in the middle of the list.
    part("list").scroll.offset = math.max(0, here - 2) * ROW
    part("map").ui.visible = exhibit.name == "garden"
    part("camera").compare.split = exhibit.name == "materials" and part("split").slider.value or 0
    if exhibit.name == "sound" and not audio.playing(part("music")) then part("music"):call("begin") end
end

function current() return EXHIBITS[here].name end

local function move_camera(dt)
    local exhibit = EXHIBITS[here]
    zoom = math.max(0.45, math.min(1.15, zoom - input.value("zoom") * 0.08))
    -- A slow swing keeps the picture alive.
    local swing = vec3(math.sin(time.seconds * 0.25) * 0.35, math.sin(time.seconds * 0.17) * 0.1, 0)
    local wanted = exhibit.target + (exhibit.eye - exhibit.target) * zoom + swing
    local look = exhibit.target
    if exhibit.name == "garden" then look = look + (part("car").world_position - look) * 0.6 end
    local share = 1 - math.exp(-dt * 2.6)
    eye, target = eye + (wanted - eye) * share, target + (look - target) * share
    local camera = part("camera")
    camera.transform.position = eye
    camera:look_at(target)
end

-- The tour does not walk through the rooms between two exhibits.
function cut_to(exhibit)
    eye, target = exhibit.eye, exhibit.target
    world.cut()
end

-- The picture and the music fade before the weather changes.
local function change_scene(dt)
    leaving = leaving + dt
    part("camera").camera.exposure = 0.6 - leaving * 14
    if leaving > 0.5 then
        world.load_scene(world.find("evening") and "scenes/main.scene.json" or "scenes/evening.scene.json")
    end
end

function update(dt)
    if leaving then change_scene(dt) end
    if not input.typing() then
        if input.pressed("next") then touring = false; show(here + 1) end
        if input.pressed("previous") then touring = false; show(here - 1) end
        if input.pressed("tour") then touring = not touring end
        if input.pressed("leave") then world.quit() end
    end
    if touring and time.seconds - arrived > TOUR_SECONDS then
        show(here + 1)
        cut_to(EXHIBITS[here])
    end
    time.scale = current() == "physics" and input.down("slow") and 0.2 or 1
    part("tour").text.value = touring and "Stop tour" or "Tour"
    move_camera(dt)
    if current() == "garden" then
        local state = part("car"):vehicle_state()
        part("speed").text.value = string.format("The car: %d km/h in gear %d", math.floor(state.speed * 3.6 + 0.5), state.gear)
        -- The image shows 160 meters.
        local place, map, dot = part("land"):to_local(part("car").world_position), part("map").ui, part("map_car").ui
        dot.x, dot.y = (place.x / 160 + 0.5) * map.width - 5, (place.z / 160 + 0.5) * map.height - 5
    end
end

function on_select() audio.play_once("sounds/click.wav", {volume = 0.15, pitch = 1.6, group = "effects"}) end

local function press(name)
    if name == "tour" then
        touring, arrived = not touring, time.seconds
    elseif name == "evening" then
        leaving = leaving or 0
        audio.stop(part("music"), 0.4)
    elseif name == "leave" then
        world.quit()
    elseif name == "stack" or name == "shake" then
        part("yard"):call(name)
        if name == "stack" then part("crane"):call("rest") end
    elseif name == "burst" then
        part("fountain"):emit(260)
        audio.play_once("sounds/whoosh.wav", {position = part("fountain").world_position, group = "effects"})
    elseif name == "pause" then
        part("music"):call("toggle_pause")
    elseif name:sub(1, 5) == "move_" then
        part("fighter"):call("move", name:sub(6))
    end
end

function on_click(button)
    audio.play_once("sounds/click.wav", {volume = 0.5, group = "effects"})
    local number = button.name:match("^exhibit_(%d+)$")
    if number then
        touring = false
        show(math.tointeger(tonumber(number)))
    else
        press(button.name:match("[^/]+$"))
    end
end

function on_change(element)
    local name = element.name:match("[^/]+$")
    if name == "turn" then
        part("shelf_light").transform.rotation = vec3(-22, -element.slider.value, 0)
    elseif name == "split" then
        part("camera").compare.split = element.slider.value
    elseif name == "use_window" then
        part("window").light.intensity = element.toggle.on and 7.5 or 0
        part("window_glass").mesh.visible = element.toggle.on
    elseif name == "use_spot" then
        part("spot").light.intensity = element.toggle.on and 64 or 0
    elseif name == "use_lantern" then
        part("lantern"):call("switch", element.toggle.on)
    elseif name == "pace" then
        part("fighter"):call("set_pace", element.slider.value)
    elseif name == "use_bat" then
        part("bat").mesh.visible = element.toggle.on
    elseif name == "crane_turn" or name == "crane_reach" then
        part("crane"):call("take_over")
    elseif name == "size" then
        part("ghost"):call("set_size", element.slider.value)
    elseif name == "missing" then
        part("ghost").mesh.parameters = {missing = element.slider.value * 0.9}
    elseif name == "use_drawing" then
        part("camera").film.shader = element.toggle.on and "shaders/drawing.glsl" or ""
    elseif name == "use_fire" then
        for _, flame in ipairs({"fire", "smoke", "embers"}) do part(flame).particles.emitting = element.toggle.on end
        part("fire_light").light.intensity = element.toggle.on and 9 or 0
    elseif name == "use_swarm" then
        part("swarm").swarm.count = element.toggle.on and 150000 or 0
    elseif name == "volume" then
        audio.set_group_volume("music", element.slider.value)
        saved.set("volume", element.slider.value)
    elseif name == "hour" then
        world.find("sky").atmosphere.time = element.slider.value
    elseif name == "pitch" then
        part("music").audio_source.pitch = element.slider.value
    end
end

function on_submit(element)
    saved.set("visitor", element.text.value)
    log("Signed the guest book: " .. element.text.value)
    greet()
end
