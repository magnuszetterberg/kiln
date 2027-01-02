"""The woods at the start: the forest of games/forest, put into this world beside the road.

All numbers of the stream and the stones come from there. This adds the night, a path down to the road, other trees, which
are from TreeGen Studio as everywhere in this film, and an edge that fits to the land around it. Files are copied, so that this game works on its own.
"""
import json
import math
import random
import shutil
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import surfaces  # noqa: E402

HERE = Path(__file__).resolve().parent.parent
FOREST = HERE.parent / "forest"
MIDDLE = (-884.0, 176.0)  # of the forest in this world. Its stream runs south, toward the road
HALF = 28.0


def forest_plan():
    """The plan of the forest. The house has a file with the same name, so it must not stay in the list of modules."""
    house = sys.modules.pop("plan", None)
    sys.path.insert(0, str(FOREST / "tools"))
    try:
        import make_ground
        import plan
    finally:
        sys.path.pop(0)
        for name in ("plan", "make_ground"):
            sys.modules.pop(name, None)
        if house:
            sys.modules["plan"] = house
    return plan, make_ground.png


plan, png = forest_plan()
smooth = plan.smooth

# The telescope in front of the cabin, and the moon that it looks at, which stands over the roof. Yaw and pitch in degrees.
# scripts/film.lua turns the sky so that the moon is there
TELESCOPE, MOON = (-3.4, -9.2), (39.0, 50.0)
TO_MOON = np.array([-math.sin(math.radians(MOON[0])), -math.cos(math.radians(MOON[0]))])
STAND = tuple(TELESCOPE - TO_MOON)  # one meter behind it
CABIN = (-8.5, -15.5, 28.0)  # as in the plan of the forest, with its turn

# The way on foot, in meters from the middle of the forest: first up to the telescope, and from there around the spring
ARRIVE = [(-3.4, -1.3), (-3.3, -4.5), (-2.95, -6.8), STAND, (-1.5, -9.3), (0.6, -9.7)]
COME = [(-1.9, 2.9), (-2.9, 1.0), ARRIVE[0]]  # where the path to it comes from: the bridge
# The way of those who come to visit at the end: up along the stream, to the telescope and the door behind it
VISIT = [(-3.1, 11.0), (-3.3, 8.0), (-3.1, 6.0), (-2.9, 3.7), (-2.9, 1.0), (-3.4, -1.3), (-3.3, -4.5), (-2.9, -6.8), (-2.4, -8.6), (-3.2, -10.4), (-5.0, -12.0)]
# Then past the fire, over the bridge, around the pond, and to the road
WAY = [(0.6, -9.7), (2.1, -8.6), (2.3, -6.6), (2.55, -4.4), (2.3, -2.6), (1.75, -1.0), (1.75, 0.6), (1.95, 2.0), (1.45, 2.72), (0.3, plan.BRIDGE), (-1.3, plan.BRIDGE + 0.05), (-2.7, 3.7),
       (-3.1, 6.0), (-3.4, 9.0), (-3.1, 12.5), (-1.9, 16.5), (-0.6, 20.5), (1.2, 24.5), (3.4, 28.6)]

FILLS = [(-0.33, 1.22, -1.75), (0.38, 0.86, 0.5), (0.29, 0.44, 2.3), (0.24, 0.50, 3.45)]  # just above the pools of the stream


def to_way(x, z):
    best = np.full(np.shape(x), 1e9)
    for (x0, z0), (x1, z1) in [*zip(COME, COME[1:]), *zip(ARRIVE, ARRIVE[1:]), *zip(WAY, WAY[1:])]:
        t = np.clip(((x - x0) * (x1 - x0) + (z - z0) * (z1 - z0)) / ((x1 - x0) ** 2 + (z1 - z0) ** 2), 0, 1)
        best = np.minimum(best, np.hypot(x - x0 - t * (x1 - x0), z - z0 - t * (z1 - z0)))
    return best


