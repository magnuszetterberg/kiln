"""Writes the whole world of Odyssey, and the way of the camera through it. What is not finished yet is made of simple shapes.

    python3 tools/make_world.py <sculta>

Needs numpy, and Sculta 0.5.1. How long each chapter takes is not here but at the top of scripts/film.lua, so the tempo
can be changed while the film runs. This program only says where things are, and in which order the camera sees them.

Meters, with Y up. X is east, where the sun rises, and Z is south. The film goes east on the ground, and back west in the air.
"""
import json
import math
import subprocess
import sys
import zlib
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent / "house" / "tools"))
import plan  # noqa: E402  The floor plan of the real house, so that it fits in here later
sys.path.insert(0, str(HERE / "tools"))
import woods as the_woods  # noqa: E402

rng = np.random.default_rng(11)

# --- Where things are ---------------------------------------------------------------------------------------------------
WIDE, POINTS, TALL = 3000.0, 2049, 200.0
ROAD = [(-1330, 60), (-1180, 170), (-1030, 226), (-955, 222), (-880, 209), (-770, 190), (-610, 60), (-430, -60), (-250, -40), (-90, 100), (90, 185), (260, 120), (400, -30),
        (530, -95), (640, -70), (718, -42)]
LAKE, LAKE_SIZE, LEVEL = (800.0, -40.0), (48.0, 62.0), 60.0
HOUSE = (884.0, LEVEL + 3.0, -46.0)  # its floor, and the corner at the front door's left
PAD = (918.0, LEVEL + 2.4, -41.0)
STATION_X, STATION_Y = -24000.0, 400000.0
MOON_AWAY, MOON_RADIUS, EARTH_RADIUS = 384.4e6, 1737.4e3, 6371e3
EYES = 1.62


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def curve(points, step):
    """A soft line through points, with one place in every `step` meters."""
    p = np.array([points[0], *points, points[-1]], float)
    line = []
    for i in range(1, len(p) - 2):
        for t in np.linspace(0, 1, 40, endpoint=False):
            a, b, c, d = p[i - 1], p[i], p[i + 1], p[i + 2]
            line.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t**3))
    return even(np.array([*line, p[-1]]), step)


def even(line, step):
    far = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
    at = np.linspace(0, far[-1], max(2, round(far[-1] / step) + 1))
    return np.stack([np.interp(at, far, line[:, k]) for k in range(line.shape[1])], 1)


def noise(x, z, size, seed):
    """Soft hills about `size` meters wide, from -1 to 1."""
    values = np.random.default_rng(seed).uniform(-1, 1, (64, 64))
    u, v = x / size + 500, z / size + 500
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - i, v - j
    a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
    get = lambda p, q: values[p % 64, q % 64]
    return (get(i, j) * (1 - a) + get(i + 1, j) * a) * (1 - b) + (get(i, j + 1) * (1 - a) + get(i + 1, j + 1) * a) * b


def near(line, x0, x1, count, reach):
    """For each point of a grid, how far it is from a line, and which place of the line is closest."""
    far, which = np.full((count, count), 1e9, np.float32), np.zeros((count, count), int)
    size = (x1 - x0) / (count - 1)
    for n, (x, z) in enumerate(line):
        i0, i1 = [int(np.clip((v - x0) / size, 0, count - 1)) for v in (x - reach, x + reach)]
        j0, j1 = [int(np.clip((v - x0) / size, 0, count - 1)) for v in (z - reach, z + reach)]
        gx, gz = np.meshgrid(x0 + size * np.arange(i0, i1 + 1), x0 + size * np.arange(j0, j1 + 1))
        d = np.hypot(gx - x, gz - z)
        part = far[j0:j1 + 1, i0:i1 + 1]
        closer = d < part
        part[closer] = d[closer]
        which[j0:j1 + 1, i0:i1 + 1][closer] = n
    return far, which


road = curve(ROAD, 3.0)
START = int(np.argmin(np.hypot(road[:, 0] + 877, road[:, 1] - 209)))  # the place of the road where the car waits


def make_heights():
    line = np.linspace(-WIDE / 2, WIDE / 2, POINTS)
    x, z = np.meshgrid(line, line)
    hills = lambda x, z: 78 + 20 * noise(x, z, 420, 1) + 9 * noise(x, z, 170, 2) + 2.2 * noise(x, z, 45, 3)
    wild = hills(x, z) + 45 * smooth(350, 1300, np.hypot(x * 0.55, z + 20))
    # The road follows the hills, but softly, and comes down to the lake
    level = hills(road[:, 0], road[:, 1])
    wide = np.exp(-0.5 * (np.arange(-60, 61) / 24) ** 2)
    level = np.convolve(np.pad(level, 60, "edge"), wide / wide.sum(), "valid")
    along = np.arange(len(road)) * 3.0
    level += (LEVEL + 2.2 - level) * smooth(along[-1] - 420, along[-1] - 40, along)
    far, which = near(road, -WIDE / 2, WIDE / 2, POINTS, 75)
    land = wild + (level[which] - wild) * (1 - smooth(5.5, 62, far))
    # The woods at the start lie on a slope above the road
    woods = the_woods.Woods(level[START] - 0.55)
    land = woods.shape(x, z, land, far)
    # The lake in its hollow, and level ground for the house and the ship
    r = np.hypot((x - LAKE[0]) / LAKE_SIZE[0], (z - LAKE[1]) / LAKE_SIZE[1])
    land += (LEVEL + 2.0 - land) * (1 - smooth(1.25, 2.6, r)) * smooth(7, 22, near(road, -WIDE / 2, WIDE / 2, POINTS, 75)[0])
    yard = np.maximum(abs(x - 903) / 34, abs(z + 41) / 30)
    land += (LEVEL + 2.4 - land) * (1 - smooth(1.0, 1.7, yard)) * smooth(1.05, 1.3, r)
    land += np.where(r < 1.25, (LEVEL - 9.5 * (1 - np.minimum(r, 1) ** 2.2) + 2.0 * smooth(1.0, 1.25, r)) - land, 0)
    return np.clip(land, 0, TALL), level, woods


land, road_level, woods = make_heights()


def off_road(x, z):
    return np.min([np.hypot(x - a, z - b) for a, b in road[START - 30:START + 30]], 0)


def height(x, z):
    """Of the ground at a place. In the woods, feet know better: see Woods.feet"""
    size = WIDE / (POINTS - 1)
    u, v = np.clip((np.asarray(x) + WIDE / 2) / size, 0, POINTS - 1.001), np.clip((np.asarray(z) + WIDE / 2) / size, 0, POINTS - 1.001)
    i, j = u.astype(int), v.astype(int)
    a, b = u - i, v - j
    return (land[j, i] * (1 - a) + land[j, i + 1] * a) * (1 - b) + (land[j + 1, i] * (1 - a) + land[j + 1, i + 1] * a) * b


woods.make_ground(height, off_road)
land = woods.sink(*np.meshgrid(*[np.linspace(-WIDE / 2, WIDE / 2, POINTS)] * 2), land)


def feet(x, z):
    return woods.feet(x, z) if woods.inside(x, z, 0.5) else float(height(x, z))


