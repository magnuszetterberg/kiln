#!/usr/bin/env python3
"""Writes the museum: its materials, prefabs, and scenes. Then run `kiln format`."""

import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent


def write(path, value):
    (HERE / path).parent.mkdir(parents=True, exist_ok=True)
    (HERE / path).write_text(json.dumps(value, indent=1) + "\n")


def at(x, y, z, turn=None, scale=None):
    result = {"position": [x, y, z]}
    if turn is not None:
        result["rotation"] = turn if isinstance(turn, list) else [0, turn, 0]
    if scale is not None:
        result["scale"] = scale if isinstance(scale, list) else [scale] * 3
    return result


def material(name, **fields):
    write(f"materials/{name}.material.json", fields)
    return f"materials/{name}.material.json"


def box(x, y, z, sx, sy, sz, look, **more):
    return {"transform": at(x, y, z, scale=[sx, sy, sz]), "mesh": {"source": "cube", "material": look}, **more}


e = {}
BRICK = {"base_color_texture": "textures/red_brick_03_diff.jpg", "normal_texture": "textures/red_brick_03_nor_gl.jpg"}
wood = material("wood", base_color=[0.36, 0.19, 0.085], roughness=0.5)
plaster = material("plaster", base_color=[0.75, 0.74, 0.72], roughness=0.85)
dark = material("dark", base_color=[0.05, 0.05, 0.055], roughness=0.4)

# The building and the garden. The floor is at Y 0, and the visitor looks toward -Z.
e["museum"] = {"transform": {}, "script": {"source": "scripts/museum.lua"}}
e["hall"] = {"transform": at(0, 0, 0), "mesh": {"source": "meshes/hall.glb"}, "collider": {"shape": "mesh"}}
e["floor"] = box(0, -0.25, 0, 42.6, 0.52, 10.6,
                 material("floor", base_color=[0.8, 0.78, 0.75], roughness=0.35, tiling=6,
                          base_color_texture="textures/concrete_pavement_02_diff.jpg",
                          normal_texture="textures/concrete_pavement_02_nor_gl.jpg", normal_strength=0.4),
                 collider={"friction": 0.8})
e["letters"] = {"transform": at(0, 3.75, -4.85), "mesh": {"source": "meshes/letters.glb"}}
material("grass", base_color=[0.8, 0.9, 0.62], roughness=1, tiling=50, base_color_texture="textures/leafy_grass_diff.jpg",
         normal_texture="textures/leafy_grass_nor_gl.jpg")
material("gravel", base_color=[1, 0.95, 0.88], roughness=1, tiling=40, base_color_texture="textures/gravel_floor_diff.jpg",
         normal_texture="textures/gravel_floor_nor_gl.jpg")
write("terrain/land.terrain.json", {"heights": "terrain/heights.png", "size": [160, 16, 160]})
e["land"] = {"transform": at(0, -5.02, 32),
             "mesh": {"source": "terrain/land.terrain.json",
                      "material": material("land", base_color=[1, 1, 1], layer_weights="terrain/weights.png",
                                           layers=["materials/grass.material.json", "materials/gravel.material.json"])},
             "collider": {"shape": "mesh", "friction": 1}}
for name, mesh in (("pines", "pine"), ("rocks", "rock")):
    e[name] = {"parent": "land", "mesh": {"source": f"meshes/{mesh}.glb", "copies": f"terrain/{name}.copies.json"}}
e["pines"]["collider"] = {"shape": "capsule", "radius": 0.25, "height": 5}
e["grass"] = {"parent": "land", "ground_cover": {"source": "meshes/tuft.glb", "layer": 1, "density": 9, "distance": 45,
                                                 "min_size": 0.6, "max_size": 1.3, "max_slope": 35, "seed": 4}}
# Long blades in between, which need no mesh.
e["meadow"] = {"parent": "land", "grass": {"layer": 1, "density": 160, "distance": 45, "height": 0.38, "width": 0.008, "bend": 0.6,
                                           "clumping": 0.8, "color": [0.02, 0.04, 0.01], "tip_color": [0.13, 0.19, 0.05], "dry": 0.1,
                                           "wind": 4.5, "wind_direction": 50, "max_slope": 35, "seed": 5}}
# The lake, with things that float in it. The buoy follows the waves with a script.
e["lake"] = {"transform": at(0, -0.75, 32), "water": {"width": 34, "length": 34, "wind": 4.5, "direction": 50, "clarity": 3.5,
                                                      "color": [0.02, 0.09, 0.085]}}
for i, (x, z, turn) in enumerate(((-5.5, 24.5, 20), (-3.8, 25.6, 70), (4.5, 30, 45))):
    e[f"raft_{i + 1}"] = {"transform": at(x, -0.4, z, turn), "mesh": {"source": "meshes/crate.glb"},
                          "collider": {"size": [0.72, 0.72, 0.72]}, "rigid_body": {"mass": 170, "buoyancy": 1}}