def grains(x, z, sizes, seed):
    """Patches of several sizes in meters, from 0 to 1."""
    values, out, whole = np.random.default_rng(seed).random((64, 64)), 0.0, 0.0
    for n, size in enumerate(sizes):
        u, v = (x * 0.8 + z * 0.6) / size + 300 + 17 * n, (z * 0.8 - x * 0.6) / size + 300
        i, k = np.floor(u).astype(int), np.floor(v).astype(int)
        a, b = smooth(u - i), smooth(v - k)
        get = lambda p, q: values[p % 64, q % 64]
        out = out + 0.7**n * ((get(i, k) * (1 - a) + get(i + 1, k) * a) * (1 - b) + (get(i, k + 1) * (1 - a) + get(i + 1, k + 1) * a) * b)
        whole += 0.7**n
    return ((out / whole - 0.5) * 1.6 + 0.5).clip(0, 1)


def hides_moon(x, z, tall, reach=2.0):
    """Whether a tree would stand between the telescope and the moon."""
    u, v = np.asarray(x) - TELESCOPE[0], np.asarray(z) - TELESCOPE[1]
    along, beside = u * TO_MOON[0] + v * TO_MOON[1], abs(u * TO_MOON[1] - v * TO_MOON[0])
    # The land rises by a third of a meter with every meter, and a tree is thin at its top
    return (along > -1) & (beside < 1.6 + reach + 0.05 * along) & (0.3 * along + tall - 1.2 > along * math.tan(math.radians(MOON[1] - 6)))


def hut():
    """Materials of the cabin, and how meters go on them."""
    wood = lambda color, wide=0.55, **numbers: surfaces.skin("wood", color, wide, shader="shaders/hut_wood.glsl", parameters=numbers)
    room = lambda color, skin=None, wide=0.5, **numbers: (surfaces.skin(skin, color, wide) if skin else {"base_color": list(color), "roughness": 0.7}) | {"shader": "shaders/hut_room.glsl"} | ({"parameters": numbers} if numbers else {})
    worn = lambda color, **more: {"base_color": list(color), "roughness": 0.5, "shader": "shaders/worn.glsl", "parameters": {"dust": 0.6, "wear": 0.8, "gloss": 0.3}} | more
    mossy = lambda skin, color, wide, moss: surfaces.skin(skin, color, wide, shader="shaders/overgrown.glsl", parameters={"moss": moss})
    return {
        "red": wood((0.235, 0.052, 0.030), flakes=0.22), "white": wood((0.80, 0.76, 0.68), flakes=0.16, base=-0.2), "door": wood((0.13, 0.19, 0.15), flakes=0.40), "wood": wood((0.40, 0.34, 0.27), paint=0),
        "firewood": wood((0.50, 0.38, 0.26), 0.35, paint=0, ends=1), "stone": mossy("stone", (0.44, 0.43, 0.41), 1.1, 0.34), "slab": mossy("stone", (0.37, 0.365, 0.35), 1.9, 0.40),
        "brick": surfaces.skin("stone", (0.42, 0.135, 0.075), 0.6, shader="shaders/overgrown.glsl", parameters={"moss": 0.1}), "mortar": surfaces.skin("stone", (0.36, 0.34, 0.31), 0.5, shader="shaders/overgrown.glsl", parameters={"moss": 0.2}),
        "roof": surfaces.skin("rust", (0.80, 0.78, 0.76), 1.5, shader="shaders/overgrown.glsl", parameters={"moss": 0.16}), "zinc": worn((0.30, 0.31, 0.31), metallic=0.8), "iron": worn((0.030, 0.028, 0.026), metallic=0.4),
        "dark": {"base_color": [0.012, 0.011, 0.010], "roughness": 1.0}, "glass": {"base_color": [0.02, 0.025, 0.02], "roughness": 0.05, "transparency": "fade", "opacity": 0.10},
        "bulb": {"base_color": [1, 0.8, 0.5], "roughness": 0.4, "emissive": [7.0, 3.6, 1.2]}, "wax": room((0.75, 0.68, 0.52), glow=0.7), "shade": room((0.7, 0.5, 0.3), glow=1.5),
        "curtain": room((0.62, 0.55, 0.44), "linen", 0.16, through=1), "roomwood": room((0.50, 0.30, 0.15), "wood", 0.6), "books": room((0.3, 0.2, 0.1), many=1), "mug": room((0.45, 0.42, 0.36)), "brasslamp": room((0.42, 0.25, 0.08))}


