"""The drive: an asphalt road through a real forest, and the car. tools/make_world.py calls this.

The trees come from TreeGen Studio, see tools/take_trees.py. How they get simpler far away is explained in
benchmarks/tree_road/README.md.
"""
import concurrent.futures
import json
import math
import os
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent / "forest" / "tools"))
import kit  # noqa: E402
import surfaces  # noqa: E402

SHARES = {"spruce_a": 0.34, "spruce_b": 0.28, "spruce_c": 0.14, "birch_a": 0.14, "birch_b": 0.10}
NEAR, MID, FAR, DISSOLVE = 12, 32, 85, 0.3  # meters where the levels change, and the share of them over which they do
# How far from the camera the sun has shadows by day. Farther away, trees are only a few pixels wide.
SHADOWS = 450
FAR_COLORS = ("red", "green", "blue", "always", "toward", "across", "above", "low")  # of the billboards, see shaders/tree_billboard.glsl
# While the sun moves, all shadows are drawn again in every frame. With meshes, those of a forest under a low sun take 23 ms.
# So by day, trees cast the shadow of a picture of them, see tree_shade.glsl. Before sunrise, they only have shadows up to this distance.
SHADE = 50
CLOSE = ("spruce_b", "spruce_c", "birch_b")  # kinds that also have a level for less than NEAR, for the walk at the start
PLANE = 20.0  # a billboard is a plane this large, see benchmarks/tree_road/make.py
HALF = 3.4  # of the road, in meters
SEAT = (-0.4, 1.2, 0.12)  # where the eyes of the driver are
# The crowns, for the light in them: how high a tree is in meters, the radius of its crown in heights, and 1 if it is round
CROWNS = {"spruce_a": (19.4, 0.25, 0), "spruce_b": (14.3, 0.30, 0), "spruce_c": (6.0, 0.47, 0), "birch_a": (13.5, 0.19, 1), "birch_b": (10.7, 0.24, 1)}
CUT = {"transparency": "cutout", "double_sided": True, "finish": "leaf"}


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def crown(off):
    """The road is higher in the middle, so that rain runs off, and a bit above the land."""
    return 0.07 - 0.01 * np.abs(off) ** 1.3


# --- The road -----------------------------------------------------------------------------------------------------------
def road_part(job):
    """A part of the road as a sheet, whose u and v are meters across and along it."""
    number, sculta, line, level, way, first = job
    kit.MESHES = HERE / "meshes"
    p = kit.Piece(f"road_{number}", "A part of the road", smooth=60)
    rows, places, ways = [], [], []
    for n, ((x, z), y, (dx, dz)) in enumerate(zip(line, level, way)):
        row = []
        for off in (-HALF, -HALF + 0.5, -1.5, 0, 1.5, HALF - 0.5, HALF):
            px, pz, py = x - dz * off, z + dx * off, y + float(crown(off)) - (0.12 if abs(off) == HALF else 0)
            row.append(f"({px:.4f},{-pz:.4f},{py:.4f})")
            places.append((px, -pz, py))
            ways.append((off, (first + n) * 1.5))
        rows.append("[" + ",".join(row) + "]")
    p.shape("sheet([" + ",\n ".join(rows) + "],t=0.02)", "leaf", (np.array(places), np.array(ways)))
    return p.build(sculta)


def make_road(w, sculta):
    line = w.even(w.road, 1.5)
    level = np.interp(np.linspace(0, 1, len(line)), np.linspace(0, 1, len(w.road)), w.road_level)
    way = np.gradient(line, axis=0)
    way /= np.linalg.norm(way, axis=1)[:, None]
    jobs = []
    for number, first in enumerate(range(0, len(line) - 1, 60)):
        part = slice(first, min(first + 61, len(line)))
        # Numbers near 0, or Sculta would lose the fine steps of places far away
        middle = line[part].mean(0).round()
        jobs.append((number, sculta, line[part] - middle, level[part], way[part], first))
        w.add(f"road_{number}", "earth", (middle[0], 0, middle[1]), mesh={"source": f"meshes/road_{number}.glb", "material": "materials/road.material.json"})
    with concurrent.futures.ThreadPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        for line_ in pool.map(road_part, jobs):
            if "FAILED" in line_:
                raise SystemExit(line_)
    w.write("materials/road.material.json", photo("asphalt_02", 1 / 3, (0.85, 0.85, 0.88)) | {"shader": "shaders/road.glsl"})


