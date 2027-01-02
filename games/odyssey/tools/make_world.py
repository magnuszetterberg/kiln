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
import drive as the_drive  # noqa: E402
import moon_base as the_base  # noqa: E402
import ship as the_ship  # noqa: E402
import lake as the_lake  # noqa: E402
import old_house as the_house  # noqa: E402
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
MOON_SITE = (12.0, 62.0)  # at the edge of the Sea of Crises, from where the Earth stands low in the west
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
fine = even(road, 0.5)  # with more places, for the height of the land below it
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
    far, which = near(fine, -WIDE / 2, WIDE / 2, POINTS, 75)
    land = wild + (np.interp(np.linspace(0, 1, len(fine)), np.linspace(0, 1, len(road)), level)[which] - wild) * (1 - smooth(5.5, 62, far))
    # The woods at the start lie on a slope above the road
    woods = the_woods.Woods(level[START] - 0.55)
    land = woods.shape(x, z, land, far)
    # The lake in its hollow, and level ground for the house and the ship
    r = np.hypot((x - LAKE[0]) / LAKE_SIZE[0], (z - LAKE[1]) / LAKE_SIZE[1])
    # Both lie in a wide valley. Its slopes are soft, or they would look like the walls of a pit
    ragged = 0.35 * noise(x, z, 60, 31) + 0.15 * noise(x, z, 23, 32)
    land += (LEVEL + 2.0 - land) * (1 - smooth(1.25, 3.3, r + ragged * smooth(1.25, 1.9, r))) * smooth(7, 22, far)
    yard = np.maximum(abs(x - 903) / 34, abs(z + 41) / 30)
    beyond = np.hypot(np.maximum(abs(x - 903) - 34, 0), np.maximum(abs(z + 41) - 30, 0))
    land += (LEVEL + 2.4 - land) * (1 - smooth(0, 125, beyond + 40 * ragged * smooth(4, 30, beyond))) * smooth(1.05, 1.3, r) * smooth(7, 22, far)
    land += np.where(r < 1.25, (LEVEL - 9.5 * (1 - np.minimum(r, 1) ** 2.2) + 2.0 * smooth(1.0, 1.25, r)) - land, 0)
    land += the_lake.ground(x, z, r, noise)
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


def visit_way():
    """The way of the visitors, every 0.2 meters, from the middle of the woods, with the height of the ground."""
    way = np.array(the_woods.VISIT)
    # Corners get round, so that nobody turns on the spot
    for _ in range(3):
        way = np.concatenate([way[:1], np.stack([way[:-1] * 0.75 + way[1:] * 0.25, way[:-1] * 0.25 + way[1:] * 0.75], 1).reshape(-1, 2), way[-1:]])
    far = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(way, axis=0).T))])
    x, z = (np.interp(np.arange(0, far[-1], 0.2), far, way[:, k]) for k in (0, 1))
    return ", ".join(f"{{{a:.3f}, {feet(a + the_woods.MIDDLE[0], b + the_woods.MIDDLE[1]) - woods.level:.3f}, {b:.3f}}}" for a, b in zip(x, z))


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


def terrain(name, heights, wide, tall, color, look={}, **more):
    png(f"terrain/{name}.png", np.round(np.clip(heights / tall, 0, 1) * 65535))
    write(f"terrain/{name}.terrain.json", {"heights": f"terrain/{name}.png", "size": [wide, tall, wide]})
    picture = color if isinstance(color, str) else f"terrain/{name}_color.png"
    if picture is not color:
        png(picture, srgb(color))
    return {"source": f"terrain/{name}.terrain.json", "material": material(name, (1, 1, 1), 0.95, base_color_texture=picture, **look), **more}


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


# --- The land -----------------------------------------------------------------------------------------------------------
FAR_TREES = []  # where they end in the mountains, as a height in that mesh. scripts/film.lua needs it too


