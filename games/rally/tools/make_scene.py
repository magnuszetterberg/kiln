"""Writes the scene, prefabs, materials, and project.json. usage: make_scene.py <project>"""
import json
import pathlib
import sys

project = pathlib.Path(sys.argv[1])


def write(path, value):
    (project / path).write_text(json.dumps(value, indent=1) + "\n")


TITLE, MONO = "fonts/BarlowCondensed-BoldItalic.ttf", "fonts/ShareTechMono-Regular.ttf"
WHITE, LIME, DIM = [1, 1, 1], [0.55, 0.95, 0.05], [0.75, 0.8, 0.85]

# --- The world ------------------------------------------------------------------------------------
entities = {
    "stage_data": {"script": {"source": "scripts/stage.lua"}},
    "track": {"parent": "stage_data", "script": {"source": "scripts/track.lua"}},
    "sky": {"environment": {"image": "day.hdr", "rotation": 40, "sun_shadow_distance": 170, "occlusion_radius": 1.2}},
    "haze": {"transform": {"position": [0, 60, 0]}, "fog": {"density": 0.0003, "falloff": 0.012, "color": [0.95, 0.97, 1]}},
    "land": {"mesh": {"source": "terrain/land.terrain.json", "material": "materials/land.material.json"},
             "collider": {"shape": "mesh", "friction": 1}},
}


def plants(name, near, far=None, reach=1500, collider=None, shadows=True):
    copies = f"terrain/{name}.copies.json"
    entities[name] = {"mesh": {"source": f"meshes/{name}.glb", "copies": copies, "max_distance": near}}
    if not shadows:
        entities[name]["mesh"]["casts_shadows"] = False
    if collider:
        entities[name]["collider"] = collider
    if far:
        entities[name + "_far"] = {"mesh": {"source": f"meshes/{far}.glb", "copies": copies, "min_distance": near,
                                            "max_distance": reach}}


plants("spruce", 90, "spruce_far", collider={"shape": "capsule", "radius": 0.2, "height": 7})
plants("pine", 100, "pine_far", collider={"shape": "capsule", "radius": 0.2, "height": 8})
plants("birch", 420, collider={"shape": "capsule", "radius": 0.15, "height": 7})
plants("grass", 42, shadows=False)
plants("bush", 140)
plants("rock", 180)
entities["rock"]["collider"] = {"shape": "sphere", "radius": 0.42}
for name, reach, collider in (("cottage", 0, {"shape": "mesh"}), ("barn", 0, {"shape": "mesh"}),
                              ("fence", 260, {"size": [4, 2, 0.12]}), ("tape", 200, None),
                              ("sign", 320, None), ("sign_left", 320, None), ("logs", 260, {"shape": "mesh"}),
                              ("bale", 260, {"size": [1.25, 2.4, 1.2]}), ("fan_a", 200, None), ("fan_b", 200, None),
                              ("fan_c", 200, None)):
    entities[name] = {"mesh": {"source": f"meshes/{name}.glb", "copies": f"terrain/{name}.copies.json"}}
    if reach:
        entities[name]["mesh"]["max_distance"] = reach
    if collider:
        entities[name]["collider"] = collider
for name, mesh in (("arch_start", "arch_start"), ("arch_split_1", "arch_split"), ("arch_split_2", "arch_split"),
                   ("arch_finish", "arch_finish")):
    entities[name] = {"transform": {"position": [0, -100, 0]}, "mesh": {"source": f"meshes/{mesh}.glb"},
                      "collider": {"shape": "mesh"}}
for i, place in enumerate(json.loads((project / "terrain/crowds.json").read_text())):
    entities[f"crowd_{i + 1}"] = {"transform": {"position": place},
                                  "audio_source": {"clip": "sounds/crowd.wav", "loop": True, "spatial": True, "volume": 1.3,
                                                   "pitch": round(0.92 + i * 7 % 10 * 0.017, 3),
                                                   "min_distance": 9, "max_distance": 95, "group": "effects"}}