e["buoy"] = {"transform": at(0.5, -0.75, 26.5), "script": {"source": "scripts/buoy.lua"}}
e["buoy_float"] = {"parent": "buoy", "transform": at(0, 0.05, 0, scale=[0.9, 0.36, 0.9]),
                   "mesh": {"source": "cylinder", "material": material("buoy", base_color=[0.75, 0.05, 0.02], roughness=0.35)}}
e["buoy_mast"] = {"parent": "buoy", "transform": at(0, 0.75, 0, scale=[0.12, 1.1, 0.12]),
                  "mesh": {"source": "cylinder", "material": material("buoy_mast", base_color=[0.85, 0.85, 0.82], roughness=0.4)}}
e["buoy_lamp"] = {"parent": "buoy", "transform": at(0, 1.4, 0, scale=[0.26, 0.26, 0.26]),
                  "mesh": {"source": "sphere", "casts_shadows": False, "material": material("buoy_lamp", base_color=[1, 0.6, 0.1], emissive=[9, 4, 0.5])}}
# A fountain. Its water fills the basin, runs over the edge, and is gone where the box of the water ends.
stone = material("fountain", base_color=[0.5, 0.48, 0.44], roughness=0.8)
FX, FZ = -5.4, 17.0
e["fountain_foot"] = box(FX, -1.1, FZ, 1.9, 2.2, 1.9, stone, collider={})
for i, (x, z, sx, sz) in enumerate(((-0.62, 0, 0.16, 1.4), (0.62, 0, 0.16, 1.4), (0, -0.62, 1.08, 0.16), (0, 0.62, 1.08, 0.16))):
    e[f"fountain_side_{i + 1}"] = box(FX + x, 0.2, FZ + z, sx, 0.4, sz, stone, collider={})
e["fountain_step"] = box(FX, 0.4, FZ, 0.36, 0.8, 0.36, stone, collider={})
e["fountain_water"] = {"transform": at(FX, 0.7, FZ), "fluid": {"size": [1.9, 1.5, 1.9], "detail": 0.045, "count": 60000, "clarity": 1.5}}
e["fountain_spout"] = {"transform": {"position": [FX, 1.3, FZ], "rotation": [-90, 0, 0]}, "fluid_source": {"flow": 12, "radius": 0.07}}
e["car"] = {"prefab": "prefabs/car.prefab.json", "transform": at(21, 0.7, 32)}
e["pole"] = {"transform": at(-8.2, -1.6, 19), "mesh": {"source": "meshes/pole.glb"}}
e["flag"] = {"parent": "pole", "transform": at(0.05, 5.1, 0, 12),
             "mesh": {"source": "meshes/flag.glb", "parameters": {"wind": 1.1},
                      "material": material("flag", base_color=[1, 1, 1], roughness=0.85, shader="shaders/flag.glsl", reach=0.4,
                                           finish="leaf", finish_strength=0.6)}}
e["bounce"] = {"transform": at(0, 2.6, 0), "light_probes": {"size": [43, 5.6, 12], "spacing": 1.3}}
# Between the shelves and on the stage, light changes over short distances, so the probes there are closer to each other.
e["bounce_shelves"] = {"transform": at(-18, 1.7, -4.0), "light_probes": {"size": [4.4, 3.2, 1.6], "spacing": 0.4}}
e["bounce_stage"] = {"transform": at(-12, 1.3, -3.6), "light_probes": {"size": [5.6, 2.4, 2.4], "spacing": 0.5}}

# 1: materials
X = -18
for row, y in enumerate((0.75, 1.65, 2.55)):
    e[f"shelf_{row + 1}"] = box(X, y - 0.04, -4.2, 4.4, 0.08, 1.0, wood)
looks = [("glaze", {"base_color": [0.55, 0.02, 0.02], "roughness": 0.04}), ("paint", {"base_color": [0.02, 0.13, 0.4], "metallic": 0.7, "roughness": 0.5, "finish": "clear_coat", "finish_roughness": 0.03}),
         ("velvet", {"base_color": [0.2, 0.012, 0.04], "roughness": 0.9, "finish": "cloth", "finish_roughness": 0.35, "finish_tint": 0.6}),
         ("glow", {"base_color": [0.05, 0.05, 0.05], "emissive": [0.5, 3, 4], "emissive_texture": "textures/holes.png", "tiling": 2}),
         ("mirror", {"base_color": [0.9, 0.9, 0.92], "metallic": 1, "roughness": 0.02}), ("gold", {"base_color": [1, 0.71, 0.29], "metallic": 1, "roughness": 0.2}),
         ("copper", {"base_color": [0.95, 0.5, 0.33], "metallic": 1, "roughness": 0.5, "finish": "brushed", "finish_strength": 0.8}),
         ("pattern", {"base_color": [0.9, 0.9, 0.9], "metallic": 1, "roughness": 1, "metallic_roughness_texture": "textures/red_brick_03_diff.jpg", "tiling": 2}),
         ("brick", {"base_color": [1, 0.9, 0.85], "roughness": 0.8, "tiling": 2, **BRICK}),
         ("bricks_deep", {"base_color": [0.6, 0.6, 0.6], "roughness": 0.5, "tiling": 2, "normal_texture": BRICK["normal_texture"], "normal_strength": 2}),
         ("stones", {"base_color": [1, 1, 1], "roughness": 0.9, "tiling": 2, "base_color_texture": "textures/gravel_floor_diff.jpg",
                     "normal_texture": "textures/gravel_floor_nor_gl.jpg"}),
         ("wax", {"base_color": [0.85, 0.62, 0.42], "roughness": 0.4, "finish": "skin", "spread": 0.05})]
