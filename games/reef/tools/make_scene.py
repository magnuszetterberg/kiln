"""Plants the reef and writes the scene, the materials, and the places of all copies."""
import json
import math
import pathlib
import random

import numpy as np

from corals import HANG, WALL
from kit import read_glb
from plan import BLUE, DEEP, SAND, SIZE, eye_height, from_route, grid, ground, noise, ocean, route, smooth

ROOT = pathlib.Path(__file__).resolve().parent.parent
rng = random.Random(7)
entities = {}


def write(path, data):
    path = ROOT / path
    path.parent.mkdir(exist_ok=True)
    text = json.dumps(data, indent=1)
    path.write_text(text + "\n")
    return str(path.relative_to(ROOT))


def material(name, color, tip=(1, 1, 1), look=0, fine=60.0, deep=0.5, vary=0.5, glow=0.06, sway=0.0, **more):
    parameters = dict(look=look, red=color[0], green=color[1], blue=color[2], tip_red=tip[0], tip_green=tip[1], tip_blue=tip[2], fine=fine, deep=deep, vary=vary, glow=glow)
    if sway:
        parameters["sway"] = sway
        more["reach"] = sway * 2
    return write(f"materials/{name}.material.json", {"base_color": [1, 1, 1], "roughness": 0.6, "shader": f"shaders/coral{'_soft' if sway else ''}.glsl", "parameters": parameters, **more})


LEAF = {"finish": "leaf", "finish_strength": 0.55}
# name: color, and color of the tips. Living corals are brown, olive, or tan from the algae in them, and only where they grow
# do they get pale or show a color of their own. The last three are rare.
PAINTS = {
    "brown": ((0.400, 0.205, 0.075), (0.680, 0.500, 0.310)), "olive": ((0.330, 0.235, 0.065), (0.700, 0.620, 0.320)), "tan": ((0.560, 0.345, 0.150), (0.780, 0.640, 0.440)),
    "straw": ((0.520, 0.385, 0.130), (0.720, 0.610, 0.330)), "mauve": ((0.440, 0.255, 0.165), (0.640, 0.480, 0.480)), "slate": ((0.330, 0.240, 0.170), (0.500, 0.470, 0.450)),
    "moss": ((0.265, 0.230, 0.070), (0.610, 0.640, 0.310)), "bone": ((0.680, 0.540, 0.350), (0.800, 0.720, 0.560)),
    "dead": ((0.300, 0.235, 0.155), (0.420, 0.355, 0.260)),
    "rose": ((0.600, 0.235, 0.220), (0.820, 0.560, 0.540)), "sky": ((0.260, 0.250, 0.340), (0.480, 0.560, 0.800)), "plum": ((0.360, 0.160, 0.230), (0.560, 0.350, 0.500)),
}
SMALL = dict(look=0, fine=280, deep=0.40, vary=0.22, glow=0.012)
LUMPY = dict(look=0, fine=230, deep=0.22, vary=0.18, glow=0.008)
BRAIN = dict(look=1, fine=38, deep=0.6, vary=0.2, glow=0.0)
SPONGE = dict(look=2, fine=90, deep=0.55, vary=0.2, glow=0.0)
FLESH = dict(look=3, fine=60, deep=0.25, vary=0.2, glow=0.01)
# Skeletons of corals that died, under short algae and dust. A third to a half of a healthy reef is dead or bare.
DEAD = dict(look=2, fine=170, deep=0.60, vary=0.12, glow=0.0)
SOFT = dict(look=3, fine=60, deep=0.25, vary=0.2, glow=0.03, sway=0.035, **LEAF)

# mesh: how far from others in meters, sizes, share, where it likes to be (0 the foot, 1 the top), how wide that is, how wide and how
# dense its stands are, and materials. Stands are in meters. Most kinds of coral grow in groups (Edwards et al. 2017), staghorn and
# tables in the largest ones, and single domes nearly anywhere.
PLANTS = {
    "staghorn_1": (0.50, (0.7, 1.6), 3.2, 0.72, 0.40, 7.0, 6.5, [("brown", SMALL), ("tan", SMALL), ("straw", SMALL), ("brown", SMALL), ("sky", SMALL), ("dead", DEAD)]),
    "staghorn_2": (0.50, (0.7, 1.5), 2.8, 0.55, 0.45, 6.0, 6.5, [("tan", SMALL), ("olive", SMALL), ("mauve", SMALL)]),
    "staghorn_3": (0.28, (0.6, 1.5), 1.8, 0.65, 0.55, 3.5, 5.0, [("brown", SMALL), ("mauve", SMALL), ("straw", SMALL), ("olive", SMALL), ("dead", DEAD)]),
    "elkhorn": (0.60, (0.6, 1.2), 0.5, 0.95, 0.25, 4.0, 5.0, [("brown", SMALL), ("tan", SMALL)]),
    "table_1": (0.72, (0.4, 1.4), 3.2, 0.85, 0.38, 5.0, 5.0, [("brown", SMALL), ("mauve", SMALL), ("olive", SMALL), ("tan", SMALL), ("dead", DEAD)]),
    "table_2": (1.10, (0.6, 1.3), 2.2, 0.80, 0.35, 6.0, 5.0, [("brown", SMALL), ("tan", SMALL), ("slate", SMALL)]),
    "cauliflower_1": (0.22, (0.5, 1.5), 2.4, 0.75, 0.55, 2.5, 3.0, [("tan", SMALL), ("brown", SMALL), ("rose", SMALL), ("dead", DEAD)]),
    "cauliflower_2": (0.34, (0.5, 1.3), 1.6, 0.70, 0.50, 3.0, 3.0, [("brown", SMALL), ("straw", SMALL), ("mauve", SMALL), ("dead", DEAD)]),
    "fingers": (0.30, (0.5, 1.3), 3.2, 0.90, 0.40, 3.0, 4.0, [("tan", SMALL), ("brown", SMALL), ("mauve", SMALL), ("moss", SMALL), ("dead", DEAD)]),
    "brain_1": (0.55, (0.4, 1.4), 0.5, 0.35, 0.50, 2.0, 1.5, [("olive", BRAIN), ("brown", BRAIN), ("moss", BRAIN)]),
    "brain_2": (0.30, (0.5, 1.6), 0.9, 0.40, 0.60, 2.0, 1.5, [("brown", BRAIN), ("straw", BRAIN), ("moss", BRAIN)]),
    "lobes": (0.62, (0.30, 1.35), 0.60, 0.20, 0.35, 5.0, 3.5, [("straw", LUMPY), ("mauve", LUMPY), ("brown", LUMPY)]),
    "crust": (0.45, (0.3, 1.3), 3.8, 0.60, 0.90, 2.5, 2.5, [("brown", LUMPY), ("mauve", LUMPY), ("moss", LUMPY), ("tan", LUMPY), ("dead", DEAD)]),
    "cabbage_1": (0.52, (0.35, 1.1), 0.45, 0.25, 0.35, 5.0, 4.0, [("brown", SMALL), ("olive", SMALL), ("straw", SMALL)]),
    "cabbage_2": (0.33, (0.5, 1.2), 0.45, 0.30, 0.40, 3.5, 5.0, [("brown", SMALL), ("tan", SMALL)]),
    "fan_1": (0.45, (0.6, 1.5), 0.08, 0.25, 0.30, 4.0, 4.0, [("brown", dict(SOFT, sway=0.07)), ("rose", dict(SOFT, sway=0.07))]),
    "fan_2": (0.32, (0.8, 1.8), 0.18, 0.30, 0.35, 4.0, 4.0, [("straw", dict(SOFT, sway=0.05)), ("plum", dict(SOFT, sway=0.05))]),
    "tubes_1": (0.32, (0.6, 1.2), 0.05, 0.30, 0.40, 2.0, 3.0, [("slate", SPONGE), ("plum", SPONGE)]),
    "tubes_2": (0.22, (0.6, 1.2), 0.08, 0.30, 0.50, 2.0, 3.0, [("tan", SPONGE), ("slate", SPONGE)]),
    "barrel": (0.62, (0.6, 1.3), 0.08, 0.20, 0.25, 4.0, 2.0, [("brown", SPONGE)]),
    "puffs_1": (0.30, (0.6, 1.2), 0.015, 0.35, 0.40, 3.0, 4.5, [("rose", SOFT), ("plum", SOFT)]),
    "puffs_2": (0.21, (0.6, 1.2), 0.025, 0.35, 0.50, 3.0, 4.5, [("bone", SOFT), ("rose", SOFT), ("plum", SOFT)]),
    "whips": (0.30, (0.7, 1.4), 0.06, 0.20, 0.30, 4.0, 4.0, [("tan", dict(SOFT, sway=0.16))]),
    "leather": (0.32, (0.4, 1.2), 0.30, 0.45, 0.45, 4.5, 4.5, [("straw", FLESH), ("tan", FLESH), ("moss", FLESH)]),
    "bubbles": (0.18, (0.7, 1.2), 0.08, 0.20, 0.30, 2.0, 2.0, [("pearl", dict(look=4, fine=20, deep=0.1, vary=0.15, glow=0.02))]),
}
PAINTS |= {"pearl": ((0.34, 0.38, 0.31), (0.66, 0.72, 0.62))}


