local function part(name) return world.find("museum/" .. name) end

local function visit(title)
    for _ = 1, 8 do
        if part("title").text.value == title then return end
        tap("e")
    end
    error("there is no exhibit " .. title)
end

local function crates()
    local list = {}
    for i = 1, 60 do
        local crate = world.find("crate_" .. i)
        if crate then table.insert(list, crate) end
    end
    return list
end

function test_keys_and_list_lead_to_every_exhibit()
    step(2)
    local seen = {}
    for _ = 1, 8 do
        seen[part("title").text.value] = true
        tap("e")
    end
    local count = 0
    for _ in pairs(seen) do count = count + 1 end
    expect(count == 8, "exhibits seen: " .. count)
    tap("q")
    expect(part("title").text.value == "The garden", part("title").text.value)
    click("exhibit_5")
    expect(part("title").text.value == "Physics", part("title").text.value)
    step(240)
    expect((part("camera").world_position - vec3(5.1, 3, 3.6)):length() < 0.6, "the camera is not there")
end

function test_tour_goes_on_by_itself()
    click("museum/tour")
    step(60 * 12)
    expect(part("title").text.value == "Lights", part("title").text.value)
    -- It cuts to the next one, so the camera is already there.
    expect((part("camera").world_position - vec3(-12.7, 1.7, 2.6)):length() < 0.6, "the camera is not there")
    click("museum/tour")
    step(60 * 12)
    expect(part("title").text.value == "Lights", "the tour did not stop")
end

function test_the_garden_and_the_radio_change_the_sound()
    visit("Sound")
    step(2)
    expect(part("hall_effect").audio_effect.reverb > 0, "the museum does not answer")
    expect(part("music_effect").audio_effect.low_pass == 20000)
    click("museum/use_radio")
    step(2)
    expect(part("music_effect").audio_effect.high_pass > 0, "the music does not come from a radio")
    visit("The garden")
    step(2)
    expect(part("hall_effect").audio_effect.reverb == 0, "the garden answers")
    expect(part("music_effect").audio_effect.low_pass == 500, "the walls do nothing")
end

function test_switches_change_the_lights()
    visit("Lights")
    click("museum/use_window")
    expect(part("window").light.intensity == 0)
    expect(not part("window_glass").mesh.visible)
    click("museum/use_lantern")
    step(60)
    expect(part("lantern").light.intensity < 0.05)
    click("museum/use_window")
    expect(part("window").light.intensity > 0)
end

function test_the_swarm_can_be_switched_off()
    visit("Particles")
    expect(part("swarm").swarm.count > 100000)
    click("museum/use_swarm")
    expect(part("swarm").swarm.count == 0)
end

function test_shaders_follow_the_controls()
    visit("Glass and holes")
    click("museum/use_drawing")
    expect(part("camera").film.shader == "shaders/drawing.glsl", part("camera").film.shader)
    click("museum/use_drawing")
    expect(part("camera").film.shader == "", part("camera").film.shader)
    click("museum/missing")
    press("right")
    step(60)
    release("right")
    expect(part("ghost").mesh.parameters.missing > 0.2, "the ghost is still complete")
end

function test_fighter_moves()
    visit("Characters")
    click("museum/move_jab")
    step(3)
    expect(part("fighter").animator.animation:find("jab"), part("fighter").animator.animation)
    step(90)
    expect(part("fighter").animator.animation:find("idle"), "still in " .. part("fighter").animator.animation)
    click("museum/pace")
    press("right")
    step(120)
    release("right")
    expect(part("pace").slider.value == 2, tostring(part("pace").slider.value))
    expect(part("fighter").animator.blend_animation:find("run"))
    expect(part("fighter").animator.blend == 1)
end

function test_time_slows_down()
    visit("Physics")
    press("f")
    step(2)
    local before = time.seconds
    step(60)
    expect(math.abs(time.seconds - before - 0.2) < 0.01, tostring(time.seconds - before))
    release("f")
    step(2)
    before = time.seconds
    step(60)
    expect(math.abs(time.seconds - before - 1) < 0.01, tostring(time.seconds - before))
end

