"""Writes the materials and the scenes: the house at night for the game, and the same house in plain light to check images.

usage: make_scene.py [--flat]
With --flat, no piece uses its images, and the house shows the plain colors of its materials.
"""
import json
import math
import pathlib
import random
import sys

from dressing import NAMES as DRESSING
from garden import FENCE, GATE, LAND, LIMB, LOW, height
from garden import NAMES as GARDEN
from make_meshes import PIECES, make_all
from plan import *

ROOT = pathlib.Path(__file__).resolve().parent.parent
FLAT = "--flat" in sys.argv


def kiln(x, y, z):
    """From the plan, where Z is up, to Kiln, where Y is up."""
    return [round(x, 4), round(z, 4), round(-y, 4)]


def material(name):
    """The material of a piece, from the images that tools/make_images.py made."""
    if FLAT or not (ROOT / f"images/{name}_color.png").exists() and not (ROOT / f"images/{name}_color.jpg").exists():
        return None
    ending = "png" if (ROOT / f"images/{name}_color.png").exists() else "jpg"
    data = {"base_color": [1, 1, 1], "roughness": 1, "metallic": 1, "base_color_texture": f"images/{name}_color.{ending}",
            "normal_texture": f"images/{name}_normal.jpg", "metallic_roughness_texture": f"images/{name}_rough.jpg"}
    if name.startswith("glass_"):
        data.update(transparency="glass", metallic=0)
    if name.startswith(("curl_", "curtain_a", "curtain_b", "curtain_c", "leaves", "rug_", "blanket")):
        data.update(transparency="cutout", double_sided=True)
    if name == "cobweb":
        data.update(transparency="fade", double_sided=True)
    if name.startswith(("grass_", "weed")):
        data.update(double_sided=True, shader="shaders/wind.glsl", parameters={"strength": 0.16, "speed": 1.0}, reach=0.3)
    if name in ("curtain_a", "curtain_b", "curtain_c", "cobweb"):
        data.update(shader="shaders/wind.glsl", parameters={"strength": 0.05 if name == "cobweb" else 0.007, "speed": 0.6}, reach=0.1)
    if name in ("curtain_a", "curtain_b", "curtain_c"):
        data.update(finish="cloth", finish_strength=0.15, finish_roughness=0.4, finish_tint=0.8)
    path = f"materials/{name}.material.json"
    (ROOT / path).write_text(json.dumps(data, indent=2) + "\n")
    return path


def mesh(name, **more):
    out = {"source": f"meshes/{name}.glb"}
    path = material(name)
    if path:
        out["material"] = path
    return {**out, **more}


entities = {}


def fixed(name, solid=True):
    entities[name] = {"mesh": mesh(name)}
    if solid:
        entities[name]["collider"] = {"shape": "mesh"}


def thing(entity, name, x, y, z=0.0, turn=0.0, tilt=(0, 0), solid=True, **more):
    """Something that the game can move: it has a shape that physics can push around later."""
    entities[entity] = {"transform": {"position": kiln(x, y, z), "rotation": [tilt[0], turn, tilt[1]]}, "mesh": mesh(name, **more)}
    if solid:
        entities[entity]["collider"] = {"shape": "mesh"}


