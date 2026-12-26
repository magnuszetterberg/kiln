"""Writes the scene, materials, and project.json. usage: make_scene.py <project>"""
import json
import pathlib
import random
import sys

project = pathlib.Path(sys.argv[1])
chance = random.Random(3)
FRONT = -5.0  # where the houses begin


def write(path, value):
    (project / path).write_text(json.dumps(value, indent=1) + "\n")


entities = {
    "sky": {"environment": {"image": "sky.hdr", "rotation": 150, "intensity": 0.16, "color": [0.62, 0.55, 1], "sun": False, "occlusion_radius": 0.6}},
    "haze": {"fog": {"density": 0.012, "falloff": 0.05, "color": [0.75, 0.6, 1]}},
    "moon": {"transform": {"rotation": [-32, 205, 0]}, "light": {"type": "directional", "color": [0.62, 0.72, 1], "intensity": 0.45, "shadows": False}},
    # Lifts the fighters out of the dark, from the side of the camera.
    "fill": {"transform": {"rotation": [-28, -35, 0]}, "light": {"type": "directional", "color": [1, 0.78, 0.72], "intensity": 2.3, "shadows": False}},
    "camera": {"transform": {"position": [0, 2.7, 10.4], "rotation": [-7, 0, 0]}, "camera": {"fov": 36, "far": 400, "bloom": 0.09, "exposure": 0.35},
               "audio_listener": {}, "script": {"source": "scripts/camera.lua"}},
}

# --- The street, from left to right --------------------------------------------------------------------------
PINK, CYAN, YELLOW, GREEN, RED, BLUE, ORANGE, WARM = ([1, 0.12, 0.5], [0.1, 0.75, 1], [1, 0.7, 0.15], [0.15, 1, 0.35], [1, 0.08, 0.05],
                                                      [0.2, 0.3, 1], [1, 0.4, 0.08], [1, 0.72, 0.42])
HOUSES = [("shop_gym", "brick", 11.6, [(ORANGE, 3.4, 4.0)]), ("shop_hotel", "dark", 14.6, [(CYAN, 7.3, 6.5)]),
          ("shop_noodles", "brick", 11.6, [(YELLOW, 5.0, 3.6), (RED, 2.0, 2.2)]), ("shop_arcade", "dark", 11.6, [(PINK, 3.6, 3.6), (CYAN, 7.2, 5.0)]),
          ("alley", None, 0, []), ("shop_pawn", "brick", 8.6, [(GREEN, 3.0, 3.8)]), ("shop_hotel", "concrete", 14.6, [(CYAN, 7.3, 6.5), (BLUE, 3.0, 3.8)]),
          ("shop_gym", "brick", 11.6, [(ORANGE, 3.4, 4.0)]), ("shop_noodles", "dark", 11.6, [(YELLOW, 5.0, 3.6), (RED, 2.0, 2.2)]),
          ("alley", None, 0, []), ("warehouse", "metal", 9.4, [(WARM, 4.0, 4.6)]), ("warehouse", "metal", 9.4, [(WARM, 4.0, 4.6)]),
          ("alley", None, 0, []), ("shop_arcade", "brick", 11.6, [(PINK, 3.6, 3.6)]), ("club", "dark", 10.4, [(PINK, 4.0, 4.2), (GREEN, 4.0, 6.6)]),
          ("shop_pawn", "concrete", 8.6, [(GREEN, 3.0, 3.8)]), ("shop_hotel", "dark", 14.6, [(CYAN, 7.3, 6.5)])]
START = -24.0
lights = []
for i, (mesh, wall, height, glows) in enumerate(HOUSES):
    x = START + i * 8
    entities[f"house_{i}"] = {"transform": {"position": [x, 0, FRONT]}, "mesh": {"source": f"meshes/{mesh}.glb", "max_distance": 60}}
    if wall:
        entities[f"wall_{i}"] = {"transform": {"position": [x + 4, height / 2, FRONT - 3], "scale": [8, height, 6]},
                                 "mesh": {"source": "cube", "material": f"materials/{wall}.material.json"}}
    else:  # what is behind the fence
        entities[f"wall_{i}"] = {"transform": {"position": [x + 4, 4.5, FRONT - 11], "scale": [8, 9, 1]},
                                 "mesh": {"source": "cube", "material": "materials/brick.material.json"}}
        lights.append((x + 4, 3.6, FRONT - 6, WARM, 30, 11))
    for tint, dx, y in glows:
        lights.append((x + dx, y, FRONT + 1.5, tint, 26, 9))
for i, (x, y, z, tint, power, reach) in enumerate(lights):
    entities[f"glow_{i}"] = {"transform": {"position": [round(x, 2), y, z]},
                             "light": {"type": "point", "color": tint, "intensity": power, "range": reach, "radius": 0.4, "shadows": False}}
entities["lights"] = {"script": {"source": "scripts/lights.lua"}}
for i in range(12):
    entities[f"road_{i}"] = {"transform": {"position": [-26 + i * 12, 0, 3.6], "scale": [12, 1, 12]}, "mesh": {"source": "plane", "material": "materials/street.material.json"}}
for i in range(48):
    entities[f"walk_{i}"] = {"transform": {"position": [-30.5 + i * 3, 0.006, FRONT + 1.3], "scale": [3, 1, 2.8]},
                             "mesh": {"source": "plane", "material": "materials/walk.material.json"}}
