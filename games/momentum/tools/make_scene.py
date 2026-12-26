"""Writes the materials, the scene, and scripts/places.lua, which tells the director where things are. usage: make_scene.py"""
import json
import math
import pathlib
import random

from layout import BALL, PANE, PIECES, even, rail_path

root = pathlib.Path(__file__).parent.parent
rng = random.Random(7)


def write(path, value):
    (root / path).write_text(json.dumps(value, indent=1) + "\n")


# --- Materials -------------------------------------------------------------------------------------------
def material(name, **fields):
    write(f"materials/{name}.material.json", fields)


def surface(name, images, tiling, color=(1, 1, 1), roughness=1.0, metallic=0.0, normal=1.0):
    material(name, base_color=list(color), roughness=roughness, metallic=metallic, tiling=tiling, normal_strength=normal,
             base_color_texture=f"textures/{images}_color.jpg", normal_texture=f"textures/{images}_normal.jpg",
             metallic_roughness_texture=f"textures/{images}_rough.jpg")


material("chrome", base_color=[0.80, 0.80, 0.81], metallic=1, roughness=0.035)
material("gold", base_color=[0.95, 0.62, 0.24], metallic=1, roughness=0.09)
material("copper", base_color=[0.90, 0.42, 0.24], metallic=1, roughness=0.12)
material("black", base_color=[0.012, 0.012, 0.014], roughness=0.06)
material("gold_brushed", base_color=[0.95, 0.62, 0.24], metallic=1, roughness=0.30, finish="brushed", finish_strength=0.9)
material("red", base_color=[0.55, 0.010, 0.008], metallic=0.65, roughness=0.36, finish="clear_coat", finish_roughness=0.03)
material("glass", base_color=[0.42, 0.62, 0.57], roughness=0.02, transparency="glass", opacity=0.10, refraction=1.5, thickness=0.05)
material("glass_ball", base_color=[0.86, 0.96, 0.97], roughness=0.01, transparency="glass", opacity=0.05, refraction=1.5, thickness=0.35)
material("letters", base_color=[0.67, 0.67, 0.71], metallic=1, roughness=0.13, shader="shaders/cooling.glsl", parameters={"heat": 0})
material("string", base_color=[0.6, 0.6, 0.62], metallic=1, roughness=0.3)
material("floor_black", base_color=[0.010, 0.010, 0.011], roughness=0.11)
material("hot", base_color=[0.05, 0.02, 0.01], roughness=0.7, emissive=[5.0, 1.0, 0.10])
material("sand", base_color=[0.50, 0.30, 0.17], roughness=0.92, tiling=400, normal_strength=0.8,
         normal_texture="textures/ripples_normal.png")
surface("table", "wood_table_worn", 9, normal=0.8)
surface("bench_dark", "dark_wood", 7, roughness=0.75)
surface("hangar", "hangar_concrete_floor", 12, roughness=0.62)
surface("concrete_floor", "concrete_floor_worn_001", 10, roughness=0.55)
surface("block", "concrete_wall_006", 1)
material("steps", base_color=[0.62, 0.62, 0.63], roughness=0.28)
surface("stone", "concrete_wall_006", 1, (0.62, 0.56, 0.52))
surface("plate", "metal_plate_02", 10, roughness=0.7, metallic=1.0)
surface("road", "asphalt_04", 30, (0.16, 0.16, 0.18), roughness=0.17, normal=0.5)
NEON = {"pink": [14, 0.5, 5.2], "blue": [0.5, 4.6, 14], "amber": [14, 4.6, 0.6]}
for name, color in NEON.items():
    material(f"neon_{name}", base_color=[0.05, 0.05, 0.05], emissive=color)
for name, rough in (("crossing", 0.5), ("arrow", 0.5), ("dirt", 0.9)):
    material(name, base_color=[1, 1, 1], roughness=rough, base_color_texture=f"textures/{name}.png", transparency="fade")
material("puddle", base_color=[0.012, 0.013, 0.015], roughness=0.03, base_color_texture="textures/puddle.png", transparency="fade")
material("crack", base_color=[1, 1, 1], roughness=0.9, base_color_texture="textures/crack.png", normal_texture="textures/crack_normal.png", transparency="fade")
material("neon_off", base_color=[0.35, 0.35, 0.36], roughness=0.25)

