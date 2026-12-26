"""Writes the materials, the scene, and scripts/places.lua, which tells the director where things are. Then run `kiln format`. usage: make_scene.py"""
import json
import math
import pathlib
import random

root = pathlib.Path(__file__).parent.parent
rng = random.Random(11)


def write(path, value):
    (root / path).write_text(json.dumps(value, indent=1) + "\n")


# --- Materials -------------------------------------------------------------------------------------------
def material(name, **fields):
    write(f"materials/{name}.material.json", fields)


def surface(name, images, tiling, color=(1, 1, 1), roughness=1.0, normal=1.0):
    fields = {"base_color": list(color), "roughness": roughness, "tiling": tiling, "normal_strength": normal}
    if (root / f"textures/{images}_color.jpg").exists():
        fields |= {"base_color_texture": f"textures/{images}_color.jpg", "normal_texture": f"textures/{images}_normal.jpg",
                   "metallic_roughness_texture": f"textures/{images}_rough.jpg"}
    else:
        fields |= {"base_color_texture": f"textures/{images}_diff.jpg", "normal_texture": f"textures/{images}_nor_gl.jpg"}
    material(name, **fields)


# Each finish, and what came closest before
material("paint_old", base_color=[0.42, 0.012, 0.010], roughness=0.30)
material("paint", base_color=[0.42, 0.012, 0.010], metallic=0.65, roughness=0.38, finish="clear_coat", finish_roughness=0.03)
material("steel_old", base_color=[0.62, 0.61, 0.59], metallic=1, roughness=0.36)
material("steel", base_color=[0.62, 0.61, 0.59], metallic=1, roughness=0.36, finish="brushed", finish_strength=0.95)
material("cloth_old", base_color=[0.34, 0.010, 0.025], roughness=0.95)
material("cloth", base_color=[0.34, 0.010, 0.025], roughness=0.95, finish="cloth", finish_roughness=0.35, finish_tint=0.35)
material("skin_old", base_color=[0.66, 0.40, 0.29], roughness=0.42)
material("skin", base_color=[0.66, 0.40, 0.29], roughness=0.42, finish="skin", spread=0.035)
for name, bend in (("glass_old", {}), ("glass", {"refraction": 1.45})):
    material(name, base_color=[0.90, 0.97, 0.98], roughness=0.02, transparency="glass", opacity=0.05, thickness=1.0, **bend)
material("ice", base_color=[0.75, 0.92, 1.0], roughness=0.32, transparency="glass", opacity=0.08, thickness=1.1, refraction=1.35)
material("ice_old", base_color=[0.75, 0.92, 1.0], roughness=0.32, transparency="glass", opacity=0.08)
material("panel", base_color=[1, 1, 1], roughness=0.8, base_color_texture="textures/panel.png", emissive=[0.55, 0.55, 0.55], emissive_texture="textures/panel.png")
material("floor_black", base_color=[0.010, 0.010, 0.011], roughness=0.13)
material("floor_dull", base_color=[0.012, 0.012, 0.014], roughness=0.42)
material("plaster", base_color=[0.60, 0.59, 0.57], roughness=0.5)
material("marble", base_color=[0.72, 0.70, 0.67], roughness=0.32)
material("change", base_color=[0.60, 0.59, 0.57], roughness=0.5, shader="shaders/glow_edge.glsl")
material("liquid", base_color=[0.90, 0.88, 0.85], metallic=1, roughness=0.06, shader="shaders/liquid.glsl", parameters={"strength": 0.02}, reach=0.05)
material("rubber", base_color=[0.02, 0.02, 0.02], roughness=0.8)
surface("rock", "aerial_rocks_02", 130, (0.80, 0.76, 0.72), 0.92)
surface("grass", "leafy_grass", 260, (0.62, 0.74, 0.46), 0.95)
material("coast", base_color=[1, 1, 1], layers=["materials/grass.material.json", "materials/rock.material.json"], layer_weights="terrain/coast_layers.png")
material("sea_old", base_color=[0.012, 0.060, 0.075], roughness=0.10, waves=0.35, wave_length=11)
surface("concrete", "concrete_wall_006", 1)
surface("hall_floor", "hangar_concrete_floor", 10, roughness=0.45)
surface("court_floor", "concrete_wall_006", 1, (1.0, 0.97, 0.92), roughness=0.9)
surface("brick", "dark_brick_wall", 4, (0.85, 0.80, 0.76))
surface("road", "asphalt_04", 1, (0.42, 0.42, 0.45), roughness=0.62, normal=0.8)
for name, color in (("room_white", (0.72, 0.70, 0.66)), ("room_red", (0.62, 0.05, 0.03)), ("room_blue", (0.03, 0.14, 0.60)), ("room_green", (0.06, 0.42, 0.10)),
                    ("room_gold", (0.80, 0.42, 0.05))):
    material(name, base_color=list(color), roughness=0.7)