# --- Files --------------------------------------------------------------------------------------------------------------
def write(name, data):
    (HERE / name).parent.mkdir(exist_ok=True)
    (HERE / name).write_text(json.dumps(data, indent=1 if "scene" in name or "project" in name else None) + "\n")


def png(name, pixels):
    """Gray with 16 bits, or colors with 8."""
    tall, wide = pixels.shape[:2]
    gray = pixels.ndim == 2
    rows = pixels.astype(">u2" if gray else "u1")
    raw = b"".join(b"\0" + rows[y].tobytes() for y in range(tall))
    chunk = lambda kind, data: len(data).to_bytes(4, "big") + kind + data + zlib.crc32(kind + data).to_bytes(4, "big")
    head = wide.to_bytes(4, "big") + tall.to_bytes(4, "big") + bytes([16 if gray else 8, 0 if gray else 2, 0, 0, 0])
    (HERE / name).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(raw, 7)) + chunk(b"IEND", b""))


def srgb(c):
    c = np.clip(c, 0, 1)
    return np.round(255 * np.where(c < 0.0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - 0.055)).astype(np.uint8)


def material(name, color, roughness=0.85, **more):
    write(f"materials/{name}.material.json", {"base_color": [round(float(c), 3) for c in color], "roughness": roughness, **more})
    return f"materials/{name}.material.json"


def terrain(name, heights, wide, tall, color, **more):
    png(f"terrain/{name}.png", np.round(np.clip(heights / tall, 0, 1) * 65535))
    write(f"terrain/{name}.terrain.json", {"heights": f"terrain/{name}.png", "size": [wide, tall, wide]})
    png(f"terrain/{name}_color.png", srgb(color))
    return {"source": f"terrain/{name}.terrain.json", "material": material(name, (1, 1, 1), 0.95, base_color_texture=f"terrain/{name}_color.png"), **more}


things = {"earth": {"transform": {}}, "moon": {"transform": {"position": [0, -4e8, 0]}}}


def add(name, parent, position=(0, 0, 0), rotation=None, scale=None, **parts):
    place = {"position": [round(float(v), 4) for v in position]}
    if rotation is not None:
        place["rotation"] = list(rotation)
    if scale is not None:
        place["scale"] = [round(float(v), 4) for v in scale]
    things[name] = {"parent": parent, "transform": place, **parts}
    if parent is None:
        del things[name]["parent"]


def box(name, parent, low, high, look, solid=False):
    """From one corner to the other."""
    low, high = np.array(low, float), np.array(high, float)
    parts = {"mesh": {"source": "cube", "material": look}}
    if solid:
        parts["collider"] = {}
    add(name, parent, (low + high) / 2, None, high - low, **parts)


WOOD = material("wood", (0.22, 0.15, 0.10))
WALL = material("wall", (0.42, 0.40, 0.36))
FLOOR = material("floor", (0.20, 0.14, 0.09))
ROOF = material("roof", (0.10, 0.09, 0.09))
GOODS = material("goods", (0.28, 0.20, 0.17))
PAINT = material("car", (0.45, 0.05, 0.03), 0.4)
DARK = material("dark", (0.03, 0.03, 0.035), 0.7)
HULL = material("hull", (0.55, 0.57, 0.60), 0.45)
PANEL = material("panel", (0.03, 0.05, 0.16), 0.35)
FOIL = material("foil", (0.75, 0.75, 0.73), 0.5)
FISH = material("fish", (0.55, 0.42, 0.16), 0.4)
GLOW = material("glow", (0, 0, 0), 0.9, emissive=[3, 3.6, 4.2])
MOON_GRAY = material("moon_ball", (0.17, 0.165, 0.16), 1)
EARTH_BLUE = material("earth_ball", (0.05, 0.14, 0.30), 0.8)


# --- The land -----------------------------------------------------------------------------------------------------------
def make_land():
    line = (np.arange(4096) + 0.5) / 4096 * WIDE - WIDE / 2
    x, z = np.meshgrid(line, line)
    patch = (0.5 + 0.5 * noise(x, z, 30, 5))[..., None]
    color = np.array([0.050, 0.062, 0.024]) * (1 - patch) + np.array([0.085, 0.092, 0.035]) * patch
    on_road = near(road, -WIDE / 2, WIDE / 2, 4096, 14)[0][..., None]
    color = color + (np.array([0.19, 0.17, 0.14]) - color) * (1 - smooth(4.0, 6.0, on_road))
    color = color + (np.array([0.065, 0.065, 0.07]) - color) * (1 - smooth(2.9, 3.6, on_road))
    r = np.hypot((x - LAKE[0]) / LAKE_SIZE[0], (z - LAKE[1]) / LAKE_SIZE[1])[..., None]
    color = color + (np.array([0.25, 0.21, 0.14]) - color) * (1 - smooth(1.05, 1.2, r))
    add("land", "earth", mesh=terrain("land", land, WIDE, TALL, color), collider={"shape": "mesh"})

    # What lies around it, for the view from high up. It bends as the Earth does
    edge = float(np.median(np.concatenate([land[0], land[-1], land[:, 0], land[:, -1]])))
    for name, wide, count, sunk in (("country", 90e3, 1025, 90), ("continent", 6000e3, 1025, 900)):
        at = np.linspace(-wide / 2, wide / 2, count)
        x, z = np.meshgrid(at, at)
        r = np.minimum(np.hypot(x, z), 4000e3)
        drop = EARTH_RADIUS - np.sqrt(EARTH_RADIUS**2 - r**2)
        hole = sunk * (1 - smooth(1300, 1900, np.maximum(abs(x), abs(z)))) if name == "country" else sunk
        up = edge - drop - hole
        green = noise(x, z, wide / 30, 7)[..., None] * 0.6 + noise(x, z, wide / 90, 8)[..., None] * 0.4
        color = np.array([0.055, 0.068, 0.030]) * (1 - 0.35 * green)
        sea = smooth(0.05, 0.12, noise(x, z, wide / 9, 9) * 0.7 + 0.4 * green[..., 0])[..., None]
        if name == "continent":
            color = color + (np.array([0.01, 0.035, 0.075]) - color) * sea * smooth(150e3, 500e3, r)[..., None]
        low = float(up.min())
        mesh = terrain(name, up - low, wide, float(up.max() - low), color, casts_shadows=False)
        add(name, "earth", (0, low, 0), mesh=mesh)

    # Trees stand close together where the film goes through the woods, and wider apart where it only flies over them
    spread = []
    for count, x0, x1, z0, z1 in ((95000, -1480, 1480, -1480, 1480), (1500, -985, -785, 75, 290)):
        spread.append(np.stack([rng.uniform(x0, x1, count), rng.uniform(z0, z1, count)], 1))
    places = np.concatenate(spread)
    for way, free in ((road[::2], 8.5), (np.array(WOODS_WAY), 2.2)):
        places = places[np.min([np.hypot(places[:, 0] - x, places[:, 1] - z) for x, z in way], 0) > free]
    r = np.hypot((places[:, 0] - LAKE[0]) / LAKE_SIZE[0], (places[:, 1] - LAKE[1]) / LAKE_SIZE[1])
    yard = np.maximum(abs(places[:, 0] - 903) / 34, abs(places[:, 1] + 41) / 24)
    path = (abs(places[:, 1] + 41) < 9) & (places[:, 0] > 700) & (places[:, 0] < 900)
    places = places[(r > 1.14) & (yard > 1) & ~path & (noise(places[:, 0], places[:, 1], 110, 12) > -0.62)]
    places = places[~woods.inside(places[:, 0], places[:, 1], -1.0)]
    # Real trees for as far as the torch and the moon show them, and simple ones behind
    close = np.hypot(places[:, 0] - the_woods.MIDDLE[0], places[:, 1] - the_woods.MIDDLE[1]) < 95
    for n, name in enumerate(("spruce_1", "spruce_2")):
        x, z = places[close][n::2].T
        rows = np.stack([x, height(x, z) - 0.05, z, rng.uniform(0, 360, len(x)), rng.uniform(0.8, 1.35, len(x))], 1)
        write(f"terrain/around_{name}.copies.json", {"copies": [[round(float(v), 2) for v in row] for row in rows]})
        add(f"around_{name}", "earth", mesh={"source": f"meshes/{name}.glb", "material": f"materials/{name}.material.json", "copies": f"terrain/around_{name}.copies.json"})
        add(f"around_{name}_leaves", "earth", mesh={"source": f"meshes/{name}_leaf.glb", "material": "materials/spruce_leaf.material.json", "copies": f"terrain/around_{name}.copies.json"})
    places = places[~close]
    birch = noise(places[:, 0], places[:, 1], 70, 14) + rng.uniform(-0.5, 0.5, len(places)) > 0.45
    for name, mine in (("birch", birch), ("spruce", ~birch)):
        x, z = places[mine].T
        size, turn = rng.uniform(0.7, 1.35, len(x)), rng.uniform(0, 360, len(x))
        rows = np.stack([x, height(x, z), z, turn, size], 1)
        write(f"terrain/{name}.copies.json", {"copies": [[round(float(v), 2) for v in row] for row in rows]})
        add(name, "earth", mesh={"source": f"meshes/{name}.glb", "copies": f"terrain/{name}.copies.json"})
    print(f"{len(places)} trees, {(len(road) - START) * 3} m of road to drive on")

    # Dashes and posts show the speed
    dashes, posts = [], []
    for i in range(4, len(road) - 2, 3):
        x, z = road[i]
        dx, dz = road[i + 1] - road[i - 1]
        turn = math.degrees(math.atan2(-dx, -dz))
        dashes.append([round(float(v), 2) for v in (x, height(x, z) + 0.02, z, turn)])
        if i % 2:
            for side in (-4.6, 4.6):
                px, pz = x - dz / math.hypot(dx, dz) * side, z + dx / math.hypot(dx, dz) * side
                posts.append([round(float(v), 2) for v in (px, height(px, pz), pz, turn)])
    write("terrain/dashes.copies.json", {"copies": dashes})
    write("terrain/posts.copies.json", {"copies": posts})
    add("dashes", "earth", mesh={"source": "meshes/dash.glb", "copies": "terrain/dashes.copies.json"})
    add("posts", "earth", mesh={"source": "meshes/post.glb", "copies": "terrain/posts.copies.json"})


