"""Builds the meshes of plants, trunks, and stones. usage: make_meshes.py <sculta program> [name or start of a name...]

The lantern and the mushrooms are Sculta scripts of their own in meshes, and are built too.
"""
import concurrent.futures
import math
import os
import subprocess
import sys

from kit import MESHES, Piece, add, cross, polar, unit

OWN = ("lantern", "toadstools", "chanterelles")


def spray(p, root, turn, rise, long, wide, droop, sag, steps=6, roll=0.0, shift=0.0):
    """A flat branch. It hangs down along its way by droop, and at both sides by sag."""
    ahead, side = polar(turn, 0), add((0, 0, math.sin(roll)), polar(turn + math.pi / 2, 0), math.cos(roll))
    rows = []
    for i in range(steps + 1):
        t = i / steps
        at = add(add(root, ahead, long * t * math.cos(rise)), (0, 0, 1), long * (math.sin(rise) * t - droop * t * t + 0.35 * droop * max(0, t - 0.7)))
        half = wide * 0.5 * (0.25 + 0.75 * min(1, t * 2.6)) * (1 - 0.86 * max(0, (t - 0.35) / 0.65) ** 1.4)
        rows.append([add(add(at, side, half * k), (0, 0, 1), -sag * half * abs(k)) for k in (-1, 0, 1)])
    p.sheet(rows, 0.004, shift)


def branch(p, root, turn, rise, long, wide, droop):
    """A branch to be seen from close by: a stem, and small sprays along it that each lean their own way."""
    ahead = polar(turn, 0)
    way = lambda t: add(add(root, ahead, long * t * math.cos(rise)), (0, 0, 1), long * (math.sin(rise) * t - droop * t * t + 0.35 * droop * max(0, t - 0.7)))
    p.tube([way(t) for t in (0, 0.3, 0.6, 0.93)], 0.006 + 0.008 * long, 0.003, segs=5)
    count = max(3, round(long / 0.15))
    for i in range(count):
        t = 0.16 + 0.78 * (i + 0.5) / count
        size = wide * 0.62 * min(1, 0.45 + t * 1.8) * (1 - 0.62 * max(0, (t - 0.35) / 0.65) ** 1.4)
        for side in (-1, 1):
            own = size * p.rng.uniform(0.75, 1.2)
            spray(p, way(min(0.97, t + p.rng.uniform(-0.03, 0.03))), turn + side * p.rng.uniform(0.75, 1.1), p.rng.uniform(-0.40, 0.12), own, 0.10 + 0.22 * own, 0.30, 0.25, 2, side * p.rng.uniform(-0.2, 0.8), 2.0)
    spray(p, way(0.86), turn, -0.1, 0.12 + 0.16 * long, 0.13, 0.2, 0.3, 2, 0.0, 2.0)


def spruce(name, tall, spread, layers, bare, close=0.0):
    """Below the height of close, its branches can be seen from close by."""
    p = Piece(name, "A spruce", tall, seed=name.removesuffix("_near"))
    p.tube([(0, 0, -0.4), (0.02, 0, tall * 0.4), (0, 0.03, tall)], tall * 0.018 + 0.03, 0.02, segs=10)
    for i in range(5):  # roots
        a = i * 1.257 + p.rng.uniform(-0.3, 0.3)
        r = tall * 0.018
        p.tube([(r * 0.5 * math.cos(a), r * 0.5 * math.sin(a), 0.30), (r * 2.0 * math.cos(a), r * 2.0 * math.sin(a), 0.04), (r * 4.5 * math.cos(a + 0.2), r * 4.5 * math.sin(a + 0.2), -0.12)], r * 0.75, r * 0.25, segs=6)
    turn = 0
    for i in range(layers):
        t = i / (layers - 1)
        z = bare + (tall * 0.965 - bare) * t ** 0.92
        long = spread * (1 - t) ** 0.82 * (0.75 + 0.25 * min(1, t * 9)) + 0.13
        count = 7 if t < 0.55 else 6 if t < 0.85 else 4
        for k in range(count):
            turn += 2 * math.pi / count + p.rng.uniform(-0.22, 0.22)
            size = long * p.rng.uniform(0.78, 1.12)
            rise = math.radians(-14 + 46 * t + p.rng.uniform(-7, 7))
            root, wide = (0, 0, z + p.rng.uniform(-0.1, 0.1)), size * p.rng.uniform(0.50, 0.66)
            if z < close:
                branch(p, root, turn, rise, size, wide, 0.20 - 0.12 * t)
            else:
                spray(p, root, turn, rise, size, wide, 0.20 - 0.12 * t, 0.42)
        turn += 0.5
    for i in range(9):  # dead twigs below
        a, z = p.rng.uniform(0, 6.28), p.rng.uniform(0.7, bare + 0.4)
        way = polar(a, p.rng.uniform(-0.5, 0.1))
        p.tube([(0, 0, z), add((0, 0, z), way, 0.35), add((0, 0, z - 0.05), way, p.rng.uniform(0.5, 0.9))], 0.012, 0.003, segs=4)
    return p