# --- The ground ---------------------------------------------------------------------------------------------------------
def photo(name, tiling, color=(1, 1, 1), ends=("color", "normal", "rough"), end="jpg", **more):
    value = {"base_color": list(color), "roughness": 1.0, "tiling": tiling, "base_color_texture": f"textures/{name}_{ends[0]}.{end}", "normal_texture": f"textures/{name}_{ends[1]}.jpg"}
    return value | ({"metallic_roughness_texture": f"textures/{name}_{ends[2]}.jpg"} if ends[2] else {}) | more


PLANTS = [("meadow_1", "grass_medium_01", 4, 0.35, 30, 0.8, 1.5), ("meadow_2", "grass_medium_01", 4, 0.9, 30, 0.8, 1.5), ("meadow_3", "grass_medium_01", 4, 1.3, 34, 0.9, 1.7), ("blades_2", "grass_medium_02", 4, 0.5, 24, 0.7, 1.2),
          ("dandelion_01_1", "dandelion_01", 4, 0.16, 18, 0.8, 1.3), ("dandelion_01_3", "dandelion_01", 4, 0.22, 18, 0.7, 1.3), ("weed_plant_02_1", "weed_plant_02", 4, 0.14, 22, 0.8, 1.5), ("weed_plant_02_2", "weed_plant_02", 4, 0.14, 22, 0.8, 1.5),
          ("celandine_01_1", "celandine_01", 4, 0.22, 26, 2.0, 3.0), ("celandine_01_2", "celandine_01", 4, 0.22, 26, 2.0, 3.2), ("weed_plant_02_3", "weed_plant_02", 4, 0.10, 26, 1.2, 2.0),
          ("shrub_03_1", "shrub_03", 4, 0.07, 34, 0.9, 1.6), ("fern_02_1", "fern_02", 2, 0.45, 50, 0.9, 1.8), ("fern_02_3", "fern_02", 2, 0.5, 40, 0.9, 1.9), ("blades_1", "grass_medium_02", 1, 0.25, 22, 0.6, 1.1),
          ("dry_branches_medium_01_1", "dry_branches_medium_01", 1, 0.05, 32, 0.6, 1.3), ("dry_branches_medium_01_2", "dry_branches_medium_01", 1, 0.10, 26, 0.5, 1.1)]