# --- The lake -----------------------------------------------------------------------------------------------------------
JETTY_END = 766.0


def make_lake():
    add("lake", "earth", (LAKE[0], LEVEL, LAKE[1]), water={"width": 2.5 * LAKE_SIZE[0], "length": 2.5 * LAKE_SIZE[1], "wind": 3, "clarity": 15, "color": [0.02, 0.10, 0.10]})
    box("jetty", "earth", (745, LEVEL + 0.85, -41.2), (JETTY_END, LEVEL + 1.0, -38.8), WOOD)
    for i, x in enumerate((751, 758, 765)):
        for side in (-1.1, 1.1):
            add(f"jetty_{i}_{'left' if side < 0 else 'right'}", "earth", (x, LEVEL - 1, -40 + side), None, (0.2, 4.2, 0.2), mesh={"source": "cylinder", "material": WOOD})
    # Trees that fell into the lake long ago
    for i, (x, z, turn, tilt, long) in enumerate(((783, -45, 30, 12, 15), (796, -35.5, -50, 20, 17), (806, -47, 80, 6, 14), (818, -36, 15, 28, 16), (826, -45, -35, 10, 12))):
        add(f"sunken_{i}", "earth", (x, height(x, z) + 1.0 + long * 0.5 * math.sin(math.radians(tilt)), z), [90 - tilt, turn, 0], (0.65, long, 0.65), mesh={"source": "cylinder", "material": WOOD})
        for k in range(4):
            a = math.radians(turn)
            s = (k - 1.2) * long * 0.2
            add(f"branch_{i}_{k}", "earth", (x + math.sin(a) * s, height(x, z) + 1.6 + long * 0.5 * math.sin(math.radians(tilt)), z + math.cos(a) * s), [25 * (-1) ** k, turn + 40 * k, 30], (0.16, 2.6, 0.16), mesh={"source": "cylinder", "material": WOOD})
    # Three shoals. scripts/film.lua moves them
    for i in range(75):
        add(f"fish_{i}", "earth", (790, LEVEL - 4, -40), None, (0.07, 0.17, 0.5), mesh={"source": "sphere", "material": FISH})


# --- The house ----------------------------------------------------------------------------------------------------------
def house_to_world(x, y, z=0.0):
    """From the floor plan, where Y is toward the back, to the world. The front door faces the lake in the west."""
    return HOUSE[0] + y, HOUSE[1] + z, HOUSE[2] + x


