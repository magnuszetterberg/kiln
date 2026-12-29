"""What grows around the house and stands there: bare trees, grass, weeds, a fence, and a swing."""
import math
import random

from plan import DEPTH, GROUND, WIDTH
from shapes import bar, box, num, points, tup

GATE = 6.05          # where the path from the porch meets the fence
LAND = (260.0, 12.0)  # the size of the landscape, and from its lowest point to its highest
LOW = GROUND - 2.0
FENCE = (-9.0, 19.5, -12.0, 17.0)  # x0, x1, y0, y1
NAMES = set()
LIMB = []            # the path of the limb that the swing hangs from, filled in by garden()


def add(a, b, k=1.0):
    return tuple(a[i] + b[i] * k for i in range(3))


def unit(v):
    size = math.sqrt(sum(q * q for q in v)) or 1
    return tuple(q / size for q in v)


def twig(p, kind, path, r0, r1, sides):
    """A branch that gets thinner toward its end."""
    loop = [(r0 * math.cos(2 * math.pi * i / sides), r0 * math.sin(2 * math.pi * i / sides)) for i in range(sides)]
    p.add(kind, f"sweep({points(loop)},[{','.join(tup(q) for q in path)}],scale_end={num(max(0.12, r1 / r0))})")


def grow(p, rng, start, way, length, r, level, lift, crooked, kind="bark", most=(9, 6, 5, 4), first=0.35):
    """A branch, and those that grow from it. lift bends them up, or down below zero."""
    steps = (4, 5, 7, 8, 9)[level]
    path, d = [start], unit(way)
    for i in range(steps):
        d = unit(add(d, (rng.gauss(0, crooked), rng.gauss(0, crooked), rng.gauss(0, crooked * 0.7) + lift * (1 if level else -1.5))))
        path.append(add(path[-1], d, length / steps))
    end = r * (0.30 if level else 0.15)
    twig(p, kind, path, r, end, (3, 3, 5, 7, 11)[level])
    if not level:
        return path
    count = rng.randint(most[-level] - 1, most[-level] + 1)
    turn = rng.uniform(0, 360)
    for i in range(count):
        t = first + (1 - first) * (i + rng.uniform(0.2, 0.8)) / count
        k = min(steps - 1, int(t * steps))
        here = add(path[k], add(path[k + 1], path[k], -1), t * steps - k)
        along = unit(add(path[k + 1], path[k], -1))
        turn += 137.5 + rng.uniform(-30, 30)
        side = unit((along[1] + 0.01, -along[0], 0.02))
        up = (along[1] * side[2] - along[2] * side[1], along[2] * side[0] - along[0] * side[2], along[0] * side[1] - along[1] * side[0])
        out = add(tuple(q * math.cos(math.radians(turn)) for q in side), up, math.sin(math.radians(turn)))
        open_ = math.radians(rng.uniform(35, 68))
        new = unit(add(tuple(q * math.cos(open_) for q in along), out, math.sin(open_)))
        thick = r * (1 - 0.58 * t)
        grow(p, rng, add(here, new, thick * 0.3), new, length * rng.uniform(0.40, 0.72) * (1.15 - 0.45 * t), thick * rng.uniform(0.42, 0.60), level - 1, lift, crooked * 1.08, kind, most, 0.25)
    return path


def blades(p, rng, count, wide, low, high, kind="grass", spread=0.05, lean=26):
    """A tuft: thin blades that bend over, each in its own direction."""
    for _ in range(count):
        h, w = rng.uniform(low, high), wide * rng.uniform(0.7, 1.3)
        bend = rng.uniform(0.10, 0.55) * h
        left, right = [], []
        for i in range(4):
            t = i / 4
            x, z = bend * t * t, h * t * (1 - 0.12 * t * bend / h)
            left.append((x - w * (1 - t * 0.75), z)), right.append((x + w * (1 - t * 0.75), z))
        loop = right + [(bend, h * (1 - 0.12 * bend / h))] + left[::-1]
        place = (rng.gauss(0, spread), rng.gauss(0, spread), -0.02)
        p.add(kind, f'extrude2d({points(loop)},-0.0006,0.0006,plane="xz")|rot({num(rng.uniform(-lean, lean))},0,{num(rng.uniform(0, 360))})|move({",".join(num(q) for q in place)})')


