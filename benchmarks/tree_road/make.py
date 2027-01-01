"""Makes the tree road benchmark: a road through a forest, with trees from Sculta on its left and trees from TreeGen Studio on its right.

    python3 make.py <sculta program> <folder with TreeGen> <output folder> [land] [trees] [billboards] [colors] [scene]

See README.md for what it needs. Without the last words, it makes everything.
"""
import concurrent.futures
import json
import math
import os
import pathlib
import random
import shutil
import subprocess
import sys
import urllib.request

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import billboards  # noqa: E402
import trees  # noqa: E402
from make_ground import png  # noqa: E402  (of games/forest, which trees.py adds to the path)
from layout import END, HIGH, LOW, POINTS, SIZE, WIDE, beside, ground, level, road, smooth  # noqa: E402

GAMES = HERE.parents[1] / "games"
SCULTA, TREEGEN, OUT = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
KILN = HERE.parents[1] / "build" / "local" / "kiln"
PARTS = sys.argv[4:] or ["land", "trees", "billboards", "colors", "scene"]
MAKERS = ("sculta", "treegen")
TREES = {"spruce_a": 20, "spruce_b": 14, "spruce_c": 6, "birch_a": 13, "birch_b": 10.5}  # and their heights
SHARES = {"spruce_a": 0.34, "spruce_b": 0.28, "spruce_c": 0.14, "birch_a": 0.14, "birch_b": 0.10}
CLOSE, NEAR, FAR = 12, 32, 110  # meters where the levels change
DISSOLVE = 0.3  # the share of these over which they do
SHADOWS = 160
# Kiln shows fewer and larger copies where they are small on the screen, and it judges that by the mesh. So the plane of a
# billboard has to be about as large as the tree: the entity is this much larger, and its copies are that much closer together
PLANE = 20.0


def write(path, value):
    (OUT / path).parent.mkdir(parents=True, exist_ok=True)
    (OUT / path).write_text(json.dumps(value, indent=1) + "\n")


def at(x, y, z, turn=(0, 0, 0), size=1.0):
    return {"position": [round(float(v), 3) for v in (x, y, z)], "rotation": list(turn), "scale": [size] * 3}


# ---------------------------------------------------------------- the land and the road
def polyhaven(name, size="2k"):
    """Photos of real surfaces, all CC0."""
    request = lambda url: urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "asset-fetch/1.0"}), timeout=300).read()
    files = None
    for kind, short in (("Diffuse", "color"), ("nor_gl", "normal"), ("arm", "rough")):
        path = OUT / "textures" / f"{name}_{short}.jpg"
        if not path.exists():
            files = files or json.loads(request(f"https://api.polyhaven.com/files/{name}"))
            path.write_bytes(request(files[kind][size]["jpg"]["url"]))


def land():
    for folder in ("images", "textures", "meshes", "materials", "shaders", "scripts", "scenes"):
        (OUT / folder).mkdir(parents=True, exist_ok=True)
    for name in ("asphalt_02", "gravel_floor", "forest_leaves_02", "forrest_ground_01"):
        polyhaven(name)
    for kind in ("color", "normal", "rough"):
        shutil.copy(GAMES / "forest" / "textures" / f"bark_brown_02_{kind}.jpg", OUT / "textures")
    side = np.linspace(-SIZE / 2, SIZE / 2, POINTS)
    x, z = np.meshgrid(side, side)
    y = ground(x, z)
    print(f"land from {y.min():.1f} to {y.max():.1f} m")
    png(OUT / "images" / "heights.png", np.round((y - LOW) / (HIGH - LOW) * 65535).clip(0, 65535).astype("u2"))
    write("meshes/land.terrain.json", {"heights": "images/heights.png", "size": [SIZE, HIGH - LOW, SIZE]})
    off = np.abs(beside(x, z)) + 0.35 * np.sin(z * 0.9 + 2 * np.sin(z * 0.37)) * np.cos(x * 0.7)
    gravel = 1 - smooth((off - 4.6) / 1.1)
    verge = (1 - gravel) * (1 - smooth((off - 9.5) / 3.5))
    patches = 0.5 + 0.5 * np.sin(x / 7.3 + 2 * np.sin(z / 11)) * np.cos(z / 6.1 + np.sin(x / 9))
    moss = (1 - gravel - verge) * smooth((patches - 0.35) / 0.35)
    weights = np.stack([1 - gravel - verge - moss, moss, gravel, verge], 2).clip(0, 1)
    png(OUT / "images" / "weights.png", np.round(weights * 255).astype("u1"))
    jobs = [(i, str(SCULTA), str(OUT / "meshes")) for i in range(ROADS)]
    with concurrent.futures.ProcessPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        print(f"{sum('triangles' in line for line in pool.map(road_part, jobs))} of {ROADS} parts of the road")