for name, rough in (("poster_1", 0.6), ("poster_2", 0.6), ("poster_3", 0.6), ("writing", 0.35), ("dirt", 0.9), ("crossing", 0.55), ("arrow", 0.55)):
    material(name, base_color=[1, 1, 1], roughness=rough, base_color_texture=f"textures/{name}.png", transparency="fade")
material("puddle", base_color=[0.012, 0.013, 0.015], roughness=0.03, base_color_texture="textures/puddle.png", transparency="fade")
for name in ("crack", "hole"):
    material(name, base_color=[1, 1, 1], roughness=0.9, base_color_texture=f"textures/{name}.png", normal_texture=f"textures/{name}_normal.png", transparency="fade")

# --- The places, far from each other ----------------------------------------------------------------------
entities, places = {}, {}
# When the pianist strikes the first note of each half bar, in seconds. The film counts in these
places["marks"] = [1.43, 3.58, 5.71, 7.81, 9.95, 12.1, 14.25, 16.41, 18.57, 20.71, 22.84, 24.98, 27.11, 29.28, 31.41, 33.54, 35.68, 37.82, 40.0, 42.15, 44.31, 46.44, 48.63, 50.83, 52.97, 55.15, 57.35, 59.54, 61.72, 63.91, 66.1, 68.3, 70.45, 72.64, 74.85, 77.1, 79.33, 81.52, 83.71, 85.89, 88.08, 90.28, 92.46, 94.7, 96.96, 99.22, 101.64, 104.05, 106.25, 108.43, 110.63, 112.86, 115.05, 117.28, 119.49, 121.69, 123.85, 126.09, 128.31, 130.55, 132.75, 134.95, 137.19, 139.43, 141.65, 143.9, 146.2, 148.6, 151.9]
SETS = {"coast": 0, "court": 3150, "alley": 3300, "rooms": 3600, "hall": 3900, "shader": 4200, "dust": 4500, "car": 4800, "steel": 4860, "cloth": 4920, "skin": 4980, "glass": 5040}
LEFT, RIGHT = {"compare_side": {"side": "left"}}, {"compare_side": {"side": "right"}}


def add(set_name, name, at=(0, 0, 0), turn=(0, 0, 0), size=(1, 1, 1), **components):
    x, y, z = at
    transform = {"position": [round(SETS[set_name] + x, 4), round(y, 4), round(z, 4)]}
    if any(turn):
        transform["rotation"] = [round(v, 3) for v in turn]
    if tuple(size) != (1, 1, 1):
        transform["scale"] = list(size)
    entities[f"{set_name}_{name}"] = {"transform": transform, **components}


def mesh(source, look="", **more):
    result = {"source": source if source in ("cube", "sphere", "plane", "cylinder") else f"meshes/{source}.glb", **more}
    if look:
        result["material"] = f"materials/{look}.material.json"
    return result


def both(set_name, name, at, old, new, turn=(0, 0, 0), size=(1, 1, 1)):
    """The same thing on both sides, but not made of the same."""
    add(set_name, name + "_old", at, turn, size, mesh=old, **LEFT)
    add(set_name, name, at, turn, size, mesh=new, **RIGHT)


def box(set_name, name, at, size, look):
    add(set_name, name, at, size=size, mesh=mesh("cube", look))


def blocks(set_name, name, places_of_blocks, size, look):
    """Cubes in a row instead of one long box, on which the images would be stretched. Turned at random, so that nobody sees them repeat."""
    path = f"terrain/{set_name}_{name}.copies.json"
    write(path, {"copies": [[round(v, 3) for v in at] + [rng.choice((0, 90, 180, 270)), size] for at in places_of_blocks]})
    add(set_name, name, mesh=mesh("cube", look, copies=path))