# How the diver looks at them: how far from it, how high above it, and at which height
SIGHTS = {"anemone": (1.05, 0.62, 0.30), "clam": (1.0, 0.75, 0.22), "eels": (2.1, 0.75, 0.25), "octopus": (1.1, 0.65, 0.10), "moray": (1.1, 0.35, 0.12), "urchin": (1.0, 0.7, 0.1)}


class Land:
    """The ground again, to ask for its height anywhere."""
    def __init__(self, deep):
        x, z = grid()
        self.y, self.grass, self.rock = ground(x, z, deep)
        self.step = SIZE / (len(x) - 1)

    def at(self, x, z, field=None):
        field = self.y if field is None else field
        u, v = (x + SIZE / 2) / self.step, (z + SIZE / 2) / self.step
        i, j = min(int(u), len(field) - 2), min(int(v), len(field) - 2)
        s, t = u - i, v - j
        return float((field[j, i] * (1 - s) + field[j, i + 1] * s) * (1 - t) + (field[j + 1, i] * (1 - s) + field[j + 1, i + 1] * s) * t)

    def rocky(self, x, z):
        return self.rock[((z + SIZE / 2) / self.step + 0.5).astype(int), ((x + SIZE / 2) / self.step + 0.5).astype(int)]

    def many(self, x, z):
        """Height, steepness, and the direction down, of many places at once."""
        def at(x, z):
            u, v = (x + SIZE / 2) / self.step, (z + SIZE / 2) / self.step
            i, j = u.astype(int), v.astype(int)
            s, t = u - i, v - j
            return (self.y[j, i] * (1 - s) + self.y[j, i + 1] * s) * (1 - t) + (self.y[j + 1, i] * (1 - s) + self.y[j + 1, i + 1] * s) * t
        dx, dz = (at(x + 0.25, z) - at(x - 0.25, z)) * 2, (at(x, z + 0.25) - at(x, z - 0.25)) * 2
        return at(x, z), np.hypot(dx, dz), np.degrees(np.arctan2(dx, dz)) + 180

    def slope(self, x, z, r=0.25):
        dx, dz = (self.at(x + r, z) - self.at(x - r, z)) / (2 * r), (self.at(x, z + r) - self.at(x, z - r)) / (2 * r)
        return math.hypot(dx, dz), math.degrees(math.atan2(dx, dz))


# What is around the ring is planned without the deep part, so that it stays the same whatever changes down there
land, whole = Land(False), Land(True)


def is_cut(x, z):
    """Whether the ground that something was planned for is gone, because the slope to the deep part begins there."""
    return abs(land.at(x, z) - whole.at(x, z)) > 0.03


class Taken:
    """Where nothing fits anymore, in cubes of 0.15 m. Most places are taken, and this is a quick way to find out."""
    CUBE = 0.15

    def __init__(self):
        self.blocks = {}  # of 32 cubes along each side

    def cube(self, x, y, z):
        return math.floor((x + 47) / self.CUBE), math.floor((y + 14) / self.CUBE), math.floor((z + 47) / self.CUBE)

    def __getitem__(self, cube):
        x, y, z = cube
        block = self.blocks.get((x >> 5, y >> 5, z >> 5))
        return block is not None and block[x & 31, y & 31, z & 31]

    def add(self, cubes):
        for key in np.unique(cubes >> 5, axis=0):
            block = self.blocks.setdefault(tuple(key.tolist()), np.zeros((32, 32, 32), bool))
            inside = cubes[((cubes >> 5) == key).all(1)] & 31
            block[inside[:, 0], inside[:, 1], inside[:, 2]] = True

    def ball(self, cube, r):
        n = int(r / self.CUBE) + 1
        q = np.mgrid[-n:n + 1, -n:n + 1, -n:n + 1].reshape(3, -1).T
        self.add(q[(q ** 2).sum(1) * self.CUBE ** 2 < r * r] + cube)

    def column(self, x, z, r, low, high):
        """From one height up to another, without the last cube."""
        a, b = self.cube(x - r, low, z - r), self.cube(x + r, high, z + r)
        q = np.mgrid[a[0]:b[0] + 1, a[1]:b[1], a[2]:b[2] + 1].reshape(3, -1).T
        self.add(q[np.hypot((q[:, 0] + 0.5) * self.CUBE - 47 - x, (q[:, 2] + 0.5) * self.CUBE - 47 - z) < r])


def rocks():
    """Old heads of coral that the reef grew over, and two arches across the route. Returns places on them, with which way is up there."""
    placed = {}
    for angle in (1.85, 5.33):
        x, z = route(angle)
        x2, z2 = route(angle + 0.01)
        placed.setdefault("arch", []).append([float(x), SAND + 0.1, float(z), math.degrees(math.atan2(x2 - x, z2 - z)), 1.75])
    tries = 0
    while sum(map(len, placed.values())) < 74 and tries < 9000:
        tries += 1
        a, side = rng.uniform(0, 2 * math.pi), rng.choice((-1, 1))
        gap = rng.uniform(3.4, 13)
        x, z = (float(q) * (1 + side * gap / 22) for q in route(a))
        if from_route(np.array([x]), np.array([z]))[0][0] < 3.3 or land.at(x, z) < -13:
            continue
        name = rng.choice(("rock_1", "rock_2", "rock_2"))
        size = rng.uniform(0.9, 2.1) if gap > 4.5 else rng.uniform(0.6, 1.0)
        if any(math.hypot(x - q[0], z - q[2]) < 1.5 * (size + q[4]) for all_ in placed.values() for q in all_):
            continue
        placed.setdefault(name, []).append([x, land.at(x, z) + 0.25 * size, z, rng.uniform(0, 360), size])
    stone = write("materials/stone.material.json", {"base_color": [1, 1, 1], "roughness": 0.9, "shader": "shaders/ground.glsl", "parameters": {"sand_level": -90}})
    return put_rocks(placed, stone)


def put_rocks(placed, stone, part=""):
    """Returns places on them, with which way is up there."""
    out = []
    for name, all_ in placed.items():
        stays = [q for q in all_ if part or name == "arch" or not is_cut(q[0], q[2])]
        copies = write(f"meshes/{part}{name}.copies.json", {"copies": [[round(v, 3) for v in q] for q in stays]})
        entities[f"{part}{name}"] = {"mesh": {"source": f"meshes/{name}.glb", "material": stone, "copies": copies}, "collider": {"shape": "mesh"}}
        head, values = read_glb(ROOT / f"meshes/{name}.glb")
        part_ = head["meshes"][0]["primitives"][0]
        corners = values(part_["attributes"]["POSITION"])[values(part_["indices"]).ravel()].reshape(-1, 3, 3).astype(float)
        normal = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
        area = np.linalg.norm(normal, axis=1)
        normal /= np.maximum(area, 1e-12)[:, None]
        for x, y, z, turn, size in all_:
            count = int(area.sum() / 2 * size ** 2 * 60)
            c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
            for i in np.random.default_rng(int(x * 100) % 9999).choice(len(area), count, p=area / area.sum()):
                p, n = corners[i].mean(0) * size, normal[i]
                out.append((c * p[0] + s * p[2] + x, p[1] + y, -s * p[0] + c * p[2] + z, c * n[0] + s * n[2], n[1], -s * n[0] + c * n[2]))
    return out