# --- The sets, far from each other ------------------------------------------------------------------------
entities, places = {}, {}
SETS = {"studio": 0, "bench": 300, "works": 600, "glass": 900, "forge": 1200, "wall": 1500, "flood": 1800, "neon": 2200,
        "sea": 6000, "desert": -2500}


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


def floor(set_name, look, size=60, friction=0.6):
    add(set_name, "floor", (0, -0.5, 0), size=(size, 1, size), mesh=mesh("cube", look), collider={"friction": friction})


def ball(set_name, name, at, radius, look="chrome", body="kinematic", mass=20, mirror=True):
    more = {"mirror": {"radius": round(radius * 1.1, 3), "resolution": 512}} if mirror else {}
    add(set_name, name, at, size=(radius * 2,) * 3, mesh=mesh("ball", look), collider={"shape": "sphere", "radius": 0.5, "bounce": 0.2},
        rigid_body={"type": body, "mass": mass}, **more)


def decal(set_name, name, look, at, size, turn=0):
    """On the floor"""
    add(set_name, name, at, (-90, turn, 0), decal={"material": f"materials/{look}.material.json", "size": [*size, 0.6]})


def light(set_name, name, at, turn, **fields):
    add(set_name, name, at, turn, light=fields)


# The black studio: the first and the last pictures
floor("studio", "floor_black", 80)
ball("studio", "ball", (0, 0.5, 0), 0.5)
add("studio", "letters", mesh=mesh("letters", "letters"))
light("studio", "glow", (0, 1.0, 1.6), (0, 0, 0), type="point", intensity=60, range=16, color=[1, 0.40, 0.12], radius=0.5, shadows=False)
light("studio", "strip", (0, 3, 2), (-60, 0, 0), type="area", width=0.5, height=5, intensity=60, range=30, color=[1, 0.95, 0.88])
light("studio", "front", (0, 4.6, 2.6), (-52, 0, 0), type="area", width=9, height=0.7, intensity=46, range=30, color=[1, 0.94, 0.86])
light("studio", "low", (0, 0.12, 3.2), (14, 0, 0), type="area", width=9, height=0.2, intensity=16, range=30, color=[0.45, 0.66, 1], shadows=False)
light("studio", "rim", (-5, 3.2, -6), (-22, -140, 0), type="area", width=3, height=1.2, intensity=70, range=40, color=[0.62, 0.78, 1])

# The workbench: a rail, and dominoes in curves
floor("bench", "table", 44)
add("bench", "rail", mesh=mesh("rail"))
path = even(rail_path(), 0.05)
ball("bench", "ball", path[0], BALL, mass=6)
places["rail"] = [[round(v, 3) for v in p] for p in path[::2]]
line = [(6.6 + i * 0.25, 0.0) for i in range(9)]
x, z, heading = 8.6, 0.0, 0.0
for length, bend in ((3.5, 0.0), (7.0, 0.42), (13.5, -0.44), (8.0, 0.0)):
    for _ in range(round(length / 0.05)):
        heading += bend * 0.05
        x, z = x + math.cos(heading) * 0.05, z + math.sin(heading) * 0.05
        line.append((x, z))
line = [(px, pz) for px, _, pz in even([(px, 0, pz) for px, pz in line], 0.44)]
start_z = path[-1][2]
for i, (px, pz) in enumerate(line):
    ax, az = line[max(i - 1, 0)]
    bx, bz = line[min(i + 1, len(line) - 1)]
    turn = -math.degrees(math.atan2(bz - az, bx - ax)) + 90
    add("bench", f"domino_{i:02d}", (px, 0.502, pz + start_z), (0, turn, 0), mesh=mesh("domino"),
        collider={"size": [0.5, 1.0, 0.14], "friction": 0.22}, rigid_body={"mass": 1.0, "gravity": 2.4})
places["dominoes"] = len(line)
light("bench", "window", (-9, 13, -13), (-42, -145, 0), type="spot", inner_angle=17, outer_angle=24, intensity=3400, range=60, color=[1, 0.86, 0.66], radius=0.12)

# The clockwork, and Newton's cradle next to it
floor("works", "bench_dark", 60)
GEARS = [("gear_big", 0, 0, 0, 1), ("gear_small", 3.2, 0, 0, -3), ("gear_big", 5.463, 2.263, 0, 1), ("gear_small", -2.263, 2.263, 0, -3), ("gear_big", -2.263, 5.463, 0, 1)]
for i, (kind, px, py, pz, _) in enumerate(GEARS):
    add("works", f"gear_{i}", (px - 1, py + 2.95, pz), mesh=mesh(kind))