def light(set_name, name, at, turn=(0, 0, 0), side=None, **fields):
    add(set_name, name, at, turn, light=fields, **(side or {}))


# The coast: a lighthouse on an island, boats, and a tunnel that opens toward them
write("terrain/coast.terrain.json", {"heights": "terrain/coast.png", "size": [1400, 150, 1400]})
add("coast", "land", (0, -40, 0), mesh={"source": "terrain/coast.terrain.json", "material": "materials/coast.material.json"})
add("coast", "lighthouse", (22, 22.4, -44), mesh=mesh("lighthouse"))
add("coast", "sea_old", (200, 0, 0), size=(5000, 1, 5000), mesh=mesh("plane", "sea_old"), **LEFT)
add("coast", "sea", (200, 0, 0), water={"width": 5000, "length": 5000, "wind": 11, "direction": 200, "fetch": 4000, "waves": 1.0, "choppiness": 1.1, "foam": 1.2,
                                        "color": [0.012, 0.085, 0.100], "clarity": 6}, **RIGHT)
FLOATS = [("boat", 70, 62, 35), ("boat", 128, 20, 160), ("buoy", 52, 84, 0), ("buoy", 96, 104, 40), ("buoy", 160, 78, 80), ("buoy", 210, 40, 10)]
for i, (kind, px, pz, turn) in enumerate(FLOATS):
    both("coast", f"float_{i}", (px, 0, pz), mesh(kind), mesh(kind), (0, turn, 0))
places["floats"] = [[px, pz, turn, 7 if kind == "boat" else 1.6] for kind, px, pz, turn in FLOATS]
# The tunnel leads along -X, and ends high above the water
TX, TY, TZ = 170, 9.0, -30
row = [TX + 1.4 + i * 2.8 for i in range(22)]
blocks("coast", "tunnel_floor", [(x, TY - 1.4, TZ + z) for x in row for z in (-1.4, 1.4)], 2.8, "concrete")
blocks("coast", "tunnel_roof", [(x, TY + 5.4, TZ + z) for x in row for z in (-1.4, 1.4)], 2.8, "concrete")
blocks("coast", "tunnel_sides", [(x, TY + y, TZ + z) for x in row for z in (-3.7, 3.7) for y in (1.4, 4.2)], 2.8, "concrete")
blocks("coast", "tunnel_end", [(TX + 63, TY + y, TZ + z) for z in (-1.4, 1.4) for y in (1.4, 4.2)], 2.8, "concrete")
for i in range(9):
    for side in (-1, 1):
        box("coast", f"tunnel_rib_{i}{'ab'[side > 0]}", (TX + 1 + i * 6, TY + 2, TZ + side * 2.2), (0.5, 4, 0.25), "concrete")
    if i > 2:
        light("coast", f"tunnel_lamp_{i}", (TX + 4 + i * 6, TY + 3.7, TZ), (-90, 0, 0), type="area", width=0.2, height=1.2, intensity=1.1, range=9, color=[1, 0.72, 0.42], shadows=False)
add("coast", "tunnel_light", (TX + 30, TY + 2, TZ))
places["tunnel"] = [TX, TY, TZ]

# The studio: four finishes, and glass
for name in ("car", "steel", "cloth", "skin", "glass"):
    box(name, "floor", (0, -0.5, 0), (50, 1, 60), "floor_black")
for name, x, z in (("car", 0, 0),):
    both("car", "paint", (x, 0, z), mesh("car_paint", "paint_old"), mesh("car_paint", "paint"), (0, 32, 0))
    add("car", "rest", (x, 0, z), (0, 32, 0), mesh=mesh("car_rest"))
    for i, (wx, wz) in enumerate(((-0.78, -1.275), (0.78, -1.275), (-0.78, 1.275), (0.78, 1.275))):
        a = math.radians(32)
        add("car", f"wheel_{i}", (x + wx * math.cos(a) + wz * math.sin(a), 0.33, z - wx * math.sin(a) + wz * math.cos(a)), (0, 32 + (180 if wx > 0 else 0), 0), mesh=mesh("wheel"))