def plant():
    """Tries places at random. Each kind grows in groups of its own, and near the diver there is hardly a gap."""
    names = list(PLANTS)
    places = {}
    # Places first on rocks, then anywhere on the ground, and then mostly on the slopes beside the route
    spots = rocks()
    dice = np.random.default_rng(5)
    x, z = dice.uniform(-46, 46, 260000), dice.uniform(-46, 46, 260000)
    close = from_route(x, z)[0] < 9
    x, z = np.concatenate([x[:120000], x[120000:][close[120000:]]]), np.concatenate([z[:120000], z[120000:][close[120000:]]])
    # Walls are small when seen from above, so they need many more
    more_x, more_z = dice.uniform(-34, 34, 1100000), dice.uniform(-34, 34, 1100000)
    wall = land.many(more_x, more_z)[1] > 1.0
    x, z = np.concatenate([x, more_x[wall]]), np.concatenate([z, more_z[wall]])
    y, steep, down = land.many(x, z)
    rock = np.array(spots)
    steeps = np.concatenate([np.hypot(rock[:, 3], rock[:, 5]) / np.maximum(rock[:, 4], 0.05), steep])
    downs = np.concatenate([np.degrees(np.arctan2(rock[:, 3], rock[:, 5])), down])
    ups = np.concatenate([rock[:, 4], np.ones(len(x))])
    on_ground = land.many(rock[:, 0], rock[:, 2])[0]
    xs, ys, zs = np.concatenate([rock[:, 0], x]), np.concatenate([np.where(rock[:, 1] < on_ground + 0.1, -99, rock[:, 1]), y]), np.concatenate([rock[:, 2], z])
    gaps, _ = from_route(xs, zs)
    groups = np.stack([noise(xs / PLANTS[n][5] + 7.7 * i, zs / PLANTS[n][5] - 3.1 * i, 100 + i) * PLANTS[n][6] for i, n in enumerate(names)], 1)
    shades = np.stack([noise(xs * 0.22 - 5.3 * i, zs * 0.22 + 2.9 * i, 200 + i) for i in range(len(names))], 1)
    base, liked, tight = (np.array([PLANTS[n][i] for n in names]) for i in (2, 3, 4))
    taken = Taken()
    keep = [(x, z, 0.52 * size) for x, z, size in anemone_places()] + [(x, z, size * {"clam": 0.42, "eels": 0.7, "octopus": 0.32, "moray": 0.20}.get(kind, 0)) for kind, _, x, z, size in bottom_places()]
    for x, z, r in keep:  # what grows higher on the wall may hang over it
        if r:
            taken.column(x, z, r, -14, land.at(x, z) + 0.25 + 0.9 * r)
    # Where the diver stops to look at something, nothing may grow into the view
    looks = [("anemone", x, z) for x, z, _ in anemone_places()] + [(kind, x, z) for kind, _, x, z, _ in bottom_places() if kind in SIGHTS]
    for kind, x, z in looks:
        far, above, _ = SIGHTS[kind]
        a = math.atan2(z, x)
        rx, rz = (float(q) for q in route(a))
        gap = max(math.hypot(rx - x, rz - z), 0.01)
        for share, wide in ((1.0, 0.95), (0.55, 0.6)):
            at_x, at_z, at_y = x + (rx - x) / gap * far * share, z + (rz - z) / gap * far * share, land.at(x, z) + above * share + 0.1
            taken.column(at_x, at_z, wide, max(at_y - wide, -14), at_y + wide)
    up = np.minimum((ys - SAND) / 5.5, 1.0)
    likes = base * np.exp(-((up[:, None] - liked) / tight) ** 2 + groups)
    likes[gaps < 4] *= ~np.array([n.startswith(("fan", "whips")) for n in names])  # nets and whips would block the view of the diver
    order = np.nonzero((ys > -14) & (ys - SAND > 0.45) & (gaps < 24) & (dice.random(len(xs)) > (gaps - 11) / 13))[0]
    grow(order, np.stack([xs, ys, zs], 1), steeps, downs, ups, likes, shades, taken, places)
    for key, all_ in places.items():
        places[key] = [q for q in all_ if not is_cut(q[0], q[2])]
    write_plants(places)