add("works", "plate", (1, 5, -1.1), size=(18, 14, 0.3), mesh=mesh("cube", "plate"))
add("works", "cradle", (0, 0, 14), mesh=mesh("cradle"))
for i in range(5):
    add("works", f"swing_{i}", ((i - 2) * 0.502, 3.4, 14), size=(1, 1, 1))
    entities[f"works_drop_{i}"] = {"parent": f"works_swing_{i}", "transform": {"position": [0, -2.3, 0], "scale": [0.5, 0.5, 0.5]}, "mesh": mesh("ball", "chrome")}
    entities[f"works_cap_{i}"] = {"parent": f"works_swing_{i}", "transform": {"position": [0, -2.3, 0]}, "mesh": mesh("cradle_cap")}
    # Two wires in a V, from the rails down to the cap of the ball
    for side in (-1, 1):
        rail, cap = (0, 1.1), (-2.0, 0.022)  # height and distance to the side
        down, across = rail[0] - cap[0], rail[1] - cap[1]
        entities[f"works_string_{i}_{'ab'[side > 0]}"] = {
            "parent": f"works_swing_{i}",
            "transform": {"position": [0, round((rail[0] + cap[0]) / 2, 4), round(side * (rail[1] + cap[1]) / 2, 4)],
                          "rotation": [round(side * math.degrees(math.atan2(across, down)), 3), 0, 0], "scale": [0.012, round(math.hypot(across, down), 3), 0.012]},
            "mesh": mesh("cylinder", "string", casts_shadows=False)}
entities["works_drop_0"]["mirror"] = {"radius": 0.28, "resolution": 512}
light("works", "key", (7, 9, 9), (-35, 38, 0), type="area", width=3, height=3, intensity=190, range=40, color=[1, 0.80, 0.58])
light("works", "side", (-8, 5, 18), (-15, -50, 0), type="area", width=1, height=5, intensity=70, range=30, color=[0.55, 0.75, 1], shadows=False)

# Three panes of glass, and one more for the finale
floor("glass", "hangar", 60)
for p, pz in enumerate((0, -9, -18, 60)):
    if p == 3:
        add("glass", "floor_2", (0, -0.5, 60), size=(60, 1, 60), mesh=mesh("cube", "hangar"), collider={"friction": 0.6})
    add("glass", f"frame_{p}", (0, 2.1, pz), mesh=mesh("frame"))
    for i, ((cx, cy), cell) in enumerate(PIECES):
        reach = max(math.hypot(*c) for c in cell)
        add("glass", f"piece_{p}_{i:02d}", (cx, cy + 2.1, pz), mesh=mesh(f"glass/piece_{i:02d}", "glass", casts_shadows=reach > 0.2),
            collider={"shape": "hull", "friction": 0.3, "bounce": 0.15}, rigid_body={"type": "static", "mass": round(0.1 + reach * 2, 2)})
ball("glass", "ball", (0, 2.1, 14), 0.42, mass=200)
del entities["glass_ball"]["collider"], entities["glass_ball"]["rigid_body"]  # It must not push the pieces twice
light("glass", "sun", (9, 11, -10), (-40, 138, 0), type="spot", inner_angle=24, outer_angle=34, intensity=5200, range=70, color=[1, 0.88, 0.70], radius=0.15)

# The forging press
floor("forge", "concrete_floor", 50)
add("forge", "anvil", mesh=mesh("anvil"))
add("forge", "ram", (0, 4.2, 0), mesh=mesh("ram"))
add("forge", "billet", (0, 1.5, 0), size=(0.75, 0.6, 0.75), mesh=mesh("cylinder", "hot", casts_shadows=False))
light("forge", "heat", (0, 1.6, 0), (0, 0, 0), type="point", intensity=90, range=22, color=[1, 0.36, 0.08], radius=0.3)
light("forge", "back", (-7, 7, -8), (-32, -140, 0), type="area", width=2, height=4, intensity=230, range=40, color=[0.45, 0.65, 1])
add("forge", "sparks", (0, 1.35, 0), (90, 0, 0), particles={
    "look": "spark", "emitting": False, "life": 1.1, "speed": 11, "spread": 88, "radius": 0.5, "gravity": 1.2, "drag": 0.9,
    "size": 0.030, "end_size": 0.008, "stretch": 0.022, "color": [1, 0.62, 0.26], "end_color": [1, 0.18, 0.03], "glow": 60})