def house():
    make_all()
    solid = ("lining_", "ceiling_", "floor_", "siding_", "spandrel", "stair_", "fireplace", "patio", "porch_deck", "porch_rail", "foundation", "doorframe_", "roof_boards", "roof_trim", "chimney")
    loose = ("door_", "curl_")
    placed = {"table", "chair", "armchair", "side_table", "wardrobe", "wardrobe_door", "bed_double", "mattress", "bed_child", "bed_iron", "lamp", "picture", "trunk", "crate",
              "coat_rack", "toy_blocks", "stove", "pantry_door", "bathtub", "basin", "lavatory", "bath_cabinet"}
    for name in PIECES:
        if name.startswith(loose) or name in placed or name in GARDEN or name in DRESSING:
            continue
        fixed(name, name.startswith(solid) or name in ("counter", "sink", "pantry", "roof_frame"))
        if name.startswith("glass_"):
            entities[name]["mesh"]["casts_shadows"] = False
        if name.startswith("window_") or name.startswith("boards_"):
            entities[name]["collider"] = {"shape": "mesh"}
    for name in PIECES:
        if name.startswith("curl_"):
            entities[name] = {"mesh": mesh(name)}

    for name, d in DOORS.items():
        # The leaf is drawn along +X from its hinge. Closed, it lies in the wall on the side that it opens to
        s = d["a"] + 0.001 if d["hinge"] == "a" else d["b"] - 0.001
        off = d["at"] + d["side"] * (d["thick"] / 2 - 0.02)
        x, y = (s, off) if d["axis"] == "x" else (off, s)
        closed = {("x", "a"): 0, ("x", "b"): 180, ("y", "a"): 90, ("y", "b"): -90}[d["axis"], d["hinge"]]
        # The way to turn so that it swings toward its side
        way = {("x", "a"): 1, ("x", "b"): -1, ("y", "a"): -1, ("y", "b"): 1}[d["axis"], d["hinge"]] * d["side"]
        entities[f"door_{name}"] = {"transform": {"position": kiln(x, y, d["z"] + 0.004), "rotation": [0, round(closed + way * d["open"], 2), -d["sag"]]},
                                    "mesh": mesh(f"door_{name}"), "collider": {"shape": "hull"}, "rigid_body": {"type": "kinematic"}}

    # Furniture, room by room
    thing("armchair", "armchair", 1.15, 2.95, turn=-128)
    thing("side_table_living", "side_table", 0.62, 3.75)
    thing("chair_living", "chair", 3.75, 1.45, 0.035, turn=70, tilt=(-88, 0))
    thing("picture_living", "picture", 1.18, 4.525, 0.004, turn=0, tilt=(-9, 0))
    thing("table_dining", "table", 2.30, 6.85, turn=7)
    thing("chair_dining_1", "chair", 1.75, 6.02, turn=172)
    thing("chair_dining_2", "chair", 2.75, 7.75, turn=-14)
    thing("chair_dining_3", "chair", 0.85, 5.35, turn=118)
    thing("stove", "stove", 8.44, 5.36, turn=-90)
    thing("pantry_door", "pantry_door", 5.236, 6.218, 0.004, turn=-90 + 40, tilt=(0, -1.0))
    thing("coat_rack", "coat_rack", 7.05, 4.598, 1.62, turn=0, tilt=(0, 2.5), solid=False)
    thing("lavatory_toilet", "lavatory", 8.34, 2.302, turn=180)
    thing("bed_main", "bed_double", 1.25, 1.36, UPPER, turn=180)
    thing("mattress_main", "mattress", 1.30, 1.42, UPPER + 0.375, turn=176, tilt=(1.0, 0.6))
    thing("wardrobe", "wardrobe", 2.60, 3.30, UPPER)
    thing("wardrobe_door", "wardrobe_door", 2.052, 3.028, UPPER, turn=-104, tilt=(0, -1.2))
    thing("bed_child", "bed_child", 5.30, 7.40, UPPER, turn=0)
    thing("toy_blocks", "toy_blocks", 6.55, 5.75, UPPER, solid=False)
    thing("bed_small", "bed_iron", 0.72, 7.32, UPPER, turn=0)
    thing("chair_small", "chair", 2.12, 6.30, UPPER, turn=-75)
    thing("bathtub", "bathtub", 3.05, 7.45, UPPER, turn=90)
    thing("basin", "basin", 4.698, 6.25, UPPER, turn=-90)
    thing("bath_cabinet", "bath_cabinet", 4.698, 6.25, UPPER + 1.30, turn=-90, tilt=(1.5, 0), solid=False)
    thing("lavatory_bath", "lavatory", 4.698, 7.45, UPPER, turn=-90)
    thing("trunk", "trunk", 1.35, 5.95, ATTIC, turn=22)
    thing("crate_1", "crate", 7.55, 3.15, ATTIC, turn=-12)
    thing("crate_2", "crate", 7.62, 3.72, ATTIC, turn=30)
    thing("chair_attic", "chair", 3.05, 2.55, ATTIC, turn=155)
    lamps = {"living": (2.45, 2.40, 0), "dining": (2.35, 6.75, 0), "kitchen": (6.55, 6.45, 0), "hall": (6.25, 2.30, 0), "main": (2.45, 1.90, UPPER), "small": (1.35, 6.65, UPPER), "bath": (3.72, 6.30, UPPER),
             "child": (6.05, 6.05, UPPER), "landing": (6.75, 2.60, UPPER)}
    for name, (x, y, z) in lamps.items():
        thing(f"lamp_{name}", "lamp", x, y, z + CEILING - 0.0005, turn=len(name) * 40, solid=False)
    dress()
    if FLAT:
        entities["ground"] = {"transform": {"position": [WIDTH / 2, GROUND, -DEPTH / 2], "scale": [60, 1, 60]}, "mesh": {"source": "plane"}, "collider": {"shape": "mesh"}}
    else:
        grounds()


