-- All numbers of the fight: moves, and who has which strengths.
-- Times are in seconds and must match the animations of tools/make_animations.py.

shared.moves = {
    jab =      {length = 0.27, hits = {0.10}, reach = 1.20, damage = 6,  stun = 0.36, push = 0.9, sound = "punch"},
    cross =    {length = 0.32, hits = {0.13}, reach = 1.25, damage = 8,  stun = 0.42, push = 1.1, lunge = 1.6, sound = "punch"},
    upper =    {length = 0.48, hits = {0.18}, reach = 1.20, damage = 15, down = {3.6, 5.2}, lunge = 2.4, sound = "heavy", word = true},
    kick =     {length = 0.46, hits = {0.17}, reach = 1.45, damage = 11, stun = 0.46, push = 3.2, sound = "kick"},
    finish =   {animation = "kick", length = 0.46, hits = {0.17}, reach = 1.45, damage = 17, down = {6.2, 3.4}, lunge = 1.6, sound = "heavy", word = true},
    jumpkick = {length = 0.30, reach = 1.25, damage = 13, down = {5.0, 3.0}, sound = "heavy", word = true},
    dash =     {animation = "jumpkick", length = 0.42, hits = {0.12}, reach = 1.5, damage = 13, down = {5.5, 3.0}, sound = "heavy", lunge = 6.5},
    spin =     {length = 0.62, hits = {0.10, 0.38}, reach = 1.65, damage = 12, down = {4.6, 4.0}, around = true, sound = "heavy", safe = true, word = true},
    swing =    {length = 0.44, hits = {0.20}, reach = 1.85, damage = 19, down = {5.2, 3.6}, sound = "clang", word = true},
    stab =     {animation = "cross", length = 0.36, hits = {0.14}, reach = 1.45, damage = 15, stun = 0.5, push = 1.6, sound = "knife"},
    slam =     {length = 0.95, hits = {0.60}, reach = 2.1, damage = 22, down = {4.0, 4.4}, around = true, sound = "slam", quake = true},
    knee =     {length = 0.36, hits = {0.14}, reach = 1.2, damage = 9, sound = "kick"},
}

shared.kinds = {
    rico = {title = "RICO", health = 100, speed = 2.7, power = 1.10, color = {0.15, 0.45, 1}},
    maya = {title = "MAYA", health = 92, speed = 3.1, power = 1.0, color = {1, 0.25, 0.15}},
    -- Attacks list what a gang member may do, most likely first.
    spike = {title = "SPIKE", health = 40, speed = 1.9, power = 0.75, score = 200, attacks = {{"jab", "cross"}, {"jab"}, {"kick"}}},
    vex = {title = "VEX", health = 48, speed = 2.6, power = 0.80, score = 300, attacks = {{"kick"}, {"stab"}, {"dash"}}},
    rocko = {title = "ROCKO", health = 85, speed = 1.5, power = 1.15, score = 500, size = 1.07, attacks = {{"cross", "upper"}, {"cross"}, {"finish"}}},
    crusher = {title = "CRUSHER", health = 260, speed = 1.7, power = 1.2, score = 3000, size = 1.24, boss = true, armor = 34,
               attacks = {{"cross", "finish"}, {"slam"}, {"dash"}}},
    baron = {title = "THE BARON", health = 380, speed = 2.7, power = 1.1, score = 10000, size = 1.10, boss = true, armor = 30,
             attacks = {{"jab", "cross", "upper"}, {"dash"}, {"spin"}, {"kick", "finish"}}},
}

shared.words = {"POW!", "WHAM!", "KRAK!", "BAM!", "THWACK!", "BOOM!"}