# --- The car ----------------------------------------------------------------------------------------
entities["car"] = {"prefab": "prefabs/car.prefab.json", "transform": {"position": [-680, 80, 690]}}
entities["ghost"] = {"transform": {"position": [0, -300, 0]},
                     "mesh": {"source": "meshes/car.glb", "material": "materials/ghost.material.json", "casts_shadows": False}}
entities["camera"] = {"transform": {"position": [-690, 90, 720]},
                      "camera": {"fov": 60, "near": 0.08, "far": 6000, "bloom": 0.06},
                      "audio_listener": {}, "script": {"source": "scripts/camera.lua"}}
entities["codriver"] = {"script": {"source": "scripts/notes.lua"}}
entities["game"] = {"script": {"source": "scripts/game.lua"}}
entities["music"] = {"audio_source": {"clip": "sounds/music.wav", "loop": True, "group": "music"}}

car = {
    "car": {"transform": {}, "vehicle": {"engine_torque": 430, "max_rpm": 7600, "gear_ratio": 5.4, "shift_seconds": 0.07,
                                         "anti_roll": 2500},
            "rigid_body": {"mass": 1230, "center_of_mass": [0, -0.24, 0.02], "damping": 0.02, "angular_damping": 0.2},
            "collider": {"shape": "hull", "source": "meshes/car_hull.glb", "friction": 0.35, "bounce": 0.1},
            "script": {"source": "scripts/car.lua"}},
    "body": {"parent": "car", "transform": {"position": [0, -0.55, 0]}, "mesh": {"source": "meshes/car.glb"}},
    "lights": {"parent": "car", "transform": {"position": [0, -0.55, 0]}, "mesh": {"source": "meshes/lights.glb", "max_distance": 0.001}},
    "flame": {"parent": "car", "transform": {"position": [-0.42, -0.25, 2.2], "rotation": [0, 180, 0]},
              "particles": {"look": "spark", "emitting": False, "life": 0.09, "speed": 5, "spread": 16, "inherit": 1,
                            "size": 0.12, "end_size": 0.03, "color": [1, 0.55, 0.15], "end_color": [1, 0.2, 0.05], "glow": 14}},
}
for i, (x, z) in enumerate(((-0.79, -1.275), (0.79, -1.275), (-0.79, 1.275), (0.79, 1.275))):
    wheel = {"radius": 0.335, "width": 0.21, "driven": True, "travel": 0.26, "stiffness": 2.0, "damping": 0.55, "brake_torque": 1900}
    wheel |= {"max_steer": 34} if z < 0 else {"handbrake_torque": 5200}
    car[f"wheel_{i + 1}"] = {"parent": "car", "transform": {"position": [x, -0.215, z]}, "wheel": wheel,
                             "mesh": {"source": "meshes/wheel.glb"}}
for name, x in (("left", -0.79), ("right", 0.79)):
    car[f"lamp_{name}"] = {"parent": "car", "transform": {"position": [x * 0.75, 0.16, -2.2], "rotation": [-1.2, -5 if x > 0 else 5, 0]},
                           "light": {"type": "spot", "intensity": 0, "range": 130, "inner_angle": 7, "outer_angle": 32,
                                     "color": [1, 0.94, 0.85], "radius": 0.08}}
    car[f"dust_{name}"] = {"parent": "car", "transform": {"position": [x, -0.45, 1.5], "rotation": [35, 180, 0]},
                           "particles": {"emitting": False, "rate": 30, "life": 2.3, "speed": 1.6, "spread": 38, "radius": 0.15,
                                         "inherit": 0.12, "drag": 1.2, "gravity": -0.012, "size": 0.7, "end_size": 4.6, "opacity": 0.3,
                                         "color": [0.56, 0.46, 0.34], "end_color": [0.6, 0.52, 0.42]}}
    car[f"dust_{name}_stones"] = {"parent": "car", "transform": {"position": [x, -0.42, 1.55], "rotation": [28, 180, 0]},
                                  "particles": {"emitting": False, "rate": 30, "life": 0.65, "speed": 5.5, "spread": 24, "inherit": 0.35,
                                                "gravity": 1, "size": 0.05, "end_size": 0.05, "opacity": 1,
                                                "color": [0.17, 0.14, 0.11], "end_color": [0.17, 0.14, 0.11]}}