def write(path, data):
    (ROOT / path).parent.mkdir(exist_ok=True)
    (ROOT / path).write_text(json.dumps(data, indent=2) + "\n")
    return path


def on_wall(entity, name, room, side, s, z, roll=0.0, off=0.002, **more):
    """Hangs something on a wall of a room. Its back is on y = 0, and it looks toward -y."""
    xs, ys = [q[0] for q in ROOMS[room]["poly"]], [q[1] for q in ROOMS[room]["poly"]]
    x, y, turn = {"north": (s, max(ys) - off, 0), "south": (s, min(ys) + off, 180), "west": (min(xs) + off, s, 90), "east": (max(xs) - off, s, -90)}[side]
    thing(entity, name, x, y, ROOMS[room]["z"] + z, turn=turn, tilt=(0, roll), solid=False, **more)


def dress():
    """What lies, hangs, and stands around. Nothing here is in the way of the player."""
    def lay(entity, name, x, y, z=0.0, turn=0.0, tilt=(0, 0), **more):
        thing(entity, name, x, y, z + 0.0015, turn=turn, tilt=tilt, solid=False, **more)

    for window, parts in {"living_a": "ab", "living_b": "c", "dining_w": "ab", "main_a": "a", "main_b": "ab", "main_w": "c", "landing": "b", "small_n": "ab", "child_n": "b", "child_e": "a"}.items():
        w = WINDOWS[window]
        x, y, turn = {("x", True): (w["c"], 0.2, 0), ("x", False): (w["c"], DEPTH - 0.2, 180), ("y", True): (0.2, w["c"], -90), ("y", False): (WIDTH - 0.2, w["c"], 90)}[w["axis"], w["at"] == 0]
        roll = {"main_a": 7, "child_n": -5}.get(window, 0)  # a rod that came loose at one end
        for part in ("rod", *parts):
            thing(f"curtain_{window}_{part}", f"curtain_{part}", x, y, w["z"] + w["h"] + 0.17, turn=turn, tilt=(0, roll if part == "rod" else 0), solid=False)

    webs = {"living": [("sw", 1.0), ("ne", 0.8)], "dining": [("nw", 1.1), ("se", 0.75)], "kitchen": [("se", 0.9)], "hall": [("sw", 0.9), ("nw", 0.7)], "main": [("se", 1.15), ("nw", 0.8)], "small": [("ne", 1.0)], "bath": [("nw", 0.7)],
            "child": [("sw", 0.95)], "landing": [("nw", 0.85), ("se", 1.0)]}
    for room, corners in webs.items():
        xs, ys = [q[0] for q in ROOMS[room]["poly"]], [q[1] for q in ROOMS[room]["poly"]]
        for corner, size in corners:
            x, y, turn = {"sw": (min(xs), min(ys), 0), "se": (max(xs), min(ys), 90), "ne": (max(xs), max(ys), 180), "nw": (min(xs), max(ys), -90)}[corner]
            thing(f"cobweb_{room}_{corner}", "cobweb", x, y, ROOMS[room]["z"] + CEILING - 0.03, turn=turn, solid=False, casts_shadows=False)
            entities[f"cobweb_{room}_{corner}"]["transform"]["scale"] = [1.45 * size] * 3

    lay("rug_living", "rug_living", 2.15, 2.10, turn=4)
    lay("rug_hall", "rug_runner", 6.32, 2.55, turn=91)
    lay("rug_main", "rug_main", 2.95, 1.45, UPPER, turn=-8)
    on_wall("picture_farm", "picture_field", "living", "north", 2.42, 1.42, roll=-2.5)
    on_wall("picture_wedding", "picture_pair", "landing", "north", 4.55, 1.38, roll=1.5)
    on_wall("picture_girl", "picture_small", "dining", "north", 1.35, 1.45, roll=-4)
    on_wall("drawings", "drawings", "child", "west", 5.36, 1.18)
    lay("clock", "clock", 2.12, 4.50, 1.215, turn=5), lay("candle_mantel", "candle", 2.92, 4.49, 1.215)
    lay("candle_table", "candle", 2.33, 6.86, 0.752), lay("dishes", "dishes", 2.30, 6.85, 0.752, turn=7), lay("bottle_table", "glass_bottle", 2.62, 6.98, 0.752, turn=40)
    lay("plant", "plant", 0.60, 3.76, 0.600, turn=30), lay("books_living", "books", 1.85, 3.35, turn=25), lay("papers_living", "papers", 3.20, 3.55, turn=70)
    lay("leaves_living", "leaves", 2.75, 3.75, 0.004, turn=10), lay("leaves_hall", "leaves", 6.45, 0.80, 0.0, turn=80), lay("leaves_hall_2", "leaves", 5.25, 1.55, 0.0, turn=190)
    lay("papers_dining", "papers", 3.90, 7.75, turn=200), lay("leaves_dining", "leaves", 0.85, 7.35, turn=0), lay("shards_dining", "glass_shards", 0.55, 6.85, turn=90)
    lay("coat", "coat", 6.94, 4.530, 1.715, turn=3)
    lay("kettle", "kettle", 8.27, 5.52, 0.807, turn=140), lay("pan", "pan", 8.63, 5.19, 0.807, turn=200), lay("leaves_kitchen", "leaves", 5.60, 7.85, turn=60), lay("shards_kitchen", "glass_shards", 7.65, 8.18, 0.88, turn=10)
    lay("shards_kitchen_2", "glass_shards", 7.55, 7.62, turn=120), lay("bottle_kitchen", "glass_bottle", 8.55, 7.35, 0.88), lay("papers_kitchen", "papers", 6.05, 5.35, turn=130)
    lay("pillow", "pillow", 1.02, 0.68, UPPER + 0.505, turn=6), lay("pillow_2", "pillow", 1.66, 0.74, UPPER + 0.500, turn=-24), lay("blanket", "blanket", 1.28, 1.40, UPPER + 0.462, turn=-2)
    lay("papers_main", "papers", 3.65, 2.70, UPPER, turn=20)
    lay("teddy", "teddy", 6.80, 6.35, UPPER, turn=-24), lay("leaves_child", "leaves", 7.95, 7.05, UPPER, turn=33), lay("leaves_child_2", "leaves", 6.45, 7.90, UPPER, turn=100), lay("shards_child", "glass_shards", 8.45, 6.45, UPPER, turn=80)
    lay("papers_child", "papers", 5.90, 5.35, UPPER, turn=250), lay("papers_small", "papers", 1.35, 6.80, UPPER, turn=300), lay("shards_small", "glass_shards", 0.52, 6.75, UPPER, turn=85)
    lay("leaves_bath", "leaves", 3.85, 8.02, UPPER, turn=15), lay("leaves_landing", "leaves", 6.75, 0.62, UPPER, turn=95)
    lay("books_attic", "books", 2.15, 5.65, ATTIC, turn=200), lay("papers_attic", "papers", 2.05, 6.35, ATTIC, turn=40), lay("leaves_attic", "leaves", 7.35, 6.70, ATTIC, turn=20), lay("candle_attic", "candle", 1.20, 5.92, ATTIC + 0.45)
    if FLAT:
        return
    write("materials/puddle.material.json", {"base_color": [1, 1, 1], "roughness": 1, "base_color_texture": "images/puddle_color.png", "metallic_roughness_texture": "images/puddle_rough.png", "transparency": "fade"})
    for name, x, y, z, w, d, turn in (("kitchen", 7.35, 7.10, 0, 1.9, 1.5, 0), ("child", 7.45, 6.90, UPPER, 2.1, 1.6, 35), ("attic", 7.35, 6.35, ATTIC, 1.5, 1.2, 80), ("patio", 6.90, 10.2, -0.54, 1.9, 1.6, 10), ("dining", 0.95, 7.0, 0, 0.9, 1.0, 130)):
        entities[f"puddle_{name}"] = {"transform": {"position": kiln(x, y, z), "rotation": [-90, turn, 0]}, "decal": {"material": "materials/puddle.material.json", "size": [w, d, 0.10], "angle": 40}}