light("car", "top", (0, 4.2, 0.5), (-90, 0, 0), type="area", width=7, height=1.2, intensity=26, range=20, color=[1, 0.96, 0.92])
light("car", "side", (-5.5, 2.2, 4), (-10, -52, 0), type="area", width=0.5, height=4, intensity=60, range=24, color=[0.55, 0.75, 1])
light("car", "line", (-4.6, 2.3, 5.4), (-14, -40, 0), type="area", width=7, height=0.22, intensity=34, range=20, color=[1, 0.98, 0.95])
light("car", "back", (4.5, 2.6, -5), (-14, 138, 0), type="area", width=3, height=0.6, intensity=60, range=24, color=[1, 0.55, 0.3])
both("steel", "ball", (0, 1.05, 0), mesh("sphere", "steel_old"), mesh("sphere", "steel"), (0, 0, 24), (2.1, 2.1, 2.1))
# Only lamps with a small source show the scratches: the highlights of area lights are not stretched
for i, (x, y, z, turn, color) in enumerate(((-1.8, 2.9, 2.8, -33, [1, 0.80, 0.58]), (2.2, 1.9, 2.5, 41, [0.45, 0.70, 1]), (0.2, 0.5, 3.8, 3, [1, 1, 1]))):
    light("steel", f"lamp_{i}", (x, y, z), ((-28, -14, 8)[i], turn, 0), type="spot", inner_angle=20, outer_angle=34, intensity=(34, 26, 14)[i], range=9, color=color, radius=0.05)
light("steel", "top", (0, 4.4, -0.6), (-90, 0, 0), type="area", width=3, height=0.5, intensity=16, range=9, color=[0.9, 0.95, 1])
both("cloth", "sheet", (0, 0, 0), mesh("cloth", "cloth_old"), mesh("cloth", "cloth"), size=(1.35, 1.35, 1.35))
light("cloth", "a", (-2, 3.2, -2.4), (-35, -140, 0), type="area", width=1.4, height=1.4, intensity=52, range=14, color=[1, 0.86, 0.74])
light("cloth", "b", (2.6, 2.0, 1.4), (-14, 62, 0), type="area", width=0.8, height=1.6, intensity=15, range=14, color=[0.62, 0.76, 1])
both("skin", "head", (0, 1.14, 0), mesh("head", "skin_old"), mesh("head", "skin"), (0, 0, 0))
add("skin", "plinth", (0, 0, 0), mesh=mesh("plinth", "floor_black"))
light("skin", "a", (-1.5, 2.5, -1.9), (-22, -142, 0), type="area", width=0.4, height=0.8, intensity=24, range=10, color=[1, 0.90, 0.80])
light("skin", "b", (1.2, 1.8, 0.75), (-6, 58, 0), type="spot", inner_angle=16, outer_angle=30, intensity=34, range=10, color=[1, 0.78, 0.62], radius=0.03)
# Glass: a head whose lowest point is at 0.06, a vase, and a ball of ice in front of stripes
add("glass", "panel", (0, 1.9, -1.9), size=(7.6, 3.8, 0.1), mesh=mesh("cube", "panel"))
both("glass", "head", (0, 0.627, 0), mesh("head_glass", "glass_old"), mesh("head_glass", "glass"), (0, 180, 0), (1.55, 1.55, 1.55))
both("glass", "vase", (-1.75, 0.72, 0.2), mesh("vase", "glass_old"), mesh("vase", "glass"), size=(1.9, 1.9, 1.9))
both("glass", "ball", (1.8, 1.28, 0.2), mesh("sphere", "ice_old"), mesh("sphere", "ice"), size=(1.1, 1.1, 1.1))
box("glass", "table", (0, 0.36, 0.1), (5.4, 0.72, 1.3), "floor_black")
light("glass", "a", (-3, 3.4, 2.6), (-34, -40, 0), type="area", width=0.6, height=2.4, intensity=52, range=16, color=[1, 0.95, 0.9])
light("glass", "b", (3.4, 2.6, 2.4), (-18, 44, 0), type="area", width=0.4, height=2.6, intensity=40, range=16, color=[0.6, 0.8, 1])

# An alley at night. It runs along -Z
blocks("alley", "road", [(x, -1.5, 8.5 - i * 3) for x in (-3, 0, 3) for i in range(20)], 3, "road")
for side in (-1, 1):
    for i in range(6):
        box("alley", f"house_{i}{'ab'[side > 0]}", (side * 6.5, 4.5, 5 - i * 10), (4, 10, 9.98), "brick")
        for level in range(2):
            box("alley", f"ledge_{i}{level}{'ab'[side > 0]}", (side * 4.45, 3.4 + level * 3.0, 5 - i * 10), (0.35, 0.22, 9.98), "concrete")
