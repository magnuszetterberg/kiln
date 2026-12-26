"""Writes scenes/main.scene.json and the places of all bridge parts. usage: make_scene.py <project>"""
import json
import math
import pathlib
import random
import sys

import bridge

project = pathlib.Path(sys.argv[1])
random.seed(11)


def write(path, value):
    (project / path).write_text(json.dumps(value, indent=1) + "\n")


def r(value, digits=2):
    return [round(v, digits) for v in value] if isinstance(value, (list, tuple)) else round(value, digits)


# --- The bridge ---------------------------------------------------------------------------------
panels = bridge.road()
write("terrain/panels.copies.json", {"copies": [r(p) for p in panels]})
columns = [p for i, p in enumerate(panels)
           if i >= int(2 * bridge.SIDE_SPAN_END // bridge.PANEL) and i % 4 == 1 and p[1] > 63.8]
write("terrain/columns.copies.json", {"copies": [r(p) for p in columns]})


def on_bridge(north, y=0.0):
    x, z = bridge.at(north)
    return {"position": r([x, y, z]), "rotation": [0, r(bridge.YAW), 0]}


solid = {"shape": "mesh", "friction": 0.6}
entities = {
    "camera": {"transform": {"position": [420, 95, 330], "rotation": [-6, 60, 0]},
               "camera": {"fov": 70, "near": 0.05, "far": 40000, "bloom": 0.05},
               "audio_listener": {}, "script": {"source": "scripts/camera.lua"}},
    "sky": {"environment": {"image": "sky.hdr", "rotation": 0, "sun_shadow_distance": 900,
                            "occlusion_radius": 1.5}},
    "haze": {"fog": {"density": 0.00014, "falloff": 0.003}},
    "land": {"transform": {"position": [0, -10, 0]},
             "mesh": {"source": "terrain/golden_gate.terrain.json",
                      "material": "materials/aerial.material.json"},
             "collider": {"shape": "mesh", "friction": 1}},
    "sea": {"transform": {"scale": [60000, 1, 60000]},
            "mesh": {"source": "plane", "material": "materials/sea.material.json", "casts_shadows": False}},
    "tower_north": {"transform": on_bridge(bridge.LENGTH / 2),
                    "mesh": {"source": "meshes/tower.glb"}, "collider": solid},
    "tower_south": {"transform": on_bridge(-bridge.LENGTH / 2),
                    "mesh": {"source": "meshes/tower.glb"}, "collider": solid},
    "cables": {"transform": on_bridge(0), "mesh": {"source": "meshes/cables.glb"}, "collider": solid},
    "road": {"mesh": {"source": "meshes/panel.glb", "copies": "terrain/panels.copies.json"},
             "collider": solid},
    "columns": {"mesh": {"source": "meshes/column.glb", "copies": "terrain/columns.copies.json"},
                "collider": solid},
    "pylon_north": {"transform": on_bridge(bridge.SIDE_SPAN_END, -6),
                    "mesh": {"source": "meshes/pylon.glb"}, "collider": solid},
    "pylon_south": {"transform": on_bridge(-bridge.SIDE_SPAN_END, -6),
                    "mesh": {"source": "meshes/pylon.glb"}, "collider": solid},
    "trees": {"mesh": {"source": "meshes/cypress.glb", "copies": "terrain/trees.copies.json",
                       "max_distance": 260},
              "collider": {"shape": "capsule", "radius": 1.9, "height": 12}},
    "trees_far": {"mesh": {"source": "meshes/cypress_far.glb", "copies": "terrain/trees.copies.json",
                           "min_distance": 260, "max_distance": 3200}},
}

# --- Ships and boats ----------------------------------------------------------------------------
entities["ship"] = {"transform": {"position": [900, 0, 60], "rotation": [0, 90, 0]},
                    "mesh": {"source": "meshes/ship.glb"}, "collider": solid,
                    "script": {"source": "scripts/ship.lua"}}
entities["ship_wake"] = {
    "parent": "ship", "transform": {"position": [0, 0.3, 100], "rotation": [10, 180, 0]},
    "particles": {"rate": 14, "life": 14, "speed": 0.7, "spread": 60, "radius": 9, "size": 8,
                  "end_size": 26, "opacity": 0.3, "color": [0.8, 0.85, 0.88], "end_color": [0.6, 0.7, 0.75]}}
for i in range(14):
    while True:
        x, z = random.uniform(150, 2400), random.uniform(-1700, 1000)
        if math.hypot(x - 300, z + 1500) > 500:
            break
    entities[f"boat_{i + 1}"] = {
        "transform": {"position": r([x, 0, z], 1), "rotation": [0, random.randrange(360), 0]},
        "mesh": {"source": "meshes/sailboat.glb"},
        "collider": {"shape": "capsule", "radius": 1.6, "height": 30},
        "script": {"source": "scripts/boat.lua"}}

# --- Traffic ------------------------------------------------------------------------------------
points = sorted(panels, key=lambda p: -((p[0] - bridge.MIDDLE[0]) * bridge.TO_NORTH[0] +
                                         (p[2] - bridge.MIDDLE[1]) * bridge.TO_NORTH[1]))
lines = ["-- Made by tools/make_scene.py: the middle of the road from north to south.",
         "shared.road = {"]
lines += [f"    vec3({p[0]:.2f}, {p[1]:.2f}, {p[2]:.2f})," for p in points] + ["}"]
(project / "scripts/road.lua").write_text("\n".join(lines) + "\n")
entities["traffic"] = {"script": {"source": "scripts/traffic.lua"}}
entities["road_data"] = {"script": {"source": "scripts/road.lua"}}

# --- The race -----------------------------------------------------------------------------------
# Distance north of the middle of the bridge, distance east, and height.
course = [(-930, 95, 24), (-790, 30, 58), (-640, 0, 91), (-470, 0, 83), (-300, 44, 50),
          (-160, 0, 38), (0, -80, 22), (190, -110, 13), (400, -70, 40), (560, -8, 128), (640, 0, 202),
          (790, 60, 165), (960, 190, 80), (960, 420, 26), (740, 520, 12), (470, 400, 12),
          (250, 170, 26), (70, 0, 44), (-130, -110, 30), (-420, -90, 56), (-640, -48, 34), (-840, 50, 30)]
places = []
for north, east, height in course:
    x, z = bridge.at(north, east)
    places.append((x, height, z))
for i, place in enumerate(places):
    before = places[i - 1] if i > 0 else None
    after = places[i + 1] if i + 1 < len(places) else None
    ways = []
    for a, b in ((before, place), (place, after)):
        if a and b:
            d = [b[k] - a[k] for k in range(3)]
            n = math.sqrt(sum(v * v for v in d))
            ways.append([v / n for v in d])
    way = [sum(v[k] for v in ways) for k in range(3)]
    yaw = math.degrees(math.atan2(-way[0], -way[2]))
    pitch = math.degrees(math.atan2(way[1], math.hypot(way[0], way[2]))) * 0.7
    entities[f"gate_{i + 1:02}"] = {"prefab": "prefabs/gate.prefab.json",
                                    "transform": {"position": r(place, 1), "rotation": r([pitch, yaw, 0], 1)}}

start = bridge.at(-1010, 120)
entities["pad"] = {"transform": {"position": r([start[0], 5.4, start[1]])},
                   "mesh": {"source": "meshes/pad.glb"}, "collider": {"shape": "mesh", "friction": 1}}
way = (places[0][0] - start[0], places[0][2] - start[1])
entities["drone"] = {"prefab": "prefabs/drone.prefab.json",
                     "transform": {"position": r([start[0], 5.46, start[1]]),
                                   "rotation": [0, r(math.degrees(math.atan2(-way[0], -way[1])), 1), 0]}}

# --- Sounds -------------------------------------------------------------------------------------
entities["music"] = {"audio_source": {"clip": "sounds/music.wav", "loop": True, "group": "music", "volume": 0.9}}
entities["sea_sound"] = {"audio_source": {"clip": "sounds/sea.wav", "loop": True, "volume": 0.12, "group": "effects"}}

# --- Screen -------------------------------------------------------------------------------------
MONO, TITLE = "fonts/ShareTechMono-Regular.ttf", "fonts/ChakraPetch-SemiBold.ttf"
WHITE, AMBER, DIM = [0.9, 0.95, 1], [1, 0.42, 0.05], [0.72, 0.82, 0.9]


def label(parent, value, size, color=WHITE, font=TITLE, **ui):
    text = {"value": value, "size": size, "font": font, "shadow": 0.6, "color": color}
    if "align" in ui:
        text["align"] = ui.pop("align")
    return {"parent": parent, "ui": ui, "text": text}


entities |= {
    "game": {"script": {"source": "scripts/game.lua"}},
    "shade": {"ui": {"fill_x": True, "fill_y": True}, "image": {"source": "images/shade.png", "opacity": 0.55}},
    "hud": {"ui": {"fill_x": True, "fill_y": True, "visible": False}, "script": {"source": "scripts/hud.lua"}},
    "horizon": {"parent": "hud", "ui": {"anchor": "center", "width": 512, "height": 64},
                "image": {"source": "images/horizon.png", "opacity": 0.75}},
    "cross": {"parent": "hud", "ui": {"anchor": "center", "width": 48, "height": 48},
              "image": {"source": "images/cross.png", "opacity": 0.9}},
    "pointer": {"parent": "hud", "ui": {"anchor": "center", "width": 44, "height": 44, "visible": False},
                "image": {"source": "images/arrow.png", "color": AMBER}},
    "speed": label("hud", "0", 54, font=MONO, anchor="left", x=60, y=0, width=150, align="right"),
    "speed_unit": label("hud", "KM/H", 18, DIM, MONO, anchor="left", x=220, y=12),
    "height": label("hud", "0", 54, font=MONO, anchor="right", x=-110, y=0, width=150, align="right"),
    "height_unit": label("hud", "M", 18, DIM, MONO, anchor="right", x=-84, y=12, width=20),
    "climb": label("hud", "", 18, DIM, MONO, anchor="right", x=-84, y=46, width=176, align="right"),
    "heading": label("hud", "000 N", 24, font=MONO, anchor="top", y=22, width=300, align="center"),
    "battery": label("hud", "16.8V", 24, font=MONO, anchor="bottom_left", x=60, y=-40),
    "mode": label("hud", "ANGLE", 24, font=MONO, anchor="bottom", y=-40, width=300, align="center"),
    "clock": label("hud", "", 40, font=MONO, anchor="top_right", x=-40, y=20, width=300, align="right"),
    "best": label("hud", "", 20, DIM, MONO, anchor="top_right", x=-40, y=68, width=300, align="right"),
    "gates": label("hud", "", 40, font=MONO, anchor="top_left", x=40, y=20),
    "gates_note": label("hud", "", 20, DIM, MONO, anchor="top_left", x=40, y=68),
    "keys": label("hud", "", 17, DIM, MONO, anchor="bottom_right", x=-40, y=-40, width=560, align="right"),
    "message": label("hud", "", 72, anchor="center", y=-150, width=1100, align="center"),
    "message_note": label("hud", "", 28, DIM, anchor="center", y=-90, width=1100, align="center"),
    "target": {"transform": {}},
    "target_mark": {"parent": "target", "ui": {"anchor": "center", "width": 56, "height": 56, "follow": True,
                                               "visible": False},
                    "image": {"source": "images/marker.png", "color": AMBER}},
    "target_text": {"parent": "target", "ui": {"anchor": "top", "y": 34, "width": 120, "follow": True, "visible": False},
                    "text": {"value": "", "size": 20, "font": MONO, "color": AMBER, "align": "center", "shadow": 0.7}},
    "menu": {"ui": {"fill_x": True, "fill_y": True}, "script": {"source": "scripts/menu.lua"}},
    "title": label("menu", "GOLDEN GATE", 104, anchor="top_left", x=90, y=90),
    "subtitle": label("menu", "DRONE SIMULATOR", 38, AMBER, anchor="top_left", x=96, y=200),
    "buttons": {"parent": "menu", "ui": {"anchor": "left", "x": 90, "y": 60, "stack": "column", "gap": 10, "width": 330}},
    "help": label("menu", "", 20, DIM, MONO, anchor="bottom_left", x=96, y=-50),
    "credit": label("menu", "Real terrain and aerial images: U.S. Geological Survey", 16, DIM, MONO,
                    anchor="bottom_right", x=-40, y=-30),
}
for name, value in (("race", "RACE"), ("fly", "FREE FLIGHT"), ("view", "VIEW: CHASE"), ("flying", "MODE: EASY"),
                    ("quit", "QUIT")):
    entities["button_" + name] = {
        "parent": "buttons", "ui": {"fill_x": True, "padding": 12, "color": [0.01, 0.025, 0.04], "opacity": 0.72,
                                    "corner_radius": 4},
        "text": {"value": value, "size": 28, "font": TITLE, "color": WHITE},
        "button": {"hover_color": [0.75, 0.22, 0.02], "pressed_color": [1, 0.4, 0.05], "selected": name == "race"}}
write("scenes/main.scene.json", {"entities": entities})

# --- Smaller files ------------------------------------------------------------------------------
write("project.json", {
    "name": "Golden Gate Drone", "main_scene": "scenes/main.scene.json", "width": 1280, "height": 720,
    "audio_groups": {"music": 0.5, "effects": 0.9},
    "actions": {
        "throttle": ["pad1_left_y", "w", "-s"], "yaw": ["pad1_left_x", "d", "-a"],
        "pitch": ["pad1_right_y", "up", "-down"], "roll": ["pad1_right_x", "right", "-left"],
        "view": ["c", "pad1_y"], "mode": ["m", "pad1_x"], "reset": ["r", "pad1_b"],
        "pause": ["escape", "pad1_start"]}})
write("terrain/golden_gate.terrain.json", {"heights": "terrain/height.png", "size": [6000, 300, 6000]})
materials = {
    "aerial": {"base_color": [1, 1, 1], "roughness": 0.95, "base_color_texture": "terrain/aerial.jpg"},
    "sea": {"base_color": [0.010, 0.040, 0.045], "roughness": 0.08, "waves": 0.45, "wave_length": 40},
    "blur": {"base_color": [0.1, 0.5, 0.8], "roughness": 0.5, "transparency": "fade", "opacity": 0.12, "double_sided": True},
    "gate_next": {"base_color": [0.02, 0.02, 0.02], "emissive": [9, 2.6, 0.2]},
    "gate_later": {"base_color": [0.02, 0.02, 0.02], "emissive": [0.15, 1.1, 1.8]},
    "gate_done": {"base_color": [0.02, 0.05, 0.03], "emissive": [0.03, 0.3, 0.08]}}
for name, value in materials.items():
    write(f"materials/{name}.material.json", value)

write("prefabs/gate.prefab.json", {"entities": {
    "gate": {"transform": {}, "mesh": {"source": "meshes/gate.glb"}, "collider": {"shape": "mesh"}},
    "light": {"parent": "gate", "mesh": {"source": "meshes/gate_light.glb",
                                         "material": "materials/gate_later.material.json", "casts_shadows": False}}}})
drone = {
    "drone": {"transform": {}, "mesh": {"source": "meshes/drone.glb"},
              "collider": {"size": [0.36, 0.12, 0.36], "friction": 0.8, "bounce": 0.2},
              "rigid_body": {"mass": 0.7, "gravity": 0, "damping": 0, "angular_damping": 0},
              "script": {"source": "scripts/drone.lua"}},
    "motor": {"parent": "drone", "audio_source": {"clip": "sounds/motor.wav", "loop": True, "volume": 0, "group": "effects"}},
    "wind": {"parent": "drone", "audio_source": {"clip": "sounds/wind.wav", "loop": True, "volume": 0, "group": "effects"}},
    "sparks": {"parent": "drone", "particles": {"look": "spark", "emitting": False, "life": 0.7, "speed": 7, "spread": 180,
               "gravity": 1, "size": 0.05, "end_size": 0.02, "stretch": 0.03, "color": [1, 0.6, 0.2], "glow": 20}},
    "spray": {"parent": "drone", "particles": {"emitting": False, "life": 0.9, "speed": 4, "spread": 180, "gravity": 0.7,
              "size": 0.4, "end_size": 1.8, "opacity": 0.6, "color": [0.8, 0.85, 0.9], "end_color": [0.8, 0.85, 0.9]}},
    "smoke": {"parent": "drone", "particles": {"emitting": False, "rate": 30, "life": 1.6, "speed": 0.5, "spread": 180,
              "gravity": -0.1, "size": 0.15, "end_size": 1.1, "opacity": 0.6, "color": [0.05, 0.05, 0.05], "end_color": [0.3, 0.3, 0.3]}}}
for i, (x, z) in enumerate(((0.118, -0.118), (-0.118, -0.118), (0.118, 0.118), (-0.118, 0.118))):
    drone[f"prop_{i + 1}"] = {"parent": "drone", "transform": {"position": [x, 0.044, z]},
                              "mesh": {"source": "meshes/prop.glb"}}
    drone[f"blur_{i + 1}"] = {"parent": "drone", "transform": {"position": [x, 0.046, z]},
                              "mesh": {"source": "meshes/blur.glb", "material": "materials/blur.material.json",
                                       "casts_shadows": False}}
write("prefabs/drone.prefab.json", {"entities": drone})