def make_house():
    add("house", "earth", HOUSE, [0, -90, 0])
    count = 0

    def room_box(x0, y0, z0, x1, y1, z1, look=WALL, name=None):
        nonlocal count
        if min(x1 - x0, y1 - y0, z1 - z0) < 0.01:
            return
        box(name or f"house_{count}", "house", (x0, z0, -y1), (x1, z1, -y0), look, True)
        count += 1

    def wall(axis, at, a, b, z, high, thick):
        """A wall with the doors and windows of the plan left open."""
        holes = [(d["a"], d["b"], d["z"], d["z"] + d["h"]) for d in plan.DOORS.values() if d["axis"] == axis and abs(d["at"] - at) < 0.02]
        holes += [(w["c"] - w["w"] / 2, w["c"] + w["w"] / 2, w["z"], w["z"] + w["h"]) for w in plan.WINDOWS.values() if w["axis"] == axis and abs(w["at"] - at) < 0.15]
        holes = sorted(h for h in holes if z - 0.1 <= h[2] < z + high and h[0] >= a and h[1] <= b)

        def part(u0, u1, z0, z1):
            (room_box(u0, at - thick / 2, z0, u1, at + thick / 2, z1) if axis == "x" else room_box(at - thick / 2, u0, z0, at + thick / 2, u1, z1))

        last = a
        for u0, u1, z0, z1 in holes:
            part(last, u0, z, z + high)
            part(u0, u1, z, z0)
            part(u0, u1, z1, z + high)
            last = u1
        part(last, b, z, z + high)

    up = plan.UPPER
    for z, high in ((0, up), (up, plan.ATTIC - up)):
        for axis, at, a, b in (("x", 0.1, 0, 9), ("x", 8.5, 0, 9), ("y", 0.1, 0.2, 8.4), ("y", 8.9, 0.2, 8.4)):
            wall(axis, at, a, b, z, high, 0.2)
    for axis, at, a, b in (("y", 4.75, 0.2, 8.4), ("x", 4.65, 0.2, 8.8)):
        wall(axis, at, a, b, 0, 2.6, 0.1)
    for axis, at, a, b in (("x", 4.65, 0.2, 8.8), ("x", 3.65, 0.2, 5.7), ("y", 4.75, 0.2, 3.6), ("y", 5.65, 1.1, 3.6), ("x", 1.15, 4.8, 5.6), ("y", 4.75, 4.7, 8.4), ("y", 2.55, 4.7, 8.4)):
        wall(axis, at, a, b, up, 2.6, 0.1)
    # Floors. The upper one is open over the stair, and the one above it where the roof failed
    room_box(0, 0, -0.7, 9, 8.6, 0, FLOOR)
    room_box(0.2, 0.2, 2.6, 7.9, 8.4, up, FLOOR)
    room_box(7.9, 3.74, 2.6, 8.8, 8.4, up, FLOOR)
    x0, x1, y0, y1 = 7.1, 8.7, 6.4, 8.2
    for part in ((0.2, 0.2, x0, 8.4), (x0, 0.2, 8.8, y0), (x1, y0, 8.8, 8.4), (x0, y1, x1, 8.4)):
        room_box(part[0], part[1], 5.46, part[2], part[3], plan.ATTIC, FLOOR)
    # The stair: two steps, a landing in the corner, and a straight flight
    for i in range(2):
        room_box(7.34 + 0.28 * i, 0.2, 0, 7.62 + 0.28 * i, 1.1, plan.RISER * (i + 1), FLOOR)
    room_box(7.9, 0.2, 0, 8.8, 1.1, plan.RISER * 3, FLOOR)
    for i in range(11):
        room_box(7.9, 1.1 + 0.24 * i, plan.RISER * (i + 2), 8.8, 1.34 + 0.24 * i, plan.RISER * (i + 4), FLOOR)
    room_box(4.6, -2.0, -0.7, 7.5, 0, plan.DECK, FLOOR)
    room_box(4.2, 8.6, -0.7, 7.2, 11.0, plan.PATIO, FLOOR)
    # The roof, with a hole over the corner that is ruined
    for side, parts in ((-1, ((-0.4, 9.4),)), (1, ((-0.4, 7.0), (8.75, 9.4)))):
        for x0, x1 in parts:
            long, a = 6.2, math.degrees(plan.PITCH)
            y, z = 4.3 + side * 2.33, 5.62 + 4.3 * plan.SLOPE - 2.33 * plan.SLOPE
            add(f"roof_{count}", "house", ((x0 + x1) / 2, z + 0.15, -y), [side * -a, 0, 0], (x1 - x0, 0.16, long), mesh={"source": "cube", "material": ROOF})
            count += 1
    for i, (x0, y0, x1, y1, z, high) in enumerate(((0.5, 0.6, 1.4, 2.4, 0, 0.8), (1.8, 4.2, 3.1, 4.6, 0, 1.2), (1.3, 6.2, 2.9, 7.4, 0, 0.75), (7.9, 4.8, 8.7, 6.0, 0, 0.9), (6.2, 7.8, 8.7, 8.4, 0, 0.9),
                                                   (4.95, 7.0, 5.9, 8.3, up, 0.5), (7.4, 4.9, 8.7, 5.4, up, 1.7), (0.6, 0.7, 2.2, 2.6, up, 0.55))):
        room_box(x0, y0, z, x1, y1, z + high, GOODS, f"furniture_{i}")
    add("house_probes", "house", (4.5, 2.7, -4.3), light_probes={"size": [9.6, 6.6, 9.2], "spacing": 0.8})


# --- Car and ship, which scripts/film.lua moves ---------------------------------------------------------------------------
def make_vehicles():
    add("car", None)
    for name, low, high, look in (("floor", (-0.85, 0.25, -2.1), (0.85, 0.42, 2.1), DARK), ("hood", (-0.85, 0.42, -2.1), (0.85, 0.88, -0.95), PAINT), ("dash", (-0.8, 0.6, -0.95), (0.8, 0.95, -0.65), DARK),
                                  ("boot", (-0.85, 0.42, 1.3), (0.85, 0.95, 2.1), PAINT), ("roof", (-0.72, 1.42, -0.25), (0.72, 1.48, 1.3), PAINT), ("seat", (-0.68, 0.42, 0.05), (-0.12, 0.62, 0.6), GOODS),
                                  ("seat_back", (-0.68, 0.6, 0.5), (-0.12, 1.15, 0.65), GOODS), ("right", (0.78, 0.42, -0.95), (0.85, 0.92, 1.3), PAINT), ("left", (-0.85, 0.42, 0.35), (-0.78, 0.92, 1.3), PAINT)):
        box(f"car_{name}", "car", low, high, look)
    for side in (-1, 1):
        add(f"car_post_{'left' if side < 0 else 'right'}", "car", (side * 0.77, 1.18, -0.6), [38, 0, 0], (0.06, 0.7, 0.06), mesh={"source": "cube", "material": PAINT})
        add(f"car_lamp_{'left' if side < 0 else 'right'}", "car", (side * 0.6, 0.68, -2.15), [-3, 0, 0], light={"type": "spot", "intensity": 900, "range": 110, "inner_angle": 14, "outer_angle": 34})
        for z in (-1.3, 1.3):
            add(f"car_wheel_{'left' if side < 0 else 'right'}_{'front' if z < 0 else 'rear'}", "car", (side * 0.78, 0.32, z), [0, 0, 90], (0.64, 0.22, 0.64), mesh={"source": "cylinder", "material": DARK})
    add("car_door", "car", (-0.82, 0.67, -0.62), None, mesh=None)
    del things["car_door"]["mesh"]
    box("car_door_panel", "car_door", (-0.03, -0.25, 0), (0.04, 0.25, 0.97), PAINT)

    # The way in is on the left. Everything in front of the seat is open
    add("ship", None)
    for name, low, high, look in (("floor", (-2, 0.9, -3.4), (2, 1.1, 3.6), HULL), ("roof", (-2, 3.35, -1.7), (2, 3.5, 3.6), HULL), ("back", (-2, 1.1, 3.4), (2, 3.35, 3.6), HULL), ("right", (1.85, 1.1, -0.9), (2, 3.35, 3.4), HULL),
                                  ("left_front", (-2, 1.1, -0.9), (-1.85, 3.35, 0.0), HULL), ("left_back", (-2, 1.1, 1.4), (-1.85, 3.35, 3.4), HULL), ("over_door", (-2, 3.05, 0), (-1.85, 3.35, 1.4), HULL),
                                  ("desk", (-1.5, 1.1, -3.3), (1.5, 1.75, -2.7), DARK), ("seat", (-0.35, 1.1, -1.7), (0.35, 1.55, -1.1), GOODS), ("seat_back", (-0.35, 1.5, -1.15), (0.35, 2.2, -1.0), GOODS), ("nose", (-1.6, 0.9, -4.6), (1.6, 1.3, -3.4), HULL),
                                  ("light", (-0.6, 3.3, 0.4), (0.6, 3.36, 1.0), GLOW)):
        box(f"ship_{name}", "ship", low, high, look)
    for side in (-1, 1):
        name = "left" if side < 0 else "right"
        add(f"ship_post_{name}", "ship", (side * 1.8, 2.4, -2.5), [42, 0, 0], (0.1, 2.5, 0.1), mesh={"source": "cube", "material": HULL})
        add(f"ship_wing_{name}", "ship", (side * 3.6, 1.0, 2.6), [0, side * 20, side * -6], (3.4, 0.15, 2.0), mesh={"source": "cube", "material": HULL})
        add(f"ship_leg_{name}", "ship", (side * 1.5, 0.45, 2.4), None, (0.15, 0.95, 0.15), mesh={"source": "cylinder", "material": DARK})
    add("ship_leg_front", "ship", (0, 0.45, -2.6), None, (0.15, 0.95, 0.15), mesh={"source": "cylinder", "material": DARK})
    add("ship_ramp", "ship", (-2.0, 1.05, 0.7))
    box("ship_ramp_plate", "ship_ramp", (-2.5, -0.08, -0.6), (0, 0, 0.6), HULL)
    add("ship_lamp", "ship", (0, 3.1, 0.7), light={"type": "point", "intensity": 14, "range": 6})