def grounds():
    """The land around the house, and what grows on it."""
    rng = random.Random("grounds")
    look = lambda name: {"base_color": [1, 1, 1], "roughness": 1, "tiling": 86, "base_color_texture": f"images/{name}_color.jpg", "normal_texture": f"images/{name}_normal.jpg", "metallic_roughness_texture": f"images/{name}_rough.jpg"}
    layers = [write(f"materials/{name}.material.json", look(name)) for name in ("ground", "path")]
    write("materials/land.material.json", {"base_color": [1, 1, 1], "roughness": 1, "layers": layers, "layer_weights": "images/land_layers.png"})
    write("meshes/land.terrain.json", {"heights": "images/land_height.png", "size": [LAND[0], LAND[1], LAND[0]]})
    entities["ground"] = {"transform": {"position": [WIDTH / 2, LOW, -DEPTH / 2]}, "mesh": {"source": "meshes/land.terrain.json", "material": "materials/land.material.json"}, "collider": {"shape": "mesh"}}
    for i, (density, distance, low, high) in enumerate(((7.0, 42, 0.7, 1.25), (15.0, 22, 0.7, 1.4), (1.6, 60, 0.7, 1.25))):
        entities[f"grass_{i + 1}"] = {"parent": "ground", "ground_cover": {"source": f"meshes/grass_{i + 1}.glb", "material": material(f"grass_{i + 1}"), "density": density, "distance": distance, "min_size": low, "max_size": high, "layer": 1,
                                                                           "seed": i}}
    entities["weeds"] = {"parent": "ground", "ground_cover": {"source": "meshes/weed.glb", "material": material("weed"), "density": 0.22, "distance": 50, "min_size": 0.7, "max_size": 1.3, "layer": 1, "seed": 9}}

    def stand(entity, name, x, y, turn=0.0, tilt=(0, 0), solid=True):
        thing(entity, name, x, y, height(x, y), turn=turn, tilt=tilt, solid=solid)

    tx, ty = -4.6, -5.2
    stand("tree_old", "tree_old", tx, ty)
    # The swing hangs from the limb, where it is 2.3 m from the trunk
    here = min(LIMB, key=lambda q: abs(q[0] - 2.3))
    thing("swing", "swing", tx + here[0], ty + here[1], height(tx, ty) + here[2] - 0.05, turn=-7, solid=False)
    entities["swing"]["script"] = {"source": "scripts/sway.lua"}
    # These throw the shade of their branches on the windows at the back
    stand("tree_back_1", "tree_2", -5.0, 13.6, turn=60), stand("tree_back_2", "tree_3", 1.6, 15.2, turn=200), stand("tree_side", "tree_1", 17.0, 2.5, turn=20)
    places = {name: [] for name in ("wood_1", "wood_2", "wood_3", "bush_1", "bush_2")}
    while sum(map(len, places.values())) < 330:
        a, r = rng.uniform(0, 2 * math.pi), 25 + 85 * rng.random() ** 0.8
        x, y = WIDTH / 2 + r * math.cos(a), DEPTH / 2 + r * math.sin(a)
        if abs(x - GATE) < 5 and y < 0 or rng.random() < 0.35 * (r < 45):
            continue
        name = rng.choices(list(places), (3, 4, 2, 1.4, 1.4))[0]
        places[name].append([x, y, rng.uniform(0, 360), rng.uniform(0.75, 1.45)])
    for x, y in ((-1.1, -0.9), (2.6, -1.0), (-1.3, 5.2), (-1.0, 8.9), (2.3, 9.7), (10.3, 7.7), (10.2, 1.4), (10.0, -2.3), (-7.5, -10.8), (0.5, -11.0), (15.8, -11.1), (13.4, 13.0)):
        places[rng.choice(("bush_1", "bush_2"))].append([x, y, rng.uniform(0, 360), rng.uniform(0.6, 1.0)])
    for name, all_ in places.items():
        write(f"meshes/{name}.copies.json", {"copies": [[round(x, 2), round(height(x, y), 3), round(-y, 2), round(turn), round(size, 2)] for x, y, turn, size in all_]})
        entities[f"{name}_all"] = {"mesh": mesh(name, copies=f"meshes/{name}.copies.json", casts_shadows=name.startswith("bush"))}
    # The fence, with the gate where the path goes through
    x0, x1, y0, y1 = FENCE
    runs = [((x0, y0), (GATE - 0.62, y0)), ((GATE + 0.62, y0), (x1, y0)), ((x0, y0), (x0, y1)), ((x1, y0), (x1, y1))]
    count = 0
    for (ax, ay), (bx, by) in runs:
        long, turn = math.hypot(bx - ax, by - ay), math.degrees(math.atan2(by - ay, bx - ax))
        for i in range(round(long / 2.45)):
            count += 1
            if rng.random() < 0.10:
                continue
            t = i * 2.45 / long
            lean = rng.gauss(0, 4) + (rng.choice((-24, 28)) if rng.random() < 0.10 else 0)
            stand(f"fence_{count}", rng.choices(("fence_1", "fence_2", "fence_3"), (4, 3, 2))[0], ax + (bx - ax) * t, ay + (by - ay) * t, turn=turn + rng.gauss(0, 1.2), tilt=(lean, rng.gauss(0, 1.2)))
    stand("gate", "gate", GATE - 0.60, y0, turn=62, tilt=(3, -4))