def garden(piece):
    def new(name, note, **more):
        NAMES.add(name)
        return piece(name, note, **more)

    rng = random.Random("trees")
    p = new("tree_old", "The old tree beside the house. One thick limb carries the swing", smooth=60)
    trunk = grow(p, rng, (0, 0, -0.25), (0.05, 0.02, 1), 5.6, 0.36, 4, 0.03, 0.15, most=(9, 6, 5, 4), first=0.52)
    LIMB[:] = grow(p, rng, add(trunk[5], (0.05, 0, 0)), (1, -0.12, 0.10), 4.4, 0.17, 3, 0.0, 0.07, most=(8, 5, 4), first=0.62)
    for i in range(6):  # roots
        a = i * 1.05 + 0.3
        path = [(0.16 * math.cos(a), 0.16 * math.sin(a), 0.34), (0.46 * math.cos(a), 0.46 * math.sin(a), 0.07), (0.95 * math.cos(a + 0.2), 0.95 * math.sin(a + 0.2), -0.09)]
        twig(p, "bark", path, 0.14, 0.04, 6)
    for i, (tall, r, lift, crooked) in enumerate(((5.0, 0.20, 0.05, 0.16), (6.4, 0.22, 0.08, 0.13), (4.2, 0.17, 0.01, 0.22))):
        p = new(f"tree_{i + 1}", "A bare tree", smooth=60)
        grow(p, rng, (0, 0, -0.3), (rng.uniform(-0.1, 0.1), rng.uniform(-0.1, 0.1), 1), tall, r, 4, lift, crooked, most=(8, 5, 4, 3))
    for i, (tall, r, lift, crooked) in enumerate(((5.2, 0.20, 0.05, 0.16), (6.6, 0.22, 0.09, 0.12), (4.4, 0.18, 0.01, 0.22))):
        p = new(f"wood_{i + 1}", "A bare tree for the distance, with fewer twigs", smooth=60)
        grow(p, rng, (0, 0, -0.3), (rng.uniform(-0.1, 0.1), rng.uniform(-0.1, 0.1), 1), tall, r, 3, lift, crooked, most=(8, 5, 4))
    for i in range(2):
        p = new(f"bush_{i + 1}", "A tangle of thin branches", smooth=60)
        for k in range(9):
            a = k * 0.72 + rng.uniform(-0.3, 0.3)
            grow(p, rng, (0.08 * math.cos(a), 0.08 * math.sin(a), -0.05), (math.cos(a), math.sin(a), rng.uniform(0.7, 1.9)), rng.uniform(0.8, 1.35), 0.013, 2, -0.03, 0.22, most=(6, 5))

    for i, (count, low, high) in enumerate(((13, 0.22, 0.62), (15, 0.10, 0.30), (9, 0.45, 0.85))):
        p = new(f"grass_{i + 1}", "A tuft of dry grass")
        blades(p, rng, count, 0.0042, low, high, spread=0.055 if i < 2 else 0.04, lean=28 if i < 2 else 16)
    p = new("weed", "Dead stalks with seed heads", smooth=60)
    for _ in range(4):
        a, tall = rng.uniform(0, 6.28), rng.uniform(0.6, 1.05)
        top = (0.16 * math.cos(a), 0.16 * math.sin(a), tall)
        twig(p, "grass", [(0.02 * math.cos(a), 0.02 * math.sin(a), -0.03), (0.07 * math.cos(a), 0.07 * math.sin(a), tall * 0.55), top], 0.0042, 0.002, 4)
        for k in range(9):
            b = k * 0.698 + rng.uniform(-0.2, 0.2)
            tip = add(top, (0.055 * math.cos(b), 0.055 * math.sin(b), rng.uniform(0.05, 0.08)))
            twig(p, "grass", [add(top, (0.004 * math.cos(b), 0.004 * math.sin(b), 0.001)), tip], 0.0013, 0.001, 3)
            p.add("grass", f"icosphere(0.0085,subdiv=1)|move({','.join(num(q) for q in add(tip, (0, 0, 0.008)))})")

    for name, lost, note in (("fence_1", (), "A length of picket fence"), ("fence_2", (3, 9, 10), "A length of picket fence with gaps"), ("fence_3", (1, 5, 6, 7, 12, 13), "What is left of a picket fence")):
        p = new(name, note)
        rng = random.Random(name)
        p.add("outside_paint", box(-0.05, -0.05, -0.4, 0.05, 0.05, 1.08))
        for z in (0.26, 0.80):
            if not (name == "fence_3" and z > 0.5):
                p.add("outside_paint", box(0.052, -0.02, z, 2.395, 0.02, z + 0.075, (0, rng.uniform(-0.7, 0.7), 0)))
        for i in range(15):
            if i in lost:
                continue
            x, h, tilt = 0.145 + 0.152 * i, 0.98 + rng.uniform(-0.02, 0.02), rng.gauss(0, 1.3) * (4 if rng.random() < 0.12 else 1)
            loop = [(-0.036, 0.06), (0.036, 0.06), (0.036, h - 0.06), (0, h), (-0.036, h - 0.06)]
            p.add("outside_paint", f'extrude2d({points(loop)},0.0225,0.040,plane="xz")|rot(0,{num(tilt)},0)|move({num(x)},0,0)')
    p = new("gate", "The gate of the garden. Its hinge is at the origin")
    for z in (0.22, 0.80):
        p.add("outside_paint", box(0.0, -0.02, z, 1.10, 0.02, z + 0.08))
    p.add("outside_paint", bar((0.05, 0.034, 0.30), (1.05, 0.034, 0.80), 0.07, 0.022))
    for i in range(8):
        h = 0.94 + 0.10 * math.sin(math.pi * i / 7)
        loop = [(-0.036, 0.06), (0.036, 0.06), (0.036, h - 0.06), (0, h), (-0.036, h - 0.06)]
        p.add("outside_paint", f'extrude2d({points(loop)},-0.040,-0.0225,plane="xz")|move({num(0.05 + 0.143 * i)},0,0)')

    p = new("swing", "A swing: a board on two ropes. The origin is where the ropes hold on", smooth=60)
    for x in (-0.24, 0.24):
        low = -2.42 + (0.10 if x > 0 else 0)
        p.add("rope", f"tube([({x},0,0.10),({x},0.004,-1.2),({x},0,{num(low - 0.06)})],r=0.011)")
    p.add("pine", box(-0.31, -0.10, -2.40, 0.31, 0.10, -2.365, (0, -11.5, 0)))


