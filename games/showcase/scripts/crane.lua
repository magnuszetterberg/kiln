-- Swings the crane by itself until a visitor takes over, and then follows the sliders.

local HOOK, EYE = vec3(0, -0.11, 0.75), vec3(0, 0.29, 0) -- the ends of the rope, on the slide and on the ball
local REST = 80 -- degrees, beside the crates

function start()
    boom, slide, ball, rope = world.find("museum/boom"), world.find("museum/boom_slide"), world.find("museum/wrecker"), world.find("museum/rope")
    turn_slider, reach_slider = world.find("museum/crane_turn").slider, world.find("museum/crane_reach").slider
    by_hand = false
    rest()
end

function rest() clock = -4 end

function take_over() by_hand = true end

function update(dt)
    if not by_hand then
        clock = entity.parent:call("current") == "physics" and clock + dt or -4
        local swing = math.max(clock, 0)
        turn_slider.value = REST * math.cos(swing * 0.9)
        reach_slider.value = 0.25 * (1 + math.cos(swing * 0.5))
    end
    boom.joint.target, slide.joint.target = turn_slider.value, reach_slider.value
    local top, bottom = slide:to_world(HOOK), ball:to_world(EYE)
    rope.transform.position = (top + bottom) * 0.5
    rope.transform.scale = vec3(0.016, 0.016, (top - bottom):length())
    rope:look_at(top)
end

-- For the tests: how far the motors are from where they should be.
function errors()
    return math.abs(boom:joint_state().position - boom.joint.target), math.abs(slide:joint_state().position - slide.joint.target)
end