# Each blow has a swarm of its own, because the last one is still in the air
for i in range(2):
    add("forge", f"swarm_{i}", (0, 1.4, 0), (90, 0, 0), swarm={
        "count": 30000, "box": [0.9, 0.1, 0.9], "round": True, "life": 2.4, "loop": False, "start": 100000, "speed": 13, "spread": 96, "gravity": 1, "drag": 0.7,
        "turbulence": 0.25, "turbulence_size": 0.9, "lands": True, "ground": -1.39, "bounce": 0.42, "size": 0.008, "end_size": 0.3, "stretch": 0.014,
        "color": [1, 0.66, 0.28], "end_color": [1, 0.14, 0.02], "brightness": 9, "seed": i})
decal("forge", "crack", "crack", (1.6, 0, 2.6), (3.2, 3.2), 25)
decal("forge", "dirt", "dirt", (0, 0, 0.5), (9, 8), 70)
add("forge", "smoke", (0, 1.4, 0), (90, 0, 0), particles={
    "look": "smoke", "emitting": False, "life": 2.6, "speed": 1.6, "spread": 70, "radius": 0.8, "gravity": -0.05, "drag": 1.0,
    "size": 0.4, "end_size": 1.9, "opacity": 0.10, "color": [0.30, 0.28, 0.27], "end_color": [0.25, 0.25, 0.25]})

# A wall of blocks, and the ball that goes through it
floor("wall", "concrete_floor", 60, 0.7)
row_count, wide = 12, 11
for row in range(row_count):
    for column in range(wide):
        px = (column - (wide - 1) / 2) * 0.8 + (0.2 if row % 2 else -0.2)
        add("wall", f"block_{row:02d}_{column:02d}", (px, 0.2 + row * 0.4, 0), (rng.choice((0, 180)), rng.choice((0, 180)), 0), mesh=mesh("block", "block"),
            collider={"size": [0.796, 0.398, 0.396], "friction": 0.6}, rigid_body={"mass": 12})
ball("wall", "ball", (0, 2.4, 20), 0.95, mass=2000)
light("wall", "sun", (-10, 12, -9), (-38, -133, 0), type="spot", inner_angle=24, outer_angle=34, intensity=4600, range=70, color=[1, 0.84, 0.62], radius=0.15)
add("wall", "dust", (0, 2.4, 0), particles={
    "look": "smoke", "emitting": False, "life": 3.6, "speed": 4.5, "spread": 100, "radius": 1.6, "drag": 1.6, "gravity": 0.02,
    "size": 0.6, "end_size": 3.4, "opacity": 0.22, "color": [0.62, 0.58, 0.53], "end_color": [0.55, 0.52, 0.48]})
add("wall", "grit", (0, 2.4, 0), particles={
    "look": "smoke", "emitting": False, "life": 1.8, "speed": 9, "spread": 75, "radius": 1.3, "drag": 0.3, "gravity": 1,
    "size": 0.05, "end_size": 0.03, "opacity": 1, "color": [0.5, 0.47, 0.43], "end_color": [0.5, 0.47, 0.43]})

add("wall", "swarm", (0, 2.4, 0), (0, 0, 0), swarm={
    "look": "solid", "count": 150000, "box": [2.6, 2.6, 0.5], "round": True, "life": 6, "loop": False, "start": 100000, "speed": 17, "spread": 62, "gravity": 1, "drag": 0.5,
    "turbulence": 0.3, "turbulence_size": 1.5, "lands": True, "ground": -2.39, "bounce": 0.3, "size": 0.013, "end_size": 0.7, "color": [0.55, 0.51, 0.46], "end_color": [0.55, 0.51, 0.46]})
decal("wall", "crack", "crack", (2.2, 0, -4.6), (4, 4), 40)
decal("wall", "dirt", "dirt", (-1.5, 0, -3.5), (8, 7), 10)

# Hundreds of balls over a stair
add("flood", "floor", (0, -0.5, 10), size=(60, 1, 60), mesh=mesh("cube", "floor_black"), collider={"friction": 0.4})
for i in range(9):
    add("flood", f"step_{i}", (0, 0.4 * (9 - i), -9 + i * 1.5), size=(18, 0.8 * (9 - i), 1.5), mesh=mesh("cube", "steps"), collider={"friction": 0.4, "bounce": 0.5})