ROADS = 24


def road_part(job):
    """A part of the road as a sheet, whose u and v are meters across and along it."""
    number, sculta, folder = job
    trees.kit.MESHES = pathlib.Path(folder)
    long = 2 * END / ROADS
    p = trees.Piece(f"road_{number}", "A part of the road", smooth=60)
    rows, ways = [], []
    for z in np.linspace(-END + long * number, -END + long * (number + 1), 41):
        slope = float(road(z + 0.5) - road(z - 0.5))
        n = math.hypot(1, slope)
        row = []
        for off in (-WIDE, -WIDE + 0.5, -1.5, 0, 1.5, WIDE - 0.5, WIDE):
            high = float(level(z)) + 0.07 - 0.02 * abs(off) ** 1.3 / 2 - (0.10 if abs(off) == WIDE else 0)
            row.append((float(road(z)) + off / n, -(z - off * slope / n), high))
            ways.append((off, z))
        rows.append(row)
    text = "[" + ",\n ".join("[" + ",".join(f"({a:.4f},{b:.4f},{c:.4f})" for a, b, c in row) + "]" for row in rows) + "]"
    p.shape(f"sheet({text},t=0.02)", "leaf", (np.array(rows).reshape(-1, 3), np.array(ways)))
    return p.build(sculta)


# ---------------------------------------------------------------- the trees
def make_trees():
    jobs = [(p.name, str(SCULTA), str(OUT / "meshes")) for p in trees.pieces()]
    with concurrent.futures.ProcessPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        print("\n".join(pool.map(trees.build, jobs)))
    subprocess.run(["node", HERE / "treegen.mjs", OUT], cwd=TREEGEN, check=True)


def material(name, **values):
    write(f"materials/{name}.material.json", values)


def photo(name, tiling, color=(1, 1, 1), end="jpg", **more):
    return {"base_color": list(color), "roughness": 1.0, "tiling": tiling, "base_color_texture": f"textures/{name}_color.{end}", "normal_texture": f"textures/{name}_normal.{end}",
            "metallic_roughness_texture": f"textures/{name}_rough.{end}"} | more


CUT = {"transparency": "cutout", "cutoff": 0.5, "double_sided": True, "finish": "leaf"}