def make_land():
    png("terrain/land.png", np.round(np.clip(land / TALL, 0, 1) * 65535))
    write("terrain/land.terrain.json", {"heights": "terrain/land.png", "size": [WIDE, TALL, WIDE]})
    add("land", "earth", mesh={"source": "terrain/land.terrain.json", "material": "materials/land.material.json"}, collider={"shape": "mesh"})
    # Trees stand close together where the film goes through the woods, and wider apart where it only flies over them
    spread = []
    for count, x0, x1, z0, z1 in ((95000, -1480, 1480, -1480, 1480), (330, -985, -785, 75, 290)):
        spread.append(np.stack([rng.uniform(x0, x1, count), rng.uniform(z0, z1, count)], 1))
    # The slopes around the lake and the house, which one sees for a long time
    own = np.random.default_rng(41)
    around = np.stack([own.uniform(690, 1090, 7000), own.uniform(-250, 170, 7000)], 1)
    spread.append(around[own.random(7000) < 1 - smooth(140, 210, np.hypot(around[:, 0] - 870, around[:, 1] + 41))])
    places = np.concatenate(spread)
    for way, free in ((road[::2], 8.5), (np.array(WOODS_WAY), 2.2)):
        places = places[np.min([np.hypot(places[:, 0] - x, places[:, 1] - z) for x, z in way], 0) > free]
    r = np.hypot((places[:, 0] - LAKE[0]) / LAKE_SIZE[0], (places[:, 1] - LAKE[1]) / LAKE_SIZE[1])
    yard = np.maximum(abs(places[:, 0] - 903) / 34, abs(places[:, 1] + 41) / 24)
    path = (abs(places[:, 1] + 41) < 9) & (places[:, 0] > 700) & (places[:, 0] < 900)
    places = places[(r > 1.14) & (yard > 1) & ~path & ((noise(places[:, 0], places[:, 1], 110, 12) > -0.62) | (r < 5))]  # no clearings around the lake
    places = places[~woods.inside(places[:, 0], places[:, 1], -1.0)]
    places = places[~the_woods.hides_moon(places[:, 0] - the_woods.MIDDLE[0], places[:, 1] - the_woods.MIDDLE[1], 21)]
    the_drive.make_ground(sys.modules[__name__], np.concatenate([places, np.array([(t[1], t[3]) for t in woods.trees])]))
    the_drive.make_road(sys.modules[__name__], sys.argv[1])

    # What lies around it, for the view from high up. It bends as the Earth does
    edge = float(np.median(np.concatenate([land[0], land[-1], land[:, 0], land[:, -1]])))
    for name, wide, count, sunk in (("country", 90e3, 1025, 90), ("region", 800e3, 513, 260), ("continent", 5000e3, 1025, 1500)):
        at = np.linspace(-wide / 2, wide / 2, count)
        x, z = np.meshgrid(at, at)
        r = np.minimum(np.hypot(x, z), 4000e3)
        drop = EARTH_RADIUS - np.sqrt(EARTH_RADIUS**2 - r**2)
        hole = sunk * (1 - smooth(1300, 1900, np.maximum(abs(x), abs(z)))) if name == "country" else sunk
        up = edge - drop - hole
        look = {"shader": "shaders/earth.glsl"}
        if name == "country":
            # As high as the trees at the edge of the real forest, with hills, and with mountains in the west, where the ship
            # flies to. In the east, they would hide the sunrise
            up += smooth(1300, 2600, np.maximum(abs(x), abs(z))) * (11 + 22 * noise(x, z, 3800, 21) + 8 * noise(x, z, 1100, 22))
            ridge = 1 - abs(noise(x, z, 9000, 23)) * 1.1 - abs(noise(x, z, 2600, 24)) * 0.35 - abs(noise(x, z, 800, 25)) * 0.12
            r_ = np.hypot(x, z)
            up += 2100 * np.clip(ridge, 0, 1) ** 2.2 * smooth(9e3, 2.2e4, r_) * (1 - smooth(3.3e4, 4.3e4, r_)) * smooth(0.25, 0.75, -x / np.maximum(r_, 1))
        low = float(up.min())
        if name == "country":
            FAR_TREES.append(round(edge + 620 - low, 1))
            look = {"shader": "shaders/far_land.glsl", "parameters": {"trees": FAR_TREES[0]}}
        mesh = terrain(name, up - low, wide, float(up.max() - low), f"textures/earth_{name}.jpg", look, casts_shadows=False)
        add(name, "earth", (0, low, 0), mesh=mesh)

    # Painted woods above the edge of the real ones, which one sees from the moon
    add("woods_from_above", "earth", (0, 30, 0), None, (1.05, 1, 1.05), mesh={"source": "terrain/land.terrain.json", "material": material("woods_from_above", (1, 1, 1), 0.95, base_color_texture="textures/earth_country.jpg", shader="shaders/far_land.glsl", transparency="cutout"), "casts_shadows": False, "visible": False})
    the_drive.make_trees(sys.modules[__name__], places, woods.trees)

    # Posts show the speed
    posts = []
    for i in range(4, len(road) - 2, 6):
        x, z = road[i]
        dx, dz = road[i + 1] - road[i - 1]
        turn = math.degrees(math.atan2(-dx, -dz))
        for side in (-4.3, 4.3):
            px, pz = x - dz / math.hypot(dx, dz) * side, z + dx / math.hypot(dx, dz) * side
            posts.append([round(float(v), 2) for v in (px, height(px, pz), pz, turn)])
    write("terrain/posts.copies.json", {"copies": posts})
    add("posts", "earth", mesh={"source": "meshes/post.glb", "copies": "terrain/posts.copies.json"})