looks, count = ("chrome", "chrome", "glass_ball", "gold_brushed", "black", "red", "red", "glass_ball"), 0
for layer in range(9):
    for a in range(9):
        for b in range(5):
            radius = rng.choice((0.22, 0.28, 0.34, 0.42))
            at = ((a - 4) * 1.15 + rng.uniform(-0.12, 0.12), 11 + layer * 1.0 + rng.uniform(-0.05, 0.05), -10.5 + b * 1.1 + rng.uniform(-0.1, 0.1))
            add("flood", f"ball_{count:03d}", at, size=(radius * 2,) * 3, mesh=mesh("sphere" if radius < 0.3 else "ball_far", rng.choice(looks)),
                collider={"shape": "sphere", "radius": 0.5, "bounce": 0.62, "friction": 0.3}, rigid_body={"type": "static", "mass": round(40 * radius ** 3 * 8, 2)})
            count += 1
places["flood"] = count
entities["flood_ball_202"]["mirror"] = {"radius": 0.5, "resolution": 128}
entities["flood_ball_202"]["transform"]["scale"] = [0.9, 0.9, 0.9]
entities["flood_ball_202"]["mesh"] = mesh("ball", "chrome")
light("flood", "key", (8, 14, 10), (-42, 40, 0), type="area", width=5, height=5, intensity=560, range=60, color=[1, 0.93, 0.84])
light("flood", "spot", (-7, 12, 8), (-42, -38, 0), type="spot", inner_angle=22, outer_angle=38, intensity=900, range=50, color=[1, 0.95, 0.88], radius=0.06)
light("flood", "rim", (-11, 9, -13), (-25, -140, 0), type="area", width=2, height=6, intensity=420, range=60, color=[0.5, 0.7, 1], shadows=False)