def birch(name, tall, lean):
    p = Piece(name, "A birch", tall)
    trunk = [(lean * max(z / tall, 0) ** 1.6 * tall, 0.05 * math.sin(z * 0.9), z) for z in (-0.4, tall * 0.2, tall * 0.45, tall * 0.7, tall)]
    p.tube(trunk, 0.10 + tall * 0.006, 0.02, segs=10)
    turn = 0
    for i in range(26):
        t = 0.36 + 0.62 * i / 25
        z = tall * t
        at = (lean * t ** 1.6 * tall, 0.05 * math.sin(z * 0.9), z)
        turn += 2.4 + p.rng.uniform(-0.3, 0.3)
        long = (1.75 * (1 - t) + 0.45) * p.rng.uniform(0.8, 1.15)
        way = polar(turn, p.rng.uniform(0.35, 0.8))
        mid, end = add(at, way, long * 0.6), add(add(at, way, long), (0, 0, 1), -0.24 * long)
        p.tube([at, mid, end], 0.022 * (1.3 - t), 0.004, segs=4)
        for q in range(4):
            k = 0.35 + 0.22 * q
            here = add(at, way, long * k)
            spray(p, add(here, (0, 0, 0.08)), turn + p.rng.uniform(-1.3, 1.3), p.rng.uniform(-0.5, 0.3), p.rng.uniform(0.55, 0.85), 0.62, 0.45, 0.35, steps=3)
    return p


def fern(name, count, long):
    p = Piece(name, "A fern")
    for i in range(count):
        size = long * p.rng.uniform(0.7, 1.1)
        spray(p, (0, 0, 0.0), i * 2.399 + p.rng.uniform(-0.2, 0.2), math.radians(p.rng.uniform(48, 68)), size, size * 0.34, 0.62, 0.18, steps=7)
    return p


def berries(name):
    p = Piece(name, "A small bush of blueberries")
    for i in range(9):
        a = i * 2.4
        root = (0.05 * math.cos(a), 0.05 * math.sin(a), -0.01)
        way = polar(a, p.rng.uniform(0.7, 1.3))
        long = p.rng.uniform(0.14, 0.24)
        spray(p, root, a, p.rng.uniform(0.7, 1.25), long, 0.13, 0.35, 0.2, steps=2)
    return p


def rock(name, squash, bumps, subdiv=4):
    p = Piece(name, "A stone. Its middle is the origin, and it is about 1 m in each direction from there", smooth=50)
    p.shape(f'icosphere(1,subdiv={subdiv})|deform("noise",amount={bumps[0]},scale={bumps[1]},octaves={bumps[2]},seed={p.rng.randrange(999)})|scale({",".join(map(str, squash))})', "rock")
    return p


def trunk(long, crooked):
    """The way of a trunk along X. It has a corner every 6 cm, so that moss.glsl can lift cushions between them."""
    steps = max(8, round(long / 0.06))
    return [(long * (i / steps - 0.5), crooked * math.sin(math.pi * i / steps) * (1 + 0.4 * math.cos(5 * i / steps)), 0.5 * crooked * math.sin(2.6 * math.pi * i / steps)) for i in range(steps + 1)]


def fallen(name, long, r0, r1, limbs, roots, crooked=0.10):
    """A tree along X that a storm has thrown over, with its roots at -X. Its thin end is broken off."""
    p = Piece(name, "A tree that has fallen, along X, with its roots at -X", long, smooth=60)
    p.tube(trunk(long, crooked), r0, r1, segs=20)
    for i in range(limbs):
        t = 0.30 + 0.66 * i / max(1, limbs - 1)
        x, a = long * (t - 0.5), i * 2.4 + p.rng.uniform(-0.4, 0.4)
        way = (0.55, math.cos(a), math.sin(a))
        size = p.rng.uniform(0.25, 0.95) * (1.1 - 0.5 * t)
        root = (x, crooked * math.sin(math.pi * t), 0)
        p.tube([root, add(root, way, size * 0.6), add(add(root, way, size), (0.1, 0, -0.12 * size))], r1 * 0.42, r1 * 0.12, segs=6)
    for i in range(roots):
        a = i * 2 * math.pi / roots + p.rng.uniform(-0.2, 0.2)
        far = r0 * p.rng.uniform(3.0, 4.6)
        side = lambda k, x: (-long / 2 + x, k * math.cos(a), k * math.sin(a))
        p.tube([side(r0 * 0.3, 0.25), side(r0 * 1.3, 0.02), side(far * 0.7, -0.06), side(far, p.rng.uniform(-0.25, 0.12))], r0 * 0.42, r0 * 0.07, segs=7)
    return p