def make_ground(w, trees):
    """Dark needles below the trees, moss and ferns around them, grass where it is open, and gravel beside the road and the lake."""
    count = 4096
    side = (np.arange(count) + 0.5) / count * w.WIDE - w.WIDE / 2
    x, z = np.meshgrid(side, side)
    off = w.near(w.fine, -w.WIDE / 2, w.WIDE / 2, count, 16)[0]
    off = np.minimum(off, 99) + 0.35 * np.sin(z * 0.9 + 2 * np.sin(x * 0.37)) * np.cos(x * 0.7)
    r = np.hypot((x - w.LAKE[0]) / w.LAKE_SIZE[0], (z - w.LAKE[1]) / w.LAKE_SIZE[1])
    gravel = np.maximum(1 - smooth((off - 4.6) / 1.1), (1 - smooth((r - 1.05) / 0.12)) * smooth((r - 0.82 - 0.1 * np.sin(x * 0.8 + 2 * np.sin(z * 0.5))) / 0.12))
    # Stony places on the ground of the lake
    stony = np.sin(x / 3.1 + 1.7 * np.sin(z / 4.3)) * np.cos(z / 2.7 + 1.3 * np.sin(x / 5.9)) + 0.5 * np.sin(x * 1.1 + np.sin(z * 0.9)) * np.sin(z * 1.3)
    gravel = np.maximum(gravel, (1 - smooth((r - 0.9) / 0.1)) * smooth((stony - 0.25) / 0.5) * 0.9)
    verge = (1 - gravel) * np.maximum(1 - smooth((off - 9.5) / 3.5), (1 - smooth((r - 1.2) / 0.3)) * smooth((r - 1.0) / 0.08))
    patches = 0.5 + 0.5 * np.sin(x / 7.3 + 2 * np.sin(z / 11)) * np.cos(z / 6.1 + np.sin(x / 9))
    # How close together the trees stand, as a share of a crown that covers the sky
    which = np.floor((trees / w.WIDE + 0.5) * count).astype(int)
    inside = ((which >= 0) & (which < count)).all(1)
    crowns = np.zeros((count, count), "f4")
    np.add.at(crowns, (which[inside, 1], which[inside, 0]), 1)
    apart = np.fft.fftfreq(count, w.WIDE / count)[:, None] ** 2 + np.fft.rfftfreq(count, w.WIDE / count)[None] ** 2
    wide = 2.4  # meters
    crowns = np.fft.irfft2(np.fft.rfft2(crowns) * np.exp(-2 * (np.pi * wide) ** 2 * apart), (count, count)) * 2 * np.pi * (wide / w.WIDE * count) ** 2
    needles = smooth((crowns + 0.25 * (patches - 0.5) - 0.18) / 0.5)
    # Nothing but old leaves in the lake. Ferns grow where there is moss, and grass in the last layer
    land = (1 - gravel - verge) * smooth((r - 1.0) / 0.08)
    open_ = land * (1 - needles)
    moss = open_ * smooth((patches - 0.30) / 0.35) * smooth((crowns - 0.02) / 0.06)
    verge = verge + open_ - moss
    weights = np.stack([1 - gravel - verge - moss, moss, gravel, verge], 2).clip(0, 1)
    w.the_woods.png(HERE / "terrain" / "land_weights.png", np.round(weights * 255).astype("u1"))
    long = w.WIDE / 3
    diff = ("diff", "nor_gl", None)
    for name, image, tiling, color, ends in (("floor", "forrest_ground_01", long, (0.25, 0.22, 0.155), diff), ("moss", "forest_leaves_02", long * 0.94, (0.30, 0.38, 0.19), ("color", "normal", "rough")),
                                             ("gravel", "gravel_floor", long * 0.91, (0.50, 0.53, 0.56), diff), ("verge", "forrest_ground_01", long, (0.27, 0.38, 0.165), diff)):
        # Light probes see these colors without the shader and without the blades of grass, and all walls near the ground got an olive light from
        # them. So they are more neutral here, and shaders/land.glsl takes that back for the eye
        w.write(f"materials/land_{name}.material.json", photo(image, tiling, [round(c * more, 4) for c, more in zip(color, (1.15, 0.95, 1.75))], ends))
    w.write("materials/land.material.json", {"base_color": [1, 1, 1], "roughness": 1.0, "layers": [f"materials/land_{n}.material.json" for n in ("floor", "moss", "gravel", "verge")], "layer_weights": "terrain/land_weights.png", "shader": "shaders/land.glsl", "parameters": {"level": w.LEVEL}})
    w.add("land_grass", "land", grass={"layer": 4, "density": 420, "distance": 55, "height": 0.27, "width": 0.0042, "clumping": 0.8, "clump_size": 0.9, "bend": 0.7, "color": [0.045, 0.072, 0.018], "tip_color": [0.140, 0.205, 0.055],
                                       "dry": 0.18, "dry_color": [0.34, 0.27, 0.15], "translucency": 0.6, "wind": 2.5})
    # Scanned plants stand between the blades, see tools/scans.py: what it is, its scan, layer, how many on a square meter, and how far they are seen
    for seed, (name, scan, layer, density, distance, small, large) in enumerate(PLANTS):
        w.add(f"land_{name}", "land", ground_cover={"source": f"meshes/scan_{name}.glb", "material": f"materials/scan_{scan}.material.json", "layer": layer, "density": density, "distance": distance, "min_size": small, "max_size": large, "seed": seed + 3})
    w.add("land_daisies", "land", ground_cover={"source": "meshes/meadow_daisy.glb", "layer": 4, "density": 0.35, "distance": 38, "min_size": 0.7, "max_size": 1.15, "seed": 31})
    # Rocks where the land is open or steep. They are seen from far away, so there are few of them
    for seed, (name, layer, density, small, large) in enumerate((("01_1", 4, 0.0016, 0.25, 0.9), ("01_4", 1, 0.0030, 0.25, 0.8), ("02_1", 4, 0.0040, 0.25, 0.9), ("02_3", 1, 0.0050, 0.2, 0.9))):
        w.add(f"land_rock_{name}", "land", ground_cover={"source": f"meshes/scan_rock_moss_set_{name}.glb", "material": f"materials/scan_rock_moss_set_{name[:2]}.material.json", "layer": layer, "density": density, "distance": 190, "min_size": small, "max_size": large,
                                                        "max_slope": 75, "casts_shadows": True, "seed": seed + 40})