box("alley", "end", (0, 4.5, -50), (14, 10, 1), "brick")
for i in range(12):
    side = 1 if i % 2 else -1
    add("alley", f"stall_{i}", (side * 3.35, 0, 1 - i * 3.9), (0, rng.uniform(-14, 14) + (-90 * side), 0), mesh=mesh("plinth", "concrete"))
    add("alley", f"stall_head_{i}", (side * 3.35, 1.05, 1 - i * 3.9), (0, rng.uniform(-24, 24) + (90 * side), 0), mesh=mesh("head", "marble"))
count = 0
for row in range(10):
    for column in range(5):
        px, py, pz = (column - 2) * 1.55 + (0.35 if row % 2 else -0.35), 3.35 - 0.42 * (1 - ((column - 2) / 2) ** 2) + rng.uniform(-0.05, 0.05), 3 - row * 4.7
        add("alley", f"lamp_{count:03d}", (px, py, pz), (0, rng.uniform(0, 90), 0), mesh=mesh("lantern", casts_shadows=False))
        glow = {"type": "point", "intensity": 3.0, "range": 6.5, "color": [1, rng.uniform(0.42, 0.52), rng.uniform(0.14, 0.22)], "radius": 0.12}
        near = row == 2
        if near:
            light("alley", f"glow_{count:03d}", (px, py - 0.45, pz), **glow)
        else:
            light("alley", f"glow_{count:03d}", (px, py - 0.45, pz), side=RIGHT, **glow)
            light("alley", f"glow_{count:03d}_old", (px, py - 0.45, pz), side=LEFT, shadows=False, **glow)
        count += 1
    box("alley", f"wire_{row}", (0, 3.33, 3 - row * 4.7), (9, 0.012, 0.012), "rubber")
# A courtyard where 100 lamps walk around 100 statues
blocks("court", "floor", [((c - 5.5) * 4, -2, (r - 5.5) * 4) for r in range(12) for c in range(12)], 4, "court_floor")
places["court"] = []
for i in range(100):
    row, column = divmod(i, 10)
    px, pz, start = (column - 4.5) * 4.2, (row - 4.5) * 4.2, rng.uniform(0, 360)
    places["court"].append([px, pz, round(start, 1), rng.choice((-1, 1))])
    add("court", f"plinth_{i:02d}", (px, 0, pz), mesh=mesh("plinth", "concrete"))
    add("court", f"head_{i:02d}", (px, 1.05, pz), (0, rng.uniform(0, 360), 0), mesh=mesh("head", "marble"))
    add("court", f"lamp_{i:02d}", (px, 1.65, pz), mesh=mesh("lantern", casts_shadows=False), size=(0.5, 0.5, 0.5))
    color = [0.35, 0.72, 1] if rng.random() < 0.2 else [1, 0.52, 0.20]
    glow = {"type": "point", "intensity": 8, "range": 4.5, "color": color, "radius": 0.04}
    # Before, there was room for 32 shadow maps, and a point light takes 6
    if i in (44, 45, 54, 55, 64):
        light("court", f"glow_{i:02d}", (px, 1.4, pz), **glow)
    else:
        light("court", f"glow_{i:02d}", (px, 1.4, pz), side=RIGHT, **glow)
        light("court", f"glow_{i:02d}_old", (px, 1.4, pz), side=LEFT, shadows=False, **glow)

# Decals. The first number is when it appears, in half bars of music since the chapter began
DECALS = [(0.0, "crossing", (0, 0, -6), (-90, 0, 0), (7.6, 3.2)), (0.5, "poster_1", (-4.5, 1.75, -4.4), (0, 90, 0), (1.25, 1.77)), (0.75, "poster_2", (-4.5, 1.72, -6.0), (0, 90, 3), (1.25, 1.77)),
          (1.0, "poster_3", (-4.5, 1.76, -7.6), (0, 90, -2), (1.25, 1.77)), (1.5, "puddle", (1.5, 0, -8.8), (-90, 30, 0), (5.5, 5.5)), (2.0, "writing", (4.5, 1.72, -8.0), (0, -90, 0), (6.4, 2.4)),
          (2.5, "dirt", (4.5, 2.2, -13.6), (0, -90, 0), (4, 3.2)), (2.75, "dirt", (-4.5, 2.2, -11.2), (0, 90, 0), (4, 3.2)), (3.0, "arrow", (0.1, 0, -11.4), (-90, 0, 0), (1.6, 3.2)),
          (3.5, "crack", (4.5, 1.9, -4.4), (0, -90, 40), (2.4, 2.4))]