def fallen_birch(name, long, r0, r1, crooked):
    """Its thin bark comes off in curls, and most of its branches broke when it fell."""
    p = fallen(name, long, r0, r1, 0, 7, crooked)
    line = trunk(long, crooked)

    def middle(t):
        k = min(max(t, 0), 0.9999) * (len(line) - 1)
        a, b = line[int(k)], line[int(k) + 1]
        return tuple(x + (y - x) * (k - int(k)) for x, y in zip(a, b))

    thick = lambda t: r0 + (r1 - r0) * t
    round_ = lambda a: (0, math.cos(a), math.sin(a))
    for i in range(22):  # what is left of branches
        t, a = 0.16 + 0.80 * (i + p.rng.random()) / 22, i * 2.4 + p.rng.uniform(-0.5, 0.5)
        r, size = thick(t) * p.rng.uniform(0.16, 0.30), p.rng.uniform(0.04, 0.16)
        way = unit(add((p.rng.uniform(0.3, 0.9), 0, 0), round_(a)))
        root = add(middle(t), way, thick(t) * 0.5)
        p.tube([root, add(root, way, thick(t) * 0.5 + size)], r, r * 0.75, segs=7, round_=False)
        for _ in range(3):  # splinters where it broke
            off = add(add(root, way, thick(t) * 0.5 + size - 0.01), (p.rng.uniform(-1, 1), p.rng.uniform(-1, 1), p.rng.uniform(-1, 1)), r * 0.5)
            p.tube([off, add(off, way, p.rng.uniform(0.015, 0.05))], r * 0.35, r * 0.05, segs=4)
    for i in range(9):  # those that hold on, with twigs
        t, a = 0.34 + 0.62 * i / 8, i * 2.4 + 0.9 + p.rng.uniform(-0.4, 0.4)
        size, r = p.rng.uniform(0.45, 1.15) * (1.15 - 0.5 * t), thick(t) * 0.24
        at, way = middle(t), unit(add((0.55, 0, 0), round_(a)))
        path = [at]
        for _ in range(4):
            path.append(add(path[-1], way, size / 4))
            way = unit(add(way, (p.rng.uniform(-0.3, 0.3), p.rng.uniform(-0.3, 0.3), p.rng.uniform(-0.35, 0.2))))
        p.tube(path, r, r * 0.35, segs=6)
        for k in (2, 3, 3, 4):
            side = unit(add(way, (p.rng.uniform(-1, 1), p.rng.uniform(-1, 1), p.rng.uniform(-1, 0.6))))
            far = p.rng.uniform(0.10, 0.32)
            p.tube([path[k], add(path[k], side, far * 0.5), add(add(path[k], side, far), (0, 0, -0.12 * far))], r * 0.32, r * 0.10, segs=4)
    for i in range(7):  # the thin end broke too
        a = i * 0.9
        off = add(middle(0.995), round_(a), r1 * 0.55)
        p.tube([off, add(off, (1, 0.1 * math.cos(a), 0.1 * math.sin(a)), p.rng.uniform(0.05, 0.16))], r1 * 0.35, r1 * 0.05, segs=4)
    for i in range(46):  # curls of bark: they follow the trunk, and then roll away from it
        t, a, turn = p.rng.uniform(0.08, 0.95), p.rng.uniform(-0.6, math.pi + 0.6), p.rng.choice((-1, 1))
        wide, far, roll = p.rng.uniform(0.05, 0.24), p.rng.uniform(0.05, 0.13), p.rng.uniform(0.010, 0.030)
        roll = max(roll, far / 3.6)  # less than one turn, or it would go through itself
        outer, inner = [], []
        columns = [(k / 3, far * p.rng.uniform(0.65, 1.1)) for k in range(4)]
        steps = 9
        lines = []
        for k, reach in columns:
            here = t + (k - 0.5) * wide / long
            r = thick(here) + 0.002
            y, z, head = r * math.cos(a), r * math.sin(a), a + turn * math.pi / 2
            points = []
            for s in range(steps + 1):
                points.append((y, z, head))
                d = reach / steps
                head += turn * d * (1 / r if s < 2 else -1 / roll * min(1, (s - 1) / 4))
                y, z = y + d * math.cos(head), z + d * math.sin(head)
            lines.append((middle(here), points))
        for s in range(steps + 1):
            for rows, gap in ((outer, 0.0), (inner, -0.0022)):
                rows.append([(m[0], m[1] + q[s][0] + gap * turn * math.sin(q[s][2]), m[2] + q[s][1] - gap * turn * math.cos(q[s][2])) for m, q in lines])
        p.sheet(outer, 0.0012)
        p.sheet(inner, 0.0012, 2.0)
    return p