# Looks that are made for this film, where the forest has its own
OWN = ("shaders/moss.glsl", "shaders/overgrown.glsl", "shaders/rings.glsl", "materials/fern.material.json", "materials/ground.material.json", "materials/ground_path.material.json")
BOARDS = ("red", "white", "door", "wood", "firewood", "roomwood", "books")
INSIDE = ("curtain", "roomwood", "books", "mug", "brasslamp", "shade", "wax", "bulb", "glass")


class Woods:
    """level: the height of the pond in the world"""

    def __init__(self, level):
        self.level = level

    def shape(self, x, z, land, off_road):
        """The world around it takes the slope of the forest, without the stream."""
        u, v = x - MIDDLE[0], z - MIDDLE[1]
        share = (1 - smooth((np.hypot(u, v) - 42) / 60)) * smooth((off_road - 4.5) / 14)
        near_ = np.hypot(u, v) < 110
        out = land.copy()
        out[near_] += (self.level + plan.land(u[near_], v[near_]) - land[near_]) * share[near_]
        return out

    def sink(self, x, z, land):
        """Out of the way below the detailed ground, except at its edge."""
        inside = HALF - np.maximum(abs(x - MIDDLE[0]), abs(z - MIDDLE[1]))
        return land - 3.0 * smooth((inside - 3.2) / 1.5)

    def make_ground(self, around, off_road):
        """Heights and kinds of ground with 5 cm between points. around: the height of the world at a place"""
        x, z = plan.grid()
        edge = HALF - np.maximum(abs(x), abs(z))
        inner = smooth((edge - 1.0) / 4.5) * smooth((off_road(x + MIDDLE[0], z + MIDDLE[1]) - 12) / 7)
        beside = np.abs(x - plan.middle(z)) - plan.wide(z)
        wet = (1 - smooth((beside - 0.10) / 0.22)) * smooth((z - plan.SPRING + 0.42) / 0.25) * (1 - smooth((z - plan.END) / 0.4))
        pond = plan.POND
        wet = np.maximum(wet, 1 - smooth((np.hypot((x - pond[0]) / pond[2], (z - pond[1]) / pond[3]) - 0.98) / 0.16))
        rough = 0.5 + 0.5 * np.sin(x * 3.1 + 2 * np.sin(z * 2.3)) * np.cos(z * 2.7 + np.sin(x * 1.9))
        # Feet walk a path in the middle, and leaves and moss come in from its sides, so that it has no edge that one could draw
        ragged, small = grains(x, z, (1.3, 0.55, 0.24, 0.12), 7), grains(x, z, (0.45, 0.17, 0.11), 8)
        path = (1 - smooth((to_way(x, z) - 0.02 - 0.50 * ragged) / 0.45)) * (0.40 + 0.60 * smooth((small - 0.28) / 0.35)) * (1 - wet)
        moss = smooth((plan.waves(x * 1.7 + 5, z * 1.6) * 3 + 0.85 + 0.25 * rough + 1.3 * (ragged - 0.5) + 0.8 * (small - 0.5) - 0.03 * np.hypot(x, z)) / 0.9)
        moss = np.maximum(moss, 1 - smooth((beside - 0.3) / 0.9)) * (1 - wet) * (1 - path)
        # Gravel beside the road, with a ragged edge
        verge = 1 - smooth((off_road(x + MIDDLE[0], z + MIDDLE[1]) + 1.1 * (rough - 0.5) + 0.7 * plan.waves(x * 2.3, z * 2.1) / 0.2 - 7.0) / 1.3)
        wet = np.maximum(wet, verge)
        path, moss = path * (1 - wet), moss * (1 - wet)
        # Pillows of moss, as in games/forest/tools/make_ground.py
        pillows = np.zeros_like(x)
        for wide, deep, turn in ((0.42, 0.11, 0.4), (0.21, 0.05, 1.3)):
            u, v = (x * np.cos(turn) + z * np.sin(turn)) / wide, (z * np.cos(turn) - x * np.sin(turn)) / wide
            best = np.full_like(x, 9.0)
            for i in (-1, 0, 1):
                for k in (-1, 0, 1):
                    a, b = np.floor(u) + i, np.floor(v) + k
                    mix = lambda c: np.modf(np.abs(np.sin(a * 127.1 + b * 311.7 + c) * 43758.5453))[0]
                    best = np.minimum(best, np.hypot(u - a - mix(0.0), v - b - mix(7.0)))
            pillows += deep * (np.sqrt(np.maximum(0, 1 - best**2)) - 0.6)
        own = plan.ground(x, z) + pillows * smooth((moss - 0.35) / 0.5)
        outside = around(x + MIDDLE[0], z + MIDDLE[1]) - self.level + 0.03
        self.heights = own * inner + outside * (1 - inner)
        low, high = float(self.heights.min()), float(self.heights.max())
        if low < plan.LOW or high > plan.HIGH:
            raise SystemExit(f"the woods go from {low:.1f} to {high:.1f} m, which does not fit into the image")
        (HERE / "images").mkdir(exist_ok=True)
        weights = np.stack([(1 - wet) * (1 - path) * (1 - moss), moss, path, wet], 2).clip(0, 1)
        weights /= weights.sum(2, keepdims=True)
        gray = np.round((self.heights - plan.LOW) / (plan.HIGH - plan.LOW) * 65535).clip(0, 65535).astype("u2")
        left, back, wide = plan.NEAR
        part = (slice(back, back + wide), slice(left, left + wide))
        for name, pixels in (("heights", gray), ("heights_near", gray[part]), ("weights", np.round(weights * 255).astype("u1")), ("weights_near", np.round(weights[part] * 255).astype("u1"))):
            png(HERE / "images" / f"{name}.png", pixels)

    def inside(self, x, z, margin=0.0):
        return np.maximum(abs(np.asarray(x) - MIDDLE[0]), abs(np.asarray(z) - MIDDLE[1])) < HALF - margin

    def height(self, x, z):
        """Of the ground at a place of the world inside the woods."""
        step = plan.SIZE / (plan.POINTS - 1)
        u = np.clip((np.asarray(x) - MIDDLE[0] + HALF) / step, 0, plan.POINTS - 1.001)
        v = np.clip((np.asarray(z) - MIDDLE[1] + HALF) / step, 0, plan.POINTS - 1.001)
        i, j = np.asarray(u).astype(int), np.asarray(v).astype(int)
        a, b = u - i, v - j
        g = self.heights
        return self.level + (g[j, i] * (1 - a) + g[j, i + 1] * a) * (1 - b) + (g[j + 1, i] * (1 - a) + g[j + 1, i + 1] * a) * b

    def feet(self, x, z):
        """Where feet stand, also on the bridge. Softer than the ground, because nobody feels every pillow of moss."""
        u, v = x - MIDDLE[0], z - MIDDLE[1]
        y = float(np.mean([self.height(x + dx, z + dz) for dx in (-0.25, 0, 0.25) for dz in (-0.25, 0, 0.25)]))
        middle = float(plan.middle(plan.BRIDGE))
        top = self.level + max(float(plan.ground(middle - 1.25, plan.BRIDGE)), float(plan.ground(middle + 1.25, plan.BRIDGE))) + 0.19
        on = float((1 - smooth((abs(u - middle) - 1.1) / 0.5)) * (1 - smooth((abs(v - plan.BRIDGE) - 0.5) / 0.4)))
        return max(y, y + (top - y) * on)

    # ------------------------------------------------------------------------------------------------------------------
    def entities(self):
        """What is always there, and what is only there while somebody is in the woods."""
        scene = json.loads((FOREST / "scenes" / "main.scene.json").read_text())["entities"]
        gone = ("camera", "walker", "words", "sky", "fog", "stump", "moss_stump")
        # Its living trees, but not the trunks that lie over the stream
        gone += tuple(f"{tree}{end}" for tree in ("spruce", "birch") for end in ("_1", "_2", "_3"))
        scene = {k: v for k, v in scene.items() if not k.startswith(gone)}
        self.clear(scene)
        stays, comes = {}, {}
        for name, entity in scene.items():
            into = stays if name in ("land", "grass", "berries", "pebbles") or name.startswith(("cottage", "window_light", "chimney")) else comes
            into[name] = entity
        stays = {("woods_land" if k == "land" else k): v | ({"parent": "woods_land"} if v.get("parent") == "land" else {}) for k, v in stays.items()}
        # The cabin, and the telescope in front of it
        on_ground = lambda x, z: float(self.height(x + MIDDLE[0], z + MIDDLE[1])) - self.level
        stays["cottage"]["transform"]["position"][1] = round(on_ground(*CABIN[:2]) + 0.1, 3)
        for name in ("base", "walls", "roof", "glass", "trim"):
            del stays[f"cottage_{name}"]
        for kind, look in hut().items():
            (HERE / "materials" / f"hut_{kind}.material.json").write_text(json.dumps(look) + "\n")
        brass = {"base_color": [0.80, 0.52, 0.20], "metallic": 1, "roughness": 0.20, "shader": "shaders/brass.glsl"}
        for kind, look in {"brass": brass, "leather": surfaces.skin("leather", (0.060, 0.026, 0.015), 0.16, shader="shaders/worn.glsl", parameters={"dust": 0.15, "wear": 0.9}),
                           "wood": surfaces.skin("wood", (0.20, 0.095, 0.042), 0.35, finish="clear_coat"), "rubber": {"base_color": [0.012, 0.011, 0.010], "roughness": 0.7, "shader": "shaders/worn.glsl", "parameters": {"dust": 0.3}},
                           "glass": {"base_color": [0.01, 0.012, 0.03], "roughness": 0.04}, "thread": {"base_color": [0.17, 0.11, 0.055], "roughness": 0.9}}.items():
            (HERE / "materials" / f"scope_{kind}.material.json").write_text(json.dumps(look) + "\n")
        for name in ("hut", "hut_stones"):
            for kind in surfaces.split(HERE / "meshes" / f"{name}.glb", BOARDS):
                stays[f"{name}_{kind}"] = {"parent": "cottage", "mesh": {"source": f"meshes/{name}__{kind}.glb", "material": f"materials/hut_{kind}.material.json"} | ({"casts_shadows": False} if kind in INSIDE else {})}
        stays["hut_lamp"] = {"parent": "cottage", "transform": {"position": [0.80, 2.24, 3.27]}, "light": {"type": "point", "color": [1, 0.58, 0.25], "intensity": 0.55, "range": 6, "radius": 0.03, "shadows": False}}
        stays["chimney_smoke"]["transform"]["position"] = [1.6, 6.15, 0.55]
        x, z = TELESCOPE
        foot = min(on_ground(x + 0.46 * math.cos(a), z + 0.46 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 7))
        stays["telescope"] = {"transform": {"position": [x, round(foot, 3), z], "rotation": [0.0, MOON[0], 0.0]}, }
        stays["telescope_tube"] = {"parent": "telescope", "transform": {"position": [0.0, 1.62, 0.0], "rotation": [MOON[1], 0.0, 0.0]}}
        for name, parent in (("telescope_stand", "telescope"), ("telescope_tube", "telescope_tube")):
            for kind in surfaces.split(HERE / "meshes" / f"{name}.glb", ("wood",)):
                stays[f"{name}_{kind}"] = {"parent": parent, "mesh": {"source": f"meshes/{name}__{kind}.glb", "material": f"materials/scope_{kind}.material.json"}}
        stays["telescope_eye"] = {"parent": "telescope_tube", "transform": {"position": [0.0, 0.0, 0.640], "rotation": [90.0, 0.0, 0.0], "scale": [0.068, 0.068, 0.068]},
                                  "mesh": {"source": "plane", "material": "materials/eyepiece_moon.material.json", "casts_shadows": False}}
        self.telescope = (x + MIDDLE[0], self.level + foot + 1.62, z + MIDDLE[1])
        # At night, colder and darker than the evening these were made for
        comes["fire_light"]["light"] |= {"intensity": 5.5, "range": 13}
        comes["lantern_light"]["light"] |= {"intensity": 1.3}
        comes["low_lantern_light"]["light"] |= {"intensity": 1.3}
        # The torch would show its single clouds as balls
        del comes["mist"]
        # The stream would only reach the pond when the camera does. So each pool also fills by itself at first, see film.lua
        for i, (x, y, z) in enumerate(FILLS):
            comes[f"fill_{i}"] = {"transform": {"position": [x, y, z], "rotation": [-90.0, 0.0, 0.0]}, "fluid_source": {"flow": 45, "radius": 0.16}, "parent": "woods_near"}
        comes["pond"]["water"] |= {"color": [0.006, 0.010, 0.008], "clarity": 0.9}
        comes["fireflies"]["swarm"] |= {"count": 160, "box": [13, 3.4, 20]}
        comes["fireflies"]["transform"]["position"][2] = 1.5
        # Two old trunks lie where people walk here, so they move to the side, and up or down with the ground there
        for name, aside in (("trunk_0", -2.5), ("trunk_2", -2.7)):
            for group in (stays, comes):
                if name in group:
                    at = group[name]["transform"]["position"]
                    x, z = at[0] + MIDDLE[0], at[2] + MIDDLE[1]
                    at[0], at[1] = at[0] + aside, round(at[1] + float(self.height(x + aside, z) - self.height(x, z)), 3)
        # In games/forest, somebody stands beside the stream. Here one walks along it, and it must not drown everything else
        for name, volume in (("brook", 0.14), ("fall", 0.13), ("spring", 0.08)):
            comes[f"sound_of_{name}"]["audio_source"]["volume"] = volume
        self.scans(comes)
        self.copy_files({**stays, **comes})
        # Roots of the forest move to their place. Those that have a parent move with it
        for group in (stays, comes):
            for name, entity in group.items():
                if "parent" not in entity:
                    entity["parent"] = "woods"
        place = {"transform": {"position": [MIDDLE[0], round(self.level, 3), MIDDLE[1]]}}
        return {"woods": {"parent": "earth", **place}, **stays}, {"entities": {"woods_near": place, **{k: v | ({"parent": "woods_near"} if v["parent"] == "woods" else {}) for k, v in comes.items()}}}

    def scans(self, comes):
        """Ferns, stones, and dead wood from scans (see tools/scans.py), in place of those that games/forest has, and more of them."""
        rng = random.Random(11)
        y = lambda x, z: float(self.height(x + MIDDLE[0], z + MIDDLE[1])) - self.level

        def lay(name, places, scan, material, **mesh):
            path = f"meshes/woods_{name}.copies.json"
            (HERE / path).write_text('{"copies": ' + json.dumps([[round(v, 3) for v in p] for p in places]) + "}\n")
            comes[f"woods_{name}"] = {"mesh": {"source": f"meshes/scan_{scan}.glb", "material": f"materials/scan_{material}.material.json", "copies": path} | mesh}

        # The same places as before
        ferns = [p for k in (1, 2) for p in self.copies[comes.pop(f"ferns_{k}")["mesh"]["copies"]]]
        for k in range(4):
            lay(f"ferns_{k + 1}", [[p[0], p[1] + 0.01, p[2], p[3], p[4] * 0.95] for p in ferns[k::4]], f"fern_02_{k + 1}", "fern_02")
        for k, scan, size, down in ((1, "01_1", 0.72, 0.0), (2, "02_3", 1.05, 0.30), (3, "01_4", 0.78, 0.0)):
            places = self.copies[comes.pop(f"boulders_{k}")["mesh"]["copies"]]
            lay(f"boulders_{k}", [[p[0], p[1] - down * p[4], p[2], p[3], p[4] * size] for p in places], f"rock_moss_set_{scan}", f"rock_moss_set_{scan[:2]}")
        for name in [n for n in comes if n.startswith("moss_boulders_")]:
            del comes[name]

        def spread(count, low, high, far=18.0, size=(0.8, 1.2), sink=0.0, apart=0.0, where=lambda x, z: True):
            """Places between low and high meters from the way, more of them close to it."""
            found = []
            for _ in range(60 * count):
                x, z = rng.uniform(-far, far), rng.uniform(-far, far)
                way = float(to_way(x, z))
                if not low < way < high or rng.random() > 1.6 / (1 + way) or plan.near_stream(x, z) < 0.35 or math.hypot(x - plan.FIRE[0], z - plan.FIRE[1]) < 1.3 or not where(x, z):
                    continue
                if math.hypot((x - plan.POND[0]) / plan.POND[2], (z - plan.POND[1]) / plan.POND[3]) < 1.1 or self.under_hut(x, z, 0.5) or any(math.hypot(x - f[0], z - f[2]) < apart for f in found):
                    continue
                s = rng.uniform(*size)
                found.append([x, y(x, z) - sink * s, z, rng.uniform(0, 360), s])
                if len(found) == count:
                    break
            return found

        for k, count in ((1, 26), (2, 40), (3, 40)):
            lay(f"branches_{k}", spread(count, 0.35, 9, size=(0.5, 1.1), sink=-0.03), f"dry_branches_medium_01_{k}", "dry_branches_medium_01")
        for k in (1, 2):
            lay(f"stump_{k}", spread(5, 1.5, 9, size=(0.55, 0.85), sink=0.10, apart=4), f"tree_stump_0{k}", f"tree_stump_0{k}")
            lay(f"shoots_{k}", spread(260, 0.30, 2.6, size=(0.7, 1.3), sink=-0.012), f"moss_{k}", "moss_01", casts_shadows=False)
        lay("trunks_1", spread(6, 1.3, 9, size=(0.8, 1.2), sink=-0.03, apart=5), "dead_tree_trunk", "dead_tree_trunk")
        lay("trunks_2", spread(3, 2.2, 9, size=(0.8, 1.0), sink=-0.22, apart=6), "dead_tree_trunk_02", "dead_tree_trunk_02")
        # Nettles like the ground beside houses
        for k in (1, 3):
            lay(f"nettles_{k}", spread(70, 0.5, 20, size=(2.2, 4.2), where=lambda x, z: self.under_hut(x, z, 1.3) and rng.random() < 0.9), f"nettle_plant_{k}", "nettle_plant")

    def under_hut(self, x, z, more):
        """Whether a place is below the cabin, or closer to it than some meters. Its steps and its firewood are in front."""
        a, u, v = math.radians(CABIN[2]), x - CABIN[0], z - CABIN[1]
        side, front = u * math.cos(a) - v * math.sin(a), u * math.sin(a) + v * math.cos(a)
        return abs(side) < 4.6 + more and -3.1 - more < front < 3.4 + more

    def clear(self, scene):
        """Nothing large stands on the new way."""
        keep = {"stones_0", "stones_1", "dam_stones", "rim_stones", "fire_ring"}
        self.copies = {}
        for entity in scene.values():
            path = entity.get("mesh", {}).get("copies")
            if not path or path in self.copies:
                continue
            name = Path(path).name.split(".")[0]
            places = json.loads((FOREST / path).read_text())["copies"]
            if name not in keep:
                places = [p for p in places if to_way(p[0], p[2]) > 0.45 + (p[4] if name.startswith("boulders") else 0) and p[2] < 24.5 - 0.0 * p[0]]
            for p in places:
                p[1] = p[1] if name in keep else round(p[1] + float(self.height(p[0] + MIDDLE[0], p[2] + MIDDLE[1])) - self.level - float(plan.ground(p[0], p[2])), 3)
            self.copies[path] = places
        self.plant()

    def plant(self):
        """Trees in this forest, as rows of kind, X, Y, Z, turn, and size. Spruces have branches down to the ground that
        reach out by the numbers here, and nobody wants to walk through them. Those of birches are above the head."""
        reach = {"spruce_a": 6.0, "spruce_b": 5.4, "spruce_c": 3.0, "birch_a": 2.0, "birch_b": 1.5}
        apart = {"spruce_a": 2.5, "spruce_b": 2.3, "spruce_c": 1.5, "birch_a": 1.6, "birch_b": 1.5}
        rng = random.Random(5)
        self.trees = []
        for _ in range(9000):
            x, z, size = rng.uniform(-HALF + 1, HALF - 1), rng.uniform(-HALF + 1, 22.5), rng.uniform(0.8, 1.15)
            way = float(to_way(x, z))
            # Only some kinds have a level for close to the camera, see CLOSE in tools/drive.py
            kind = rng.choice(("spruce_a", "spruce_a", "spruce_b", "spruce_b", "birch_a") if way > 13 else ("spruce_b", "spruce_b", "spruce_c", "birch_b"))
            out = reach[kind] * size
            fire = math.hypot(x - plan.FIRE[0], z - plan.FIRE[1])
            pond = math.hypot(x - plan.POND[0], z - plan.POND[1]) - max(plan.POND[2:4])
            cabin = math.hypot(x - CABIN[0], z - CABIN[1])
            if cabin < 5.0 + 0.6 * out or hides_moon(x, z, 15 * size, 0.5 * out):
                continue
            # At the end, the film looks down over the creek at the front of the cabin, from 50 degrees high in the south
            along, beside = (x - CABIN[0]) * 0.41 + (z - CABIN[1]) * 0.912, abs((x - CABIN[0]) * 0.912 - (z - CABIN[1]) * 0.41)
            if 0 < along < 20 and beside < 3.5 + 0.7 * out:
                continue
            creek = np.arange(-6.0, 4.5, 0.5)
            u, v = x - plan.middle(creek), z - creek
            if np.any((u * 0.41 + v * 0.912 > 0) & (u * 0.41 + v * 0.912 < 9) & (abs(u * 0.912 - v * 0.41) < 0.5 + 0.8 * out)):
                continue
            if way < out or plan.near_stream(x, z) < 0.7 * out + 0.5 or pond < 0.7 * out + 0.5 or fire < out + 1.5:
                continue
            if any(math.hypot(x - t[6], z - t[7]) < (apart[kind] + apart[t[0]]) * 0.95 for t in self.trees):
                continue
            wx, wz = x + MIDDLE[0], z + MIDDLE[1]
            self.trees.append((kind, wx, float(self.height(wx, wz)) - 0.08, wz, rng.uniform(0, 360), size, x, z))

    def copy_files(self, entities):
        """Everything that these entities use, and what those files use."""
        done = set()

        def need(value):
            if isinstance(value, dict):
                for v in value.values():
                    need(v)
            elif isinstance(value, list):
                for v in value:
                    need(v)
            elif isinstance(value, str) and "/" in value and value not in done and (FOREST / value).is_file():
                done.add(value)
                target = HERE / value
                target.parent.mkdir(exist_ok=True)
                if value in self.copies:
                    target.write_text('{"copies": ' + json.dumps(self.copies[value]) + "}\n")
                elif value not in OWN and not value.startswith("images/"):  # those are made here
                    shutil.copyfile(FOREST / value, target)
                    if value.endswith(".glb") and (FOREST / value).with_suffix(".sculta").is_file():
                        shutil.copyfile((FOREST / value).with_suffix(".sculta"), target.with_suffix(".sculta"))
                if value.endswith(".json") and value not in self.copies:
                    need(json.loads((FOREST / value).read_text()))

        need(entities)
        print(f"woods: {len(done)} files, {len(self.trees)} trees")