def player(flashlight):
    entities["player"] = {
        "transform": {"position": kiln(6.05, -3.4, GROUND + 1.10)},
        "collider": {"shape": "capsule", "radius": 0.22, "height": 1.30, "friction": 0}, "rigid_body": {"mass": 70, "lock_rotation": True, "gravity": 0},
        "script": {"source": "scripts/player.lua"}}
    entities["camera"] = {"parent": "player", "transform": {"position": [0, 0.5, 0]}, "camera": {"fov": 68, "near": 0.03, "far": 600}}
    entities["flashlight"] = {"parent": "camera", "transform": {"position": [0.16, -0.17, -0.05]}}
    if flashlight:
        entities["camera"]["camera"].update(bloom=0.09, exposure=0.7)
        entities["camera"]["auto_exposure"] = {"strength": 0.55, "min": -2.5, "max": 1.4, "to_dark": 3, "to_bright": 0.6}
        entities["camera"]["film"] = {"look": "film", "contrast": 1.06, "saturation": 0.92, "shadows": [0.92, 0.99, 1.10], "highlights": [1.03, 1.0, 0.95], "vignette": 0.32, "grain": 0.022, "fringe": 0.12}
        # A hot spot, the wide cone around it, and the faint light that the hand and the lens throw everywhere
        for part, light in {"spot": {"intensity": 18, "inner_angle": 2, "outer_angle": 17, "radius": 0.02}, "cone": {"intensity": 12, "inner_angle": 10, "outer_angle": 40, "radius": 0.03},
                            "spill": {"intensity": 1.0, "inner_angle": 20, "outer_angle": 80, "radius": 0.05}}.items():
            entities[f"flashlight_{part}"] = {"parent": "flashlight", "light": {"type": "spot", "color": [1.0, 0.93, 0.82], "range": 22, **light}}