def log(name, long, r, stubs, crooked=0.0):
    """A trunk along X that somebody has cut."""
    p = Piece(name, "A trunk that lies along X", long, smooth=60)
    p.tube(trunk(long, crooked), r * 1.03, r * 0.94, segs=20, round_=False)
    for i in range(stubs):
        x, a = p.rng.uniform(-long * 0.4, long * 0.4), p.rng.uniform(0.3, 2.8)
        way = (0.35, math.cos(a), math.sin(a))
        p.tube([(x, 0, 0), add((x, 0, 0), way, r + p.rng.uniform(0.05, 0.22))], r * 0.24, r * 0.15, segs=7, round_=False)
    for s in (-1, 1):
        p.shape(f"cyl({r * (0.90 if s < 0 else 0.84):.3f},0.02,segs=20,axis=x)|move({s * (long / 2 + 0.004):.3f},0,0)", "board")
    return p


def stump(name):
    p = Piece(name, "A stump with roots", 1.0, smooth=60)
    p.shape("cone(0.31,0.23,0.62,segs=22)|deform(\"noise\",amount=0.03,scale=4,octaves=2,seed=3)|move(0,0,0.06)", "bark", ([(0, 0, -0.25), (0, 0, 0.37)], 0.27))
    for i in range(7):
        a = i * 0.9 + p.rng.uniform(-0.2, 0.2)
        far = p.rng.uniform(0.55, 0.85)
        p.tube([(0.16 * math.cos(a), 0.16 * math.sin(a), 0.16), (0.36 * math.cos(a), 0.36 * math.sin(a), 0.0), (far * math.cos(a + 0.2), far * math.sin(a + 0.2), -0.14)], 0.10, 0.03, segs=8)
    p.shape("cyl(0.205,0.02,segs=22)|move(0,0,0.372)", "board")
    return p


def flume(name):
    """Half of a hollow trunk along Y that water runs through. The bottom of its inside is the origin."""
    p = Piece(name, "Half of a hollow trunk along Y, open at the top, that water runs through", 1.3, smooth=40)
    loop = [(0.245 * math.cos(math.pi * i / 14), 0.15 - 0.245 * math.sin(math.pi * i / 14)) for i in range(15)] + [(0.155 * math.cos(math.pi * i / 14), 0.155 - 0.155 * math.sin(math.pi * i / 14)) for i in range(14, -1, -1)]
    p.shape(f'extrude2d([{",".join(f"({x:.4f},{y:.4f})" for x, y in loop)}],-0.65,0.65,plane="xz")', "bark", ([(0, -0.65, 0.15), (0, 0.65, 0.15)], 0.24))
    return p


def bench(name):
    p = Piece(name, "Half of a trunk along X on two short logs, 0.42 m high", 1.7, smooth=40)
    loop = ",".join(f"({0.19 * math.cos(math.pi * i / 10):.4f},{-0.13 * math.sin(math.pi * i / 10):.4f})" for i in range(10, -1, -1))
    p.shape(f'extrude2d([{loop}],-0.85,0.85,plane="yz")|move(0,0,0.405)', "bark", ([(-0.85, 0, 0.35), (0.85, 0, 0.35)], 0.17))
    for x in (-0.55, 0.55):
        p.tube([(x, 0, -0.15), (x, 0, 0.32)], 0.12, 0.12, segs=14, round_=False)
    p.shape("box(1.69,0.372,0.02,at=(0,0,0.40))", "board")
    return p


def flame(name):
    """Upright sheets that cross each other."""
    p = Piece(name, "Sheets for the flames of a camp fire, 0.75 m high")
    for i in range(4):
        c, s = 0.27 * math.cos(i * math.pi / 4), 0.27 * math.sin(i * math.pi / 4)
        p.sheet([[(c * k, s * k, z) for k in (-1, 0, 1)] for z in (0, 0.25, 0.5, 0.75)], 0.001)
    return p