# --- Space --------------------------------------------------------------------------------------------------------------
def crater(ground, wide, x, z, radius, deep):
    count = len(ground)
    size = wide / (count - 1)
    reach = int(radius * 2.2 / size) + 1
    i, j = int((x + wide / 2) / size), int((z + wide / 2) / size)
    i0, i1, j0, j1 = max(0, i - reach), min(count, i + reach), max(0, j - reach), min(count, j + reach)
    if i0 >= i1 or j0 >= j1:
        return
    gx, gz = np.meshgrid(np.arange(i0, i1) * size - wide / 2 - x, np.arange(j0, j1) * size - wide / 2 - z)
    r = np.hypot(gx, gz) / radius
    ground[j0:j1, i0:i1] += deep * np.where(r < 1, r * r * 1.25 - 1, 0.25 * np.exp(-((r - 1) * 2.6) ** 2)) * (1 - smooth(1.8, 2.2, r))


def make_space():
    add("station", "earth", (STATION_X, STATION_Y, -41), [0, 0, 0])
    add("station_truss", "station", (0, 3.5, 0), None, (4, 4, 100), mesh={"source": "cube", "material": FOIL})
    for i, (x, y, z, turn, wide, long) in enumerate(((0, 0, 0, 90, 4.3, 52), (-14, 0, 7, 0, 4.2, 12), (-14, 0, -8, 0, 4.2, 12), (12, -4, 0, None, 4, 9), (2, -3.5, 5, None, 3.5, 6))):
        add(f"station_module_{i}", "station", (x, y, z), [0, 0, 0] if turn is None else [90, turn, 0], (wide, long, wide), mesh={"source": "cylinder", "material": HULL})
    for i, z in enumerate((-47, -35, 35, 47)):
        for side in (-1, 1):
            add(f"station_wing_{i}_{'a' if side < 0 else 'b'}", "station", (side * 20, 3.5, z), [0, 0, 12], (33, 0.15, 10), mesh={"source": "cube", "material": PANEL})

    # The near side of the moon. The base looks along -Z, like the ship when it comes down
    for name, wide, count, seed in (("moon_land", 9000.0, 2049, 21), ("moon_far", 800e3, 1025, 22)):
        at = np.linspace(-wide / 2, wide / 2, count)
        x, z = np.meshgrid(at, at)
        ground = wide / 400 * noise(x, z, wide / 12, seed) + wide / 2500 * noise(x, z, wide / 60, seed + 1)
        dice = np.random.default_rng(seed)
        for _ in range(900):
            radius = wide * 0.0022 * (1 - dice.random()) ** -0.62
            if radius < wide / 9:
                crater(ground, wide, *dice.uniform(-wide / 2, wide / 2, 2), radius, radius * 0.22)
        if name == "moon_land":
            flat = 1 - smooth(70, 420, np.hypot(x, np.maximum(0, abs(z - 90) - 120)))
            ground = ground * (1 - flat) + 0 * flat - 70 * smooth(wide * 0.42, wide / 2, np.maximum(abs(x), abs(z)))
            ground -= 0.15 * flat
        else:
            ground = ground * smooth(0, 60e3, np.hypot(x, z)) * 0.6 - 60 - (MOON_RADIUS - np.sqrt(MOON_RADIUS**2 - x**2 - z**2))
        gray = np.array([0.15, 0.145, 0.14]) * (1 + 0.35 * noise(x, z, wide / 14, seed + 2) + 0.2 * noise(x, z, wide / 70, seed + 3))[..., None]
        low = float(ground.min())
        add(name, "moon", (0, low, 0), mesh=terrain(name, ground - low, wide, float(ground.max() - low), gray, **({} if name == "moon_land" else {"casts_shadows": False})))
    add("moon_ball", None, (0, MOON_AWAY, 0), None, [2 * MOON_RADIUS] * 3, mesh={"source": "sphere", "material": MOON_GRAY, "casts_shadows": False})
    add("earth_ball", "moon", (-0.9 * MOON_AWAY, 0.40 * MOON_AWAY, 0), None, [2 * EARTH_RADIUS] * 3, mesh={"source": "sphere", "material": EARTH_BLUE, "casts_shadows": False})
    add("moon_sun", "moon", (0, 0, 0), [-32, 60, 0], light={"type": "directional", "intensity": 0, "shadow_distance": 220})

    # A hangar that is open to the south, a passage to the west, and a round room with a wide window toward Earth
    def part(name, low, high, look=HULL):
        box(f"base_{name}", "moon", low, high, look, True)

    part("floor", (-12, -0.3, -16), (12, 0, 16), FOIL)
    part("roof", (-12, 9, -16), (12, 9.4, 16))
    part("back", (-12, 0, -16.4), (12, 9, -16))
    part("right", (12, 0, -16), (12.4, 9, 16))
    part("left_a", (-12.4, 0, -16), (-12, 9, -2.0))
    part("left_b", (-12.4, 0, 2.0), (-12, 9, 16))
    part("left_over", (-12.4, 3, -2.0), (-12, 9, 2.0))
    part("way_floor", (-26, -0.3, -2), (-12, 0, 2), FOIL)
    part("way_roof", (-26, 3, -2), (-12.4, 3.3, 2))
    part("way_a", (-26, 0, -2.3), (-12.4, 3, -2))
    part("way_b", (-26, 0, 2), (-12.4, 3, 2.3))
    part("room_floor", (-37, -0.3, -7), (-26, 0, 7), FOIL)
    part("room_roof", (-37, 5, -7), (-26, 5.3, 7))
    part("room_a", (-37, 0, -7.3), (-26, 5, -7))
    part("room_b", (-37, 0, 7), (-26, 5, 7.3))
    part("room_back_a", (-26.3, 0, -7), (-26, 5, -2))
    part("room_back_b", (-26.3, 0, 2), (-26, 5, 7))
    part("room_back_over", (-26.3, 3, -2), (-26, 5, 2))
    part("sill", (-37.3, 0, -7), (-37, 0.8, 7))
    part("lintel", (-37.3, 4.6, -7), (-37, 5, 7))
    for i, z in enumerate((-7, -2.4, 2.4, 6.8)):
        part(f"frame_{i}", (-37.3, 0.8, z), (-37, 4.6, z + 0.2))
    part("bench", (-31.5, 0, 2.5), (-30.7, 0.45, 5.5), GOODS)
    for i, (x, y, z, strong) in enumerate(((-6, 8.2, -9, 90), (6, 8.2, -9, 90), (-6, 8.2, 8, 90), (6, 8.2, 8, 90), (-16, 2.7, 0, 9), (-22, 2.7, 0, 9), (-31, 4.6, 0, 7))):
        add(f"base_lamp_{i}", "moon", (x, y, z), light={"type": "point", "intensity": strong, "range": 22, "color": [0.85, 0.93, 1]})
        add(f"base_glow_{i}", "moon", (x, y + 0.2, z), None, (1.4, 0.08, 0.4), mesh={"source": "cube", "material": GLOW, "casts_shadows": False})
    add("base_probes", "moon", (-13, 4, 0), light_probes={"size": [52, 10, 34], "spacing": 2})