for i, (name, fields) in enumerate(looks):
    e[f"ball_{i + 1}"] = {"transform": at(X - 1.65 + 1.1 * (i % 4), 2.55 - 0.9 * (i // 4) + 0.33, -4.1, scale=0.66),
                          "mesh": {"source": "sphere", "material": material(name, **fields)}}
    if "finish" in fields:
        # The left side of the split picture shows the same without the finish.
        plain = {key: value for key, value in fields.items() if key in ("base_color", "metallic", "roughness")}
        e[f"ball_{i + 1}_plain"] = {**e[f"ball_{i + 1}"], "mesh": {"source": "sphere", "material": material(name + "_plain", **plain)}, "compare_side": {"side": "left"}}
        e[f"ball_{i + 1}"]["compare_side"] = {"side": "right"}

e["shelf_light"] = {"transform": at(X, 3.6, 0.4, [-22, 0, 0]),
                    "light": {"type": "area", "width": 2.4, "height": 0.5, "intensity": 30, "range": 7, "color": [1, 0.93, 0.85]}}

# 2: lights
X = -12
e["stage"] = box(X, 0.1, -3.6, 5.6, 0.2, 2.6, plaster)
for i, (dx, kind, size) in enumerate(((-1.5, "cube", 0.7), (0, "sphere", 0.9), (1.5, "cube", 0.6))):
    e[f"statue_{i + 1}"] = {"transform": at(X + dx, 0.2 + size / 2, -3.7, 30 * i, size), "mesh": {"source": kind, "material": plaster}}
e["window"] = {"transform": at(X - 2.7, 1.6, -3.4, [0, -90, 0]),
               "light": {"type": "area", "width": 1.6, "height": 1.8, "intensity": 7.5, "range": 6, "color": [0.45, 0.7, 1]}}
e["window_glass"] = {"parent": "window", "transform": at(0, 0, 0.03, scale=[1.6, 1.8, 0.03]),
                     "mesh": {"source": "cube", "casts_shadows": False, "material": material("window", base_color=[0, 0, 0], emissive=[1.1, 1.7, 2.4])}}
e["spot"] = {"transform": at(X + 1.4, 4.4, -2.2, [-68, 15, 0]),
             "light": {"type": "spot", "intensity": 64, "range": 7, "inner_angle": 10, "outer_angle": 19, "color": [1, 0.55, 0.25]}}
e["lantern"] = {"transform": at(X, 1.9, -3.2), "script": {"source": "scripts/lantern.lua"},
                "light": {"type": "point", "intensity": 3, "range": 6, "radius": 0.08, "color": [1, 0.3, 0.75]}}
e["lantern_ball"] = {"parent": "lantern", "transform": {"scale": [0.16] * 3},
                     "mesh": {"source": "sphere", "casts_shadows": False, "material": material("lantern", base_color=[0, 0, 0], emissive=[9, 2.7, 6.8])}}
e["moon"] = {"transform": {"rotation": [-40, 150, 0]}, "light": {"type": "directional", "intensity": 0.0, "color": [0.6, 0.75, 1], "angle": 1, "shadow_distance": 40}}

# 3: see-through things
X = -6
for i, (dx, color) in enumerate(((-1.6, [0.9, 0.12, 0.08]), (0, [0.1, 0.65, 0.25]), (1.6, [0.1, 0.3, 0.9]))):
    e[f"glass_{i + 1}"] = {"transform": at(X + dx, 1.25, -2.2, scale=0.9),
                           "mesh": {"source": "sphere", "material": material(f"glass_{i + 1}", base_color=color, roughness=[0.02, 0.45, 0.02][i], transparency="glass", opacity=[0.75, 0.9, 0.12][i], refraction=1.5, thickness=0.9)}}
    e[f"glass_foot_{i + 1}"] = {"transform": at(X + dx, 0.4, -2.2, scale=[0.5, 0.8, 0.5]), "mesh": {"source": "cube", "material": dark}}
e["holes"] = {"transform": at(X, 1.9, -3.6, scale=[3.6, 2.4, 0.02]),
              "mesh": {"source": "cube", "material": material("holes", base_color=[1, 0.8, 0.45], metallic=1, roughness=0.3, tiling=2,
                                                             base_color_texture="textures/holes.png", transparency="cutout", cutoff=0.5, double_sided=True)}}
e["behind"] = {"transform": at(X, 1.9, -4.7), "light": {"type": "point", "intensity": 10, "range": 6, "color": [1, 0.75, 0.45]}}
e["ghost"] = {"transform": at(X, 3.2, -2.2, scale=0.5), "script": {"source": "scripts/ghost.lua"},
              "mesh": {"source": "cube", "casts_shadows": False,
                       "material": material("ghost", base_color=[0.1, 0.8, 0.9], emissive=[0.05, 0.5, 0.6], transparency="fade", opacity=0.7,
                                            shader="shaders/hologram.glsl", parameters={"lines": 14})}}

# 4: a character
X = 0
e["plinth"] = {"transform": at(X, 0, -2.4), "mesh": {"source": "meshes/plinth.glb"}}
e["fighter"] = {"transform": at(X, 0.22, -2.4, 180), "mesh": {"source": "meshes/rico.glb", "rig": "fighter.rig.json"},
                "animator": {"animation": "animations/idle.animation.json"}, "script": {"source": "scripts/fighter.lua"}}
e["hand"] = {"parent": "fighter", "bone_attachment": {"bone": "hand_r"}}
e["bat"] = {"parent": "hand", "transform": {"position": [0.07, 0, 0], "rotation": [-20, 0, 0]}, "mesh": {"source": "meshes/bat.glb", "visible": False}}
e["trail"] = {"particles": {"look": "spark", "emitting": False, "life": 0.35, "speed": 0.4, "spread": 180, "size": 0.05, "end_size": 0.01,
                            "color": [1, 0.6, 0.2], "end_color": [1, 0.15, 0.03], "glow": 14, "opacity": 1}, "transform": {}}
e["fighter_light"] = {"transform": at(X + 1.2, 4.3, 0.6, [-52, 20, 0]),
                      "light": {"type": "spot", "intensity": 78, "range": 7.5, "inner_angle": 12, "outer_angle": 22, "color": [1, 0.93, 0.82]}}

# 5: physics
X = 6
e["yard"] = box(X, 0.1, -3.0, 5.5, 0.2, 3.6, wood, collider={"friction": 0.7}, rigid_body={"type": "static"}, script={"source": "scripts/yard.lua"})
for name, dx, dz, sx, sz in (("left", -2.7, 0, 0.1, 3.6), ("right", 2.7, 0, 0.1, 3.6), ("front", 0, 1.8, 5.5, 0.1)):
    e[f"edge_{name}"] = box(X + dx, 0.32, -3.0 + dz, sx, 0.36, sz, dark, collider={})
e["pusher"] = box(X - 2.2, 0.5, -3.2, 0.3, 0.5, 2.2, material("steel", base_color=[0.6, 0.6, 0.62], metallic=1, roughness=0.3),
                  collider={}, rigid_body={"type": "kinematic"})
e["counter"] = {"transform": at(X + 1.7, 0.9, -3.0, scale=[1.8, 1.4, 3.2]), "collider": {"sensor": True}, "script": {"source": "scripts/counter.lua"}}
e["counter_label"] = {"parent": "counter", "ui": {"follow": True, "y": -40, "anchor": "bottom"}, "text": {"value": "", "size": 22, "shadow": 0.8, "align": "center"}}
e["top"] = {"transform": at(X - 1.0, 2.6, -4.2, scale=[0.7, 0.12, 0.7]), "mesh": {"source": "cube", "material": "materials/gold.material.json"},
            "collider": {}, "rigid_body": {"gravity": 0, "damping": 0.8, "angular_damping": 0.02, "mass": 2}}

# A crane with a ball that knocks the crates over. Joints hold its parts together.
e["crane"] = {"transform": at(X + 0.9, 0.2, -4.12), "mesh": {"source": "meshes/crane_mast.glb"}, "collider": {"size": [0.3, 4.4, 0.3]},
              "script": {"source": "scripts/crane.lua"},
              "ros_joint_states": {"topic": "crane/joint_states", "command_topic": "crane/joint_command"}}
e["boom"] = {"parent": "crane", "transform": at(0, 2.29, 0), "mesh": {"source": "meshes/crane_boom.glb"},
             "collider": {"size": [0.3, 0.2, 0.9]}, "rigid_body": {"mass": 40},
             "joint": {"min": -85, "max": 85, "motor": "position", "speed": 60, "strength": 900}}
e["boom_slide"] = {"parent": "boom", "transform": at(0, 0.12, 0.35), "mesh": {"source": "meshes/crane_reach.glb"},
              "collider": {"size": [0.12, 0.12, 1.5]}, "rigid_body": {"mass": 10},
              "joint": {"type": "slide", "axis": [0, 0, 1], "max": 1.2, "motor": "position", "speed": 0.7, "strength": 900}}
e["wrecker"] = {"parent": "boom_slide", "transform": at(0, -1.8, 0.75), "mesh": {"source": "meshes/crane_ball.glb"},
             "collider": {"shape": "sphere", "radius": 0.21, "bounce": 0.2}, "rigid_body": {"mass": 25, "angular_damping": 0.6},
             "joint": {"type": "rope", "anchor": [0, 0.29, 0], "to_anchor": [0, -0.11, 0.75], "length": 1.4}}
e["rope"] = {"transform": at(X + 0.9, 1.8, -2.85, scale=[0.016, 0.016, 1.4]), "mesh": {"source": "cube", "material": dark}}
e["counterweight"] = {"parent": "boom", "transform": at(0, 0.12, -0.62), "mesh": {"source": "meshes/crane_weight.glb"},
                      "collider": {"size": [0.44, 0.36, 0.3]}, "rigid_body": {"mass": 25}, "joint": {"type": "fixed"}}
e["plate"] = {"parent": "boom", "transform": at(0, 0.03, -0.38), "mesh": {"source": "meshes/crane_plate.glb"},
              "collider": {"size": [0.44, 0.6, 0.03]}, "rigid_body": {"mass": 1, "center_of_mass": [0, -0.2, 0], "angular_damping": 0.8},
              "joint": {"type": "ball"}}
e["beacon"] = {"parent": "boom", "transform": at(0, 0.24, 0), "mesh": {"source": "meshes/crane_beacon.glb"},
               "collider": {"shape": "cylinder", "radius": 0.06, "height": 0.1}, "rigid_body": {"mass": 0.5},
               "joint": {"motor": "speed", "target": 260, "strength": 5}}
e["beacon_light"] = {"parent": "beacon", "transform": at(0, 0.055, 0.07, 180),
                     "light": {"type": "spot", "color": [1, 0.32, 0.04], "intensity": 9, "range": 6, "inner_angle": 14, "outer_angle": 34, "shadows": False}}

for name, dx in (("yard_light", 6), ("particle_light", 12), ("stage_light", 18)):
    e[name] = {"transform": at(dx + 0.4, 4.4, 0.9, [-55, 0, 0]),
               "light": {"type": "spot", "intensity": 38 if dx != 12 else 8, "range": 7.5, "inner_angle": 15, "outer_angle": 42, "color": [1, 0.9, 0.78]}}

# 6: particles
X = 12
e["bowl"] = {"transform": at(X - 1.2, 0, -2.8), "mesh": {"source": "meshes/bowl.glb"}, "collider": {"shape": "hull"}}
e["fire"] = {"parent": "bowl", "transform": at(0, 0.86, 0, [90, 0, 0]),
             "particles": {"rate": 90, "life": 0.6, "speed": 1.5, "spread": 10, "radius": 0.24, "gravity": -0.12, "size": 0.5, "end_size": 0.3,
                           "color": [1, 0.36, 0.06], "end_color": [1, 0.08, 0.01], "glow": 5, "opacity": 0.16}}
e["smoke"] = {"parent": "bowl", "transform": at(0, 1.6, 0, [90, 0, 0]),
              "particles": {"rate": 9, "life": 3, "speed": 0.8, "spread": 14, "radius": 0.15, "gravity": -0.02, "size": 0.35, "end_size": 1.3,
                            "color": [0.12, 0.12, 0.12], "end_color": [0.25, 0.25, 0.25], "opacity": 0.16}}
e["embers"] = {"parent": "bowl", "transform": at(0, 0.95, 0, [90, 0, 0]),
               "particles": {"look": "spark", "rate": 22, "life": 1.3, "speed": 2.1, "spread": 24, "radius": 0.2, "drag": 0.7, "gravity": -0.05, "size": 0.022,
                             "end_size": 0.008, "stretch": 0.03, "color": [1, 0.6, 0.2], "end_color": [1, 0.15, 0.02], "glow": 22, "opacity": 1}}
e["fire_light"] = {"parent": "bowl", "transform": at(0, 1.35, 0), "light": {"type": "point", "color": [1, 0.42, 0.13], "intensity": 9, "range": 8, "radius": 0.15}}
e["leaves"] = {"transform": at(X + 1.4, 4.3, -3.0, [-90, 0, 0]),
               "particles": {"look": "image", "image": "textures/leaf.png", "rate": 14, "life": 5.2, "speed": 0.5, "spread": 60, "radius": 1.1, "gravity": 0.03,
                             "drag": 0.6, "size": 0.17, "end_size": 0.17, "opacity": 1, "color": [0.8, 0.32, 0.04], "end_color": [0.55, 0.14, 0.02]}}
leaf_paint = material("leaf_paint", base_color=[0.5, 0.17, 0.03], roughness=0.6, base_color_texture="textures/leaf.png")
for i in range(26):
    # Those that have fallen lie flat on the floor, turned by the golden angle.
    angle, away = i * 2.4, 0.32 * (i + 0.6) ** 0.5
    e[f"fallen_{i + 1}"] = {"transform": at(round(X + 1.4 + away * math.cos(angle), 3), 0.01, round(-2.7 + away * math.sin(angle), 3), [-90, round(angle * 90) % 360, 0]),
                            "decal": {"material": leaf_paint, "size": [0.19, 0.19, 0.1], "opacity": 0.9}}
e["fountain"] = {"transform": at(X + 1.4, 0.3, -3.4, [90, 0, 0]),
                 "particles": {"look": "spark", "emitting": False, "life": 1.3, "speed": 5.2, "spread": 11, "gravity": 1, "size": 0.04, "end_size": 0.03,
                               "stretch": 0.03, "color": [0.4, 0.7, 1], "end_color": [0.7, 0.3, 1], "glow": 9, "opacity": 1}}

# 7: sound
X = 18
for side in (-1, 1):
    e["speaker_left" if side < 0 else "speaker_right"] = {"transform": at(X + 1.3 * side, 0.02, -3.6), "mesh": {"source": "meshes/speaker.glb"}, "collider": {"shape": "hull"}}
e["music"] = {"transform": at(X, 1.2, -3.4), "script": {"source": "scripts/music.lua"},
              "audio_source": {"clip": "sounds/music_menu.ogg", "loop": True, "play_on_start": False, "spatial": True, "min_distance": 3, "max_distance": 26, "doppler": 0, "group": "music"}}
# The museum rings, the garden does not, and the music comes there through the walls.
e["echoes"] = {"audio_rays": {"absorption": 0.12}}
e["water_effect"] = {"audio_effect": {"applies_to": "everything"}}
e["music_effect"] = {"audio_effect": {"applies_to": "group", "group": "music"}}
for i in range(1, 9):
    e[f"bar_{i}"] = {"parent": "music", "transform": at(-0.77 + 0.22 * (i - 1), 0, 0, scale=[0.15, 0.1, 0.15]),
                     "mesh": {"source": "cube", "material": material(f"bar_{i}", base_color=[0, 0, 0], emissive=[0.4 + 0.45 * i, 1.4, 4.0 - 0.45 * i])}}

e["swarm"] = {"transform": at(13.4, 0.15, -3.1, [90, 0, 0]),
              "swarm": {"look": "glow", "count": 150000, "life": 4, "speed": 1.3, "spread": 28, "drag": 0.35, "swirl": 260, "turbulence": 0.22,
                        "turbulence_size": 0.5, "round": True, "box": [0.5, 0.5, 0.05], "size": 0.007, "color": [0.15, 0.6, 1.0],
                        "end_color": [0.9, 0.12, 0.6], "brightness": 1.4}}
# Dust in the air, which shows where the sun shines through the windows.
e["motes"] = {"transform": at(0, 2.2, 0),
              "swarm": {"look": "solid", "count": 40000, "fill": True, "box": [44, 4.2, 9], "speed": 0.02, "turbulence": 0.3, "turbulence_size": 1.2,
                        "turbulence_speed": 0.25, "size": 0.002, "color": [1, 0.95, 0.85]}}
e["camera"] = {"transform": at(0, 1.8, 4.6), "camera": {"fov": 48, "far": 400, "exposure": 0.6}, "auto_exposure": {"strength": 0.6}, "compare": {"split": 0, "angle": 8},
               "film": {"look": "neutral", "vignette": 0.25, "grain": 0.015}, "audio_listener": {}}
# Its surroundings are drawn live, so visitors see the room behind them in it.
e["ball_5"]["mirror"] = {"radius": 0.4}

# The guide on the left side of the screen.
styles = {"button": {"ui": {"padding": 9, "color": [0.045, 0.05, 0.06], "opacity": 1, "corner_radius": 8, "fill_x": True},
                     "text": {"value": "", "size": 19}, "button": {"hover_color": [0.10, 0.11, 0.13], "pressed_color": [0.35, 0.2, 0.05]}}}
for name, parts in styles.items():
    write(f"styles/{name}.prefab.json", {"entities": {name: parts}})
BRASS = [0.75, 0.42, 0.10]


def button(name, parent, value, **ui):
    e[name] = {"prefab": "styles/button.prefab.json", "parent": parent, "ui": ui, "text": {"value": value}}


def label(name, parent, value, size=19, **more):
    e[name] = {"parent": parent, "ui": more.pop("ui", {}), "text": {"value": value, "size": size, **more}}


e["guide"] = {"ui": {"x": 24, "y": 24, "width": 330, "height": 672, "stack": "column", "gap": 10, "padding": 18, "color": [0.008, 0.009, 0.011],
                     "opacity": 0.86, "corner_radius": 14}}
label("title", "guide", "", 28, bold=True)
label("about", "guide", "", 18, color=[0.55, 0.56, 0.58], ui={"fill_x": True, "height": 118})
e["controls"] = {"parent": "guide", "ui": {"fill_x": True, "height": 172, "stack": "column", "gap": 8}}
label("list_title", "guide", "Exhibits", 18, color=BRASS)
e["list"] = {"parent": "guide", "ui": {"fill_x": True, "height": 146, "stack": "column", "gap": 6}, "scroll": {"bar_color": BRASS}}
e["bottom_row"] = {"parent": "guide", "ui": {"fill_x": True, "stack": "row", "gap": 8}}
button("tour", "bottom_row", "Tour", fill_x=False, width=92)
button("evening", "bottom_row", "Evening", fill_x=False, width=104)
button("leave", "bottom_row", "Leave", fill_x=False, width=82)

# The sky of the day. The evening has an image instead.
DAY = {"time": 14.6, "day": 95, "clouds": 0.3, "wind": 12, "shadow_distance": 60}

# What each exhibit lets the visitor change. The script shows the ones of the current exhibit.
SLIDER = {"track_color": [0.05, 0.05, 0.06], "fill_color": BRASS}


def group(name):
    e[f"controls_{name}"] = {"parent": "controls", "ui": {"fill_x": True, "stack": "column", "gap": 8, "visible": False}}


def slider(name, parent, text, low, high, value, step=0):
    label(f"{name}_text", parent, text, 17, color=[0.55, 0.56, 0.58])
    e[name] = {"parent": parent, "ui": {"fill_x": True, "height": 22}, "slider": {"min": low, "max": high, "value": value, "step": step, **SLIDER}}


def toggle(name, parent, text, on):
    e[f"{name}_row"] = {"parent": parent, "ui": {"fill_x": True, "stack": "row", "gap": 12}}
    e[name] = {"parent": f"{name}_row", "ui": {"width": 48, "height": 24}, "toggle": {"on": on, "on_color": BRASS}}
    label(f"{name}_text", f"{name}_row", text, 18)


group("materials")
slider("turn", "controls_materials", "Light direction", -45, 45, 20)
slider("split", "controls_materials", "Compare: basic | advanced", 0, 1, 0)
group("lights")
toggle("use_window", "controls_lights", "Area light", True)
toggle("use_spot", "controls_lights", "Spot light", True)
toggle("use_lantern", "controls_lights", "Point light", True)
group("glass")
slider("size", "controls_glass", "Ghost size", 0.2, 0.9, 0.5)
slider("missing", "controls_glass", "Dissolve", 0, 1, 0)
toggle("use_drawing", "controls_glass", "Drawing effect", False)
group("fighter")
slider("pace", "controls_fighter", "Speed: idle, walk, run", 0, 2, 0)
e["moves"] = {"parent": "controls_fighter", "ui": {"fill_x": True, "stack": "row", "gap": 8}}
for move in ("jab", "kick", "spin"):
    button(f"move_{move}", "moves", move.capitalize(), fill_x=False)
toggle("use_bat", "controls_fighter", "Hold a bat", False)
group("physics")
e["yard_buttons"] = {"parent": "controls_physics", "ui": {"fill_x": True, "stack": "row", "gap": 8}}
button("stack", "yard_buttons", "Reset crates", fill_x=False)
button("shake", "yard_buttons", "Shake", fill_x=False)
slider("crane_turn", "controls_physics", "Crane angle", -80, 80, 80)
slider("crane_reach", "controls_physics", "Crane reach", 0, 1.2, 0.5)
group("particles")
button("burst", "controls_particles", "Fountain")
toggle("use_fire", "controls_particles", "Fire", True)
toggle("use_swarm", "controls_particles", "150,000 GPU particles", True)
group("sound")
slider("volume", "controls_sound", "Music volume", 0, 1, 0.7, 0.05)
slider("pitch", "controls_sound", "Playback speed", 0.5, 1.5, 1, 0.1)
toggle("use_radio", "controls_sound", "Like an old radio", False)
toggle("use_water", "controls_sound", "As if under water", False)
button("pause", "controls_sound", "Pause")
group("garden")
label("visitor_text", "controls_garden", "Sign the guest book", 17, color=[0.55, 0.56, 0.58])
e["visitor"] = {"parent": "controls_garden", "ui": {"fill_x": True, "padding": 9, "color": [0.03, 0.03, 0.035], "opacity": 1, "corner_radius": 8},
                "text": {"value": "", "size": 19}, "text_input": {"placeholder": "Your name", "max_length": 20}}
label("speed", "controls_garden", "", 18)
slider("hour", "controls_garden", "Time of day", 4, 23, DAY["time"])
e["map"] = {"ui": {"anchor": "top_right", "x": -24, "y": 24, "width": 170, "height": 170, "visible": False},
            "image": {"source": "terrain/heights.png", "color": [0.55, 0.8, 0.35], "opacity": 0.85}}
e["map_car"] = {"parent": "map", "ui": {"width": 10, "height": 10, "color": [1, 0.1, 0.05], "opacity": 1, "corner_radius": 5}}
label("message", "museum", "", 17, color=BRASS, shadow=0.8, ui={"anchor": "bottom_right", "x": -28, "y": -24})

for name, parts in e.items():
    if name != "museum":
        parts.setdefault("parent", "museum")
write("prefabs/museum.prefab.json", {"entities": e})

# The car, which drives around the lake by itself.
wheel = {"radius": 0.335, "width": 0.21, "driven": True, "travel": 0.26, "stiffness": 2.0, "damping": 0.55, "brake_torque": 1900}
car = {"car": {"transform": {}, "vehicle": {"engine_torque": 300, "max_rpm": 6500, "gear_ratio": 4.5, "anti_roll": 2500},
               "rigid_body": {"mass": 1230, "center_of_mass": [0, -0.24, 0]},
               "collider": {"shape": "hull", "source": "meshes/car_hull.glb", "friction": 0.35},
               "script": {"source": "scripts/car.lua"},
               "ros_imu": {"topic": "car/imu"}, "ros_odometry": {"topic": "car/odom"}, "ros_twist": {"topic": "car/cmd_vel"}},
       "lidar": {"parent": "car", "transform": at(0, 1.1, 0), "ros_lidar": {"topic": "car/scan", "min_range": 0.5}},
       "front_camera": {"parent": "car", "transform": at(0, 0.6, -1.2), "camera": {"fov": 70}, "film": {"contrast": 1.1},
                        "ros_camera": {"topic": "car/camera", "rate": 15}},
       "body": {"parent": "car", "transform": at(0, -0.55, 0), "mesh": {"source": "meshes/car.glb"}},
       "engine": {"parent": "car", "audio_source": {"clip": "sounds/engine_load.wav", "loop": True, "volume": 0.5, "spatial": True, "min_distance": 3,
                                                    "max_distance": 60, "group": "effects"},
                  "audio_effect": {"low_pass": 1500}},
       "dust": {"parent": "car", "transform": at(0, -0.45, 1.6, [30, 180, 0]),
                "particles": {"rate": 26, "emitting": False, "life": 1.8, "speed": 1.2, "spread": 45, "radius": 0.6, "inherit": 0.1, "drag": 1.2, "size": 0.5,
                              "end_size": 2.6, "opacity": 0.16, "color": [0.5, 0.44, 0.36], "end_color": [0.55, 0.5, 0.44]}}}
for i, (x, z) in enumerate(((-0.79, -1.275), (0.79, -1.275), (-0.79, 1.275), (0.79, 1.275))):
    turning = {"max_steer": 34} if z < 0 else {"handbrake_torque": 4000, "grip": 1.1}
    car[f"wheel_{i + 1}"] = {"parent": "car", "transform": at(x, -0.215, z), "wheel": {**wheel, **turning}, "mesh": {"source": "meshes/wheel.glb"}}
write("prefabs/car.prefab.json", {"entities": car})
stamp = material("stamp", base_color=[0.85, 0.82, 0.7], roughness=0.8, base_color_texture="textures/leaf.png")
write("prefabs/crate.prefab.json", {"entities": {"crate_stamp": {
    "parent": "crate", "transform": at(0, 0.37, 0.36), "decal": {"material": stamp, "size": [0.42, 0.42, 0.16], "opacity": 0.85, "order": 1}},
    "crate": {
    "transform": {}, "mesh": {"source": "meshes/crate.glb"}, "script": {"source": "scripts/crate.lua"},
    "collider": {"shape": "hull", "friction": 0.6, "bounce": 0.05}, "rigid_body": {"mass": 12}}}})
write("prefabs/marble.prefab.json", {"entities": {"marble": {
    "transform": {"scale": [0.36] * 3}, "mesh": {"source": "sphere", "material": "materials/glaze.material.json"},
    "collider": {"shape": "sphere", "radius": 0.5, "bounce": 0.75}, "rigid_body": {"mass": 6}}}})

# Two scenes that only differ in their weather.
hall = {"prefab": "prefabs/museum.prefab.json"}
write("scenes/main.scene.json", {"entities": {
    "museum": hall, "sky": {"environment": {}, "atmosphere": DAY},
    "haze": {"fog": {"density": 0.002, "falloff": 0.05, "color": [0.95, 0.97, 1]}}}})
write("scenes/evening.scene.json", {"entities": {
    "museum": hall, "evening": {},
    "sky": {"environment": {"image": "dusk.hdr", "rotation": 60, "intensity": 0.35, "sun_shadow_distance": 60}},
    "haze": {"transform": at(0, -1, 0), "fog": {"density": 0.012, "height": 0, "falloff": 0.5, "shafts": 0.5, "color": [0.9, 0.93, 1]}}}})