for name in ("engine_load", "engine_coast", "turbo", "gravel", "slide", "wind"):
    car[name] = {"parent": "car", "audio_source": {"clip": f"sounds/{name}.wav", "loop": True, "volume": 0, "group": "effects"}}
write("prefabs/car.prefab.json", {"entities": car})

# --- The screen --------------------------------------------------------------------------------------


def label(parent, value, size, color=WHITE, font=TITLE, **ui):
    text = {"value": value, "size": size, "font": font, "shadow": 0.6, "color": color}
    if "align" in ui:
        text["align"] = ui.pop("align")
    return {"parent": parent, "ui": ui, "text": text}


entities |= {
    "shade": {"ui": {"fill_x": True, "fill_y": True}, "image": {"source": "images/shade.png", "opacity": 0.5}},
    "hud": {"ui": {"fill_x": True, "fill_y": True, "visible": False}, "script": {"source": "scripts/hud.lua"}},
    "dial": {"parent": "hud", "ui": {"anchor": "bottom_right", "x": -30, "y": -26, "width": 210, "height": 210},
             "image": {"source": "images/dial.png", "opacity": 0.95}},
    "needle": {"parent": "dial", "ui": {"anchor": "center", "width": 176, "height": 176}, "image": {"source": "images/needle.png"}},
    "gear": label("dial", "1", 44, LIME, anchor="center", y=-34, width=80, align="center"),
    "speed": label("dial", "0", 62, anchor="center", y=36, width=160, align="center"),
    "speed_unit": label("dial", "km/h", 18, DIM, anchor="center", y=76, width=100, align="center"),
    "clock": label("hud", "0:00.00", 46, font=MONO, anchor="top_right", x=-36, y=20, width=300, align="right"),
    "best": label("hud", "", 21, DIM, MONO, anchor="top_right", x=-36, y=72, width=400, align="right"),
    "message": label("hud", "", 92, anchor="center", y=-120, width=1100, align="center"),
    "message_note": label("hud", "", 30, DIM, anchor="center", y=-42, width=1100, align="center"),
    "progress": {"parent": "hud", "ui": {"anchor": "bottom_left", "x": 40, "y": -60, "width": 6, "height": 300,
                                         "color": [1, 1, 1], "opacity": 0.28, "corner_radius": 3}},
    "progress_dot": {"parent": "progress", "ui": {"anchor": "bottom", "width": 18, "height": 18, "color": LIME, "opacity": 1, "corner_radius": 9}},
    "left": label("hud", "", 22, DIM, MONO, anchor="bottom_left", x=36, y=-22),
    "menu": {"ui": {"fill_x": True, "fill_y": True}, "script": {"source": "scripts/menu.lua"}},
    "menu_fade": {"parent": "menu", "ui": {"width": 760, "fill_y": True}, "image": {"source": "images/fade.png", "opacity": 0.8}},
    "title": label("menu", "GRAVEL", 150, anchor="top_left", x=80, y=40),
    "subtitle": label("menu", "RALLY", 60, LIME, anchor="top_left", x=86, y=180),
    "info": label("menu", "", 26, DIM, anchor="top_left", x=240, y=204),
    "buttons": {"parent": "menu", "ui": {"anchor": "top_left", "x": 80, "y": 270, "stack": "column", "gap": 8, "width": 400}},
    "help": label("menu", "", 18, DIM, MONO, anchor="bottom_left", x=84, y=-34),
}
for slot, (x, size) in enumerate(((0, 128), (118, 78), (206, 78))):
    note = f"note_{slot + 1}"
    entities[note] = {"parent": "hud", "ui": {"anchor": "top", "x": x - 60, "y": 18 if slot == 0 else 34, "width": size, "height": size,
                                              "color": [0.01, 0.015, 0.02], "opacity": 0.55 if slot == 0 else 0.4, "corner_radius": 14}}
    entities[f"note_image_{slot + 1}"] = {"parent": note, "ui": {"anchor": "center", "width": size - 14, "height": size - 14},
                                          "image": {"source": "images/6_right.png", "opacity": 1 if slot == 0 else 0.8}}
    entities[f"note_number_{slot + 1}"] = label(note, "", 40 if slot == 0 else 24, anchor="bottom_right", x=-9, y=-2)
    entities[f"note_text_{slot + 1}"] = label(note, "", 24, LIME, anchor="bottom", y=56, width=180, align="center")
    entities[f"note_distance_{slot + 1}"] = label(note, "", 24 if slot == 0 else 18, DIM, MONO, anchor="bottom", y=28 if slot == 0 else 22,
                                                  width=120, align="center")