# --- The lake -----------------------------------------------------------------------------------------------------------
JETTY_END = 766.0
# Where the camera swims, so that nothing grows there
SWIM = [(768, -40), (773.5, -40.2), (779, -42), (786, -41), (791, -39.5), (797, -40.5), (806, -42.5), (815, -42), (821, -40), (829, -40), (835, -40), (847, -40)]


def make_lake():
    add("lake", "earth", (LAKE[0], LEVEL, LAKE[1]), water={"width": 2.5 * LAKE_SIZE[0], "length": 2.5 * LAKE_SIZE[1], "wind": 3, "clarity": 19, "color": [0.027, 0.039, 0.026]})
    the_lake.Lake(sys.modules[__name__]).make(even(np.array(SWIM, float), 0.5))


# --- The house ----------------------------------------------------------------------------------------------------------
def house_to_world(x, y, z=0.0):
    """From the floor plan, where Y is toward the back, to the world. The front door faces the lake in the west."""
    return HOUSE[0] + y, HOUSE[1] + z, HOUSE[2] + x


def make_house():
    add("house", "earth", HOUSE, [0, -90, 0])
    the_house.OldHouse(sys.modules[__name__], plan, house_to_world).make(height)


# --- Car and ship, which scripts/film.lua moves ---------------------------------------------------------------------------
def make_vehicles():
    the_drive.make_car(sys.modules[__name__])

    the_ship.make_ship(sys.modules[__name__])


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
    add("station_all", "station", mesh={"source": "meshes/station.glb"})

    # Three squares inside each other and the ball below them. All take their color from the same map, and each ends at the
    # height of the next, so that nobody sees an edge
    place = {"latitude": MOON_SITE[0], "longitude": MOON_SITE[1]}
    below = lambda r: 60 + MOON_RADIUS - np.sqrt(MOON_RADIUS**2 - r**2)
    for name, wide, count, seed, hole in (("moon_land", 9000.0, 2049, 21, 0), ("moon_middle", 90e3, 2049, 23, 3600), ("moon_far", 800e3, 1025, 22, 36e3)):
        at = np.linspace(-wide / 2, wide / 2, count)
        x, z = np.meshgrid(at, at)
        edge, r = np.maximum(abs(x), abs(z)), np.hypot(x, z)
        ground = wide / 400 * noise(x, z, wide / 12, seed) + wide / 2500 * noise(x, z, wide / 60, seed + 1)
        dice = np.random.default_rng(seed)
        for _ in range({"moon_land": 900, "moon_middle": 1500, "moon_far": 9000}[name]):
            radius = wide * (0.0014 if name == "moon_far" else 0.0022) * (1 - dice.random()) ** -0.62
            if radius < wide / 9:
                crater(ground, wide, *dice.uniform(-wide / 2, wide / 2, 2), radius, radius * min(0.22, 0.22 * (4000 / radius) ** 0.45))
        ground *= 1 - smooth(wide * 0.36, wide * 0.5, edge)
        # Never so deep that what lies below shows. The large craters of the real moon have flat floors too
        floor = {"moon_land": 240, "moon_middle": 850, "moon_far": 1000}[name]
        ground = np.where(ground < -0.6 * floor, -floor + 0.4 * floor * np.exp((ground + 0.6 * floor) / (0.4 * floor)), ground)
        if name == "moon_land":
            flat = 1 - smooth(70, 420, np.hypot(x, np.maximum(0, abs(z - 90) - 120)))
            ground = (ground * (1 - flat) - 0.15 * flat) - (below(r) + 2) * smooth(wide * 0.30, wide * 0.5, edge)
        else:
            ground = ground * smooth(hole, hole * 2, edge) - below(r) - (320 if name == "moon_middle" else 1080) * (1 - smooth(hole, hole * 1.15, edge))
            if name == "moon_middle":
                ground -= 250 * smooth(wide * 0.47, wide * 0.5, edge)
        low = float(ground.min())
        look = {"shader": "shaders/moon.glsl", "parameters": place | ({"clean": 45, "photo": 1} if name == "moon_land" else {})}
        if name == "moon_land":
            look |= {"normal_texture": "textures/moon_dust_normal.jpg", "metallic_roughness_texture": "textures/moon_dust_light.jpg", "tiling": round(wide / 3.1)}
            the_base.make_ground(sys.modules[__name__], ground, wide)
        add(name, "moon", (0, low, 0), mesh=terrain(name, ground - low, wide, float(ground.max() - low), "textures/moon_map.jpg", look, **({} if name == "moon_land" else {"casts_shadows": False})))
    ball = lambda name, picture, **more: {"source": "meshes/globe.glb", "material": material(name, (1, 1, 1), 1, base_color_texture=f"textures/{picture}.jpg", **more), "casts_shadows": False}
    # scripts/film.lua turns it: seen from the Earth, it shows the side that everybody knows
    add("moon_ball", None, (0, MOON_AWAY, 0), [180, 0, 0], [MOON_RADIUS] * 3, mesh=ball("moon_ball", "moon_map", shader="shaders/moon.glsl", parameters={"globe": 1}))
    add("earth_ball", "moon", (-0.9 * MOON_AWAY, 0.40 * MOON_AWAY, 0), [0, 0, -114], [EARTH_RADIUS] * 3,
        mesh=ball("earth_ball", "earth_globe", shader="shaders/earth.glsl", parameters={"globe": 1, "latitude": 46, "longitude": 4, "clouds_": 0.5}) | {"parameters": {"globe": 1, "latitude": 46, "longitude": 4, "clouds_": 0.5, "towns": 2.5}})  # with the same day as in the telescope
    # The same where the film is, for the last look through the telescope. A bit lower than the land
    add("earth_below", None, (0, -EARTH_RADIUS - 5000, 0), None, [EARTH_RADIUS] * 3, mesh={"visible": False, "source": "meshes/globe.glb", "material": "materials/earth_ball.material.json", "casts_shadows": False})
    material("eyepiece_moon", (1, 1, 1), 1, base_color_texture="textures/moon_map.jpg", shader="shaders/eyepiece.glsl", transparency="cutout")
    # Around everything, for the time when there is no air
    write("materials/star_ball.material.json", {"base_color": [0, 0, 0], "roughness": 1, "shader": "shaders/stars.glsl", "double_sided": True, "transparency": "fade"})
    add("star_ball", None, scale=[9e8] * 3, mesh={"visible": False, "source": "meshes/globe.glb", "material": "materials/star_ball.material.json", "casts_shadows": False})
    add("moon_sun", "moon", (0, 0, 0), [-24, 60, 0], light={"type": "directional", "intensity": 0, "shadow_distance": 220})

    the_base.make_base(sys.modules[__name__])