def cottage():
    """A wooden cottage, 9 by 6 meters. The door is toward -Y. Each surface is a mesh."""
    def one(name, *shapes):
        p = Piece("cottage_" + name, "A part of the cottage", smooth=30)
        for text in shapes:
            p.shape(text, "board")
        return p
    both = (-1, 1)
    yield one("base", "box(9.1,6.1,1.6,at=(0,0,-0.35))", "box(1.8,1.0,0.9,at=(0,-3.5,-0.05))", "box(0.7,0.7,1.5,at=(1.6,0.4,5.1))")
    yield one("walls", 'extrude2d([(-3,0.4),(3,0.4),(3,3.1),(0,5.0),(-3,3.1)],-4.5,4.5,plane="yz")')
    yield one("roof", *(f"box(9.9,3.95,0.14,at=(0,0,0))|rot({32.3 * s},0,0)|move(0,{-1.66 * s},4.03)" for s in both))
    yield one("glass", *(f"box(1.0,0.1,1.15,at=({x},{3.02 * t},1.9))" for x in (-2.7, 2.7) for t in both), *(f"box(0.1,1.0,1.15,at=({4.52 * s},0,1.9))" for s in both))
    yield one("trim", *(f"box(0.18,0.18,2.75,at=({4.48 * s},{2.98 * t},1.75))" for s in both for t in both),
              *(f"box(1.25,0.08,0.13,at=({x},{3.03 * t},{z}))" for x in (-2.7, 2.7) for t in both for z in (1.28, 2.52)),
              *(f"box(0.12,0.08,1.3,at=({x + d},{3.04 * t},1.9))" for x in (-2.7, 2.7) for t in both for d in (-0.56, 0, 0.56)),
              *(f"box(1.1,0.085,0.05,at=({x},{3.035 * t},1.95))" for x in (-2.7, 2.7) for t in both),
              *(f"box(0.08,1.25,0.13,at=({4.53 * s},0,{z}))" for s in both for z in (1.28, 2.52)), "box(1.1,0.12,2.2,at=(0,-3.0,1.5))")


def pieces():
    yield spruce("spruce_1", 9.5, 1.95, 24, 1.3)
    yield spruce("spruce_2", 12.5, 2.2, 28, 2.2)
    yield spruce("spruce_3", 4.2, 1.25, 16, 0.25)
    yield spruce("spruce_1_near", 9.5, 1.95, 24, 1.3, 4.6)
    yield spruce("spruce_2_near", 12.5, 2.2, 28, 2.2, 5.0)
    yield spruce("spruce_3_near", 4.2, 1.25, 16, 0.25, 3.4)
    yield birch("birch_1", 7.5, 0.05)
    yield birch("birch_2", 8.5, -0.10)
    yield fern("fern_1", 13, 0.75)
    yield fern("fern_2", 9, 0.5)
    yield berries("berries")
    yield rock("rock_1", (1, 1, 1), (0.16, 1.4, 3))
    yield rock("rock_2", (1.1, 0.95, 0.78), (0.28, 1.2, 4))
    yield rock("rock_3", (1.25, 0.9, 0.62), (0.30, 1.6, 4))
    yield rock("slab", (1.15, 0.92, 0.17), (0.16, 1.5, 4))
    yield rock("pebble", (1.2, 0.9, 0.55), (0.12, 1.2, 1), subdiv=2)
    yield log("log_fall", 2.7, 0.17, 3)
    yield log("log_old", 5.2, 0.27, 6, 0.05)
    yield fallen("fallen_spruce", 6.2, 0.20, 0.10, 13, 11)
    yield fallen_birch("fallen_birch", 5.8, 0.12, 0.045, 0.16)
    yield log("log_bridge", 2.7, 0.105, 0)
    yield log("log_fire", 0.62, 0.05, 0)
    yield stump("stump")
    yield flume("flume")
    yield bench("bench")
    yield flame("flame")
    yield from cottage()


def one(name):
    os.nice(10)
    if name in OWN:
        run = subprocess.run([sys.argv[1], "eval", "--strict", "--scene", "--out", MESHES / f"{name}.glb", MESHES / f"{name}.sculta"], capture_output=True, text=True)
        return f"{name}: " + ("FAILED " + (run.stdout + run.stderr)[-600:] if run.returncode else "done")
    return next(p for p in pieces() if p.name == name).build(sys.argv[1])


if __name__ == "__main__":
    names = [p.name for p in pieces()] + list(OWN)
    names = [n for n in names if not sys.argv[2:] or any(n.startswith(w) for w in sys.argv[2:])]
    with concurrent.futures.ProcessPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        lines = list(pool.map(one, names))
    print("\n".join(lines))
    sys.exit(any("FAILED" in line for line in lines))