for name, value in (("race", "DRIVE"), ("restart", "RESTART"), ("stage", "STAGE"), ("daytime", "TIME"), ("view", "VIEW"), ("quit", "QUIT")):
    entities["button_" + name] = {
        "parent": "buttons", "ui": {"fill_x": True, "padding": 9, "color": [0.01, 0.015, 0.02], "opacity": 0.6, "corner_radius": 3},
        "text": {"value": value, "size": 32, "font": TITLE, "color": WHITE},
        "button": {"hover_color": [0.20, 0.42, 0.01], "pressed_color": [0.4, 0.7, 0.03], "selected": name == "race"}}
write("scenes/main.scene.json", {"entities": entities})

# --- Smaller files -------------------------------------------------------------------------------------
write("project.json", {
    "name": "Gravel Rally", "main_scene": "scenes/main.scene.json", "width": 1280, "height": 720,
    "audio_groups": {"music": 0.5, "effects": 0.75, "voice": 1.0},
    "actions": {
        "gas": ["pad1_right_trigger", "w", "up"], "brake": ["pad1_left_trigger", "s", "down"],
        "steer": ["pad1_left_x", "d", "right", "-a", "-left"], "handbrake": ["space", "pad1_a"],
        "recover": ["r", "pad1_y"], "view": ["c", "pad1_x"], "look_back": ["b", "pad1_right_shoulder"],
        "restart": ["backspace", "pad1_back"], "pause": ["escape", "pad1_start"]}})
write("terrain/land.terrain.json", {"heights": "terrain/heights.png", "size": [1840, 150, 1840]})


def ground(name, texture, meters, color):
    write(f"materials/{name}.material.json", {
        "base_color": color, "roughness": 1, "tiling": round(1840 / meters), "base_color_texture": f"textures/{texture}_diff.jpg",
        "normal_texture": f"textures/{texture}_nor_gl.jpg"})


ground("forest", "forrest_ground_01", 3.2, [0.85, 0.85, 0.8])
ground("gravel", "gravel_floor", 2.6, [1.0, 0.95, 0.88])
ground("meadow", "leafy_grass", 2.8, [0.9, 1.0, 0.7])
ground("stone", "aerial_rocks_02", 9, [0.9, 0.9, 0.9])
write("materials/land.material.json", {
    "base_color": [1, 1, 1], "base_color_texture": "terrain/tint.jpg", "layer_weights": "terrain/weights.png",
    "layers": [f"materials/{name}.material.json" for name in ("forest", "gravel", "meadow", "stone")]})
write("materials/ghost.material.json", {"base_color": [0.25, 0.6, 1], "roughness": 0.4, "transparency": "fade", "opacity": 0.22,
                                         "emissive": [0.05, 0.16, 0.3]})