# --- The trees ----------------------------------------------------------------------------------------------------------
def levels_of(tree):
    """Each level of a tree, and the meters from where to where it is seen."""
    return ((("close", 0, NEAR), ("near", NEAR, MID)) if tree in CLOSE else (("near", 0, MID),)) + (("mid", MID, FAR),)


def level_parts(tree, level, color=None):
    """The meshes of one level, with leaves of a color that makes them as bright as those of the other levels."""
    parts = {}
    for end in ("", "_leaf"):
        mesh = {"source": f"meshes/treegen_{tree}_{level}{end}.glb", "material": f"materials/treegen_{tree}{end}{f'_{level}' if end and (level == 'close' or level == 'mid' and tree.startswith('spruce')) else ''}.material.json"}
        if end and color is not None:
            mesh["parameters"] = {c: round(float(v), 3) for c, v in zip(("red", "green", "blue"), color)}
        parts[end] = mesh
    return parts


def tree_materials(write, looks):
    parts = [(HERE / "shaders" / f"tree_{name}.glsl").read_text().partition("// --- Light in a crown.")[2].partition("// --- To here")[0] for name in ("leaf", "bark", "billboard")]
    assert parts[0] and parts[0] == parts[1] == parts[2], "the light in a crown must be the same in all three shaders"
    for tree in SHARES:
        crown = dict(zip(("tall", "broad", "ball"), CROWNS[tree]))
        kind = tree.split("_")[0]
        write(f"materials/treegen_{tree}.material.json", photo(f"treegen_{kind}_bark", 1, ends=("color", "normal", "rough")) | {"shader": "shaders/tree_bark.glsl", "parameters": crown})
        leaf = photo(f"treegen_{kind}_leaf", 1, (0.80, 0.64, 0.72) if kind == "spruce" else (0.62, 0.60, 0.66), end="png")
        leaf |= {"shader": "shaders/tree_leaf.glsl", "cutoff": 0.43, "parameters": crown} | CUT
        if tree in CLOSE:
            write(f"materials/treegen_{tree}_leaf_close.material.json", {k: v.replace("_leaf_", "_leaf_close_") if k.endswith("_texture") else v for k, v in leaf.items()})
        write(f"materials/treegen_{tree}_leaf.material.json", leaf)
        write(f"materials/treegen_{tree}_leaf_shade.material.json", leaf | {"shader": "shaders/tree_leaf_shade.glsl", "parameters": {"from": SHADE - 10, "to": SHADE}})
        if kind == "spruce":
            # A whole branch on each sheet, see tools/make_sprays.py
            leaf |= {k: leaf[k].replace("_leaf_", "_spray_") for k in ("base_color_texture", "normal_texture")} | {"parameters": crown | {"pixels": 2048}}
            del leaf["metallic_roughness_texture"]  # the shader has its own
            write(f"materials/treegen_{tree}_leaf_mid.material.json", leaf)
        if tree not in looks:
            continue
        wide, base = looks[tree]["size"]
        colors = dict(zip(FAR_COLORS, looks[tree]["far"]))
        write(f"materials/treegen_{tree}_far.material.json", {"base_color": [1, 1, 1], "roughness": 1.0, "base_color_texture": f"images/treegen_{tree}_far_color.png", "shader": "shaders/tree_billboard.glsl", "cutoff": 0.5,
              "reach": round(1.5 * wide, 1), "parameters": {"wide": round(wide / PLANE, 5), "base": round(base / PLANE, 5), "ahead": round(0.3 * wide / PLANE, 5), "shadows": SHADOWS} | crown | colors} | CUT)
        write(f"materials/treegen_{tree}_shade.material.json", {"base_color": [1, 1, 1], "base_color_texture": f"images/treegen_{tree}_far_color.png", "shader": "shaders/tree_shade.glsl", "cutoff": 0.5,
              "reach": round(1.5 * wide, 1), "parameters": {"wide": round(wide / PLANE, 5), "base": round(base / PLANE, 5)}} | CUT)