# Light gates over a wet road
add("neon", "floor", (0, -0.5, -170), size=(140, 1, 420), mesh=mesh("cube", "road"), collider={})
names = list(NEON)
for i in range(26):
    kind = names[(i // 2) % 3]
    add("neon", f"gate_{i:02d}", (0, 0, -14 * i), mesh=mesh("gate", casts_shadows=False))
    add("neon", f"tube_{i:02d}", (0, 0, -14 * i), mesh=mesh("gate_tube", f"neon_{kind}", casts_shadows=False))
    peak = max(NEON[kind])
    for side in (-1, 1):
        light("neon", f"lamp_{i:02d}_{'ab'[side > 0]}", (side * 3.1, 2.5, -14 * i), (0, 90 * side, 0), type="area", width=0.15, height=4.5, intensity=34, range=15,
              color=[round(c / peak, 3) for c in NEON[kind]])
    if i % 2 == 0:
        decal("neon", f"arrow_{i:02d}", "arrow", (rng.choice((-1.6, 1.6)), 0, -14 * i - 6), (1.5, 3.6))
    if i % 4 == 1:
        decal("neon", f"crossing_{i:02d}", "crossing", (0, 0, -14 * i - 5), (6.4, 2.8))
    decal("neon", f"puddle_{i:02d}", "puddle", (rng.uniform(-2.6, 2.6), 0, -14 * i - rng.uniform(1, 12)), (rng.uniform(3, 5.5),) * 2, rng.uniform(0, 360))
add("neon", "rain", (0, 8, -170), swarm={
    "count": 110000, "fill": True, "around_camera": True, "box": [34, 16, 34], "speed": 11, "wind": [1.2, 0, 0], "size": 0.0045, "stretch": 0.018, "color": [0.55, 0.68, 1], "end_color": [0.55, 0.68, 1], "brightness": 2.5})
ball("neon", "ball", (0, 0.8, 20), 0.8)
add("neon", "spray", (0, 0.1, 20), (35, 180, 0), particles={
    "look": "smoke", "emitting": False, "rate": 600, "life": 0.5, "speed": 7, "spread": 38, "radius": 0.3, "gravity": 0.8, "drag": 0.8, "inherit": 0.35,
    "size": 0.05, "end_size": 0.35, "opacity": 0.30, "color": [0.8, 0.85, 0.9], "end_color": [0.7, 0.75, 0.8]})

# The sea, and one ball in its waves
add("sea", "water", (0, 0, 0), water={"width": 6000, "length": 6000, "wind": 10, "direction": 30, "fetch": 9000, "waves": 1.0, "choppiness": 1.15, "foam": 1.1,
                                      "color": [0.010, 0.060, 0.075], "clarity": 6})
ball("sea", "ball", (0, 3.2, 0), 1.6)

# The desert: the same dominoes, but as tall as houses
add("desert", "dunes", (0, -1.5, 0), mesh={"source": "terrain/dunes.terrain.json", "material": "materials/sand.material.json"}, collider={"shape": "mesh", "friction": 0.8})
write("terrain/dunes.terrain.json", {"heights": "terrain/dunes.png", "size": [1600, 46, 1600]})
for i in range(13):
    add("desert", f"slab_{i:02d}", (0, 9.4, -8.6 * i), mesh=mesh("monolith", "stone"), collider={"size": [7, 18, 2.4], "friction": 0.5}, rigid_body={"mass": 400})
    add("desert", f"dust_{i:02d}", (0, 1, -8.6 * i - 14), (90, 0, 0), particles={
        "look": "smoke", "emitting": False, "life": 5, "speed": 7, "spread": 88, "radius": 4, "drag": 1.3, "gravity": 0.01,
        "size": 3, "end_size": 13, "opacity": 0.30, "color": [0.80, 0.62, 0.46], "end_color": [0.80, 0.64, 0.50]})
ball("desert", "ball", (0, 7, 90), 7, mass=5000)
add("desert", "wake", (0, 1, 90), (25, 180, 0), particles={
    "look": "smoke", "emitting": False, "rate": 60, "life": 4, "speed": 6, "spread": 50, "radius": 3, "drag": 1.0, "gravity": 0.01,
    "size": 2.5, "end_size": 11, "opacity": 0.26, "color": [0.80, 0.62, 0.46], "end_color": [0.80, 0.64, 0.50]})

# --- What belongs to no set --------------------------------------------------------------------------------
entities["camera"] = {"transform": {"position": [0, 1, 4]}, "camera": {"fov": 30, "near": 0.05, "far": 4000, "f_stop": 1.0, "focus": 4, "shutter": 0.012, "sharpness": 0.4},
                      "film": {"look": "film", "contrast": 1.08, "saturation": 1.05, "vignette": 0.35, "grain": 0.025, "fringe": 0.25, "streaks": 0.2},
                      "script": {"source": "scripts/director.lua"}}
entities["sky"] = {"environment": {"image": "skies/studio_small_09.hdr", "intensity": 0.1, "occlusion_radius": 1}}
entities["air"] = {"fog": {}}
entities["places"] = {"script": {"source": "scripts/places.lua"}}
entities["music"] = {"audio_source": {"clip": "sounds/momentum.ogg", "play_on_start": False, "group": "music"}}
entities["dark"] = {"ui": {"fill_x": True, "fill_y": True, "opacity": 1}}
entities["word"] = {"ui": {"anchor": "center"}, "text": {"value": "", "size": 270, "font": "fonts/Anton-Regular.ttf", "align": "center"}}
entities["line"] = {"ui": {"anchor": "center", "y": 430}, "text": {"value": "", "size": 60, "shadow": 0.8, "font": "fonts/Michroma-Regular.ttf", "align": "center"}}

write("scenes/main.scene.json", {"entities": entities})
write("project.json", {"name": "Momentum", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "picture_aspect": 2.39, "render_scale": 0.85,
                       "audio_groups": {"music": 0.78, "effects": 0.7}, "actions": {"quit": ["escape", "pad1_back"], "again": ["space", "pad1_start"]}})


def lua(value):
    if isinstance(value, dict):
        return "{" + ", ".join(f"{k} = {lua(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list):
        return "{" + ", ".join(lua(v) for v in value) + "}"
    return json.dumps(value)


places["sets"] = SETS
places["pieces"] = [[round(cx, 3), round(cy, 3)] for (cx, cy), _ in PIECES]
places["members"] = {s: [n for n, e in entities.items() if n.startswith(s + "_") and any(c in e for c in ("mesh", "light", "decal", "water", "swarm"))] for s in SETS}
lines = "".join(f"shared.{name} = {lua(value)}\n" for name, value in places.items())
(root / "scripts" / "places.lua").write_text("-- Written by tools/make_scene.py. Where things are, for the director.\n" + lines)
print(len(entities), "entities")