for i in range(9):
    DECALS.append((4.0 + i * 0.18, "hole", (4.5, 1.55 + 0.34 * math.sin(i * 2.1), -5.6 - i * 0.62), (0, -90, i * 47), (0.40, 0.40)))
for i, (beat, look, at, turn, size) in enumerate(DECALS):
    # Walls are not all in one line, so the boxes reach far
    add("alley", f"decal_{i:02d}", at, turn, decal={"material": f"materials/{look}.material.json", "size": [*size, 1.3], "order": 1 if look in ("poster_1", "poster_2", "poster_3", "writing") else 0 if look in ("dirt", "puddle") else 2}, **RIGHT)
places["decals"] = [d[0] for d in DECALS]

# Four rooms in a row, each with one lamp that shines on a colored wall. Seen along -Z
COLORS = ["room_red", "room_gold", "room_green", "room_blue"]
for i, color in enumerate(COLORS):
    z = -9 * i
    box("rooms", f"floor_{i}", (0, -0.25, z), (9.4, 0.5, 9), "room_white")
    box("rooms", f"roof_{i}", (0, 4.45, z), (9.4, 0.5, 9), "room_white")
    box("rooms", f"left_{i}", (-4.6, 2.1, z), (0.4, 4.2, 9), color if i % 2 == 0 else "room_white")
    box("rooms", f"right_{i}", (4.6, 2.1, z), (0.4, 4.2, 9), "room_white" if i % 2 == 0 else color)
    side = -1 if i % 2 == 0 else 1
    light("rooms", f"lamp_{i}", (-side * 1.2, 4.0, z + 0.5), (-38, -90 * side, 0), type="spot", inner_angle=26, outer_angle=48, intensity=150, range=14, color=[1, 0.93, 0.84], radius=0.06)
    add("rooms", f"plinth_{i}", (side * 2.6, 0, z - 2.2), (0, 15, 0), mesh=mesh("plinth", "room_white"))
    add("rooms", f"head_{i}", (side * 2.6, 1.06, z - 2.2), (0, 180 + side * 30, 0), mesh=mesh("head", "plaster"))
    both("rooms", f"probes_{i}", (0, 2.1, z), {}, {})
    del entities[f"rooms_probes_{i}_old"], entities[f"rooms_probes_{i}"]["mesh"]
    entities[f"rooms_probes_{i}"]["light_probes"] = {"size": [9, 4.2, 9], "spacing": 1.1}
for i in range(5):
    z = 4.5 - 9 * i
    if i in (0, 4):
        box("rooms", f"wall_{i}", (0, 2.1, z), (9.4, 4.2, 0.3), "room_white")
        continue
    for name, x, y, w, h in (("a", -3.05, 2.1, 3.3, 4.2), ("b", 3.05, 2.1, 3.3, 4.2), ("c", 0, 3.65, 2.8, 1.1)):
        box("rooms", f"wall_{i}{name}", (x, y, z), (w, h, 0.3), "room_white")
add("rooms", "probes_old", (0, 2.1, 0), light_probes={"size": [9, 4.2, 9], "spacing": 1.1}, **LEFT)

# A hall of heads, with walls that hide most of them
box("hall", "floor", (0, -0.5, -40), (90, 1, 110), "hall_floor")
box("hall", "back", (0, 6, -92), (90, 14, 1), "concrete")
ROWS, COLUMNS = 20, 16
copies = [[round((c - (COLUMNS - 1) / 2) * 2.1, 3), 0, round(-r * 2.1, 3), round(rng.uniform(-10, 10), 1), 1] for r in range(ROWS) for c in range(COLUMNS)]
write("terrain/heads.copies.json", {"copies": copies})
places["heads"] = len(copies)
add("hall", "heads", (0, 1.06, -12), (0, 180, 0), mesh=mesh("head", "marble", copies="terrain/heads.copies.json"))
add("hall", "plinths", (0, 0, -12), (0, 180, 0), mesh=mesh("plinth", "concrete", copies="terrain/heads.copies.json"))
entities["hall_heads"]["transform"]["position"][2] = entities["hall_plinths"]["transform"]["position"][2] = -12 - 2.1 * (ROWS - 1)
for i in range(7):
    for k in range(8):
        box("hall", f"wall_{i}{k}", ((k - 3.5) * 8.4 + (2.1 if i % 2 else -2.1), 2.6, -17.25 - i * 8.4), (5.2, 5.2, 0.4), "concrete")