def make_trees(w, places, woods):
    """places: X and Z of each tree. woods: more of them, as made by Woods.plant"""
    looks = json.loads((HERE / "tools" / "trees.json").read_text())
    tree_materials(w.write, looks)
    rng = np.random.default_rng(5)
    x, z = places.T
    off = np.min([np.hypot(x - a, z - b) for a, b in w.road[::3]], 0)
    # Birches and young trees like light, so they stand at the road and where the forest is thin
    light = np.maximum(1 - smooth((off - 12) / 16), smooth((w.noise(x, z, 70, 14) - 0.25) / 0.4))
    names = list(SHARES)
    chance = np.array(list(SHARES.values())) * np.where(np.array([n in ("spruce_a", "spruce_b") for n in names]), 1 - 0.55 * light[:, None], 1 + 1.9 * light[:, None])
    which = (rng.random(len(x))[:, None] > np.cumsum(chance / chance.sum(1, keepdims=True), 1)).sum(1)
    rows = np.stack([x, w.height(x, z) - 0.06, z, rng.uniform(0, 360, len(x)), rng.uniform(0.78, 1.18, len(x))], 1)
    for n, tree in enumerate(names):
        own = np.concatenate([rows[which == n], np.array([t[1:6] for t in woods if t[0] == tree]).reshape(-1, 5)])
        for end, shrink in (("", 1), ("_far", PLANE)):
            mine = (own / (shrink, shrink, shrink, 1, 1)).round(4 if end else 2).tolist()
            (HERE / "terrain" / f"{tree}{end}.copies.json").write_text('{"copies": [' + ",\n".join(json.dumps(row, separators=(",", ":")) for row in mine) + "]}\n")
        copies = {"copies": f"terrain/{tree}.copies.json"}
        for level, least, most in levels_of(tree):
            more = {"casts_shadows": False, "dissolve": DISSOLVE, "max_distance": most} | ({"min_distance": least} if least else {})
            for end, mesh in level_parts(tree, level, looks[tree][level]).items():
                w.add(f"{tree}_{level}{end}", "earth", mesh=mesh | copies | more)
        # One mesh casts the shadow of all close levels, so that it stays the same when they change
        for end, mesh in level_parts(tree, "mid").items():
            mesh["material"] = f"materials/treegen_{tree}{end}{'_shade' if end else ''}.material.json"
            w.add(f"{tree}_shadow{end}", "earth", mesh=mesh | copies | {"only_shadow": True, "max_distance": SHADE})
        w.add(f"{tree}_shade", "earth", scale=(PLANE,) * 3, mesh={"source": "plane", "material": f"materials/treegen_{tree}_shade.material.json", "copies": f"terrain/{tree}_far.copies.json",
                                                                   "only_shadow": True, "max_distance": 1.5 * SHADOWS})
        w.add(f"{tree}_far", "earth", scale=(PLANE,) * 3, mesh={"source": "plane", "material": f"materials/treegen_{tree}_far.material.json", "copies": f"terrain/{tree}_far.copies.json",
                                                                 "casts_shadows": False, "dissolve": DISSOLVE, "min_distance": FAR})
    print(f"{len(x) + len(woods)} trees of TreeGen, {len(woods)} of them in the woods")