def height(x, y):
    """The ground at a place of the plan, in meters. Level around the house, and hilly farther away."""
    dx, dy = max(-2.5 - x, 0, x - WIDTH - 2.5), max(-4.5 - y, 0, y - DEPTH - 4.0)
    far = math.hypot(dx, dy)
    wave = 0.55 * math.sin(x * 0.071 + 1.3) * math.cos(y * 0.063) + 0.30 * math.sin(x * 0.151 - y * 0.117 + 0.4) + 0.10 * math.sin(x * 0.43 + 2) * math.sin(y * 0.39)
    k = min(1, far / 30)
    return GROUND + k * k * (3 - 2 * k) * wave + 2.6 * max(0, min(1, (far - 30) / 60)) ** 1.5 + 0.03 * min(1, far / 3) * math.sin(x * 1.3) * math.cos(y * 1.1)


def bare(x, y):
    """How bare the soil is, from 0 to 1: below the house, on the path, and where people walked."""
    def near(x0, y0, x1, y1, soft):
        return max(0.0, 1 - math.hypot(max(x0 - x, 0, x - x1), max(y0 - y, 0, y - y1)) / soft)
    wander = GATE + 0.35 * math.sin(y * 0.55) * min(1, max(0, -4 - y) / 3)
    path = max(0.0, 1.25 - abs(x - wander) / (0.55 + 0.15 * math.sin(y * 1.9))) if -40 < y < -2 else 0.0
    return min(1.0, max(near(-0.1, -0.1, WIDTH + 0.1, DEPTH + 0.1, 0.35), near(4.2, -2.6, WIDTH, 0, 0.5), near(3.4, DEPTH, 8.2, 12.2, 0.25), path))
