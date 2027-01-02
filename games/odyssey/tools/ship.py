"""The ship: a small one for three people, which takes off from behind the house and lands on the moon. Its meshes are in
meshes/ship_*.sculta, and scripts/film.lua moves it. The nose points along -Z, and the door is on the left."""

import surfaces

SCREENS = ((0, "horizon"), (1, "map"), (2, "engines"))


def make_ship(w):
    shader = lambda name, **more: {"shader": f"shaders/{name}.glsl"} | more
    w.write("materials/ship_hull.material.json", {"base_color": [0.60, 0.60, 0.575], "roughness": 0.5, "base_color_texture": "textures/ship_marks.png"} | shader("ship_hull"))
    w.write("materials/ship_lining.material.json", {"base_color": [0.33, 0.33, 0.31], "roughness": 0.85, "base_color_texture": "textures/ship_marks.png"} | shader("ship_lining"))
    w.write("materials/ship_light.material.json", {"base_color": [0.8, 0.8, 0.8], "shader": "shaders/ship_light.glsl"})
    w.write("materials/ship_keys.material.json", {"base_color": [0.4, 0.3, 0.2], "shader": "shaders/ship_light.glsl", "parameters": {"red": 1, "green": 0.45, "blue": 0.10}})
    w.write("materials/ship_glow.material.json", {"base_color": [0.1, 0.1, 0.1]} | shader("ship_glow"))
    # Black metal reflects next to nothing, like the coating on the screens of an aircraft. Otherwise the lamps of the hangar hide the picture
    w.write("materials/ship_screen.material.json", {"base_color": [0.01, 0.01, 0.01], "roughness": 0.25, "metallic": 1} | shader("ship_screen"))
    w.write("materials/ship_view.material.json", {"base_color": [0.01, 0.01, 0.01], "roughness": 0.2, "transparency": "fade", "opacity": 1} | shader("ship_screen", parameters={"kind": 5}))

    def part(name, parent="ship", at=(0, 0, 0), turn=None, look=None, **mesh):
        w.add(f"ship_{name}", parent, at, turn, mesh={"source": f"meshes/ship_{name}.glb"} | ({"material": f"materials/ship_{look}.material.json"} if look else {}) | mesh)

    w.add("ship", None)
    part("hull", look="hull")
    part("lining", look="lining")
    for name in ("trim", "inside"):
        surfaces.dress(w, f"ship_{name}", "ship")
    w.add("ship_legs", "ship")  # scripts/film.lua pulls them in
    surfaces.dress(w, "ship_legs", "ship_legs")
    # There is no glass in the windows: nobody could see it, and it took as long to light as the whole hangar
    part("lights", look="light", casts_shadows=False)
    part("keys", look="keys", casts_shadows=False)
    part("glow", look="glow", casts_shadows=False)

    screen = lambda name, kind, parent, at, turn, size: w.add(f"ship_{name}", parent, at, turn, size, mesh={"source": "plane", "material": "materials/ship_screen.material.json", "casts_shadows": False, "parameters": {"kind": kind}})
    for kind, name in SCREENS:
        screen(name, kind, "ship", (0.72 * (kind - 1), 1.598, -2.781), [34.4, 0, 0], (0.585, 1, 0.325))
    for side, name, kind in ((-1, "body", 3), (1, "journey", 4)):
        w.add(f"ship_arm_{name}", "ship", (side * 1.08, 1.93, -2.62), [60, side * -42, 0])
        surfaces.dress(w, "ship_screen", f"ship_arm_{name}", f"ship_arm_{name}")
        screen(name, kind, f"ship_arm_{name}", (0, 0.004, 0), None, (0.45, 1, 0.262))
    w.add("ship_view", "ship", (0, 1.915, -2.90), [78, 0, 0], (0.56, 1, 0.30), mesh={"source": "plane", "material": "materials/ship_view.material.json", "casts_shadows": False})

    w.add("ship_ramp", "ship", (-2.02, 1.05, 0.70))
    surfaces.dress(w, "ship_ramp", "ship_ramp")
    w.add("ship_lamp", "ship", (0, 3.05, 0.7), light={"type": "point", "color": [1, 0.94, 0.86], "intensity": 9, "range": 7, "radius": 0.25})
    # The light of the screens on the desk and on the hands of whoever sits there
    w.add("ship_desk_light", "ship", (0, 2.2, -2.45), light={"type": "point", "color": [0.45, 0.80, 1.0], "intensity": 0.25, "range": 2.5, "radius": 0.3, "shadows": False})
    for side, name in ((-1, "left"), (1, "right")):
        w.add(f"ship_beam_{name}", "ship", (side * 0.62, 1.04, -4.95), [-12, 0, 0], light={"type": "spot", "color": [1, 0.95, 0.88], "intensity": 0, "range": 90, "inner_angle": 14, "outer_angle": 34, "radius": 0.08})
    # What the engines blow from the ground
    w.add("ship_dust", "ship", (0, 0.3, 0), particles={"look": "smoke", "emitting": False, "rate": 0, "life": 2.6, "speed": 7, "spread": 180, "radius": 2.6, "drag": 1.3, "gravity": -0.02, "size": 0.7, "end_size": 4.5, "color": [0.42, 0.34, 0.24], "end_color": [0.42, 0.36, 0.28], "opacity": 0.30})

    # What is heard from the garden to the end. scripts/film.lua says when
    for name in ("meadow", "ship_cabin", "ship_engine", "ship_lift", "ship_air", "space_music", "base_air"):
        w.add(f"sound_{name}", None, audio_source={"clip": f"sounds/{name}.ogg", "loop": True, "volume": 0})