light("hall", "sun", (0, 20, 0), (-48, 34, 0), type="directional", intensity=2.6, color=[1, 0.90, 0.78], shadow_distance=70)

# Shaders: a head that turns into light, and one of liquid metal
box("shader", "floor", (0, -0.5, 0), (60, 1, 60), "floor_black")
for name, x, new in (("change", -1.15, mesh("head", "change", parameters={"height": 0})), ("liquid", 1.15, mesh("head", "liquid"))):
    add("shader", f"plinth_{name}", (x, 0, 0), mesh=mesh("plinth", "concrete"))
    both("shader", name, (x, 1.04, 0), mesh("head", "plaster"), new, (0, 180, 0), (1.3, 1.3, 1.3))
light("shader", "a", (-3.2, 4.0, 3.2), (-36, -44, 0), type="area", width=2.4, height=1.6, intensity=52, range=16, color=[1, 0.90, 0.8])
light("shader", "b", (4.0, 2.4, -2.6), (-14, 122, 0), type="area", width=0.5, height=3, intensity=60, range=16, color=[0.45, 0.68, 1])
light("shader", "c", (4.2, 2.2, 3.6), (-4, 50, 0), type="area", width=0.6, height=4, intensity=36, range=16, color=[1, 0.35, 0.55])
light("shader", "d", (0.6, 5.2, 0.8), (-90, 0, 0), type="area", width=5, height=2.4, intensity=26, range=16, color=[0.75, 0.86, 1])
light("shader", "e", (-1.4, 0.5, 5.2), (10, -12, 0), type="area", width=4, height=0.25, intensity=16, range=16, color=[0.4, 0.9, 1], shadows=False)

# A million particles around a head. Before, one emitter had 4000 at most
box("dust", "floor", (0, -0.5, 0), (120, 1, 120), "floor_dull")
add("dust", "plinth", (0, 0, 0), size=(1.4, 1.0, 1.4), mesh=mesh("plinth", "floor_black"))
add("dust", "head", (0, 1.05, 0), (0, 180, 0), (1.6, 1.6, 1.6), mesh=mesh("head", "marble"))
add("dust", "swarm", (0, 1.9, 0), (90, 0, 0), swarm={"look": "glow", "count": 700000, "box": [15, 0.9, 15], "round": True, "life": 7, "speed": 0.12, "spread": 180, "swirl": 95, "turbulence": 0.45,
    "turbulence_size": 2.2, "turbulence_speed": 0.5, "size": 0.011, "end_size": 0.4, "color": [1, 0.42, 0.12], "end_color": [0.12, 0.35, 1], "brightness": 3}, **RIGHT)
add("dust", "burst", (0, 1.9, 0), (90, 0, 0), swarm={"look": "glow", "count": 300000, "box": [1.2, 1.4, 1.2], "round": True, "life": 4.5, "loop": False, "start": 100000, "speed": 13, "spread": 180, "gravity": 0.55,
    "drag": 0.9, "turbulence": 0.7, "turbulence_size": 1.8, "lands": True, "bounce": 0.45, "size": 0.014, "end_size": 0.3, "stretch": 0.012, "color": [1, 0.62, 0.25], "end_color": [1, 0.10, 0.35], "brightness": 5}, **RIGHT)
add("dust", "swarm_old", (0, 1.9, 0), (90, 0, 0), particles={"look": "spark", "emitting": False, "rate": 900, "life": 4.0, "speed": 0.5, "spread": 180, "radius": 5, "size": 0.045, "end_size": 0.02,
    "color": [1, 0.5, 0.2], "end_color": [0.2, 0.4, 1], "glow": 24}, **LEFT)