def make_black():
    """The sky of a place without air gives no light. Its stars are in shaders/stars.glsl."""
    (HERE / "terrain" / "black.hdr").write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 16\n" + bytes(8 * 16 * 4))


# --- The way of the camera ------------------------------------------------------------------------------------------------
class Way:
    """One chapter: places with times, and what the camera looks at from when on. The times only matter compared with each
    other, because scripts/film.lua stretches each chapter to the seconds in its table."""

    def __init__(self, name, start=None):
        self.name, self.t, self.keys, self.looks = name, 0.0, [], []
        self.at, self.marks = None, {}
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

    def mark(self, name):
        """Something happens here, which a script waits for."""
        self.marks[name] = self.t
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


WOODS_WAY, ARRIVE = ([(the_woods.MIDDLE[0] + x, the_woods.MIDDLE[1] + z) for x, z in way] for way in (the_woods.WAY, the_woods.ARRIVE))


def eye_at(pivot, yaw, pitch):
    """Where the eye is at a telescope that turns at this place, a place just behind that, and the direction that it looks to."""
    a, b = math.radians(yaw), math.radians(pitch)
    way = np.array((-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b)))
    # So close that the glass, 34 mm in radius, is as large as the view through it, which is 0.467 of the height of the picture
    far = 0.640 + 0.034 / (0.467 * 2 * math.tan(math.radians(31)))
    return [np.array(pivot) - d * way for d in (far, far + 0.20)] + [way]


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
    lane_y = [float(v) for v in road_level + the_drive.crown(1.55)]
    seat = the_drive.SEAT
    first, last = heading(lane[START], lane[START + 2]), heading(lane[-6], lane[-4])
    car_first = (lane[START][0], lane_y[START], lane[START][1])
    car_last = (lane[-5][0], lane_y[-5], lane[-5][1])

    spot = lambda x, y, z: (the_woods.MIDDLE[0] + x, woods.level + y, the_woods.MIDDLE[1] + z)
    # Up to the cabin, a look at the moon, and then one through the telescope. The view through it is in scripts/film.lua
    look = Way("The telescope", on_land(*ARRIVE[0], EYES))
    eye, behind, to_moon = eye_at(woods.telescope, *the_woods.MOON)
    look.look("at", *spot(-6.6, 5.3, -13.2)).hold(1.2).walk(ARRIVE[1:4], 1.0)
    look.look("turn", the_woods.MOON[0], the_woods.MOON[1] - 9, blend=1.8).hold(2.3).look("turn", *the_woods.MOON, blend=1.1).to(1.3, *behind).to(0.9, *eye)
    look.mark("moon_on").hold(20).mark("moon_off").to(0.8, *behind).look("turn", the_woods.MOON[0] - 20, 12, blend=1.4).to(1.3, *on_land(*ARRIVE[3], EYES))

    way = WOODS_WAY
    walk = Way("The woods", look.at)
    walk.look("ahead").walk([*ARRIVE[4:], *way[1:3]], 1.1)
    walk.look("at", *spot(-0.7, 2.75, -5.0), blend=1.8).walk(way[3:4], 0.95).hold(2.2)  # The hollow trunk
    walk.look("at", *spot(-0.15, 1.35, -2.4), blend=2.2).walk(way[4:6], 0.9).hold(2.6)  # The fall
    walk.look("at", *spot(3.3, 1.15, 1.35), blend=2.0).walk(way[6:7], 1.0).hold(3.6)  # The fire, which is behind the camera
    walk.look("ahead", blend=1.8).walk(way[7:10], 1.05)
    walk.look("at", *spot(0.35, 1.0, -0.6), blend=1.6).hold(1.8).look("at", *spot(2.2, 0.7, 8.5), blend=2.4).walk(way[10:13], 1.05)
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
    shore.walk([(856, -41.0), (867, door[2]), (878.5, door[2])], 1.7)  # through the gate
    shore.look("at", *house_to_world(6.15, 4.5, 1.55), blend=2.6).to(2.1, *door)

    inside = Way("The house", shore.at)
    go = lambda points, speed=1.25: inside.walk([house_to_world(x, y, z + EYES) for x, y, z in points], speed, ground=False, round_=1)
    inside.look("at", *house_to_world(6.15, 4.5, 1.5)).hold(0.6)
    go([(6.05, 0.5, 0), (6.1, 1.9, 0), (5.3, 2.97, 0)]).mark("slam").look("at", *house_to_world(2.4, 4.0, 0.9))
    go([(4.2, 2.97, 0), (3.2, 2.5, 0)]).mark("music").hold(2.0).look("at", *house_to_world(3.95, 6.5, 1.2))
    go([(3.7, 3.3, 0), (3.95, 4.1, 0), (3.97, 5.3, 0)]).look("at", *house_to_world(2.0, 7.0, 0.8))
    go([(3.8, 6.2, 0)]).mark("chair")
    go([(4.0, 6.95, 0)]).hold(0.8).look("at", *house_to_world(8.0, 6.9, 1.0)).hold(0.6)
    go([(4.75, 7.02, 0), (5.6, 7.0, 0)]).look("ahead")
    go([(5.87, 5.9, 0), (5.87, 4.2, 0)]).mark("above")
    go([(6.3, 2.3, 0), (6.7, 0.8, 0), (7.25, 0.66, 0)])
    go([(8.3, 0.66, 0.572), (8.35, 1.1, 0.62), (8.35, 3.74, 2.86)], 1.15)
    # Along the corridor, where somebody stands
    inside.look("at", *house_to_world(1.0, 4.15, plan.UPPER + 1.45), blend=1.3)
    go([(8.3, 4.15, 2.86), (7.9, 4.15, 2.86)], 1.0).mark("ghost").hold(0.5)
    go([(7.2, 4.15, 2.86)], 0.9)
    inside.look("at", *house_to_world(7.9, 7.4, 6.6), blend=2.2)
    go([(6.65, 4.15, 2.86), (6.62, 5.3, 2.86), (6.7, 6.3, 2.86)]).hold(1.8)
    inside.look("at", PAD[0], PAD[1] + 2, PAD[2], blend=1.4)  # The ship, through the window to the back
    go([(6.4, 7.5, 2.86)]).hold(2.2).look("ahead")
    go([(6.65, 6.0, 2.86), (6.62, 4.15, 2.86), (8.3, 4.15, 2.86), (8.35, 3.74, 2.86), (8.35, 1.1, 0.62), (8.3, 0.66, 0.572), (7.25, 0.66, 0)], 1.9)
    go([(6.5, 1.2, 0), (5.95, 3.0, 0)], 1.8).mark("back")
    go([(5.87, 4.2, 0), (5.87, 5.6, 0), (5.53, 7.2, 0), (5.53, 8.4, 0)], 1.8).mark("out")
    go([(5.53, 9.0, plan.PATIO), (5.53, 10.0, plan.PATIO)], 1.5)

    inside_ship = lambda p: turned(PAD, 0, p)
    board = Way("The ship", inside.at)
    board.look("at", PAD[0], PAD[1] + 2, PAD[2]).hold(1.5).walk([(903, -41.5), (911.5, PAD[2] + 0.7)], 2.1).look("ahead", blend=1.0)
    board.to(0.6, *inside_ship((-4.6, EYES, 0.7))).to(1.8, *inside_ship((-2.0, 1.1 + EYES, 0.7))).to(1.3, *inside_ship((-0.7, 1.1 + EYES, 0.3)))
    ship_seat = (0, 2.45, -1.45)
    board.look("turn", 0, -4, blend=1.6).to(1.6, *inside_ship((0.0, 1.1 + EYES, -0.75))).to(1.0, *inside_ship(ship_seat)).hold(2.5)

    fly = Way("Back over the forest", board.at)
    x, y, z = board.at
    fly.hold(0.5).to(3.0, x, y + 16, z).look("at", 765, 62, -52, blend=3.0).to(3.0, x - 4, y + 42, z - 6)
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
    # Right through a cloud, which is to the right of the forest at this hour
    for seconds, px, py, pz in ((3.0, -1800, 1000, -500), (3.5, -3000, 4200, -1700), (3.5, -4200, 16000, -1700), (3.5, -6500, 62000, -30), (3.5, -9000, 200000, -20), (3.0, -11500, 360000, 0)):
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
    base.look("at", -0.9 * MOON_AWAY, 0.40 * MOON_AWAY, 0, blend=4.0).walk([(-31, EYES, 0), (-34.6, EYES, 0)], 1.15, ground=False).hold(0.8)

    home = Way("Home", base.at)
    eye, behind, to_earth = eye_at((the_base.TELESCOPE[0], the_base.TELESCOPE[1], 0), 90, math.degrees(math.atan2(*the_base.TO_EARTH[::-1])))
    home.look("at", -0.9 * MOON_AWAY, 0.40 * MOON_AWAY, 0).hold(0.6).to(1.1, *behind).to(0.9, *eye).mark("earth_on").hold(25)

    chapters = [look, walk, car, drive, park, lake, swim, shore, inside, board, fly, rise, station, away, down, base, home]
    along = ", ".join(f"{{{x:.2f}, {y:.2f}, {z:.2f}}}" for (x, z), y in zip(lane[START:-4], lane_y[START:-4]))
    (HERE / "scripts" / "route.lua").write_text(
        "-- Written by tools/make_world.py. Where the camera goes in each chapter, with times from 0 to 1, and what it looks at.\n"
        "function start()\n    shared.chapters = {\n" + ",\n".join(c.lua() for c in chapters) + "}\n"
        f"    shared.road = {{{along}}}\n"
        f"    shared.pad, shared.seat = {{{PAD[0]}, {PAD[1]}, {PAD[2]}}}, {{{', '.join(map(str, seat))}}}\n"
        f"    shared.ship_seat = {{{', '.join(map(str, ship_seat))}}}\n"
        f"    shared.haunt = {{{', '.join(f'{k} = {v / inside.t:.5f}' for k, v in inside.marks.items())}}}\n"
        f"    shared.eye = {{{', '.join(f'{k} = {v / c.t:.5f}' for c in (look, home) for k, v in c.marks.items())}}}\n"
        f"    shared.far_trees = {FAR_TREES[0]}\n"
        f"    shared.walkers = {{{visit_way()}}}\n"
        f"    shared.telescope = {{{', '.join(f'{v:.3f}' for v in woods.telescope)}}}\n"
        f"    shared.to_moon, shared.to_earth = {{{', '.join(f'{v:.5f}' for v in to_moon)}}}, {{{', '.join(f'{v:.5f}' for v in to_earth)}}}\n"
        f"    shared.level, shared.moon_away, shared.moon_radius = {LEVEL}, {MOON_AWAY}, {MOON_RADIUS}\n    shared.moon_site = {{{MOON_SITE[0]}, {MOON_SITE[1]}}}\nend\n")
    for c in chapters:
        print(f"{c.name:24}{c.t:6.1f} s")
    print(f"{'':24}{sum(c.t for c in chapters):6.1f} s without the drive, if nothing is stretched")