def make_stars():
    """A sky without air, as a small .hdr panorama."""
    picture = np.zeros((512, 1024, 3), np.float32)
    count = 5000
    row = (np.arccos(rng.uniform(-1, 1, count)) / math.pi * 511).astype(int)
    picture[row, rng.integers(0, 1024, count)] = np.minimum(0.35 * (1 - rng.random(count)) ** -0.75, 30)[:, None]
    top = picture.max(-1)
    power = np.where(top > 1e-9, np.floor(np.log2(np.maximum(top, 1e-9))) + 1, 0)
    pixels = np.zeros((512, 1024, 4), np.uint8)
    pixels[..., :3] = np.clip(picture * (256 / 2.0**power)[..., None], 0, 255)
    pixels[..., 3] = np.where(top > 1e-9, power + 128, 0)
    (HERE / "terrain" / "stars.hdr").write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 512 +X 1024\n" + pixels.tobytes())


# --- The way of the camera ------------------------------------------------------------------------------------------------
class Way:
    """One chapter: places with times, and what the camera looks at from when on. The times only matter compared with each
    other, because scripts/film.lua stretches each chapter to the seconds in its table."""

    def __init__(self, name, start=None):
        self.name, self.t, self.keys, self.looks = name, 0.0, [], []
        self.at = None
        if start is not None:
            self.key(start)

    def key(self, p):
        self.at = np.array(p, float)
        self.keys.append((self.t, *self.at))

    def walk(self, points, speed, ground=True, eyes=EYES, round_=2):
        """Along points of (x, z) on the ground, or of (x, y, z), with the corners cut a little."""
        points = [self.at] + [np.array((p[0], 0, p[1]) if len(p) == 2 else p, float) for p in points]
        line = np.array(points)
        for _ in range(round_ if len(line) > 2 else 0):
            q = [line[0]]
            for a, b in zip(line[:-1], line[1:]):
                q += [a + (b - a) * 0.25, a + (b - a) * 0.75]
            line = np.array([*q, line[-1]])
        flat = line.copy()
        if ground:
            flat[:, 1] = 0
        flat = even(flat, 0.8)
        if ground:
            flat[:, 1] = [feet(x, z) + eyes for x, _, z in flat]
        for a, b in zip(flat[:-1], flat[1:]):
            self.t += max(0.02, float(np.linalg.norm(b - a))) / speed
            self.key(b)
        return self

    def hold(self, seconds):
        self.t += seconds
        self.key(self.at)
        return self

    def to(self, seconds, *p):
        self.t += seconds
        self.key(p)
        return self

    def look(self, kind, *more, blend=1.6):
        self.looks.append((self.t, kind, *more, blend))
        return self

    def lua(self):
        end = self.t or 1
        number = lambda v: f'"{v}"' if isinstance(v, str) else f"{v:.10g}"
        keys = ", ".join("{" + ", ".join(number(v) for v in (k[0] / end, *(round(float(c), 3) for c in k[1:]))) + "}" for k in self.keys)
        looks = ", ".join("{" + ", ".join(number(v) for v in (round(k[0] / end, 5), *k[1:])) + "}" for k in self.looks)
        return f"    {{name = \"{self.name}\", natural = {end:.1f},\n     keys = {{{keys}}},\n     looks = {{{looks}}}}}"


WOODS_WAY = [(the_woods.MIDDLE[0] + x, the_woods.MIDDLE[1] + z) for x, z in the_woods.WAY]