def materials():
    for file in HERE.glob("shaders/*.glsl"):
        shutil.copy(file, OUT / "shaders")
    for name in ("foliage", "birch"):
        shutil.copy(GAMES / "forest" / "shaders" / f"{name}.glsl", OUT / "shaders")
    # Leaves of birches are yellow in the forest, where it is autumn
    leaves = (OUT / "shaders" / "foliage.glsl").read_text()
    for autumn, summer in (("vec3(0.050, 0.050, 0.006)", "vec3(0.022, 0.045, 0.008)"), ("vec3(0.330, 0.200, 0.022)", "vec3(0.150, 0.230, 0.040)"), ("vec3(0.170, 0.190, 0.030)", "vec3(0.105, 0.185, 0.030)")):
        assert autumn in leaves
        leaves = leaves.replace(autumn, summer)
    # As in leaf.glsl
    end = "s.base_color = vec4(mix(dark, bright,"
    assert end in leaves
    leaves = leaves.replace(end, "s.base_color = vec4(vec3(red, green, blue) * mix(dark, bright,").replace("uniform float wind", "uniform float red = 1.0;\nuniform float green = 1.0;\nuniform float blue = 1.0;\nuniform float wind")
    (OUT / "shaders" / "foliage.glsl").write_text(leaves)
    for file in HERE.glob("scripts/*.lua"):
        shutil.copy(file, OUT / "scripts")
    for name, photo_, tiling, color in (("floor", "forrest_ground_01", 680, (0.72, 0.66, 0.56)), ("moss", "forest_leaves_02", 640, (0.55, 0.62, 0.40)), ("gravel", "gravel_floor", 620, (0.50, 0.53, 0.56)),
                                        ("verge", "forrest_ground_01", 680, (0.42, 0.44, 0.30))):
        material(f"ground_{name}", **photo(photo_, tiling, color))
    material("ground", base_color=[1, 1, 1], roughness=1.0, layers=[f"materials/ground_{n}.material.json" for n in ("floor", "moss", "gravel", "verge")], layer_weights="images/weights.png")
    material("road", **photo("asphalt_02", 1 / 3, (0.85, 0.85, 0.88)), shader="shaders/road.glsl")
    material("fern", base_color=[1, 1, 1], roughness=0.6, shader="shaders/foliage.glsl", parameters={"kind": 1}, **CUT)
    for tree, tall in TREES.items():
        kind = tree.split("_")[0]
        bark = photo("bark_brown_02", tall, (0.62, 0.55, 0.48)) if kind == "spruce" else {"base_color": [1, 1, 1], "roughness": 0.6, "shader": "shaders/birch.glsl"}
        material(f"sculta_{tree}", **bark)
        material(f"treegen_{tree}", **photo(f"treegen_{kind}_bark", 1, end="png"))
        material(f"sculta_{tree}_leaf", base_color=[1, 1, 1], roughness=0.6, shader="shaders/foliage.glsl", parameters={"kind": 0 if kind == "spruce" else 2}, **CUT)
        for end in ("leaf", "leaf_close"):
            material(f"treegen_{tree}_{end}", **photo(f"treegen_{kind}_{end}", 1, (0.80, 0.62, 0.72) if kind == "spruce" else (0.85, 0.75, 0.80), end="png"), shader="shaders/leaf.glsl", **(CUT | {"cutoff": 0.43}))


def tree_parts(maker, tree, level_):
    """The entities of one tree, without their places."""
    return {f"{maker}_{tree}_{level_}{end}": {"mesh": {"source": f"meshes/{maker}_{tree}_{level_}{end}.glb", "material": f"materials/{maker}_{tree}{end}{'_close' if end and level_ == 'close' else ''}.material.json"}} for end in ("", "_leaf")}


def levels_of(maker):
    """Each level, and where it takes over from the one before."""
    # Those of Sculta have all they can show already
    return ([("close", 0), ("near", CLOSE)] if maker == "treegen" else [("near", 0)]) + [("mid", NEAR), ("far", FAR)]


def painted(parts, color):
    """The same with leaves of other colors."""
    color = {c: round(float(v), 3) for c, v in zip(("red", "green", "blue"), color)}
    return {name: part | {"mesh": part["mesh"] | {"parameters": color}} if name.endswith("_leaf") else part for name, part in parts.items()}


def shadow_of(maker, tree):
    """One mesh casts the shadow of all levels, so that it stays the same when they change."""
    return {f"{name}_shadow": {"mesh": part["mesh"] | {"only_shadow": True}} for name, part in tree_parts(maker, tree, "mid").items()}


def far_material(one, size, gain=(1, 1, 1), lit=(1, 1, 1)):
    """A billboard. The second colors are for where there are no shadows any more."""
    name, (wide, base) = "_".join(one) + "_far", size
    colors = {c: round(float(g), 3) for c, g in zip(("red", "green", "blue", "lit_red", "lit_green", "lit_blue"), (*gain, *lit))}
    material(name, base_color=[1, 1, 1], roughness=0.75, base_color_texture=f"images/{name}_color.png", shader="shaders/billboard.glsl", reach=round(1.5 * wide, 1),
             parameters={"wide": round(wide / PLANE, 5), "base": round(base / PLANE, 5), "ahead": round(0.3 * wide / PLANE, 5), "shadows": SHADOWS} | colors, **CUT)
    return f"materials/{name}.material.json"