function test_mouse_drags_a_crate()
    visit("Physics")
    step(300)
    local crate = crates()[6]
    -- The top one. Look for it on the screen, as a visitor would.
    local x, y
    for try_y = 100, 500, 20 do
        for try_x = 420, 1100, 20 do
            move_mouse(try_x, try_y)
            local hit = physics.raycast(input.mouse_ray())
            if not x and hit and hit.entity == crate then x, y = try_x + 10, try_y + 10 end
        end
    end
    expect(x, "the top crate cannot be seen")
    local before = crate.world_position
    move_mouse(x, y)
    press("mouse_left")
    step(2)
    expect(crate.light, "it does not glow while it is held")
    for i = 1, 40 do
        move_mouse(x + i * 4, y - i * 2)
        step()
    end
    expect(crate.world_position.x > before.x + 0.5, "it moved by " .. crate.world_position.x - before.x)
    expect(crate.world_position.y > before.y + 0.1, "it was not lifted")
    -- It may land on the stack again, so compare with where the mouse held it.
    local held = crate.world_position
    release("mouse_left")
    step(180)
    expect(not crate.light)
    expect(crate.world_position.y < held.y - 0.1, "it did not fall")

    click("museum/stack")
    step(5)
    expect(#crates() == 6, "crates: " .. #crates())
    expect(crates()[1] ~= crate and not crate.alive)
end

function test_the_crane_knocks_the_crates_over()
    visit("Physics")
    step(180)
    local before = {}
    for i, crate in ipairs(crates()) do before[i] = crate.world_position end
    step(600)
    local moved = 0
    for i, crate in ipairs(crates()) do
        if (crate.world_position - before[i]):length() > 0.3 then moved = moved + 1 end
    end
    expect(moved >= 2, "moved crates: " .. moved)
    -- Then the visitor takes over.
    local crane = part("crane")
    part("crane_turn").slider.value = -40
    part("crane_reach").slider.value = 0.8
    crane:call("take_over")
    step(300)
    local turn, reach = crane:call("errors")
    expect(turn < 1 and reach < 0.02, turn .. " degrees, " .. reach .. " meters")
    expect((part("wrecker").world_position - part("boom_slide").world_position):length() < 2.2)
end

function test_sensor_counts()
    visit("Physics")
    step(200)
    local first = crates()[1]
    for i = 1, 9 do
        local thing = world.find("crate_" .. i) or world.find("marble_" .. i)
        if thing ~= first then thing:destroy() end
    end
    step(2)
    expect(part("counter_label").text.value == "0 objects", part("counter_label").text.value)
    first.transform.position = vec3(7.7, 1.2, -3)
    first:set_velocity(vec3(0, 0, 0))
    step(60)
    expect(part("counter_label").text.value == "1 object", part("counter_label").text.value)
end

function test_a_line_divides_the_shelf()
    local compare = part("camera").compare
    expect(compare.split == 0)
    click("museum/split")
    tap("right", 10)
    expect(compare.split > 0.3, "the line is at " .. compare.split)
    visit("Lights")
    expect(compare.split == 0, "the line is still there")
    visit("Materials")
    expect(compare.split > 0.3)
end

function test_music_pauses()
    visit("Sound")
    step(5)
    expect(audio.playing(part("music")))
    click("museum/pause")
    step(2)
    expect(not audio.playing(part("music")))
    expect(part("pause").text.value == "Play")
    click("museum/pause")
    step(2)
    expect(audio.playing(part("music")))
    -- Two steps of 0.05 to the left.
    click("museum/volume")
    tap("left", 2)
    expect(math.abs(audio.group_volume("music") - 0.6) < 0.001, "volume " .. audio.group_volume("music"))
    expect(saved.get("volume") == part("volume").slider.value)
end

function test_guest_book_and_evening()
    visit("The garden")
    click("museum/visitor")
    type_text("Eve")
    expect(input.typing())
    expect(part("title").text.value == "The garden", "a letter in the name was taken for a key")
    tap("enter")
    expect(part("message").text.value == "Welcome, Eve!", part("message").text.value)
    click("museum/evening")
    step(40)
    expect(world.find("evening"), "it is still day")
    expect(part("moon").light.intensity > 0)
    expect(part("title").text.value == "The garden")
    expect(part("message").text.value == "Welcome, Eve!")
    click("museum/evening")
    step(40)
    expect(not world.find("evening"))
end

function test_the_hour_changes_the_sky()
    visit("The garden")
    local sky = world.find("sky")
    local before = sky.atmosphere.time
    click("museum/hour")
    tap("right", 5)
    expect(sky.atmosphere.time > before + 0.5, "it is " .. sky.atmosphere.time)
    expect(sky.atmosphere.time == part("hour").slider.value)
end

function test_car_drives_laps()
    local laps, last, angle = 0, nil, 0
    for _ = 1, 60 * 40 do
        step()
        local place = part("car").world_position - vec3(0, 0, 32)
        expect(place.y > -0.5 and place.y < 2, "the car is at height " .. place.y)
        expect(math.abs(vec3(place.x, 0, place.z):length() - 21) < 5, "the car left the road")
        angle = math.atan(place.z, place.x)
        if last and last < 0 and angle >= 0 or last and last > 2 and angle < -2 then laps = laps + 0.5 end
        last = angle
    end
    expect(laps >= 1.5, "laps: " .. laps)
end