add("dust", "burst_old", (0, 1.9, 0), (90, 0, 0), particles={"look": "spark", "emitting": False, "life": 3, "speed": 11, "spread": 180, "radius": 0.6, "gravity": 0.55, "drag": 0.9, "size": 0.03, "end_size": 0.01,
    "stretch": 0.02, "color": [1, 0.62, 0.25], "end_color": [1, 0.1, 0.35], "glow": 40}, **LEFT)
light("dust", "a", (-3.4, 4.4, 3.0), (-36, -48, 0), type="area", width=1.2, height=1.2, intensity=34, range=16, color=[1, 0.6, 0.35])
light("dust", "b", (3.6, 3.4, -3.2), (-6, 132, 0), type="spot", inner_angle=10, outer_angle=20, intensity=160, range=16, color=[0.4, 0.6, 1], radius=0.1)

# --- What belongs to no place --------------------------------------------------------------------------------
film = {"look": "film", "contrast": 1.10, "saturation": 1.08, "vignette": 0.30, "grain": 0.015, "fringe": 0.10, "streaks": 0.2}
lens = {"fov": 40, "near": 0.05, "far": 6000, "f_stop": 0, "focus": 4}
entities["camera"] = {"transform": {"position": [0, 1, 4]}, "camera": {**lens, "sharpness": 0.35}, "film": film,
                      "compare": {"split": 0.5, "left_camera": "camera_old", "line": 3}, "script": {"source": "scripts/director.lua"}}
entities["camera_old"] = {"camera": {**lens, "sharpness": 0}, "film": film}
entities["sky_old"] = {"environment": {"image": "skies/dusk.hdr", "intensity": 1, "occlusion_radius": 1}, **LEFT}
entities["sky"] = {"environment": {"occlusion_radius": 1}, **RIGHT}
entities["fog"] = {"fog": {}}
entities["places"] = {"script": {"source": "scripts/places.lua"}}
entities["music"] = {"audio_source": {"clip": "sounds/prelude.ogg", "play_on_start": False, "group": "music"}}

# Titles
FONT, WIDE = "fonts/Anton-Regular.ttf", "fonts/Michroma-Regular.ttf"
# What is compared stands on a dark plate at the line, and is read from there to the outside. The director moves both plates
for side, other in (("left", "right"), ("right", "left")):
    entities[f"plate_{side}"] = {"ui": {"anchor": f"bottom_{other}", "y": -54, "width": 620, "height": 146, "padding": 20}}
    entities[f"value_{side}"] = {"parent": f"plate_{side}", "ui": {"anchor": f"top_{other}", "y": -6}, "text": {"value": "", "size": 50, "font": FONT, "align": other}}
    entities[f"cost_{side}"] = {"parent": f"plate_{side}", "ui": {"anchor": f"bottom_{other}"}, "text": {"value": "", "size": 30, "font": WIDE, "align": other}}
entities["cover"] = {"ui": {"fill_x": True, "fill_y": True, "opacity": 1}}
entities["bar"] = {"ui": {"anchor": "center", "width": 3, "height": 0, "color": [1, 1, 1], "opacity": 0}}
entities["big"] = {"ui": {"anchor": "center", "y": -20}, "text": {"value": "", "size": 150, "font": FONT, "align": "center", "shadow": 0.5}}
entities["small"] = {"ui": {"anchor": "center", "y": 110}, "text": {"value": "", "size": 34, "font": WIDE, "align": "center", "shadow": 0.8}}

write("scenes/main.scene.json", {"entities": entities})
write("project.json", {"name": "The Divide", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "render_scale": 0.58,
                       "picture_aspect": 1.7778, "audio_groups": {"music": 1.0}, "actions": {"quit": ["escape", "pad1_back"], "again": ["space", "pad1_start"]}})


def lua(value):
    if isinstance(value, dict):
        return "{" + ", ".join(f"{k} = {lua(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list):
        return "{" + ", ".join(lua(v) for v in value) + "}"
    return json.dumps(value)


places["sets"] = SETS
places["members"] = {s: [n for n, e in entities.items() if n.startswith(s + "_") and any(c in e for c in ("mesh", "light", "decal", "water", "swarm", "light_probes"))] for s in SETS}
lines = "".join(f"shared.{name} = {lua(value)}\n" for name, value in places.items())
(root / "scripts" / "places.lua").write_text("-- Written by tools/make_scene.py. Where things are, for the director.\n" + lines)
print(len(entities), "entities")