def grow(order, spots, steeps, downs, ups, likes, shades, taken, places, larger=1.0):
    """Puts one coral after the other where there is still room for it. Likes say how much each kind wants each place."""
    names, cells = list(PLANTS), {}
    hangs, walls = np.array([n in HANG for n in names]), np.array([n in WALL for n in names])
    for k in order:
        x, y, z = (float(q) for q in spots[k])
        steep, down = steeps[k], downs[k]
        cube = taken.cube(x, y, z)
        if taken[cube]:
            continue
        end = "" if steep < 0.55 else "_wall"
        if ups[k] < -0.15:
            end = "_hang"
        wish = likes[k] * (hangs if end == "_hang" else np.where(walls, 1, 0.15) if steep > 1.2 else 1)
        name = names[min(np.searchsorted(np.cumsum(wish), rng.random() * wish.sum()), len(names) - 1)]
        i, j = int(x // 1.5), int(z // 1.5)
        # Arrays with room for more, one for each square of the ground: rows of x, z, y, and how wide
        near = [cells[key] for key in ((i + a, j + b) for a in range(-2, 3) for b in range(-2, 3)) if key in cells]
        # They may grow into each other a little. Late ones are as large as the gap that is left
        room = 9
        if near:
            q = np.concatenate([grown[:n] for grown, n in near]) if len(near) > 1 else near[0][0][:near[0][1]]
            room = float((np.sqrt((x - q[:, 0]) ** 2 + (z - q[:, 1]) ** 2 + (y - q[:, 2]) ** 2) / 0.60 - q[:, 3]).min())
        wide, (low, high), *_, paints = PLANTS[name]
        size = larger * (low + (high - low) * rng.random() ** 2.5)  # most colonies are small, and few get large
        if wide * size > room:
            size = room / wide
            if size < 0.45 * low:
                if room < 0.08:
                    taken.add(np.array([cube]))
                continue
        r = wide * size
        grown, n = cells.get((i, j), (np.empty((64, 4)), 0))
        if n == len(grown):
            grown = np.concatenate([grown, np.empty_like(grown)])
        grown[n] = x, z, y, r
        cells[i, j] = grown, n + 1
        # Everything in here is too close, also for the smallest
        taken.ball(cube, max(0.60 * (r + 0.07) - taken.CUBE, 0))
        shade = min(int((shades[k][names.index(name)] * 0.8 + 0.5) * len(paints)), len(paints) - 1) if rng.random() < 0.8 else rng.randrange(len(paints))
        if name not in (WALL if end == "_wall" else HANG if end else names):
            end = ""
        # On a slope, the lower edge must not float. What leans, leans away from the wall
        y -= 0.02 if end else 0.02 + 0.35 * min(steep, 1.5) * min(r, 0.6)
        turn = down + rng.gauss(0, 14) if end else rng.uniform(0, 360)
        places.setdefault((name, max(shade, 0), end), []).append([round(float(x), 2), round(float(y), 3), round(float(z), 2), round(turn % 360), round(size, 2)])


def write_plants(places, part=""):
    total = 0
    for (name, shade, end), all_ in sorted(places.items()):
        if not all_:
            continue
        paint, look = PLANTS[name][7][shade]
        color, tip = PAINTS[paint]
        look = dict(look)
        soft = "sway" in look
        path = material(f"{name}_{paint}", color, tip, **look)
        copies = write(f"meshes/{part}{name}_{paint}{end}.copies.json", {"copies": all_})
        # The sun is too weak down there for the shadows of what moves
        entity = entities[f"{part}{name}_{paint}{end}"] = {"mesh": {"source": f"meshes/{name}{end}.glb", "material": path, "copies": copies, "casts_shadows": not soft or (not part and name.startswith(("puffs", "fan")))}}
        if PLANTS[name][0] < 0.35 or name == "crust":  # too small to be seen through this much water
            entity["mesh"]["max_distance"] = 26
        total += len(all_)
    print(f"{total} corals of {len(places)} kinds {'in the deep part' if part else 'around the ring'}")


# How each kind lives on the slope: its share, the depth it likes best, and how far from that it still grows, in meters. Branches need
# light, plates catch what is left of it, and below 25 m most is what lives from the current: fans, whips, sponges, and soft corals.
SLOPE = {"staghorn_1": (2.4, 9, 7), "staghorn_2": (2.4, 10, 8), "staghorn_3": (1.8, 12, 8), "elkhorn": (0.2, 5, 4), "table_1": (2.6, 12, 8), "table_2": (2.0, 15, 9), "cauliflower_1": (1.8, 10, 8), "cauliflower_2": (1.4, 12, 9),
         "fingers": (1.6, 9, 7), "brain_1": (0.6, 15, 9), "brain_2": (0.9, 16, 10), "lobes": (0.9, 17, 9), "crust": (3.2, 22, 16), "cabbage_1": (2.4, 24, 8), "cabbage_2": (2.2, 26, 10), "fan_1": (0.9, 31, 10), "fan_2": (1.5, 29, 12),
         "tubes_1": (0.45, 31, 12), "tubes_2": (0.6, 28, 13), "barrel": (0.5, 31, 11), "puffs_1": (0.8, 33, 10), "puffs_2": (1.1, 30, 11), "whips": (1.3, 34, 11), "leather": (0.7, 18, 8), "bubbles": (0.3, 24, 9)}


def out_there(count, dice, closest=0.0):
    """Random places on the slope to the deep part, which the diver can reach."""
    x, z = dice.uniform(-108, 108, count), dice.uniform(-108, 108, count)
    out, share = ocean(x, z)
    good = (out > closest) & (share > 0.4) & (np.hypot(x, z) < 106)
    return x[good], z[good]


def plant_deep():
    """The slope. There is less with every meter, and more on what is steep or sticks out than on the sand of the terraces."""
    dice = np.random.default_rng(15)
    places, names = {}, list(PLANTS)
    x, z = out_there(1700000, dice, -2.0)
    more_x, more_z = out_there(3000000, dice, -2.0)  # for walls, which are small when seen from above
    wall = whole.many(more_x, more_z)[1] > 0.9
    x, z = np.concatenate([x, more_x[wall]]), np.concatenate([z, more_z[wall]])
    y, steep, down = whole.many(x, z)
    good = np.array([True] * len(x)) & (np.abs(y - land.many(x, z)[0]) > 0.03)
    x, y, z, steep, down = (q[good] for q in (x, y, z, steep, down))
    # Seen from above, walls are small, so they keep more of the places. Sand has only a few, in patches
    depth, patch = -y, noise(x * 0.16, z * 0.16, 300)
    cover = np.interp(depth, (8, 14, 24, 36, 48), (0.95, 0.85, 0.60, 0.42, 0.20))
    chance = cover * np.where(whole.rocky(x, z) > 0.5, 0.40 + 0.35 * np.minimum(steep, 2), 0.012 + 0.10 * np.clip(patch - 0.25, 0, 1))
    good = dice.random(len(x)) < chance
    x, y, z, steep, down, depth = (q[good] for q in (x, y, z, steep, down, depth))
    rock = np.array(rocks_deep())  # first, or the ground around them would take all of the room
    rock = rock[(rock[:, 1] > whole.many(rock[:, 0], rock[:, 2])[0] + 0.1) & (dice.random(len(rock)) < 0.8)]
    x, y, z = (np.concatenate([rock[:, i], q]) for i, q in enumerate((x, y, z)))
    steep = np.concatenate([np.hypot(rock[:, 3], rock[:, 5]) / np.maximum(rock[:, 4], 0.05), steep])
    down, ups = np.concatenate([np.degrees(np.arctan2(rock[:, 3], rock[:, 5])), down]), np.concatenate([rock[:, 4], np.ones(len(depth))])
    depth = -y
    groups = np.stack([noise(x / PLANTS[n][5] + 7.7 * i, z / PLANTS[n][5] - 3.1 * i, 400 + i) * PLANTS[n][6] for i, n in enumerate(names)], 1)
    shades = np.stack([noise(x * 0.22 - 5.3 * i, z * 0.22 + 2.9 * i, 500 + i) for i in range(len(names))], 1)
    share, best, wide = (np.array([SLOPE[n][i] for n in names]) for i in range(3))
    likes = share * np.exp(-((depth[:, None] - best) / wide) ** 2 + groups)
    grow(np.arange(len(x)), np.stack([x, y, z], 1), steep, down, ups, likes, shades, Taken(), places, 1.25)
    write_plants(places, "deep_")


def rocks_deep():
    """Blocks that broke off and lie at the foot of the cliffs, and arches that cross the canyon."""
    dice = np.random.default_rng(16)
    x, z = out_there(40000, dice, 3.0)
    y, steep, _ = whole.many(x, z)
    placed = {}
    # The foot of a cliff: flat here, and high on one side within a few meters
    high = np.max([whole.many(np.clip(x + 4 * math.cos(a), -118, 118), np.clip(z + 4 * math.sin(a), -118, 118))[0] for a in np.arange(8) * math.pi / 4], 0) - y
    for k in np.nonzero((steep < 0.5) & (high > 2.6))[0]:
        size = float(dice.uniform(0.8, 2.6))
        if sum(map(len, placed.values())) >= 90 or any(math.hypot(x[k] - q[0], z[k] - q[2]) < 1.7 * (size + q[4]) for all_ in placed.values() for q in all_):
            continue
        placed.setdefault(f"rock_{1 + int(dice.random() < 0.6)}", []).append([float(x[k]), float(y[k]) + 0.2 * size, float(z[k]), float(dice.uniform(0, 360)), size])
    for far in (47.0, 66.0):  # where the canyon is lowest at this distance from the middle
        turn = np.linspace(4.0, 4.7, 200)
        a = float(turn[np.argmin(whole.many(far * np.cos(turn), far * np.sin(turn))[0])])
        px, pz = far * math.cos(a), far * math.sin(a)
        placed.setdefault("arch", []).append([px, whole.at(px, pz) + 0.1, pz, 90 - math.degrees(a), 2.0])
    return put_rocks(placed, "materials/stone.material.json", "deep_")


def rubble_deep():
    dice = np.random.default_rng(18)
    x, z = out_there(160000, dice)
    y, steep, _ = whole.many(x, z)
    good = (steep < 0.45) & (np.abs(y - land.many(x, z)[0]) > 0.03) & (dice.random(len(x)) < 0.30 * (noise(x * 0.35, z * 0.35, 310) * 0.5 + 0.5) ** 2)
    rows = [[round(float(v), 2) for v in q] for q in np.stack([x, y, z, dice.uniform(0, 360, len(x)), dice.uniform(0.7, 2.2, len(x))], 1)[good]]
    entities["deep_rubble"] = {"mesh": {"source": "meshes/rubble_1.glb", "material": "materials/rubble_1.material.json", "copies": write("meshes/deep_rubble.copies.json", {"copies": rows}), "casts_shadows": False, "max_distance": 22}}


def rubble():
    """Bits of coral and shell on the sand, most of them at the foot of the reef."""
    dice = np.random.default_rng(8)
    x, z = dice.uniform(-34, 34, 110000), dice.uniform(-34, 34, 110000)
    y, steep, _ = land.many(x, z)
    gap = from_route(x, z)[0]
    drift = noise(x * 0.7, z * 0.7, 61) + 0.5
    good = (np.abs(y - whole.many(x, z)[0]) < 0.03) & (y < SAND + 0.75) & (steep < 0.5) & (gap < 9) & (dice.random(len(x)) < 0.06 + 0.95 * np.clip((y - SAND) / 0.5, 0, 1) * drift ** 2 + 0.25 * drift ** 4)
    places = np.stack([x, y - 0.002, z, dice.uniform(0, 360, len(x)), dice.uniform(0.6, 1.6, len(x))], 1)[good]
    for i, paint in enumerate(("bone", "pearl")):
        rows = [[round(float(v), 3) for v in row] for row in places[i::2]]
        entities[f"rubble_{i + 1}"] = {"mesh": {"source": f"meshes/rubble_{i + 1}.glb", "material": material(f"rubble_{i + 1}", (0.50, 0.42, 0.34) if i else (0.62, 0.56, 0.46), (0.85, 0.70, 0.62), fine=130, deep=0.5, vary=0.35, glow=0.0),
                                                "copies": write(f"meshes/rubble_{i + 1}.copies.json", {"copies": rows}), "casts_shadows": False}}
    print(f"{len(places)} heaps of rubble")


def water():
    write("meshes/floor.terrain.json", {"heights": "images/heights.png", "size": [SIZE, DEEP, SIZE]})
    plain = [write(f"materials/{n}.material.json", {"base_color": [1, 1, 0] if n == "floor_rock" else [1, 1, 1], "roughness": 0.9}) for n in ("floor_bare", "floor_meadow", "floor_rock")]
    write("materials/floor.material.json", {"base_color": [1, 1, 1], "roughness": 0.9, "layers": plain, "layer_weights": "images/weights.png", "shader": "shaders/ground.glsl"})
    entities["floor"] = {"transform": {"position": [0, -DEEP, 0]}, "mesh": {"source": "meshes/floor.terrain.json", "material": "materials/floor.material.json"}, "collider": {"shape": "mesh"}}
    entities["seagrass"] = {"parent": "floor", "grass": {"layer": 2, "density": 260, "distance": 32, "height": 0.42, "width": 0.012, "bend": 0.7, "clumping": 0.7, "clump_size": 0.8, "color": [0.012, 0.05, 0.012],
                                                         "tip_color": [0.10, 0.30, 0.05], "dry": 0.12, "dry_color": [0.20, 0.17, 0.05], "wind": 2.2}}
    entities["sea"] = {"water": {"width": 400, "length": 400, "wind": 6, "waves": 1.3, "color": [0.014, 0.122, 0.222], "clarity": 32}}
    entities["sky"] = {"atmosphere": {"time": 11.2, "latitude": 12, "day": 100, "clouds": 0, "haze": 0.6, "shadow_distance": 45}, "environment": {"color": [0.72, 0.93, 1.0], "intensity": 1.0, "occlusion_radius": 0.8}}


# mesh, number in paint.part, and length in meters
SPECIES = {"clownfish": ("clown", 0, 0.10), "blue_tang": ("tang", 1, 0.24), "yellow_tang": ("tang", 2, 0.19), "moorish_idol": ("idol", 3, 0.21), "emperor": ("angel", 4, 0.32), "butterfly": ("disk", 5, 0.19), "parrotfish": ("parrot", 6, 0.46),
           "anthias": ("damsel", 7, 0.10), "chromis": ("damsel", 8, 0.085), "sergeant": ("disk", 9, 0.16), "triggerfish": ("trigger", 10, 0.36), "gramma": ("damsel", 11, 0.09), "fusilier": ("slim", 12, 0.25), "snapper": ("grouper", 13, 0.25),
           "wrasse": ("wrasse", 14, 0.20), "flame": ("angel", 15, 0.12), "hind": ("grouper", 16, 0.38), "lionfish": ("lion", 17, 0.32), "sprat": ("sprat", 18, 0.085), "powder_tang": ("tang", 19, 0.21)}


def shaders():
    paint = (ROOT / "tools/shaders/paint.part").read_text()
    for name in ("swimmer", "shoal"):
        own = (ROOT / f"tools/shaders/{name}.part").read_text()
        head, body = own.split("\n\n", 1)
        (ROOT / f"shaders/{name}.glsl").write_text(f"// Written by tools/make_scene.py from tools/shaders/{name}.part and paint.part.\n{head}\n\n{paint}\n{body}")
    # Kiln draws the shadows of everything with a vertex function again in every frame, so only what moves may have one
    coral, sway = (ROOT / "shaders/coral.glsl").read_text(), (ROOT / "tools/shaders/sway.part").read_text()
    (ROOT / "shaders/coral_soft.glsl").write_text(f"// Written by tools/make_scene.py from shaders/coral.glsl and tools/shaders/sway.part.\n{coral}\n{sway}")


def way(a, wide_x, wide_z, hills):
    """As in shaders/shoal.glsl, for a fish in the middle."""
    return wide_x * math.cos(a) + 0.18 * wide_x * math.sin(2 * a + 1), hills * math.sin(2 * a), wide_z * math.sin(a) + 0.12 * wide_z * math.cos(3 * a)


def loop(wide, low, high, near, room, hills):
    """Looks for a closed way through open water: at least room meters above the ground, and within near meters of the route."""
    best = None
    for _ in range(400):
        a = rng.uniform(0, 2 * math.pi)
        x, z = (float(q) for q in route(a))
        x, z = x + rng.uniform(-near, near), z + rng.uniform(-near, near)
        wx, wz = rng.uniform(*wide), rng.uniform(*wide)
        ground_ = max(land.at(x + q[0], z + q[2]) for q in (way(b * 0.2, wx, wz, hills) for b in range(32)))
        y = max(ground_ + room + hills, rng.uniform(low, high))
        if best is None or y < best[1]:
            best = (x, y, z, wx, wz)
        if y <= high:
            return x, y, z, wx, wz
    return best


shoals = 0


def shoal(species, count, way_, width, height, long, speed, chaos=0.0, hills=0.4, dart=0.12, sizes=(0.8, 1.2)):
    global shoals
    shoals += 1
    x, y, z, wide_x, wide_z = way_
    mesh, number, size = SPECIES[species]
    name = f"shoal_{shoals}_{species}"
    copies = []
    for _ in range(count):
        # Denser in the middle, like a drop
        q, r, b = rng.uniform(-1, 1), rng.random() ** 0.7, rng.uniform(0, 2 * math.pi)
        thin = math.sqrt(max(0.05, 1 - q * q))
        copies.append([round(x + r * thin * width * math.cos(b), 3), round(y + r * thin * height * math.sin(b), 3), round(z + q * long / 2, 3), 0, round(size * rng.uniform(*sizes), 3)])
    write(f"meshes/{name}.copies.json", {"copies": copies})
    write(f"materials/{name}.material.json", {"base_color": [1, 1, 1], "roughness": 0.35, "shader": "shaders/shoal.glsl", "reach": round(1.6 * max(wide_x, wide_z) + hills + width + long / 2, 1),
          "parameters": dict(species=number, middle_x=round(x, 3), middle_y=round(y, 3), middle_z=round(z, 3), wide_x=round(wide_x, 2), wide_z=round(wide_z, 2), hills=hills, speed=speed, chaos=chaos, phase=round(rng.uniform(0, 6.28), 2), dart=dart,
                             wag=round(min(14, 5 + 1.0 / size), 1))})
    mesh += "" if mesh == "sprat" else "_shoal"
    entities[name] = {"mesh": {"source": f"meshes/{mesh}.glb", "material": f"materials/{name}.material.json", "copies": f"meshes/{name}.copies.json", "casts_shadows": False}}


swimmers = {}


def swimmer(species, x, z, up=1.0, sizes=(0.85, 1.2), **more):
    mesh, number, size = SPECIES[species]
    size = round(size * rng.uniform(*sizes), 3)
    path = write(f"materials/{species}.material.json", {"base_color": [1, 1, 1], "roughness": 0.35, "transparency": "cutout", "shader": "shaders/swimmer.glsl", "parameters": {"species": number}, "reach": 0.1})
    name = f"{species}_{sum(n.startswith(species) for n in swimmers) + 1}"
    swimmers[name] = {"size": size, "own": round(rng.random(), 3), **more}
    entities[name] = {"transform": {"position": [round(x, 2), round(min(land.at(x, z) + up, -0.8), 2), round(z, 2)], "scale": [size] * 3},
                      "mesh": {"source": f"meshes/{mesh}.glb", "material": path, "parameters": {"size": size, "own": swimmers[name]["own"]}}, "script": {"source": "scripts/swimmer.lua"}}


def beside(a, gap):
    """A place beside the route: outside of the ring if gap is above 0."""
    x, z = (float(q) for q in route(a))
    r = math.hypot(x, z)
    return x * (1 + gap / r), z * (1 + gap / r)


def fish():
    shaders()
    for i in range(26):  # clouds of anthias above the edges of the reef
        shoal("anthias", rng.randint(110, 190), loop((1.2, 2.4), -6.5, -3.0, 4, 0.45, 0.45), 0.3, 0.9, 1.0, rng.choice((-1, 1)) * 0.32, 1.0, 0.45, 0.22, (0.75, 1.25))
    # Small mixed groups close to the ground, all along the way
    for i in range(90):
        kind = ("sergeant", "blue_tang", "yellow_tang", "butterfly", "wrasse", "gramma", "snapper", "flame", "powder_tang", "anthias", "chromis", "gramma")[i % 12]
        small = SPECIES[kind][2] < 0.13
        shoal(kind, rng.randint(18, 34) if small else rng.randint(6, 13), loop((0.7, 2.0), -9.5, -8.2, 2.6, 0.35, 0.15), 0.35, 0.22, 0.9, rng.choice((-1, 1)) * rng.uniform(0.16, 0.34), rng.uniform(0.5, 1.0), 0.15, 0.22, (0.7, 1.25))
    for i in range(14):
        shoal("chromis", rng.randint(80, 130), loop((1.1, 2.2), -6.5, -3, 4, 0.4, 0.4), 0.3, 0.7, 1.0, rng.choice((-1, 1)) * 0.28, 1.0, 0.4, 0.2, (0.75, 1.2))
    for i in range(8):
        shoal("sergeant", rng.randint(24, 40), loop((2.2, 4.5), -6, -3, 5, 0.7, 0.4), 0.8, 0.6, 3.0, rng.choice((-1, 1)) * 0.38, 0.25, 0.4, 0.25)
    for i in range(5):
        shoal("snapper", rng.randint(45, 70), loop((2.5, 5), -7.5, -4, 2.5, 0.6, 0.3), 0.8, 0.5, 3.2, rng.choice((-1, 1)) * 0.30, 0.0, 0.3, 0.15)
    for i in range(4):
        shoal("fusilier", rng.randint(120, 190), loop((9, 16), -4, -2.0, 8, 0.6, 0.35), 1.2, 0.6, 9.0, rng.choice((-1, 1)) * 0.95, 0.0, 0.35, 0.2)
    for i in range(5):
        shoal("yellow_tang", rng.randint(18, 30), loop((2.5, 5), -6, -3, 5, 0.6, 0.35), 0.9, 0.5, 2.5, rng.choice((-1, 1)) * 0.33, 0.15, 0.35, 0.25)
    shoal("powder_tang", 34, loop((3.5, 6), -6, -3, 5, 0.6, 0.35), 0.9, 0.5, 3.0, 0.4, 0.1, 0.35, 0.25)
    for i in range(4):  # thousands of small silver fish that turn as one
        shoal("sprat", 1700, loop((1.8, 3.2), -6, -3.4, 2, 1.0, 0.5), 0.9, 0.9, 10.0, rng.choice((-1, 1)) * 0.8, 0.12, 0.5, 0.18)

    kinds = [("blue_tang", 12, {}), ("yellow_tang", 8, {}), ("moorish_idol", 10, {}), ("emperor", 8, dict(pace=0.28)), ("butterfly", 16, {}), ("parrotfish", 6, dict(pace=0.42, reach=5)), ("triggerfish", 4, dict(pace=0.3)), ("gramma", 8, dict(reach=1.2, high=0.7)),
             ("wrasse", 14, dict(pace=0.5, reach=4)), ("flame", 7, dict(reach=1.5, high=0.8)), ("hind", 5, dict(pace=0.16, reach=2, still=0.7, high=0.7, shy=0.7)), ("lionfish", 5, dict(pace=0.10, reach=1.2, still=0.8, high=0.9, shy=0.4)), ("powder_tang", 5, {}), ("anthias", 8, dict(reach=1.6)),
             ("snapper", 5, {})]
    for species, count, more in kinds:
        first = rng.uniform(0, 6.28)
        for i in range(count):
            x, z = beside(first + 6.28318 * (i + rng.uniform(-0.3, 0.3)) / count, rng.choice((-1, 1)) * rng.uniform(1.5, 4.2))
            swimmer(species, x, z, rng.uniform(0.5, 1.6), **more)
    entities["fish"] = {"script": {"source": "scripts/fish.lua"}}
    print(f"{sum(len(json.loads((ROOT / e['mesh']['copies']).read_text())['copies']) for n, e in entities.items() if n.startswith('shoal_'))} fish in {shoals} shoals, and {len(swimmers)} by themselves")


def anemone_places():
    """At the foot of the reef, where the diver looks. Always the same, because corals leave these places free."""
    dice = random.Random(77)
    for i in range(26):
        a, side = 6.28318 * (i + dice.uniform(-0.2, 0.2)) / 26, 1 if i % 2 else -1
        for gap in (1.6 + 0.15 * k for k in range(30)):
            x, z = beside(a, side * gap)
            if land.at(x, z) > SAND + 0.55:
                break
        yield x, z, dice.uniform(1.0, 1.6)


# number in creature.glsl, roughness of what it leaves out, and looks: color, color of marks
CREATURES = {
    "crab": (0, [((0.62, 0.10, 0.03), (0.95, 0.62, 0.35)), ((0.10, 0.22, 0.45), (0.95, 0.55, 0.15)), ((0.45, 0.30, 0.12), (0.92, 0.85, 0.62))]),
    "shrimp": (1, [((0.8, 0.03, 0.03), (1, 1, 1))]),
    "starfish_1": (2, [((0.03, 0.14, 0.72), (0.25, 0.50, 1.0)), ((0.80, 0.16, 0.03), (1.0, 0.70, 0.30)), ((0.48, 0.08, 0.42), (0.95, 0.60, 0.85))]),
    "starfish_2": (2, [((0.72, 0.42, 0.20), (0.30, 0.04, 0.02)), ((0.75, 0.05, 0.05), (1.0, 0.80, 0.60))]),
    "urchin": (3, [((0.012, 0.010, 0.018), (0.55, 0.50, 0.60)), ((0.20, 0.02, 0.16), (0.90, 0.60, 0.85))]),
    "clam": (4, [((0.02, 0.10, 0.60), (0.10, 0.85, 0.90)), ((0.25, 0.05, 0.50), (0.30, 0.75, 1.0)), ((0.05, 0.30, 0.10), (0.85, 0.85, 0.15)), ((0.45, 0.18, 0.03), (0.15, 0.80, 0.70))]),
    "turtle": (5, [((0.3, 0.2, 0.1), (0.8, 0.7, 0.5))]), "manta": (6, [((0.02, 0.02, 0.03), (0.8, 0.8, 0.8))]),
    "stingray": (7, [((0.36, 0.26, 0.10), (0.05, 0.35, 1.0))]), "shark": (8, [((0.3, 0.3, 0.3), (0.8, 0.8, 0.8))]),
    "jellyfish": (9, [((0.62, 0.70, 0.78), (0.80, 0.84, 0.90))]),
    "moray": (10, [((0.30, 0.20, 0.03), (0.85, 0.72, 0.25)), ((0.06, 0.04, 0.03), (0.88, 0.85, 0.75))]), "octopus": (11, [((0.45, 0.12, 0.05), (0.85, 0.62, 0.42))]),
    "eels": (12, [((0.8, 0.8, 0.6), (0.1, 0.1, 0.1))]), "cucumber": (13, [((0.28, 0.12, 0.05), (0.80, 0.45, 0.15)), ((0.05, 0.05, 0.06), (0.55, 0.10, 0.10))]),
    "slug": (14, [((0.03, 0.12, 0.75), (1.0, 0.85, 0.10)), ((0.85, 0.10, 0.45), (1.0, 0.95, 0.95)), ((0.95, 0.90, 0.80), (0.60, 0.05, 0.55))]),
}


def creature(kind, position, size=1.0, turn=0.0, look=None, script=None, lean=(0, 0), **more):
    number, looks = CREATURES[kind]
    look = rng.randrange(len(looks)) if look is None else look
    main_, mark = looks[look]
    data = {"base_color": [1, 1, 1], "roughness": 0.5, "shader": "shaders/creature.glsl", "reach": 0.7 if kind in ("turtle", "manta") else 0.25,
            "parameters": dict(creature=number, red=main_[0], green=main_[1], blue=main_[2], mark_red=mark[0], mark_green=mark[1], mark_blue=mark[2])}
    if kind == "jellyfish":
        data |= {"transparency": "fade", "double_sided": True}
    path = write(f"materials/{kind}_{look + 1}.material.json", data)
    name = f"{kind}_{sum(n.rsplit('_', 1)[0] == kind for n in entities) + 1}"
    entities[name] = {"transform": {"position": [round(float(q), 3) for q in position], "rotation": [round(lean[0], 1), round(turn, 1), round(lean[1], 1)], "scale": [round(size, 2)] * 3},
                      "mesh": {"source": f"meshes/{kind}.glb", "material": path, "parameters": {"yaw": round(turn, 1), "size": round(size, 2)}, **more}}
    if script:
        entities[name]["script"] = {"source": f"scripts/{script}.lua"}
    return name


def bottom_places():
    """Free places for what lives on the ground beside the route: kind, place, size."""
    dice = random.Random(99)
    for kind, count, gaps, sizes in (("clam", 14, (1.5, 2.6), (0.8, 1.5)), ("eels", 5, (0.3, 1.0), (0.9, 1.2)), ("octopus", 3, (1.7, 2.4), (1.0, 1.3)), ("moray", 7, (2.1, 2.9), (1.0, 1.5)), ("starfish_1", 22, (0.5, 2.4), (0.9, 1.7)), ("starfish_2", 12, (0.4, 2.0), (0.9, 1.5)),
                                     ("urchin", 26, (1.2, 2.8), (0.8, 1.4)), ("cucumber", 10, (0.4, 1.8), (0.9, 1.4)), ("crab", 22, (0.5, 2.0), (1.0, 1.7)), ("shrimp", 16, (1.6, 2.4), (1.2, 1.7)), ("slug", 12, (1.4, 2.2), (1.5, 2.4))):
        for i in range(count):
            a = 6.28318 * (i + dice.uniform(-0.35, 0.35)) / count + 0.37 * len(kind)
            side, gap = dice.choice((-1, 1)), dice.uniform(*gaps)
            x, z = beside(a, side * gap)
            while kind == "moray" and gap < 6 and land.at(x, z) < SAND + 1.1:  # in the wall, not on the sand
                gap += 0.1
                x, z = beside(a, side * gap)
            yield kind, a, x, z, dice.uniform(*sizes)


def sit(kind, x, z, size, turn, a=0.0):
    y = land.at(x, z)
    slope_x, slope_z = (land.at(x + 0.1, z) - land.at(x - 0.1, z)) / 0.2, (land.at(x, z + 0.1) - land.at(x, z - 0.1)) / 0.2
    t = math.radians(turn)
    right, back = slope_x * math.cos(t) - slope_z * math.sin(t), slope_x * math.sin(t) + slope_z * math.cos(t)
    lean = -math.degrees(math.atan(back)), math.degrees(math.atan(right))
    script = {"clam": "anemone", "crab": "crab", "eels": "worms"}.get(kind)
    if kind == "moray":  # out of the reef, toward the route
        rx, rz = (float(q) for q in route(a))
        turn, lean = math.degrees(math.atan2(-(rx - x), -(rz - z))), (4, 0)
        y += 0.05  # its tail is inside of the rock
    if kind in ("eels", "crab"):
        lean = (0, 0)
    creature(kind, (x, y + (0.05 if kind == "clam" else 0), z), size, turn, script=script, lean=lean, **({} if kind in ("clam", "octopus", "moray", "crab", "urchin") else {"casts_shadows": kind != "eels"}))


def animals():
    """Everything that is not a fish. What lives on the ground sits on it, turned as it is."""
    for kind, a, x, z, size in bottom_places():
        sit(kind, x, z, size, rng.uniform(0, 360), a)
    for kind, size, more in (("turtle", 1.0, dict(at=0.9, way=-1, speed=0.42, low=-6.6, high=-4.6, weave=0.9, beat=2.1, room=2.2, glides="true")), ("turtle", 0.8, dict(at=3.8, way=1, speed=0.62, low=-6.0, high=-3.6, weave=1.4, beat=2.6, room=2.0, glides="true")),
                             ("manta", 1.0, dict(at=2.3, way=-1, speed=0.95, low=-4.6, high=-3.0, weave=1.6, beat=1.5, room=3.6, over=1.6, bank=1.0, glides="true")),
                             ("shark", 1.0, dict(at=5.0, way=-1, speed=0.95, gap=1.5, low=-5.6, high=-3.6, weave=2.6, beat=3.4, room=3.2, over=1.2)), ("shark", 0.85, dict(at=1.6, way=1, speed=1.05, gap=-2.0, low=-5.4, high=-3.2, weave=2.6, beat=3.8, room=3.2, over=1.2)),
                             ("stingray", 1.3, dict(at=0.3, way=1, speed=0.45, low=-9.8, high=-9.3, weave=0.7, beat=7.0, over=0.14, room=1.2)), ("stingray", 1.6, dict(at=2.9, way=-1, speed=0.40, low=-9.8, high=-9.4, weave=0.8, beat=6.0, over=0.14, room=1.2)), ("stingray", 1.2, dict(at=4.7, way=1, speed=0.5, low=-9.8, high=-9.2, weave=0.6, beat=7.0, over=0.14, room=1.2))):
        x, z = beside(more["at"], 0)
        cruisers[creature(kind, (x, -6, z), size, script="cruiser")] = more
    for i in range(4):
        x, z = beside(rng.uniform(4.1, 5.6) if i < 2 else rng.uniform(0, 6.28), rng.uniform(-2.5, 3.5))
        creature("jellyfish", (x, rng.uniform(-5.0, -2.6), z), rng.uniform(0.7, 1.5), look=0, script="jellyfish", casts_shadows=False)


def anemones():
    """Large anemones with a family of clownfish each, and worms that hide. Both know how close the diver is."""
    kinds = [("anemone_1", (0.32, 0.24, 0.12), (0.62, 0.50, 0.42)), ("anemone_1", (0.38, 0.27, 0.15), (0.60, 0.62, 0.42)), ("anemone_2", (0.36, 0.28, 0.20), (0.62, 0.50, 0.60)), ("anemone_1", (0.26, 0.25, 0.14), (0.58, 0.62, 0.52)), ("anemone_2", (0.44, 0.33, 0.18), (0.75, 0.68, 0.48))]
    paths = [write(f"materials/anemone_{i + 1}.material.json", {"base_color": [1, 1, 1], "roughness": 0.4, "shader": "shaders/anemone.glsl", "reach": 0.4, **LEAF,
                   "parameters": dict(red=c[0], green=c[1], blue=c[2], tip_red=t[0], tip_green=t[1], tip_blue=t[2])}) for i, (_, c, t) in enumerate(kinds)]
    for i, (x, z, size) in enumerate(anemone_places()):
        kind = i % len(kinds)
        y = land.at(x, z)
        name = f"anemone_{i + 1}"
        entities[name] = {"transform": {"position": [round(x, 2), round(y - 0.085 * size, 3), round(z, 2)], "rotation": [0, rng.randrange(360), 0], "scale": [round(size, 2)] * 3},
                          "mesh": {"source": f"meshes/{kinds[kind][0]}.glb", "material": paths[kind], "parameters": {"size": round(size, 2)}}, "script": {"source": "scripts/anemone.lua"}}
        for k in range(rng.choice((3, 4, 5))):
            fish_name = f"clownfish_{sum(n.startswith('clownfish') for n in entities) + 1}"
            long = round(SPECIES["clownfish"][2] * 1.35 * (1.15 if k == 0 else rng.uniform(0.6, 0.9)), 3)
            entities[fish_name] = {"transform": {"position": [round(x, 2), round(y + 0.35 * size, 2), round(z, 2)], "scale": [long] * 3},
                                   "mesh": {"source": "meshes/clown.glb", "material": "materials/clownfish.material.json", "parameters": {"size": long}}, "script": {"source": "scripts/clownfish.lua"}}
            guests[fish_name] = {"home": f'"{name}"', "size": long, "around": round(0.30 * size, 2), "above": round(0.30 * size, 2)}
    write("materials/clownfish.material.json", {"base_color": [1, 1, 1], "roughness": 0.35, "transparency": "cutout", "shader": "shaders/swimmer.glsl", "parameters": {"species": 0}, "reach": 0.1})
    worm = [write(f"materials/worms_{i + 1}.material.json", {"base_color": [1, 1, 1], "roughness": 0.5, "shader": "shaders/worm.glsl", "reach": 0.2, "double_sided": True, "parameters": dict(red=c[0], green=c[1], blue=c[2])})
            for i, c in enumerate(((0.95, 0.12, 0.05), (0.05, 0.25, 0.95), (1.0, 0.62, 0.05), (0.75, 0.10, 0.75), (0.95, 0.90, 0.85)))]
    for i in range(60):
        a, side = 6.28318 * (i + rng.uniform(-0.4, 0.4)) / 60, rng.choice((-1, 1))
        x, z = beside(a, side * rng.uniform(2.2, 3.6))
        entities[f"worms_{i + 1}"] = {"transform": {"position": [round(x, 2), round(land.at(x, z) + rng.uniform(0.0, 0.06), 3), round(z, 2)], "rotation": [0, rng.randrange(360), 0], "scale": [round(rng.uniform(1.0, 1.7), 2)] * 3},
                                      "mesh": {"source": f"meshes/{rng.choice(('worms', 'feathers'))}.glb", "material": worm[i % 5], "casts_shadows": False}, "script": {"source": "scripts/worms.lua"}}


guests, cruisers = {}, {}


def animals_deep():
    """What lives on the slope. Fewer kinds than above, and larger ones."""
    global land
    land = whole  # everything from here on is about the whole ground
    dice = np.random.default_rng(17)
    x, z = out_there(60000, dice, 4.0)
    y, steep, _ = land.many(x, z)
    inside = np.hypot(x, z) < 98
    x, y, z, steep = (q[inside] for q in (x, y, z, steep))
    used = []

    def find(low, high, flat, apart=6.0):
        """A place at this depth, on sand or at a wall, that is not close to the last ones."""
        for k in dice.permutation(len(x)):
            if low < -y[k] < high and (steep[k] < 0.2 if flat else 0.7 < steep[k] < 1.6) and all(math.hypot(x[k] - a, z[k] - b) > apart for a, b in used):
                used.append((x[k], z[k]))
                return float(x[k]), float(z[k])
        raise SystemExit(f"no place between {low} and {high} m")

    before = len(entities)
    # Schools: how many, of which kind, how many fish, how high above the ground, width of the way, and the depth
    for count, kind, many, above, wide, long, speed, depths, flat in ((7, "anthias", 130, 0.9, 1.6, 1.0, 0.32, (12, 24), False), (3, "chromis", 100, 0.9, 1.6, 1.0, 0.28, (11, 17), False), (4, "snapper", 65, 1.6, 4.0, 3.4, 0.32, (22, 36), True),
                                                                      (3, "fusilier", 150, 4.5, 11.0, 9.0, 0.95, (18, 32), True), (3, "powder_tang", 20, 1.4, 3.5, 3.0, 0.35, (12, 20), False), (2, "sprat", 1500, 5.0, 3.0, 9.0, 0.75, (22, 32), True), (3, "sergeant", 26, 1.4, 3.0, 2.8, 0.35, (12, 20), False)):
        for _ in range(count):
            px, pz = find(*depths, flat)
            top = max(land.at(px + q[0], pz + q[2]) for q in (way(b * 0.2, wide, wide, 0) for b in range(32)))
            shoal(kind, many, (px, top + above, pz, wide * float(dice.uniform(0.8, 1.2)), wide * float(dice.uniform(0.8, 1.2))), 0.3 * wide ** 0.6, 0.6, long, speed * float(dice.choice((-1, 1))), 0.8 if long < 2 else 0.1, 0.4, 0.2)
    for species, count, depths, flat, more in (("hind", 7, (14, 38), False, dict(pace=0.16, reach=2.5, still=0.7, high=0.8, shy=0.8)), ("emperor", 6, (13, 30), False, dict(pace=0.28)), ("lionfish", 6, (16, 36), False, dict(pace=0.10, reach=1.5, still=0.8, high=1.0, shy=0.4)),
                                               ("triggerfish", 4, (14, 30), True, dict(pace=0.3, reach=4)), ("moorish_idol", 6, (12, 26), False, {}), ("butterfly", 6, (12, 28), False, {}), ("parrotfish", 3, (11, 18), False, dict(pace=0.42, reach=5))):
        for _ in range(count):
            swimmer(species, *find(*depths, flat, 3.0), float(dice.uniform(0.6, 1.6)), sizes=(1.1, 1.7) if species in ("hind", "triggerfish", "parrotfish") else (0.9, 1.25), **more)
    for kind, count, depths, flat, sizes in (("eels", 4, (14, 34), True, (1.0, 1.3)), ("clam", 5, (11, 18), True, (1.3, 2.2)), ("starfish_1", 8, (12, 38), True, (1.0, 1.8)), ("starfish_2", 6, (12, 36), True, (1.0, 1.6)), ("urchin", 10, (12, 34), True, (0.9, 1.6)),
                                             ("cucumber", 6, (13, 38), True, (1.1, 1.7)), ("octopus", 2, (13, 30), True, (1.1, 1.5))):
        for _ in range(count):
            px, pz = find(*depths, flat, 3.0)
            sit(kind, px, pz, float(dice.uniform(*sizes)), float(dice.uniform(0, 360)))
    # Closed ways of the large ones: the middle, how wide, and how deep
    middle = (56 * math.cos(BLUE), 56 * math.sin(BLUE))
    for kind, size, more in (("shark", 1.35, dict(at=0.5, way=1, speed=1.15, x=middle[0], z=middle[1], wide=26, low=-30, high=-19, weave=5, turns=3, beat=3.2, room=3.6, over=2.0)), ("shark", 1.1, dict(at=3.0, way=-1, speed=1.0, x=middle[0], z=middle[1], wide=17, low=-24, high=-14, weave=4, turns=2, beat=3.5, room=3.4, over=1.8)),
                             ("shark", 1.5, dict(at=4.4, way=1, speed=1.25, x=1.25 * middle[0], z=1.25 * middle[1], wide=22, low=-38, high=-30, weave=4, turns=3, beat=3.0, room=3.6, over=2.0)), ("manta", 1.5, dict(at=1.2, way=-1, speed=1.0, x=middle[0], z=middle[1], wide=21, low=-17, high=-9, weave=4, turns=2, beat=1.4, room=4.0, over=3.0, bank=1.0, glides="true")),
                             ("turtle", 1.1, dict(at=2.0, way=1, speed=0.5, x=0.8 * middle[0], z=0.8 * middle[1], wide=13, low=-15, high=-9, weave=2, turns=3, beat=2.2, room=2.2, over=1.4, glides="true")), ("stingray", 1.9, dict(at=5.5, way=-1, speed=0.42, x=middle[0], z=middle[1], wide=18, low=-45, high=-44, weave=3, turns=2, beat=6.0, over=0.16, room=1.2))):
        cruisers[creature(kind, (more["x"] + more["wide"], -12, more["z"]), size, script="cruiser")] = {k: round(v, 2) if isinstance(v, float) else v for k, v in more.items()}
    print(f"{len(entities) - before} entities live in the deep part")


def plankton():
    entities["plankton"] = {"swarm": {"look": "glow", "count": 9000, "fill": True, "around_camera": True, "box": [16, 9, 16], "speed": 0.015, "wind": [0.03, 0.0, 0.02], "turbulence": 0.25, "turbulence_size": 1.4, "size": 0.0045, "color": [0.75, 0.95, 1.0], "brightness": 0.5}}


def sights():
    """Where the tour dives down, one after another: how far away from it the diver stays, and how high above."""
    order = ("anemone", "clam", "anemone", "moray", "eels", "anemone", "octopus", "anemone", "clam", "anemone", "eels", "moray")
    found = []
    for i, kind in enumerate(order):
        middle = 0.30 + 6.28318 * i / len(order)
        near = [(abs((math.atan2(e["transform"]["position"][2], e["transform"]["position"][0]) - middle + math.pi) % 6.28318 - math.pi), n, e["transform"]["position"]) for n, e in entities.items() if n.rsplit("_", 1)[0] == kind and e["transform"]["position"][1] > -12 and math.hypot(e["transform"]["position"][0], e["transform"]["position"][2]) < 34 and n not in (q[0] for q in found)]
        gap, name, (x, y, z) = min(near)
        if gap < 0.22:
            found.append((name, kind, x, y, z))
    rows = [f'    {{name = "{n}", at = {math.atan2(z, x) % 6.28318:.3f}, position = vec3({x}, {y}, {z}), far = {SIGHTS[k][0]}, above = {SIGHTS[k][1]}, height = {SIGHTS[k][2]}}}' for n, k, x, y, z in found]
    table = lambda name, of: f"shared.{name} = {{\n" + ",\n".join(f"    {n} = {{{', '.join(f'{k} = {v}' for k, v in q.items())}}}" for n, q in of.items()) + "}\n"
    (ROOT / "scripts/fish.lua").write_text("-- Written by tools/make_scene.py: how large each fish is, and how it lives. scripts/swimmer.lua and others read this.\n"
                                           + table("swimmers", swimmers) + table("guests", guests) + table("cruisers", cruisers) + "shared.sights = {\n" + ",\n".join(rows) + "}\n")
    print(f"{len(found)} sights")


def diver():
    sights()
    x, z = route(0.0)
    entities["diver"] = {"transform": {"position": [round(float(x), 2), round(float(eye_height(0.0)), 2), round(float(z), 2)]}, "script": {"source": "scripts/diver.lua"}}
    entities["camera"] = {"parent": "diver", "camera": {"fov": 64, "near": 0.05, "far": 300, "bloom": 0.04, "exposure": 0.3},
                          "auto_exposure": {"strength": 0.45, "min": -2, "max": 2}, "film": {"look": "film", "contrast": 1.08, "saturation": 1.0, "shadows": [1.20, 1.0, 0.92], "highlights": [1.12, 1.0, 0.95], "vignette": 0.2}, "audio_listener": {}}
    entities["torch"] = {"parent": "camera", "transform": {"position": [0.22, -0.16, 0.0], "rotation": [1.5, 2.0, 0]}, "light": {"type": "spot", "color": [1.0, 0.95, 0.86], "intensity": 0, "range": 16, "inner_angle": 9, "outer_angle": 30, "shadows": False}}
    for side, x in (("left", -0.20), ("right", 0.20)):
        # Up is -Z of the emitter
        entities[f"bubbles_{side}"] = {"parent": "diver", "transform": {"position": [x, -0.24, -0.34], "rotation": [90, 0, 0]},
                                       "particles": {"look": "image", "image": "images/bubble.png", "rate": 0, "life": 3.2, "speed": 0.45, "spread": 34, "radius": 0.035, "gravity": -0.06, "drag": 1.1, "size": 0.010, "end_size": 0.024, "opacity": 0.8, "inherit": 0.5}}
    entities["sound_of_sea"] = {"audio_source": {"clip": "sounds/sea.ogg", "loop": True, "volume": 0.34, "group": "reef"}}
    entities["sound_of_reef"] = {"audio_source": {"clip": "sounds/crackle.ogg", "loop": True, "volume": 1.0, "group": "reef"}, "script": {"source": "scripts/reef_sounds.lua"}}


if __name__ == "__main__":
    water()
    plant()
    rubble()
    fish()
    anemones()
    animals()
    plant_deep()
    rubble_deep()
    animals_deep()
    plankton()
    diver()
    write("scenes/main.scene.json", {"entities": entities})
    write("project.json", {"name": "Reef", "main_scene": "scenes/main.scene.json", "width": 1920, "height": 1080, "capture_mouse": True, "mouse_smoothing": 40, "audio_groups": {"diver": 1, "reef": 1},
                           "actions": {"ahead": ["w", "-s", "up", "-down", "pad1_left_y"], "side": ["d", "-a", "right", "-left", "pad1_left_x"], "rise": ["space", "-ctrl", "e", "-q", "pad1_right_trigger", "-pad1_left_trigger"], "fast": ["shift", "pad1_left_stick"], "torch": ["f", "pad1_y"], "look_x": ["pad1_right_x"], "look_y": ["pad1_right_y"]}})