def make_level_colors(one, size):
    maker, tree = one
    name = "_".join(one)
    path = far_material(one, size)
    flat = lambda end: lambda color: {"tree": {"transform": {"scale": [PLANE] * 3}, "mesh": {"source": "plane", "material": path, "casts_shadows": False,
                                                                                         "parameters": {end + c: float(v) for c, v in zip(("red", "green", "blue"), color)} | {"shadows": 1e6 if end == "" else 1}}}}
    levels = []
    for level_, distance in levels_of(maker)[:-1]:
        parts = {key: part | {"mesh": part["mesh"] | {"casts_shadows": False}} for key, part in tree_parts(maker, tree, level_).items()}
        levels.append((level_, distance, True, lambda color, parts=parts: painted(parts, color)))
    levels += [("far", FAR, True, flat("")), ("far_lit", FAR, False, flat("lit_"))]
    gains = billboards.match(KILN, OUT, name, TREES[tree], shadow_of(maker, tree), levels)
    far_material(one, size, gains["far"], gains["far_lit"])
    return {f"{name}_{level_}": [round(float(v), 3) for v in gain] for level_, gain in gains.items()}


def make_billboards():
    materials()
    write("project.json", {"name": "Tree road", "main_scene": "scenes/bake.scene.json"})
    write("scenes/bake.scene.json", {"entities": {}})
    names = [(maker, tree) for maker in MAKERS for tree in TREES]
    with concurrent.futures.ThreadPoolExecutor(6) as pool:  # more would only wait for the GPU
        write("images/sizes.json", list(pool.map(lambda one: billboards.bake(KILN, OUT, png, "_".join(one), tree_parts(*one, "mid")), names)))


def make_colors():
    """How bright each level has to be to look like the others."""
    materials()
    names = [(maker, tree) for maker in MAKERS for tree in TREES]
    sizes = json.loads((OUT / "images" / "sizes.json").read_text())
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        colors = {}
        for found in pool.map(make_level_colors, names, sizes):
            colors |= found
    write("images/colors.json", colors)


def places():
    """One list for each side and kind of tree, which both makers use. So they can also be compared with the same forest."""
    rng = np.random.default_rng(5)
    step = 5.0
    side = np.arange(-SIZE / 2 + 12, SIZE / 2 - 12, step)
    x, z = np.meshgrid(side, side)
    x, z = (v.ravel() + rng.uniform(-0.42, 0.42, v.size) * step for v in (x, z))
    off = beside(x, z)
    open_ = np.sin(x / 47 + 2 * np.sin(z / 71)) * np.cos(z / 53 + np.sin(x / 90))
    keep = (np.abs(off) > 10.5 + 2.5 * rng.random(x.size)) & (rng.random(x.size) < 0.88 - 0.75 * smooth((open_ - 0.72) / 0.2))
    x, z, off, open_ = x[keep], z[keep], off[keep], open_[keep]
    y = ground(x, z) - 0.06
    # Birches and young trees like light, so they stand at the road and around clearings
    light = np.maximum(1 - smooth((np.abs(off) - 12) / 16), smooth((open_ - 0.35) / 0.4))
    names = list(TREES)
    chance = np.array([SHARES[n] for n in names]) * np.where(np.array([n in ("spruce_a", "spruce_b") for n in names]), 1 - 0.55 * light[:, None], 1 + 1.9 * light[:, None])
    chance = np.cumsum(chance / chance.sum(1, keepdims=True), 1)
    which = (rng.random(x.size)[:, None] > chance).sum(1)
    turn, size = rng.uniform(0, 360, x.size), rng.uniform(0.78, 1.18, x.size)
    for s, name in ((-1, "left"), (1, "right")):
        for k, tree in enumerate(names):
            here = (np.sign(off) == s) & (which == k)
            for end, shrink in (("", 1), ("_far", PLANE)):
                rows = (np.stack([x, y, z, turn, size], 1)[here] / (shrink, shrink, shrink, 1, 1)).round(5).tolist()
                (OUT / "meshes" / f"{name}_{tree}{end}.copies.json").write_text('{"copies": [' + ",\n".join(map(json.dumps, rows)) + "]}\n")
    print(f"{x.size} trees")