# --- The car ------------------------------------------------------------------------------------------------------------
# What the inside of the car is made of
def cabin():
    plain = lambda color, gloss, dust=0.5, **more: {"base_color": list(color), "roughness": 0.5, "shader": "shaders/worn.glsl", "parameters": {"gloss": gloss, "dust": dust, "wear": 0.6}} | more
    photo_ = lambda name, color, wide, dust=0.5, **more: surfaces.skin(name, color, wide, shader="shaders/worn.glsl", parameters={"dust": dust, "wear": 0.5}) | more
    return {
        "plastic": photo_("grain", (0.040, 0.037, 0.034), 0.17, 0.9), "gloss": plain((0.014, 0.0135, 0.013), 0.75), "shadow": plain((0.004, 0.004, 0.004), 0.05, 0.0), "print": plain((0.55, 0.55, 0.52), 0.2, 0.0),
        "leather": photo_("leather", (0.034, 0.028, 0.024), 0.30, 0.3), "fabric": photo_("wool", (0.200, 0.150, 0.110), 0.20, 0.2), "carpet": photo_("carpet", (0.075, 0.068, 0.062), 0.50, 0.2),
        "lining": photo_("linen", (0.42, 0.38, 0.32), 0.16, 0.0), "trim": photo_("grain", (0.075, 0.069, 0.062), 0.17, 0.2), "thread": plain((0.30, 0.25, 0.18), 0.1, 0.0), "belt": photo_("linen", (0.035, 0.033, 0.032), 0.035, 0.0),
        "chrome": plain((0.62, 0.61, 0.59), 0.97, 0.3, metallic=1), "rubber": plain((0.017, 0.017, 0.017), 0.1, 0.6), "paper": plain((0.62, 0.59, 0.52), 0.05, 0.0), "map": plain((0.62, 0.62, 0.62), 0.25, 0.3, base_color_texture="textures/car_map.jpg", tiling=3.1), "pine": plain((0.020, 0.110, 0.045), 0.1, 0.0),
        "wood": {"base_color": [0.42, 0.27, 0.17], "roughness": 0.55, "tiling": 2.4, "base_color_texture": "textures/wood_table_worn_color.jpg", "normal_texture": "textures/wood_table_worn_normal.jpg", "finish": "clear_coat"},
        "tail": {"base_color": [0.42, 0.012, 0.008], "roughness": 0.12, "shader": "shaders/car_lens.glsl"}, "amber": {"base_color": [0.60, 0.20, 0.015], "roughness": 0.12, "shader": "shaders/car_lens.glsl"}, "clear": {"base_color": [0.75, 0.75, 0.72], "roughness": 0.12, "shader": "shaders/car_lens.glsl"},
        "plate": plain((0.62, 0.62, 0.58), 0.6, 0.5), "ink": plain((0.01, 0.01, 0.01), 0.4, 0.0), "tire": plain((0.030, 0.028, 0.026), 0.02, 0.8), "rim": plain((0.42, 0.42, 0.41), 0.55, 0.3, metallic=0.9), "steel": plain((0.30, 0.25, 0.22), 0.5, 0.0, metallic=0.9),
        "lens": {"base_color": [0.75, 0.72, 0.66], "roughness": 0.25}, "screen": {"base_color": [0.01, 0.02, 0.015], "roughness": 0.15, "emissive": [0.03, 0.12, 0.07]}}


def worn(w, name, parent, which=""):
    for kind in surfaces.split(HERE / "meshes" / f"{name}.glb"):
        w.add(f"{name}_{kind}{which}", parent, mesh={"source": f"meshes/{name}__{kind}.glb", "material": f"materials/cabin_{kind}.material.json"})


