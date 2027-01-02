-- The film is one shot, so the camera must never jump, leave the ground, or go through a wall.
local EVERY = 0.25 -- seconds between the places that are checked
local MOST_TURNED = 60 -- degrees that the camera turns in a second

local function at(t)
    world.find("camera"):call("go", t)
    step(1)
    local p = shared.place
    return vec3(p[1], p[2], p[3])
end

local function chapter(name)
    for i, c in ipairs(shared.chapters) do
        if c.name == name then return shared.begin[i], shared.begin[i + 1], i end
    end
    error("there is no chapter " .. name)
end

local function along(name, check)
    local from, to = chapter(name)
    local before
    for t = from + 0.05, to - 0.05, EVERY do
        local p = at(t)
        check(p, before, name .. " at " .. string.format("%.1f s", t))
        before = p
    end
end

function test_it_takes_at_most_eight_minutes()
    step(1)
    log(string.format("%d:%02d", shared.long // 60, math.floor(shared.long % 60)))
    expect(shared.long <= 480, "longer than 8 minutes")
end

function test_feet_stay_on_the_ground()
    step(1)
    for _, name in ipairs({"The telescope", "The woods", "Into the car", "To the house", "The house"}) do
        along(name, function(p, before, where)
            -- Feet stand beside a gap between boards, and the porch of the house has lost one
            local hit
            for _, off in ipairs({vec3(0, 0, 0), vec3(-0.2, 0, 0), vec3(0.2, 0, 0), vec3(0, 0, -0.2), vec3(0, 0, 0.2)}) do
                local one = physics.raycast(p + off, vec3(0, -1, 0), 30)
                if one and (not hit or p.y - hit.point.y >= 2 and one.point.y > hit.point.y) then hit = one end
            end
            expect(hit, "nothing below the camera in " .. where)
            if name == "The woods" or name == "The house" then
                local high = p.y - hit.point.y
                expect(high > 1.3 and high < 2.0, string.format("%.2f m above the ground in %s", high, where))
            end
            expect(not before or (p - before):length() / EVERY < 3.5, "too fast in " .. where)
        end)
    end
end

function test_it_goes_through_doors_and_not_through_walls()
    step(1)
    for _, name in ipairs({"The telescope", "To the house", "The house", "Down to the base", "The moon base", "Home"}) do
        along(name, function(p, before, where)
            if before and p.y < 200 and (p - before):length() > 0.01 then
                local hit = physics.raycast(before, (p - before):normalized(), (p - before):length() + 0.15)
                expect(not hit, "runs into " .. (hit and hit.entity.name or "") .. " in " .. where)
            end
        end)
    end
end

function test_the_swim_is_under_water_and_above_the_ground()
    step(1)
    local from, to = chapter("Under water")
    for t = from + 0.1, to - 3, EVERY do
        local p = at(t)
        local hit = physics.raycast(p, vec3(0, -1, 0), 30)
        expect(hit and p.y - hit.point.y > 0.5, "too close to the ground at " .. t)
        expect(p.y < shared.level - 0.3, "out of the water at " .. t)
    end
end

function test_the_sun_rises_during_the_drive()
    step(1)
    local from, to = chapter("The drive")
    at(from)
    expect(world.find("sky").atmosphere.time < 3.2, "it is not night at the start of the drive")
    at(to)
    expect(math.abs(world.find("sky").atmosphere.time - 6.3) < 0.05, "the sun is not low at the end of the drive")
    at(chapter("To the house"))
    expect(math.abs(world.find("sky").atmosphere.time - 8.6) < 0.05, "the sun is not above the trees when the camera leaves the lake")
end

function test_chapters_join_without_a_jump()
    step(1)
    for i = 2, #shared.chapters do
        if shared.chapters[i].name ~= "Down to the base" then
            local a, b = at(shared.begin[i] - 0.02), at(shared.begin[i] + 0.02)
            local far = math.max(0.4, 0.06 * math.abs(a.y))
            expect((a - b):length() < far, string.format("jumps %.2f m into %s", (a - b):length(), shared.chapters[i].name))
        end
    end
end

-- A head that turns faster than this looks like a cut. Keys that jump to a chapter are the only thing that may do that
function test_the_camera_pans_and_never_snaps()
    step(1)
    local camera, wide, fastest, where, before, seen, through = world.find("camera"), 0.1, {}, {}, nil, nil, nil
    for t = 0, shared.long, wide do
        at(t)
        local r = camera.transform.rotation
        local pitch, yaw = math.rad(r.x), math.rad(r.y)
        local look = vec3(-math.sin(yaw) * math.cos(pitch), math.sin(pitch), -math.cos(yaw) * math.cos(pitch))
        local i = 1
        while i < #shared.chapters and t >= shared.begin[i + 1] do i = i + 1 end
        local name = shared.chapters[i].name
        -- It is dark when the eye comes to a telescope and leaves it. Through one, a small turn is a long way, and the circle stays
        local change = name == "Down to the base" and seen ~= name or shared.lens ~= through
        if before and not change then
            local turned = math.deg(math.acos(math.max(-1, math.min(1, look:dot(before))))) / wide
            if turned > (fastest[name] or 0) then fastest[name], where[name] = turned, t end
        end
        before, seen, through = look, name, shared.lens
    end
    for _, c in ipairs(shared.chapters) do
        log(string.format("%s: at most %.0f degrees a second, at %.1f s", c.name, fastest[c.name], where[c.name]))
    end
    for _, c in ipairs(shared.chapters) do
        expect(fastest[c.name] < MOST_TURNED, string.format("%.0f degrees a second in %s at %.1f s", fastest[c.name], c.name, where[c.name]))
    end
end

function test_the_pilot_stays_in_the_ship()
    step(1)
    local from = chapter("Back over the forest")
    local _, to = chapter("Down to the base")
    for t = from + 0.1, to - 0.1, 0.5 do
        at(t)
        local seat = world.find("ship"):to_local(world.find("camera").world_position)
        local s = shared.ship_seat
        expect((seat - vec3(s[1], s[2], s[3])):length() < 0.3, string.format("the ship is %.1f m away at %.1f s", (seat - vec3(s[1], s[2], s[3])):length(), t))
    end
end

function test_keys_lead_to_every_chapter()
    step(1)
    for i = 2, #shared.chapters do
        tap("right")
        step(1)
        expect(shared.chapter == i, "right did not lead to chapter " .. i)
    end
    tap("r")
    step(1)
    expect(shared.chapter == 1, "R did not start again")
    tap("space")
    step(1)
    local t = shared.time
    step(30)
    expect(shared.time == t, "space did not pause")
end

function test_it_closes_ten_seconds_after_the_end()
    step(1)
    at(shared.long - 0.5)
    step(20)
    expect(not shared.closes, "it wants to close before the end")
    step(60 * 5)
    expect(shared.closes and shared.closes > 4 and shared.closes < 6, "it does not count down")
    tap("r")
    step(2)
    expect(not shared.closes and shared.chapter == 1, "R does not stop it from closing")
end

function test_one_hears_something_everywhere_and_nothing_after_the_end()
    step(1)
    local function loudest(t)
        at(t)
        step(60)
        local most = 0
        for _, name in ipairs({"meadow", "ship_cabin", "ship_engine", "ship_lift", "ship_air", "space_music", "base_air"}) do
            most = math.max(most, world.find("sound_" .. name).audio_source.volume)
        end
        return most
    end
    for _, name in ipairs({"The ship", "Back over the forest", "Up into space", "The space station", "To the moon", "Down to the base", "The moon base"}) do
        local from, to = chapter(name)
        for _, u in ipairs({0.25, 0.5, 0.75}) do
            expect(loudest(from + (to - from) * u) > 0.1, string.format("it is silent in %s at %.2f", name, u))
        end
    end
    expect(loudest(shared.long) < 0.02, "a sound goes on after the end")
end

-- Through the telescope, one sees the base from the Earth, and at the end the cabin from the moon
function test_both_telescopes_show_what_is_at_the_other_end()
    step(1)
    local camera, from = world.find("camera"), chapter("The telescope")
    local function sees(name)
        local r, p = camera.transform.rotation, camera.world_position
        local pitch, yaw = math.rad(r.x), math.rad(r.y)
        local look = vec3(-math.sin(yaw) * math.cos(pitch), math.sin(pitch), -math.cos(yaw) * math.cos(pitch))
        local to = world.find(name).world_position - p
        return math.deg(math.acos(math.min(1, look:dot(to:normalized())))) < 0.5 * camera.camera.fov, to:length()
    end
    local on, off = from + shared.eye.moon_on * (shared.begin[2] - from), from + shared.eye.moon_off * (shared.begin[2] - from)
    at(on - 1)
    expect(not shared.lens and world.find("sky"), "it looks through the telescope too early")
    at(off - 1)
    step(5)
    expect(shared.lens == "moon", "nobody looks at the moon")
    for _, name in ipairs({"aliens/alien_1", "aliens/alien_3"}) do
        local seen, far = sees(name)
        expect(seen and far < 250, string.format("%s is not in the lens, or %.0f m away", name, far))
    end
    at(off + 1.5)
    expect(not shared.lens and world.find("sky") and not world.find("aliens"), "the moon is still there after the look")
    at(shared.long - 3)
    step(5)
    expect(shared.lens == "earth" and world.find("woods_near"), "the woods are not there at the end")
    for _, name in ipairs({"cottage", "telescope"}) do
        local seen, far = sees(name)
        expect(seen and far < 150, string.format("%s is not in the lens, or %.0f m away", name, far))
    end
    tap("r")
    step(3)
    expect(shared.chapter == 1 and not shared.lens, "R does not lead back from the lens")
end

function test_the_first_alien_films_the_one_that_dances()
    step(1)
    local on = shared.eye.moon_on * shared.begin[2]
    local lens, dancer = "aliens/alien_recorder", "aliens/alien_2_pelvis"
    local function to_dancer()
        local way = world.find(lens):to_local(world.find(dancer).world_position)
        return -way.z / way:length()
    end
    local lowest = {}
    for name, s in pairs({robot = {10, 13.2}, twerk = {14.8, 17.5}}) do
        lowest[name] = 9
        local first, moved = nil, 0
        for t = on + s[1], on + s[2], 0.1 do
            at(t)
            step(1)
            expect(to_dancer() > 0.9, string.format("the camera looks past the dancer at %.1f s", t))
            local arm, body = world.find("aliens/alien_2_forearm_left").world_position, world.find(dancer)
            lowest[name] = math.min(lowest[name], body.transform.position.y)
            local place = arm + vec3(0, body.transform.position.y, 0)
            first = first or place
            moved = math.max(moved, (place - first):length())
        end
        expect(moved > 0.1, "nobody dances the " .. name)
    end
    expect(lowest.robot > 1.0 and lowest.twerk < 0.75, "the two dances look the same")
end

function test_the_hips_go_up_and_down_and_the_shoulders_do_not()
    step(1)
    local on = shared.eye.moon_on * shared.begin[2]
    local low, high = {}, {}
    for t = on + 14.5, on + 16.4, 0.05 do
        at(t)
        step(1)
        for _, name in ipairs({"pelvis", "head", "foot_left", "foot_right"}) do
            local y = world.find("aliens/alien_2_" .. name).transform.position.y
            low[name], high[name] = math.min(low[name] or 9, y), math.max(high[name] or -9, y)
        end
    end
    local hips, head = high.pelvis - low.pelvis, high.head - low.head
    expect(hips > 0.14 and head < 0.75 * hips, string.format("the hips move %.2f m, and the head %.2f m", hips, head))
    expect(high.foot_left - low.foot_left < 0.01 and high.foot_right - low.foot_right < 0.01, "the feet do not stay on the ground")
end

function test_nothing_goes_black_on_the_way_into_a_telescope()
    step(1)
    for mark, name in pairs({moon_on = "telescope_eye", earth_on = "base_telescope_eye", moon_off = "telescope_eye"}) do
        local now = (mark == "earth_on" and shared.begin[#shared.begin - 1] or 0)
        local long = (mark == "earth_on" and shared.long or shared.begin[2]) - now
        at(now + shared.eye[mark] * long + (mark == "moon_off" and 0.05 or -0.05))
        local glass = world.find(name)
        expect(not shared.lens and glass and glass.mesh.parameters.bright > 0, "there is no picture in the glass at " .. mark)
        -- It fills the view exactly as the telescope does one moment later
        local eye = world.find("camera") or entity
        expect(glass:to_local(eye.world_position):length() * 0.068 < 0.075, "the eye is not at the glass at " .. mark)
    end
end

function test_words_only_show_after_f1()
    step(1)
    local function shown()
        local all = ""
        for _, name in ipairs({"title", "clock", "keys"}) do all = all .. world.find(name).text.value end
        return all
    end
    at(60)
    expect(shown() == "", "there are words before somebody asks for them")
    press("f1")
    step(1)
    release("f1")
    step(1)
    expect(shown():find("The woods") and shown():find("F1"), "F1 does not show the chapter and the keys")
    press("f1")
    step(1)
    release("f1")
    expect(shown() == "", "F1 does not take the words away")
end

function test_somebody_says_something_and_leaves_five_seconds_later()
    step(1)
    local off = shared.eye.moon_off * shared.begin[2]
    local text = world.find("subtitle").text
    at(off - 5.2)
    expect(text.value == "", "it is said too early")
    at(off - 4)
    expect(text.value == "...wtf" and text.opacity > 0.9 and shared.lens == "moon", "nobody says it")
    at(off - 0.1)
    expect(text.value == "" and shared.lens == "moon", "the eye leaves too early")
    at(off + 0.1)
    expect(not shared.lens, "the eye does not leave after five seconds")
end

function test_what_they_filmed_with_stays_and_they_come_to_visit()
    step(1)
    at(chapter("The moon base") + 20)
    expect(not world.find("aliens") and not world.find("visitors"), "somebody is still outside of the window")
    expect(world.find("alien_probe") and world.find("alien_left_recorder_case").mesh.visible, "their lamp or their camera is gone")
    local from = shared.long - 9
    local before
    for t = from, shared.long - 2, 1 do
        at(t)
        step(1)
        local first, last = world.find("visitors/alien_1").world_position, world.find("visitors/alien_3").world_position
        local door = world.find("telescope").world_position
        local left = (first - door):length()
        expect(not before or left < before - 0.5, string.format("they do not come closer at %.1f s", t))
        expect((first - last):length() > 2 and (first - last):length() < 4, "they do not walk behind each other")
        before = left
    end
    expect(before < 3, string.format("%.1f m from the telescope, the film is over", before))
    at(shared.eye.moon_on * shared.begin[2] + 12)
    expect(not world.find("alien_left_recorder_case").mesh.visible, "there are two cameras while they dance")
end

function test_plants_of_the_base_are_inside()
    step(1)
    local count = 0
    for i = 0, 7 do
        local tree = world.find("base_tree_" .. i)
        local p = tree.transform.position
        expect(p.x > -37 and p.x < -26.2 and math.abs(p.z) < 7, "tree " .. i .. " stands outside of the room")
        count = count + 1
    end
    expect(count == 8 and not world.find("base_pachira_aquatica_01_0"), "there are other trees")
end