def save(name, light, flashlight):
    scene = {**light}
    for own in [n for n in entities if n in ("player", "camera") or n.startswith("flashlight")]:
        del entities[own]
    player(flashlight)
    scene.update(entities)
    (ROOT / "scenes").mkdir(exist_ok=True)
    (ROOT / f"scenes/{name}.scene.json").write_text(json.dumps({"entities": scene}, indent=1) + "\n")


def gap_test():
    """A test that looks for gaps with rays, with the openings of the plan in it."""
    boxes = [[round(v, 3) for v in o] for o in openings(0.05)]
    places = {"living": (2.4, 2.4, 1.5), "dining": (2.4, 6.9, 1.5), "kitchen": (6.4, 6.4, 1.5), "hall": (6.3, 2.4, 1.5), "toilet": (8.3, 4.2, 1.5), "main": (2.6, 2.0, UPPER + 1.5), "small": (1.4, 6.0, UPPER + 1.5),
              "bath": (3.9, 6.0, UPPER + 1.5), "child": (6.2, 6.2, UPPER + 1.5), "landing": (6.8, 3.0, UPPER + 1.5), "corridor": (2.0, 4.15, UPPER + 1.5), "attic": (5.6, 4.3, ATTIC + 1.5)}
    lua = ["-- Written by tools/make_scene.py. From the middle of each room, rays go in all directions. A ray may only leave the house",
           "-- through a door, a window, or the hole in the roof. Coordinates are those of tools/plan.py.", "local OPENINGS = {"]
    lua += ["    {" + ", ".join(str(v) for v in b) + "}," for b in boxes] + ["}", "local PLACES = {"]
    lua += [f"    {n} = {{{x}, {y}, {round(z, 2)}}}," for n, (x, y, z) in places.items()] + ["}", f"local RUIN = {{{RUIN[0]}, {RUIN[1]}}}", """
local function leaves_through_an_opening(o, d)
    for _, b in ipairs(OPENINGS) do
        local near, far = 0, 60
        for i = 1, 3 do
            if math.abs(d[i]) < 1e-9 then
                if o[i] < b[i] or o[i] > b[i + 3] then near = 99 end
            else
                local t1, t2 = (b[i] - o[i]) / d[i], (b[i + 3] - o[i]) / d[i]
                near, far = math.max(near, math.min(t1, t2)), math.min(far, math.max(t1, t2))
            end
        end
        if near < far then return true end
    end
    -- The hole in the roof: about a meter around the place where water came in
    for t = 0.5, 6, 0.1 do
        local x, y, z = o[1] + d[1] * t, o[2] + d[2] * t, o[3] + d[3] * t
        if z > 5.4 and math.abs(x - RUIN[1]) < 1.1 and math.abs(y - RUIN[2]) < 1.3 then return true end
    end
    return false
end

function test_no_gap_shows_the_sky()
    step(1)
    local bad = {}
    for name, o in pairs(PLACES) do
        for i = 0, 5999 do
            local up = 1 - 2 * (i + 0.5) / 6000
            local around, flat = i * 2.399963, math.sqrt(1 - up * up)
            local d = {flat * math.cos(around), flat * math.sin(around), up}
            local hit = physics.raycast(vec3(o[1], o[3], -o[2]), vec3(d[1], d[3], -d[2]), 60)
            local out = not hit
            if hit and not out then
                local x, y = hit.point.x, -hit.point.z
                -- The soil below the floorboards is inside of the foundation, so it stays dark
                out = x < -0.05 or x > 9.05 or y < -0.05 or y > 8.65
            end
            if out and not leaves_through_an_opening(o, d) then
                bad[#bad + 1] = string.format("%s toward (%.2f, %.2f, %.2f)", name, d[1], d[2], d[3])
            end
        end
    end
    for i = 1, math.min(#bad, 12) do log(bad[i]) end
    expect(#bad == 0, #bad .. " rays leave the house through gaps")
end
"""]
    (ROOT / "tests/gaps.test.lua").write_text("\n".join(lua))