def make_car(w):
    for kind, look in cabin().items():
        w.write(f"materials/cabin_{kind}.material.json", look)
    w.write("materials/car_paint.material.json", {"base_color": [0.26, 0.016, 0.012], "metallic": 0.35, "roughness": 0.5, "finish": "clear_coat", "shader": "shaders/car_paint.glsl"})
    w.write("materials/car_glass.material.json", {"base_color": [0.01, 0.03, 0.025], "roughness": 0.03, "transparency": "fade", "opacity": 0.05})
    w.write("materials/car_lamps.material.json", {"base_color": [0.8, 0.8, 0.8], "roughness": 0.1, "shader": "shaders/lamp.glsl"})
    w.write("materials/car_gauges.material.json", {"base_color": [1, 1, 1], "base_color_texture": "textures/car_instruments.png", "shader": "shaders/gauges.glsl", "finish": "clear_coat"})
    part = lambda name, parent, at=(0, 0, 0), turn=None, **mesh: w.add(name, parent, at, turn, mesh={"source": f"meshes/{name}.glb"} | mesh)
    paint = {"material": "materials/car_paint.material.json"}
    w.add("car", None)
    # It leans and nods on its springs, and the wheels do not
    w.add("car_body", "car")
    part("car_shell", "car_body", **paint)
    worn(w, "car_trim", "car_body")
    worn(w, "car_inside", "car_body")
    worn(w, "car_seats", "car_body")
    part("car_glass", "car_body", material="materials/car_glass.material.json", casts_shadows=False)
    part("car_lamps", "car_body", material="materials/car_lamps.material.json")
    w.add("car_gauges", "car_body", (-0.40, 0.945, -0.428), [70, 0, 0], (0.40, 1, 0.108), mesh={"source": "plane", "material": "materials/car_gauges.material.json"})
    w.add("car_column", "car_body", (-0.40, 0.915, -0.30), [64, 0, 0])
    w.add("car_steering", "car_column")
    worn(w, "car_steering", "car_steering")
    w.add("car_dome", "car_body", (0, 1.34, 0.35), light={"type": "point", "color": [1, 0.80, 0.55], "intensity": 0, "range": 3.5, "radius": 0.04})
    w.add("car_door", "car_body", (-0.90, 0, -0.55))
    part("car_door_shell", "car_door", **paint, parameters={"door": 1})
    worn(w, "car_door_trim", "car_door")
    w.write("materials/car_mirror.material.json", {"base_color": [0.8, 0.8, 0.8], "shader": "shaders/mirror.glsl", "transparency": "cutout"})
    mirror = {"source": "cube", "material": "materials/car_mirror.material.json"}
    w.add("car_mirror_side", "car_door", (-0.07, 1.02, 0.0725), [0, 0, 0], (0.128, 0.076, 0.004), mesh=mirror)
    w.add("car_mirror_inside", "car_body", (0.02, 1.315, -0.139), [0, 0, 0], (0.224, 0.050, 0.004), mesh=mirror)
    for side, name in ((-1, "left"), (1, "right")):
        w.add(f"car_lamp_{name}", "car_body", (side * 0.69, 0.61, -2.14), [-3, side * -2, 0], light={"type": "spot", "color": [1, 0.90, 0.74], "intensity": 380, "range": 110, "inner_angle": 12, "outer_angle": 36, "radius": 0.05})
        for z, end in ((-1.275, "front"), (1.275, "rear")):
            w.add(f"car_hub_{name}_{end}", "car", (side * 0.79, 0.335, z))
            w.add(f"car_wheel_{name}_{end}", f"car_hub_{name}_{end}")
            worn(w, "car_wheel", f"car_wheel_{name}_{end}", f"_{name}_{end}")
    for name in ("engine_load", "engine_coast", "wind", "gravel"):
        w.add(f"car_{name}", "car", (0, 0.7, -1.2), audio_source={"clip": f"sounds/car_{name}.wav", "loop": True, "volume": 0})