def main():
    for source in sorted((HERE / "meshes").glob("*.sculta")):
        # Those of the forest and the house are copied, the road is made in tools/drive.py, the lake in
        # tools/make_lake_meshes.py, and the figure in the house in tools/make_ghost.py
        made = source.with_suffix(".glb")
        if source.name.startswith(("road_", "lake_", "house_")) or (the_woods.FOREST / "meshes" / source.name).exists() or made.exists() and made.stat().st_mtime >= source.stat().st_mtime:
            continue
        subprocess.run([sys.argv[1], "eval", "--strict", "--scene", "--out", source.with_suffix(".glb"), source], check=True, capture_output=True)
    stays, comes = woods.entities()
    write("zones/woods.prefab.json", comes)
    the_base.make_visitors(sys.modules[__name__], comes["entities"]["woods_near"]["transform"]["position"])
    make_land()
    things.update(stays)
    make_lake()
    make_house()
    make_vehicles()
    make_space()
    make_black()
    make_way()
    words = lambda anchor, y, size: {"ui": {"anchor": anchor, "y": y}, "text": {"value": "", "size": size, "shadow": 0.8, "align": "center"}}
    scene = {
        "route": {"script": {"source": "scripts/route.lua"}},
        "camera": {"transform": {"position": [0, 100, 0]}, "camera": {"fov": 62, "near": 0.05, "far": 1_000_000_000, "bloom": 0.05},
                   "auto_exposure": {"strength": 0.75, "min": -3, "max": 4, "to_dark": 2.5, "to_bright": 1},
                   "film": {"look": "film", "contrast": 1.05, "saturation": 0.96, "vignette": 0.22, "grain": 0.012, "shader": "shaders/lens.glsl"}, "audio_listener": {}, "script": {"source": "scripts/film.lua"}},
        # In a telescope, one sees a round picture. What would be beside it is behind these, so that nobody has to draw it
        **{f"beside_{side}": {"parent": "camera", "transform": {"position": [0, 0, -1]}, "mesh": {"source": "cube", "material": material("beside", (0, 0, 0), 1, metallic=1), "casts_shadows": False, "visible": False}} for side in ("left", "right")},
        # A narrow beam, and a faint ring of light around it that casts no shadows
        "torch": {"transform": {}, "light": {"type": "spot", "color": [1, 0.93, 0.80], "intensity": 0, "range": 24, "inner_angle": 4, "outer_angle": 21, "radius": 0.02}},
        "torch_spill": {"parent": "torch", "light": {"type": "spot", "color": [1, 0.93, 0.80], "intensity": 0, "range": 14, "inner_angle": 10, "outer_angle": 52, "shadows": False}},
        "fog": {"transform": {"position": [0, round(woods.level, 2), 0]}, "fog": {"density": 0.03, "falloff": 0.16, "shafts": 0.35}},
        "sky": {"transform": {}, "atmosphere": {"time": 2.5, "clouds": 0.3, "cloud_height": 3500, "cloud_thickness": 900, "cloud_density": 0.5, "haze": 0.9, "moonlight": 4, "shadow_distance": 45, "air_before_land": 1}},
        "title": words("bottom", -60, 34), "clock": words("bottom", -28, 20), "keys": words("top", 24, 20), "subtitle": words("bottom", -130, 96), **things}
    write("scenes/main.scene.json", {"entities": scene})
    write("project.json", {"name": "Odyssey", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "render_scale": 0.85, "actions": {
        "pause": ["space", "pad1_start"], "next": ["right", "pad1_right"], "back": ["left", "pad1_left"], "faster": ["up", "pad1_up"], "slower": ["down", "pad1_down"], "words": ["f1"], "again": ["r"], "quit": ["escape"]}, "view_keys": {"help": ["f2"]}})


if __name__ == "__main__":
    main()