MOON = 225
night = {
    # The moon is opposite of the sun. At midnight of this day it stands 40 degrees high, and "north" puts it into the
    # northwest, so that it shines through the broken roof and into the rooms at the back and at the west side
    "sky": {"atmosphere": {"time": 0, "latitude": 50, "day": 81, "north": MOON, "moonlight": 2.2, "stars": 1.6, "haze": 2, "clouds": 0.36, "cloud_density": 0.5, "wind": 14, "wind_direction": 60}},
    "mist": {"transform": {"position": [0, GROUND, 0]}, "fog": {"color": [0.75, 0.85, 1.0], "density": 0.013, "height": 1.0, "falloff": 0.06, "shafts": 0.5}},
    # The moon of the sky is too weak for rooms, and brighter it would make a day of the night. This light comes from the
    # same place, and gives the beams through the windows
    "moon": {"transform": {"rotation": [-40, MOON, 0]}, "light": {"type": "directional", "color": [0.60, 0.76, 1.0], "intensity": 3.2, "angle": 0.5, "shadow_distance": 45}},
    "dust": {"swarm": {"look": "solid", "count": 9000, "fill": True, "around_camera": True, "box": [9, 5, 9], "speed": 0.012, "turbulence": 0.25, "turbulence_size": 0.8, "turbulence_speed": 0.12,
                       "size": 0.0022, "color": [0.9, 0.85, 0.75]}},
    "bounce_ground": {"transform": {"position": [4.5, 1.25, -4.3]}, "light_probes": {"size": [9.4, 3.0, 9.0], "spacing": 0.6}},
    "bounce_upper": {"transform": {"position": [4.5, 4.15, -4.3]}, "light_probes": {"size": [9.4, 3.0, 9.0], "spacing": 0.6}},
    "bounce_attic": {"transform": {"position": [4.5, 7.6, -4.3]}, "light_probes": {"size": [9.4, 4.2, 9.0], "spacing": 0.8}},
}
bright = {"sky": {"environment": {"color": [1, 1, 1], "intensity": 0.75, "occlusion_radius": 0.35}}, "sun": {"transform": {"rotation": [-48, 25, 0]}, "light": {"type": "directional", "intensity": 1.6, "shadow_distance": 40}}}

if __name__ == "__main__":
    house()
    save("main", night, True)
    save("bright", bright, False)
    gap_test()
    (ROOT / "project.json").write_text(json.dumps({
        "name": "house", "main_scene": "scenes/main.scene.json", "width": 1280, "height": 720, "capture_mouse": True,
        "actions": {"forward": ["w", "up", "pad1_left_y"], "strafe": ["d", "-a", "pad1_left_x"], "turn": ["right", "-left", "pad1_right_x"], "look": ["pad1_right_y", "page_up", "-page_down"],
                    "back": ["s", "down"], "run": ["shift", "pad1_left_stick"], "flashlight": ["f", "pad1_x"]}}, indent=2) + "\n")
    print(f"{len(entities)} entities")
