-- Sounds like wood when it hits something.

function on_collision(other, point, speed)
    if speed > 1.2 then
        audio.play_once("sounds/clang.wav", {position = point, volume = math.min(0.5, speed * 0.06), pitch = 0.45 + math.random() * 0.1, group = "effects"})
    end
end