entities["curb"] = {"transform": {"position": [40, 0, FRONT + 2.76], "scale": [144, 0.05, 0.16]}, "mesh": {"source": "cube", "material": "materials/curb.material.json"}}
for i in range(30):
    entities[f"line_{i}"] = {"transform": {"position": [-28 + i * 4.6, 0.008, 4.6], "scale": [2.2, 1, 0.14]}, "mesh": {"source": "plane", "material": "materials/line.material.json"}}
for i in range(9):
    x = -20 + i * 14 - (4 if i == 8 else 0)  # not in front of the club
    entities[f"lamp_{i}"] = {"transform": {"position": [x, 0, FRONT + 0.75]}, "mesh": {"source": "meshes/lamp.glb"}}
    entities[f"lamp_light_{i}"] = {"parent": f"lamp_{i}", "transform": {"position": [0, 5.85, 1.8], "rotation": [-82, 0, 0]},
                                   "light": {"type": "spot", "color": WARM, "intensity": 900, "range": 13, "inner_angle": 28, "outer_angle": 58, "radius": 0.15}}
for i in range(34):  # the city behind
    height = chance.uniform(16, 46)
    entities[f"tower_{i}"] = {"transform": {"position": [round(-60 + i * 6.4 + chance.uniform(-2, 2), 1), round(height / 2, 1), round(-34 - chance.uniform(0, 45), 1)],
                                            "scale": [round(chance.uniform(6, 12), 1), round(height, 1), 8]},
                              "mesh": {"source": "cube", "material": "materials/tower.material.json", "casts_shadows": False}}


def prop(name, mesh, x, z, turn=0.0, size=1.0):
    entities[name] = {"transform": {"position": [x, 0, z], "rotation": [0, turn, 0], "scale": [size] * 3}, "mesh": {"source": f"meshes/{mesh}.glb"}}


for i, (mesh, x, z, turn) in enumerate((
        ("coupe", -9, -3.05, 0), ("coupe", 33.5, -3.05, 180), ("dumpster", 9.6, -4.2, 180), ("dumpster", 50.5, -4.2, 180), ("dumpster", 75, -4.2, 180),
        ("bags", 11.8, -4.4, 20), ("bags", 13.2, -4.3, 140), ("bags", 53, -4.4, 60), ("bags", 77.5, -4.3, 200), ("bags", 29.4, -4.5, 90),
        ("hydrant", 5.6, -3.7, 0), ("hydrant", 43, -3.7, 0), ("vending", 15.2, -4.45, 0), ("vending", 47.3, -4.45, 0), ("vending", 62, -4.45, 0))):
    prop(f"prop_{i}", mesh, x, z, turn)
prop("tank_1", "tower", 4, -8, 10)
entities["tank_1"]["transform"]["position"][1] = 11.6
prop("tank_2", "tower", 45, -8, 40)
entities["tank_2"]["transform"]["position"][1] = 11.6
for i, (x, z) in enumerate(((13.5, 1.4), (39, -2.6), (57.5, 1.2), (82, -2.4))):  # steam from below
    entities[f"steam_{i}"] = {"transform": {"position": [x, 0.12, z], "rotation": [90, 0, 0]},
                              "particles": {"rate": 7, "life": 3.2, "speed": 0.75, "spread": 14, "size": 0.22, "end_size": 2.6, "opacity": 0.16, "gravity": -0.02,
                                            "color": [0.7, 0.7, 0.75], "end_color": [0.7, 0.7, 0.75]}}
entities["rain"] = {"transform": {"position": [0, 8.5, 1], "rotation": [-84, 0, 0]},
                    "particles": {"look": "spark", "rate": 1500, "life": 1.0, "speed": 9.5, "spread": 2, "radius": 7.5, "size": 0.010, "end_size": 0.010,
                                  "stretch": 0.035, "color": [0.55, 0.65, 0.9], "end_color": [0.55, 0.65, 0.9], "opacity": 0.5, "glow": 1.2}}

exec((pathlib.Path(__file__).parent / "scene_game.py").read_text())  # adds the rest of the entities
write("scenes/main.scene.json", {"entities": entities})


def material(name, **values):
    write(f"materials/{name}.material.json", values)


for name, texture, tiling, tint in (("brick", "red_brick_03", 3, [0.6, 0.5, 0.5]), ("dark", "dark_brick_wall", 3, [0.5, 0.5, 0.62]),
                                    ("concrete", "concrete_wall_006", 2, [0.7, 0.7, 0.75]), ("metal", "corrugated_iron_02", 3, [0.55, 0.65, 0.75])):
    material(name, base_color=tint, roughness=0.75, tiling=tiling, base_color_texture=f"textures/{texture}_diff.jpg", normal_texture=f"textures/{texture}_nor_gl.jpg")
material("walk", base_color=[0.42, 0.42, 0.46], roughness=0.38, base_color_texture="textures/concrete_pavement_02_diff.jpg", normal_texture="textures/concrete_pavement_02_nor_gl.jpg")
material("street", base_color=[1, 1, 1], roughness=1, base_color_texture="textures/street.jpg", normal_texture="textures/street_normal.jpg",
         metallic_roughness_texture="textures/street_rough.jpg")
material("curb", base_color=[0.16, 0.16, 0.17], roughness=0.5)
material("line", base_color=[0.5, 0.42, 0.12], roughness=0.5)
material("tower", base_color=[0.008, 0.008, 0.014], roughness=0.9, tiling=1, emissive=[0.55, 0.55, 0.55], emissive_texture="textures/windows.png")