def make_way():
    def on_land(x, z, up):
        return float(x), feet(x, z) + up, float(z)

    def turned(origin, yaw, p):
        a = math.radians(yaw)
        return origin[0] + p[0] * math.cos(a) + p[2] * math.sin(a), origin[1] + p[1], origin[2] - p[0] * math.sin(a) + p[2] * math.cos(a)

    heading = lambda a, b: math.degrees(math.atan2(a[0] - b[0], a[1] - b[1]))
    smooth_y = [float(v) for v in height(road[:, 0], road[:, 1])]
    # The car keeps to the right
    way = np.gradient(road, axis=0)
    lane = road + 1.55 * np.stack([-way[:, 1], way[:, 0]], 1) / np.linalg.norm(way, axis=1)[:, None]
    lane_y = [float(v) for v in height(lane[:, 0], lane[:, 1])]
    seat = (-0.4, 1.2, 0.12)
    first, last = heading(lane[START], lane[START + 2]), heading(lane[-6], lane[-4])
    car_first = (lane[START][0], lane_y[START], lane[START][1])
    car_last = (lane[-5][0], lane_y[-5], lane[-5][1])

    spot = lambda x, y, z: (the_woods.MIDDLE[0] + x, woods.level + y, the_woods.MIDDLE[1] + z)
    way = WOODS_WAY
    walk = Way("The woods", on_land(*way[0], EYES))
    walk.look("ahead").hold(1.5).walk(way[1:3], 1.05)
    walk.look("at", *spot(-0.7, 2.75, -5.0), blend=1.8).walk(way[3:4], 0.95).hold(2.2)  # The hollow trunk
    walk.look("at", *spot(-0.9, 1.75, -1.6), blend=2.2).walk(way[4:6], 0.9).hold(3.2)  # The fall
    walk.look("at", *spot(3.3, 1.15, 1.35), blend=2.0).walk(way[6:7], 1.0).hold(1.2)  # The fire
    walk.look("ahead", blend=1.8).walk(way[7:10], 1.05)
    walk.look("at", *spot(0.35, 1.0, -0.6), blend=1.6).hold(1.6).look("at", *spot(2.2, 0.7, 8.5), blend=2.4).walk(way[10:13], 1.05)
    walk.look("ahead", blend=2.2).walk(way[13:16], 1.35)
    walk.look("at", *(np.array(car_first) + (0, 0.9, 0)), blend=3.0).walk(way[16:], 1.4)

    by_door = turned(car_first, first, (-1.9, 0, 0.1))
    car = Way("Into the car", walk.at)
    car.look("at", *(np.array(car_first) + (0, 0.9, 0))).walk([(by_door[0], by_door[2])], 1.4).hold(1.4)
    car.to(1.8, *turned(car_first, first, (-0.75, 1.3, 0.12))).to(1.0, *turned(car_first, first, seat)).look("turn", first, -3, blend=1.5)
    car.hold(2.5)

    drive = Way("The drive", turned(car_first, first, seat))
    drive.look("drive").hold(1)
    drive.key(turned(car_last, last, seat))

    out = turned(car_last, last, (-1.9, 0, 0.1))
    park = Way("Out of the car", turned(car_last, last, seat))
    park.look("turn", last, -2).hold(1.2).look("at", 770, LEVEL + 1, -40).to(1.0, *turned(car_last, last, (-0.8, 1.35, 0.12)))
    park.to(1.3, *on_land(out[0], out[2], EYES)).hold(0.8)

    top = LEVEL + 1.0 + EYES
    lake = Way("Into the lake", park.at)
    lake.look("at", 800, LEVEL + 1, -40).walk([(728, -41), (742, -40)], 3.2).walk([(746, top, -40), (JETTY_END - 0.6, top, -40)], 5.5, ground=False)
    lake.look("ahead", blend=0.5)
    for i in range(1, 11):  # The jump
        t = i * 0.1
        lake.to(0.1, JETTY_END - 0.6 + 5.2 * t, top + 2.2 * t - 4.9 * t * t, -40)
    lake.to(0.45, 772.0, LEVEL - 2.4, -40).to(1.2, 773.5, LEVEL - 3.2, -40.2)

    swim = Way("Under water", lake.at)
    swim.look("ahead")
    under = lambda x, z, up: (x, max(float(height(x, z)) + up, LEVEL - 9), z)
    swim.walk([(779, LEVEL - 4.6, -42.0), under(786, -41, 2.0)], 1.7, ground=False)
    swim.look("at", 796, LEVEL - 6, -36).walk([under(791, -39.5, 1.9), under(797, -40.5, 2.1)], 1.5, ground=False)
    swim.look("ahead").walk([under(806, -42.5, 2.6), under(815, -42, 2.2)], 1.7, ground=False)
    swim.look("at", 818, LEVEL - 2, -36).walk([under(821, -40, 2.4)], 1.5, ground=False)
    swim.look("turn", -90, 42, blend=2.5).walk([(829, LEVEL - 4.0, -40), (835, LEVEL - 1.2, -40)], 1.7, ground=False)

    door = house_to_world(6.05, -1.0, plan.DECK + EYES)
    shore = Way("To the house", swim.at)
    shore.look("at", *house_to_world(5, 0, 3.4), blend=1.8).to(1.3, 837.5, LEVEL + 0.25, -40).to(2.2, 842.5, LEVEL + 0.45, -40)
    shore.walk([(847, LEVEL + 1.3, -40), (849.5, float(height(849.5, -40)) + EYES, -40)], 1.5, ground=False).hold(1.0)
    shore.walk([(856, -41.5), (868, -41), (880.5, door[2])], 1.7)
    shore.to(1.9, *door)

    inside = Way("The house", shore.at)
    go = lambda points, speed=1.25: inside.walk([house_to_world(x, y, z + EYES) for x, y, z in points], speed, ground=False, round_=1)
    inside.look("at", *house_to_world(6.3, 4.0, 1.3)).hold(0.6)
    go([(6.05, 0.5, 0), (6.1, 1.9, 0), (5.3, 2.97, 0)]).look("at", *house_to_world(2.4, 4.0, 0.9))
    go([(4.2, 2.97, 0), (3.2, 2.5, 0)]).hold(2.0).look("at", *house_to_world(3.95, 6.5, 1.2))
    go([(3.7, 3.3, 0), (3.95, 4.1, 0), (3.97, 5.3, 0)]).look("at", *house_to_world(2.0, 7.0, 0.8))
    go([(3.8, 6.2, 0), (4.0, 6.95, 0)]).look("at", *house_to_world(8.0, 6.9, 1.0)).hold(0.8)
    go([(4.75, 7.02, 0), (5.6, 7.0, 0)]).look("ahead")
    go([(5.87, 5.9, 0), (5.87, 4.2, 0), (6.3, 2.3, 0), (6.7, 0.8, 0), (7.25, 0.66, 0)])
    go([(8.3, 0.66, 0.572), (8.35, 1.1, 0.62), (8.35, 3.74, 2.86), (8.3, 4.15, 2.86), (7.4, 4.15, 2.86)], 1.15)
    inside.look("at", *house_to_world(7.9, 7.4, 6.6), blend=2.2)
    go([(6.65, 4.15, 2.86), (6.62, 5.3, 2.86), (6.7, 6.3, 2.86)]).hold(2.4)
    inside.look("at", PAD[0], PAD[1] + 2, PAD[2], blend=1.4)  # The ship, through the window to the back
    go([(6.4, 7.5, 2.86)]).hold(2.4).look("ahead")
    go([(6.65, 6.0, 2.86), (6.62, 4.15, 2.86), (8.3, 4.15, 2.86), (8.35, 3.74, 2.86), (8.35, 1.1, 0.62), (8.3, 0.66, 0.572), (7.25, 0.66, 0)], 1.9)
    go([(6.5, 1.2, 0), (5.95, 3.0, 0), (5.87, 4.2, 0), (5.87, 5.6, 0), (5.53, 7.2, 0), (5.53, 8.4, 0)], 1.8)
    go([(5.53, 9.0, plan.PATIO), (5.53, 10.0, plan.PATIO)], 1.5)

    inside_ship = lambda p: turned(PAD, 0, p)
    board = Way("The ship", inside.at)
    board.look("at", PAD[0], PAD[1] + 2, PAD[2]).hold(1.5).walk([(903, -41.5), (911.5, PAD[2] + 0.7)], 2.1).look("ahead", blend=1.0)
    board.to(0.6, *inside_ship((-4.6, EYES, 0.7))).to(1.8, *inside_ship((-2.0, 1.1 + EYES, 0.7))).to(1.3, *inside_ship((-0.7, 1.1 + EYES, 0.3)))
    ship_seat = (0, 2.45, -1.45)
    board.look("turn", 0, -4, blend=1.6).to(1.6, *inside_ship((0.0, 1.1 + EYES, -0.75))).to(1.0, *inside_ship(ship_seat)).hold(2.5)

    fly = Way("Back over the forest", board.at)
    x, y, z = board.at
    fly.hold(0.5).to(3.0, x, y + 16, z).look("at", *house_to_world(4.5, 4.3, 4), blend=3.0).to(3.0, x - 4, y + 42, z - 6)
    fly.look("at", 640, 62, -70, blend=3.0).to(4.5, 850, LEVEL + 72, -52)
    times = ((0.80, 0.44, 84, 5.2), (0.60, 0.24, 88, 5.0), (0.40, 0.06, 92, 5.0), (0.20, None, 98, 5.0), (0.03, None, 112, 4.6))
    for here, there, up, seconds in times:
        i = START + int(here * (len(road) - 1 - START))
        px, pz = road[max(0, i - 25):i + 25].mean(0)
        fly.to(seconds, px, smooth_y[i] + up, pz + 10)
        if there is not None:
            j = START + int(there * (len(road) - 1 - START))
            fly.look("at", road[j][0], smooth_y[j], road[j][1], blend=3.5)
        elif here > 0.1:
            fly.look("at", -1500, smooth_y[START] + 60, 260, blend=4.0)
    fly.look("fly", blend=4.0).to(3.6, -1130, 330, 120)

    rise = Way("Up into space", fly.at)
    rise.look("turn", 90, 14, blend=4.0)
    for seconds, px, py, pz in ((3.0, -1750, 1000, 60), (3.5, -2700, 4200, 0), (3.5, -4200, 16000, -20), (3.5, -6500, 62000, -30), (3.5, -9000, 200000, -20), (3.0, -11500, 360000, 0)):
        if py == 16000:
            rise.look("turn", 90, -14, blend=5.0)
        rise.to(seconds, px, py, pz)

    station = Way("The space station", rise.at)
    sx, sy, sz = STATION_X, STATION_Y, -41
    station.look("at", sx, sy, sz, blend=4)
    for seconds, far, up, side in ((1.8, 5200, 1200, 6), (1.6, 2100, 300, 14), (1.6, 800, 90, 26), (1.8, 330, 40, 36), (2.4, 150, 20, 40), (5.5, 62, 9, 39), (6.0, 8, 3, 32), (6.0, -45, 6, 36), (4.0, -110, 14, 46)):
        station.to(seconds, sx + far, sy + up, sz + side)
    station.look("turn", 10, 60, blend=5.0).to(3.0, sx - 170, sy + 60, sz + 40)

    away = Way("To the moon", station.at)
    away.look("turn", 0, 96, blend=3.5)
    for seconds, py in ((1.5, 401500), (1.5, 2.5e6), (1.8, 1.6e7), (1.6, 4.5e7), (1.6, 9e7), (1.4, 1.3e8)):
        share = min(1, max(0, (py - 401500) / 2e7))
        away.to(seconds, station.at[0] * (1 - share), py, station.at[2] * (1 - share))

    down = Way("Down to the base", (0, MOON_AWAY - 1.3e8, 3500))
    down.look("turn", 0, -84)
    for seconds, py, pz in ((1.6, 4e7, 3500), (2.0, 3.5e6, 3500), (2.4, 2e5, 3600), (2.4, 14000, 3300), (2.6, 1100, 2100), (3.0, 130, 900), (3.2, 22, 260), (3.2, 4.2, 70), (3.0, 3.1, 22), (2.6, ship_seat[1] + 0.35, 2), (1.6, ship_seat[1], ship_seat[2])):
        if py == 2e5:
            down.look("turn", 0, -48, blend=3.5)
        if py == 1100:
            down.look("turn", 0, -14, blend=4.0)
        if py == 22:
            down.look("turn", 0, -2, blend=3.0)
        down.to(seconds, 0, py, pz)
    down.hold(1.0)

    base = Way("The moon base", down.at)
    base.look("turn", 0, -3).hold(1.2).look("ahead", blend=1.4).to(1.2, 0.0, 1.1 + EYES, -0.75).to(1.3, -0.7, 1.1 + EYES, 0.3).to(1.3, -2.0, 1.1 + EYES, 0.7).to(1.9, -4.6, EYES, 0.7)
    base.walk([(-8, EYES, 0.3), (-12, EYES, 0), (-26, EYES, 0)], 1.55, ground=False)
    base.look("at", -0.9 * MOON_AWAY, 0.40 * MOON_AWAY, 0, blend=4.0).walk([(-31, EYES, 0), (-35.4, EYES, 0)], 1.15, ground=False).hold(9)

    chapters = [walk, car, drive, park, lake, swim, shore, inside, board, fly, rise, station, away, down, base]
    along = ", ".join(f"{{{x:.2f}, {y:.2f}, {z:.2f}}}" for (x, z), y in zip(lane[START:-4], lane_y[START:-4]))
    (HERE / "scripts" / "route.lua").write_text(
        "-- Written by tools/make_world.py. Where the camera goes in each chapter, with times from 0 to 1, and what it looks at.\n"
        "function start()\n    shared.chapters = {\n" + ",\n".join(c.lua() for c in chapters) + "}\n"
        f"    shared.road = {{{along}}}\n"
        f"    shared.pad, shared.seat = {{{PAD[0]}, {PAD[1]}, {PAD[2]}}}, {{{', '.join(map(str, seat))}}}\n"
        f"    shared.ship_seat = {{{', '.join(map(str, ship_seat))}}}\n"
        f"    shared.level, shared.moon_away, shared.moon_radius = {LEVEL}, {MOON_AWAY}, {MOON_RADIUS}\nend\n")
    for c in chapters:
        print(f"{c.name:24}{c.t:6.1f} s")
    print(f"{'':24}{sum(c.t for c in chapters):6.1f} s without the drive, if nothing is stretched")