def scene():
    materials()
    places()
    entities = {
        "land": {"transform": at(0, LOW, 0), "mesh": {"source": "meshes/land.terrain.json", "material": "materials/ground.material.json"}, "collider": {"shape": "mesh"}},
        "grass": {"parent": "land", "grass": {"layer": 4, "density": 240, "distance": 55, "height": 0.34, "width": 0.006, "clumping": 0.7, "color": [0.022, 0.034, 0.008], "tip_color": [0.13, 0.17, 0.045], "dry": 0.2, "dry_color": [0.22, 0.17, 0.08], "wind": 2.5}},
        "ferns": {"parent": "land", "ground_cover": {"source": "meshes/fern.glb", "material": "materials/fern.material.json", "layer": 2, "density": 0.35, "distance": 55, "min_size": 0.7, "max_size": 1.4}},
        "sky": {"atmosphere": {"time": 15.2, "day": 190, "latitude": 58, "north": 35, "clouds": 0.35, "haze": 1.6, "shadow_distance": SHADOWS}, "environment": {"occlusion_radius": 0.6}},
        "fog": {"fog": {"color": [0.80, 0.90, 1.0], "density": 0.0009, "falloff": 0.012}},
    }
    colors = json.loads((OUT / "images" / "colors.json").read_text())
    for i in range(ROADS):
        entities[f"road_{i}"] = {"mesh": {"source": f"meshes/road_{i}.glb", "material": "materials/road.material.json"}}
    for maker in MAKERS:
        for side in ("left", "right"):
            shown = (maker == "sculta") == (side == "left")
            for tree in TREES:
                copies = f"meshes/{side}_{tree}.copies.json"
                levels = levels_of(maker)
                for (level_, least), (_, most) in zip(levels, [*levels[1:], ("", 0)]):
                    mesh = {"visible": shown, "casts_shadows": False, "dissolve": DISSOLVE} | ({"min_distance": least} if least else {}) | ({"max_distance": most} if most else {})
                    if level_ == "far":
                        entities[f"{side}_{maker}_{tree}_far"] = {"transform": at(0, 0, 0, size=PLANE), "mesh": {"source": "plane", "material": f"materials/{maker}_{tree}_far.material.json", "copies": f"meshes/{side}_{tree}_far.copies.json"} | mesh}
                        continue
                    for name, parts in painted(tree_parts(maker, tree, level_), colors[f"{maker}_{tree}_{level_}"]).items():
                        entities[f"{side}_{name}"] = {"mesh": parts["mesh"] | {"copies": copies} | mesh}
                for name, parts in shadow_of(maker, tree).items():
                    entities[f"{side}_{name}"] = {"mesh": parts["mesh"] | {"copies": copies, "visible": shown}}
    entities["camera"] = {"transform": at(0, 2, 0), "camera": {"fov": 60, "near": 0.1, "far": 2600, "sharpness": 0.35}, "auto_exposure": {"strength": 0.6, "min": -3, "max": 4},
                          "film": {"look": "film", "contrast": 1.04, "vignette": 0.15}, "script": {"source": "scripts/visit.lua"}}
    entities["words"] = {"ui": {"anchor": "bottom", "y": -36}, "text": {"value": "", "size": 24, "color": [1, 1, 1], "shadow": 0.7, "align": "center"}}
    write("scenes/main.scene.json", {"entities": entities})
    write("project.json", {"name": "Tree road", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "capture_mouse": True, "mouse_smoothing": 25, "show_statistics": True,
                           "actions": {"ahead": ["w", "-s", "up", "-down", "pad1_left_y"], "side": ["d", "-a", "right", "-left", "pad1_left_x"], "rise": ["e", "-q"], "fast": ["shift", "pad1_left_stick"],
                                       "film": ["c", "pad1_b"], "both": ["1"], "only_sculta": ["2"], "only_treegen": ["3"], "billboards": ["b", "pad1_y"], "lift": ["h"], "mark": ["m"], "look_x": ["pad1_right_x"], "look_y": ["pad1_right_y"]}})
    # One of each, next to each other, to look at them
    line = {"land": {"mesh": {"source": "plane", "material": "materials/ground_floor.material.json"}, "transform": at(0, 0, 0, size=200)}, "sky": entities["sky"],
            "camera": {"transform": at(0, 9, 46, (-1, 0, 0)), "camera": {"fov": 46}}}
    for m, maker in enumerate(MAKERS):
        for k, tree in enumerate(TREES):
            for name, parts in tree_parts(maker, tree, "close" if maker == "treegen" else "near").items():
                line[name] = parts | {"transform": at((m * 5 + k - 4.5) * 7, 0, 0)}
    write("scenes/line.scene.json", {"entities": line})


if __name__ == "__main__":
    for part in PARTS:
        {"land": land, "trees": make_trees, "billboards": make_billboards, "colors": make_colors, "scene": scene}[part]()