def main():
    for source in sorted((HERE / "meshes").glob("*.sculta")):
        subprocess.run([sys.argv[1], "eval", "--strict", "--scene", "--out", source.with_suffix(".glb"), source], check=True, capture_output=True)
    stays, comes = woods.entities()
    write("zones/woods.prefab.json", comes)
    make_land()
    things.update(stays)
    make_lake()
    make_house()
    make_vehicles()
    make_space()
    make_stars()
    make_way()
    words = lambda anchor, y, size: {"ui": {"anchor": anchor, "y": y}, "text": {"value": "", "size": size, "shadow": 0.8, "align": "center"}}
    scene = {
        "route": {"script": {"source": "scripts/route.lua"}},
        "camera": {"transform": {"position": [0, 100, 0]}, "camera": {"fov": 62, "near": 0.05, "far": 1_000_000_000, "bloom": 0.05},
                   "auto_exposure": {"strength": 0.75, "min": -3, "max": 4, "to_dark": 2.5, "to_bright": 1},
                   "film": {"look": "film", "contrast": 1.05, "saturation": 0.96, "vignette": 0.22, "grain": 0.012}, "audio_listener": {}, "script": {"source": "scripts/film.lua"}},
        # A narrow beam, and a faint ring of light around it that casts no shadows
        "torch": {"transform": {}, "light": {"type": "spot", "color": [1, 0.93, 0.80], "intensity": 0, "range": 24, "inner_angle": 4, "outer_angle": 21, "radius": 0.02}},
        "torch_spill": {"parent": "torch", "light": {"type": "spot", "color": [1, 0.93, 0.80], "intensity": 0, "range": 14, "inner_angle": 10, "outer_angle": 52, "shadows": False}},
        "fog": {"transform": {"position": [0, round(woods.level, 2), 0]}, "fog": {"density": 0.03, "falloff": 0.16, "shafts": 0.35}},
        "sky": {"transform": {}, "atmosphere": {"time": 2.5, "clouds": 0.3, "haze": 0.9, "moonlight": 4, "shadow_distance": 160, "air_before_land": 1}},
        "title": words("bottom", -60, 34), "clock": words("bottom", -28, 20), "keys": words("top", 24, 20), **things}
    write("scenes/main.scene.json", {"entities": scene})
    write("project.json", {"name": "Odyssey", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "render_scale": 0.85, "actions": {
        "pause": ["space", "pad1_start"], "next": ["right", "pad1_right"], "back": ["left", "pad1_left"], "faster": ["up", "pad1_up"], "slower": ["down", "pad1_down"], "words": ["h"], "again": ["r"], "quit": ["escape"]}})


if __name__ == "__main__":
    main()
