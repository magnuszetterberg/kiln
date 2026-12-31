"""Everything that grows on the reef: corals, sponges, sea fans, anemones, and the rocks below them."""
import math

from kit import Piece, across, add, cross, num, polar, sub, unit

PI = math.pi
# Kinds, which the shaders know as the whole part of V
STEM, TIP, POLYP = 0, 1, 2


def bent(rng, start, way, long, steps=4, crooked=0.12, lift=0.0):
    """A path that wanders from its way, and turns up by lift."""
    path, here, step = [start], start, long / steps
    for _ in range(steps):
        way = unit((way[0] + rng.gauss(0, crooked), way[1] + rng.gauss(0, crooked), way[2] + rng.gauss(0, crooked) + lift))
        here = add(here, way, step)
        path.append(here)
    return path, way


def branching(p, start, way, long, r, level, spread, lift, crooked, shrink, forks, depth=0, levels=None, segs=6):
    rng = p.rng
    levels = levels or level
    path, out = bent(rng, start, way, long * rng.uniform(0.8, 1.2), 3, crooked, lift)
    u0, u1 = depth / (levels + 1), (depth + 1) / (levels + 1)
    # Flat ends: a round one has twice as many triangles as the whole branch, and nearly all are inside of a joint. The tips of
    # these corals end in a small cup, which is as blunt
    p.tube(path, r, r * (0.72 if level else 0.38), STEM, segs, u0, u1, round_=False)
    if not level:
        return
    first = rng.uniform(0, 2 * PI)
    count = rng.choice(forks)
    for i in range(count):
        side, up = across(out)
        a = first + 2 * PI * i / count + rng.uniform(-0.4, 0.4)
        lean = spread * rng.uniform(0.6, 1.25)
        new = add(tuple(c * math.cos(lean) for c in out), add(tuple(c * math.cos(a) for c in side), up, math.sin(a)), math.sin(lean))
        at = path[-1] if i < 2 else path[-2]
        branching(p, add(at, new, -r * 0.6), unit(new), long * shrink, r * 0.74, level - 1, spread, lift, crooked, shrink, forks, depth + 1, levels, segs)


def staghorn(name, note, arms, long, r, level, spread, lift, forks=(2, 3), shrink=0.8, rise=(0.35, 1.2)):
    p = Piece(name, note)
    for i in range(arms):
        a = 2 * PI * i / arms + p.rng.uniform(-0.4, 0.4)
        branching(p, (0.05 * math.cos(a), 0.05 * math.sin(a), -0.08), polar(a, p.rng.uniform(*rise)), long, r, level, spread, lift, 0.10, shrink, forks)
    return p


def table(name, wide, tiers=1):
    p = Piece(name, "A table coral: a flat plate on a stalk, covered with small branches")
    rng = p.rng
    for tier in range(tiers):
        high = 0.32 * wide * (0.75 + 0.75 * tier) + 0.08
        size = wide * (1 - 0.32 * tier)
        mx, my = (rng.uniform(-0.2, 0.2) * wide * tier for _ in range(2))
        lobes = [(rng.uniform(0, 2 * PI), rng.uniform(0.05, 0.12)) for _ in range(5)]
        edge = lambda a: size * (1 + sum(k * math.cos((n + 2) * a + b) for n, (b, k) in enumerate(lobes)))
        level = lambda q, a: high + 0.10 * size * q ** 2 + 0.03 * size * math.sin(3 * a + tier) * q
        rows = [[(mx + edge(a) * q * math.cos(a), my + edge(a) * q * math.sin(a), level(q, a)) for a in (2 * PI * k / 54 for k in range(54))] for q in (0.02, 0.2, 0.4, 0.6, 0.78, 0.92, 1.0)]
        p.sheet(rows, 0.012 + 0.008 * wide, STEM, closed=True)
        p.tube([(0, 0, -0.1), (mx * 0.4, my * 0.4, high * 0.5), (mx, my, high)], 0.13 * wide, 0.20 * wide, STEM, 9, 0, 0.1)
        # Hundreds of short branches stand close together, and those at the edge reach out, so that no plate is to be seen from above
        count, ends = int(1500 / (1 + 0.6 * tier)), int(230 / (1 + 0.4 * tier))
        for i in range(count + ends):
            rim = i >= count
            q, a = (rng.uniform(0.93, 1.0), 2 * PI * (i - count + rng.random()) / ends) if rim else (math.sqrt((i + 0.5) / count) * 0.97, i * 2.39996)
            at = (mx + edge(a) * q * math.cos(a), my + edge(a) * q * math.sin(a), level(q, a))
            out = unit((math.cos(a) * (1.3 if rim else 0.5 * q) + rng.gauss(0, 0.25), math.sin(a) * (1.3 if rim else 0.5 * q) + rng.gauss(0, 0.25), 0.45 if rim else 1.1))
            at = add(at, (0, 0, 0.006))  # or they would show below the plate
            p.tube([at, add(at, out, rng.uniform(0.022, 0.048) * (1.5 if rim else 1) * (0.6 + 0.4 * wide))], 0.0095 * (0.6 + 0.4 * wide), 0.0048, TIP, 4, 0.35, 1, round_=False)
    return p


def cauliflower(name, note, wide, count, r, knobs=2):
    p = Piece(name, note)
    rng = p.rng
    for i in range(count):
        rise = math.asin(min(1, (i + 0.5) / count * 0.98 + 0.02))
        a = i * 2.39996
        way = polar(a, rise)
        end = tuple(c * wide * rng.uniform(0.85, 1.08) for c in way)
        path = [tuple(c * 0.1 for c in end), add(tuple(c * 0.55 for c in end), (rng.gauss(0, 0.02), rng.gauss(0, 0.02), 0.01)), end]
        p.tube(path, r * 0.75, r, STEM, 6, 0, 0.8, round_=knobs < 2)
        for _ in range(knobs):
            out = unit(add(way, (rng.gauss(0, 0.5), rng.gauss(0, 0.5), rng.gauss(0, 0.4))))
            p.tube([add(end, way, -r), add(add(end, way, -r), out, r * 2.4)], r * 0.8, r * 0.6, TIP, 5, 0.7, 1)
    return p


def mound(name, note, wide, high, lobes=0, bumps=(0.10, 1.2, 3), subdiv=4):
    p = Piece(name, note)
    top = lambda q: q[:, 2] / high
    p.ball((0, 0, 0), wide, STEM, subdiv, (1, 1, high / wide), top, (bumps[0] * wide, bumps[1] / wide, bumps[2]))
    for i in range(lobes):
        a, q = i * 2.4 + p.rng.uniform(-0.3, 0.3), math.sqrt((i + 0.6) / lobes) * 0.85 * wide
        r = wide * p.rng.uniform(0.18, 0.40)
        p.ball((q * math.cos(a), q * math.sin(a), high * (1 - 0.7 * (q / wide) ** 2) - r * 0.35), r, STEM, 2 if wide < 0.6 else 3, (1, 1, 1.15), top, (0.24 * r, 1.7 / r, 3))
    return p


def cabbage(name, wide, leaves):
    p = Piece(name, "A plate coral: wide, low leaves that overlap like tiles")
    rng = p.rng
    for i in range(leaves):
        q = (i + 0.5) / leaves
        a, r = i * 2.39996, wide * (0.12 + 0.62 * q)
        lean, high = 0.75 + 0.60 * q, wide * rng.uniform(0.45, 0.85) * (1 - 0.25 * q)
        half, wave, turn = rng.uniform(1.0, 1.7) * (1.2 - 0.5 * q), rng.uniform(0, 6), rng.uniform(-0.2, 0.2)
        rows = []
        for j in range(7):
            t = j / 6
            row = []
            for k in range(25):
                s = k / 24 * 2 - 1
                b = a + turn + s * half * (0.6 + 0.4 * t)
                out = r * 0.45 + high * math.sin(lean) * t + 0.07 * wide * t * t * math.sin(5 * s + wave) + 0.03 * wide * t * t * math.sin(13 * s + 2 * wave)
                up = high * math.cos(lean) * t * (1 - 0.35 * s * s) + 0.035 * wide * t * math.sin(9 * s + 2 * wave)
                row.append((out * math.cos(b), out * math.sin(b), up - 0.03))
            rows.append(row)
        p.sheet(rows, 0.010 + 0.007 * wide, STEM)
    return p


def fan(name, high, seed):
    """Grows toward random places in its outline, one short step at a time, as roots and veins do."""
    p = Piece(name, "A sea fan: a flat net of branches, across the current", seed=seed)
    rng = p.rng
    inside = lambda x, z: (x / (0.62 * high)) ** 2 + ((z - 0.56 * high) / (0.46 * high)) ** 2 < 1 + 0.12 * math.sin(7 * math.atan2(z - 0.5 * high, x) + 1)
    goals = [q for q in ((rng.uniform(-0.75, 0.75) * high, rng.uniform(0.05, 1.1) * high) for _ in range(2600)) if inside(*q)]
    nodes, parent, step = [(0.0, 0.0), (0.0, 0.05 * high)], [-1, 0], 0.030 * high
    for _ in range(70):
        pulls = {}
        for g in goals:
            i = min(range(len(nodes)), key=lambda k: (nodes[k][0] - g[0]) ** 2 + (nodes[k][1] - g[1]) ** 2)
            gap = math.dist(nodes[i], g)
            if gap < 0.45 * high:
                x, z = pulls.get(i, (0, 0))
                pulls[i] = (x + (g[0] - nodes[i][0]) / gap, z + (g[1] - nodes[i][1]) / gap)
        if not pulls:
            break
        for i, (x, z) in pulls.items():
            size = math.hypot(x, z) or 1
            nodes.append((nodes[i][0] + x / size * step + rng.gauss(0, 0.1) * step, nodes[i][1] + z / size * step))
            parent.append(i)
        fresh = nodes[-len(pulls):]
        goals = [g for g in goals if min(math.dist(g, n) for n in fresh) > 0.95 * step]
        if len(nodes) > 1500:
            break
    children = {}
    for i, q in enumerate(parent):
        children.setdefault(q, []).append(i)
    weight = [1] * len(nodes)
    for i in range(len(nodes) - 1, 0, -1):
        weight[parent[i]] += weight[i]
    place = lambda i: (nodes[i][0], 0.04 * high * math.sin(4 * nodes[i][0] / high) + 0.02 * high * math.sin(9 * nodes[i][1] / high), nodes[i][1] - 0.04)
    thick = lambda i: high * (0.0032 + 0.00125 * math.sqrt(weight[i]))
    # Each line goes on along its heaviest branch, so there are few, long shapes
    todo = [(0, 0)]
    while todo:
        before, i = todo.pop()
        path = [before] if before != i else []
        while True:
            path.append(i)
            next_ = sorted(children.get(i, []), key=lambda k: -weight[k])
            if not next_:
                break
            todo += [(i, k) for k in next_[1:]]
            i = next_[0]
        if len(path) > 1:
            line = [place(k) for k in path]
            if len(line) > 5:
                line = line[:1] + line[1:-1:2] + line[-1:]
            p.tube(line, thick(path[1]), thick(path[-1]) * 0.8, STEM, 5, line[0][2] / high, line[-1][2] / high)
    return p


def tubes(name, count, high, r):
    p = Piece(name, "Tube sponges, open at the top")
    rng = p.rng
    for i in range(count):
        a, q = i * 2.4 + rng.uniform(-0.4, 0.4), 0.0 if i == 0 else r * rng.uniform(1.6, 2.7) * math.sqrt(i) * 0.75
        tall, wide = high * rng.uniform(0.55, 1.0) * (1 - 0.06 * i), r * rng.uniform(0.75, 1.15)
        lean, wave = rng.uniform(0.05, 0.28) * (i > 0), rng.uniform(0, 6)
        rows = []
        for j in range(12):
            t = j / 11
            grow = wide * (0.62 + 0.42 * t ** 0.7 + 0.06 * math.sin(9 * t + wave) - 0.12 * max(0, t - 0.88) / 0.12)
            x, y = math.cos(a) * (q + lean * tall * t * t) + 0.02 * math.sin(5 * t + wave), math.sin(a) * (q + lean * tall * t * t)
            rows.append([(x + grow * (1 + 0.05 * math.sin(3 * b + wave + 4 * t)) * math.cos(b), y + grow * (1 + 0.05 * math.sin(3 * b + wave + 4 * t)) * math.sin(b), tall * t - 0.06) for b in (2 * PI * k / 16 for k in range(16))])
        p.sheet(rows, 0.26 * wide, STEM, closed=True)
    return p


def barrel(name, high, wide):
    p = Piece(name, "A barrel sponge, large enough to sit in")
    wave = [p.rng.uniform(0, 6) for _ in range(4)]
    rows = []
    for j in range(16):
        t = j / 15
        grow = wide * (0.40 + 0.62 * math.sin(PI * (0.10 + 0.62 * t))) * (1 - 0.10 * max(0, t - 0.8) / 0.2)
        rows.append([(r * math.cos(b), r * math.sin(b), high * t * (1 + 0.04 * math.sin(3 * b + wave[1])) - 0.08) for b, r in (
            (b, grow * (1 + 0.05 * math.sin(13 * b + 1.2 * math.sin(4 * t + wave[2])) + 0.05 * math.sin(2 * b + wave[0]))) for b in (2 * PI * k / 78 for k in range(78)))])
    p.sheet(rows, 0.10 * wide, STEM, closed=True)
    return p


def puffs(name, high, seed):
    p = Piece(name, "A soft coral: a clear trunk, and branches with thick bunches of polyps", seed=seed)
    rng = p.rng

    def grow(start, way, long, r, level):
        path, out = bent(rng, start, way, long, 3, 0.16, 0.05)
        p.tube(path, r, r * 0.65, STEM, 8, start[2] / high, path[-1][2] / high)
        if level == 0:
            for _ in range(26):
                at = add(path[-1], unit((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0.3, 1))), 0.060 * high * rng.uniform(0.35, 1.15))
                p.ball(at, 0.0165 * high * rng.uniform(0.6, 1.4), POLYP, 1, u=at[2] / high)
            return
        for i in range(rng.choice((3, 4))):
            side, up = across(out)
            a, lean = i * 2 * PI / 3.5 + rng.uniform(-0.5, 0.5), rng.uniform(0.5, 1.05)
            new = unit(add(tuple(c * math.cos(lean) for c in out), add(tuple(c * math.cos(a) for c in side), up, math.sin(a)), math.sin(lean)))
            grow(path[-1 - i % 2], new, long * 0.62, r * 0.55, level - 1)
    grow((0, 0, -0.05), (0, 0, 1), 0.42 * high, 0.075 * high, 2)
    return p


def whips(name, count, high):
    p = Piece(name, "Sea whips: long rods that lean with the current")
    for i in range(count):
        a, q = i * 2.4, 0.045 * math.sqrt(i)
        path, _ = bent(p.rng, (q * math.cos(a), q * math.sin(a), -0.04), polar(a, 1.35 - 0.09 * math.sqrt(i)), high * p.rng.uniform(0.55, 1), 7, 0.07, 0.05)
        p.tube(path, 0.0085, 0.0045, STEM, 7)
    return p


def leather(name, wide):
    p = Piece(name, "A leather coral: a thick, fleshy cap with deep folds at its edge, on a short stalk")
    wave = p.rng.uniform(0, 6)
    fold = lambda a: math.sin(5 * a + wave) + 0.6 * math.sin(8 * a + 2.1 * wave)
    high = lambda q, a: wide * (0.40 + 0.13 * (1 - q) ** 2 + 0.10 * q * q - 0.16 * q ** 6 + 0.15 * q ** 3 * fold(a))
    reach = lambda q, a: wide * q * (1 + 0.10 * math.sin(3 * a + wave) - 0.07 * q * q * fold(a))
    p.sheet([[(reach(q, a) * math.cos(a), reach(q, a) * math.sin(a), high(q, a)) for a in (2 * PI * k / 60 for k in range(60))] for q in (0.10, 0.25, 0.42, 0.58, 0.72, 0.84, 0.93, 1)], 0.09 * wide, STEM, closed=True)
    p.tube([(0, 0, -0.08), (0, 0, 0.05 * wide), (0, 0, 0.10 * wide)], 0.40 * wide, 0.46 * wide, STEM, 14, 0, 0)
    return p


def anemone(name, wide, arms, long, bulb):
    p = Piece(name, "An anemone: a foot, a disk, and tentacles that the shader moves")
    rng = p.rng
    # A folded column under a wavy disk, and arms that hang over its edge
    rows = []
    for j in range(12):
        u = j / 11
        foot, bend = 0.55 + 0.42 * u ** 2.2, rng.uniform(-0.012, 0.012)
        rows.append([((wide * foot * (1 + (0.035 + 0.05 * u) * math.sin(7 * b + 1.5 * u) + 0.025 * math.sin(17 * b + 4 * u))) * math.cos(b) + bend, wide * foot * (1 + (0.035 + 0.05 * u) * math.sin(7 * b + 1.5 * u) + 0.025 * math.sin(17 * b + 4 * u)) * math.sin(b),
                      -0.12 + (0.12 + 0.36 * wide) * u + 0.045 * wide * u * math.sin(5 * b + 1)) for b in (2 * PI * k / 56 for k in range(56))])
    p.sheet(rows, 0.012, STEM, closed=True, u=lambda q: q[:, 0] * 0)
    p.shape(f'icosphere({num(0.96 * wide)},subdiv=4)|scale(1,1,0.16)|deform("noise",amount={num(0.05 * wide)},scale={num(3 / wide)},octaves=2,seed=4)|move(0,0,{num(0.34 * wide)})', STEM, lambda q: q[:, 0] * 0)
    for i in range(arms):
        q, a = math.sqrt((i + 2) / (arms + 2)), i * 2.39996
        at = (0.88 * wide * q * math.cos(a), 0.88 * wide * q * math.sin(a), 0.40 * wide - 0.10 * wide * q ** 3)
        way = polar(a, 1.45 - 1.75 * q ** 2.4 + rng.gauss(0, 0.15))
        path, out = bent(rng, at, way, long * rng.uniform(0.70, 1.25), 6, 0.17, 0.06)
        if bulb:  # points close together near the end, where the shader makes it swell
            a, b = path[-2], path[-1]
            path[-1:] = [add(a, sub(b, a), t) for t in (0.4, 0.6, 0.75, 0.88, 1.0)]
        p.tube(path, 0.036 * wide, 0.019 * wide, TIP, 8)
    return p


def rubble(name, count):
    """What storms break off: bits of branches, shells, and pebbles that lie in the sand."""
    p = Piece(name, "Broken coral and shells in the sand")
    rng = p.rng
    for i in range(count):
        a, r = rng.uniform(0, 2 * PI), 0.22 * math.sqrt(rng.random())
        at, turn, what = (r * math.cos(a), r * math.sin(a), 0.004), rng.uniform(0, 2 * PI), rng.random()
        if what < 0.55:
            thick = rng.uniform(0.004, 0.009)
            path, out = bent(rng, at, polar(turn, rng.uniform(-0.1, 0.3)), rng.uniform(0.03, 0.09), 3, 0.25)
            p.tube(path, thick, thick * 0.6, STEM, 7)
            if rng.random() < 0.6:
                p.tube([path[1], add(path[1], polar(turn + rng.choice((-0.9, 0.9)), 0.3), rng.uniform(0.015, 0.035))], thick * 0.7, thick * 0.4, TIP, 6)
        elif what < 0.8:  # half a shell, with ribs
            size = rng.uniform(0.012, 0.026)
            p.sheet([[(at[0] + size * u * math.cos(turn + b) * (1 + 0.06 * math.cos(14 * b)), at[1] + size * u * math.sin(turn + b) * (1 + 0.06 * math.cos(14 * b)), 0.006 + size * 0.45 * (1 - u * u)) for b in (-1.2 + 2.4 * k / 16 for k in range(17))] for u in (0.12, 0.4, 0.7, 1)], 0.0015, TIP)
        else:
            size = rng.uniform(0.006, 0.018)
            p.ball(at, size, STEM, 2, (1, rng.uniform(0.6, 1), 0.6), rng.random(), (size * 0.25, 1.5 / size, 2))
    return p


def bubbles(name, wide):
    p = Piece(name, "A bubble coral: clear bubbles, pressed together")
    for i in range(70):
        z = 1 - (i + 0.5) / 70 * 0.95
        a, r = i * 2.39996, math.sqrt(1 - z * z)
        p.ball((wide * r * math.cos(a), wide * r * math.sin(a), 0.7 * wide * z), wide * p.rng.uniform(0.13, 0.19), POLYP, 2, (1, 1, 1.15), u=z)
    return p


def rock(name, size, seed, bumps=0.4):
    p = Piece(name, "A rock of old coral", seed=seed)
    wide = max(size)
    p.shape(f'icosphere(1,subdiv=5)|deform("noise",amount={bumps},scale=1.3,octaves=5,seed={seed})|scale({size[0]},{size[1]},{size[2]})', STEM, lambda q: q[:, 2] / size[2] * 0.5 + 0.5)
    for i in range(5):
        a, r = p.rng.uniform(0, 2 * PI), wide * p.rng.uniform(0.25, 0.45)
        p.shape(f'icosphere({r:.3f},subdiv=4)|deform("noise",amount={0.35 * r:.3f},scale={1.4 / r:.3f},octaves=4,seed={seed + i})|move({0.75 * size[0] * math.cos(a):.3f},{0.75 * size[1] * math.sin(a):.3f},{size[2] * p.rng.uniform(-0.3, 0.45):.3f})', STEM,
                lambda q: q[:, 2] / size[2] * 0.5 + 0.5)
    return p


def arch(name, wide, high, r):
    p = Piece(name, "An arch of old coral to swim through")
    for i in range(15):
        a = PI * i / 14
        at = (wide * math.cos(a), p.rng.uniform(-0.25, 0.25) * r, high * math.sin(a) - 0.4)
        size = r * p.rng.uniform(0.85, 1.25) * (1.25 - 0.35 * math.sin(a))
        p.shape(f'icosphere({size:.3f},subdiv=4)|deform("noise",amount={0.42 * size:.3f},scale={1.2 / size:.3f},octaves=5,seed={i * 7 + 3})|scale(1.15,1.3,1)|move({",".join(f"{c:.3f}" for c in at)})', STEM, lambda q: q[:, 2] / high)
    return p


def worms(name, count):
    """Christmas tree worms: pairs of small spiral trees that sit in other corals."""
    p = Piece(name, "Christmas tree worms, two spirals each")
    for i in range(count):
        a, q = i * 2.4, 0.055 * math.sqrt(i)
        for side in (-1, 1):
            foot = (q * math.cos(a) + side * 0.009, q * math.sin(a), 0)
            top = add(foot, (side * 0.014, 0, 0.055))
            p.tube([add(foot, (0, 0, -0.03)), foot, top], 0.0032, 0.0018, STEM, 5)
            rows = []
            for j in range(33):
                t = j / 32
                b, r, z = t * 2 * PI * 4.2, 0.0165 * (1 - t) ** 0.8 + 0.002, 0.012 + 0.043 * t
                mid = add(foot, (side * 0.014 * z / 0.055, 0, z))
                rows.append([add(mid, (math.cos(b) * r * s, math.sin(b) * r * s, 0.004 * s)) for s in (0.1, 0.55, 1.0)])
            # U goes outward, so that the edges can be lighter
            flat = [c for row in rows for c in row]
            import numpy as np
            from kit import nearest
            p.sheet(rows, 0.0012, TIP, u=nearest(np.array(flat), np.tile([0.1, 0.55, 1.0], len(rows))))
    return p


def feathers(name, count):
    p = Piece(name, "Feather duster worms: tubes with a crown of thin arms")
    for i in range(count):
        a, q = i * 2.4, 0.07 * math.sqrt(i)
        foot, high = (q * math.cos(a), q * math.sin(a), -0.03), p.rng.uniform(0.10, 0.19)
        path, _ = bent(p.rng, foot, polar(a, 1.3), high, 4, 0.10, 0.1)
        p.tube(path, 0.008, 0.009, STEM, 7, 0, 0)
        for k in range(26):
            b = 2 * PI * k / 26
            way = polar(b, 0.75)
            p.tube([path[-1], add(path[-1], way, 0.035), add(add(path[-1], way, 0.055), (math.cos(b) * 0.02, math.sin(b) * 0.02, 0.004))], 0.0028, 0.0016, TIP, 4)
    return p


WALL = ("staghorn_3", "cauliflower_1", "cauliflower_2", "fingers", "brain_1", "brain_2", "lobes", "crust", "cabbage_1", "cabbage_2", "tubes_1", "tubes_2", "puffs_1", "puffs_2", "fan_1", "fan_2", "leather", "bubbles")

HANG = ("puffs_1", "puffs_2", "fan_2", "whips", "tubes_2", "crust", "cabbage_2")  # and below overhangs


def pieces():
    for p in every():
        p.leans = {"_wall": 48} if p.name in WALL else {}
        if p.name in HANG:
            p.leans["_hang"] = 128
        yield p


def every():
    yield staghorn("staghorn_1", "Staghorn coral, a thicket of long branches", 9, 0.26, 0.026, 3, 0.55, 0.14)
    yield staghorn("staghorn_2", "Staghorn coral, wide and low", 11, 0.30, 0.024, 3, 0.62, 0.05, rise=(0.15, 0.7))
    yield staghorn("staghorn_3", "Staghorn coral, small and dense", 9, 0.15, 0.019, 3, 0.65, 0.16)
    yield staghorn("elkhorn", "Elkhorn coral, thick arms", 6, 0.36, 0.062, 2, 0.60, 0.10, rise=(0.35, 0.9))
    yield table("table_1", 0.85)
    yield table("table_2", 1.25, 2)
    yield cauliflower("cauliflower_1", "Cauliflower coral", 0.22, 60, 0.024)
    yield cauliflower("cauliflower_2", "Cauliflower coral, larger and rounder", 0.34, 85, 0.031)
    yield cauliflower("fingers", "Finger coral, blunt fingers that point up", 0.30, 48, 0.040, 1)
    yield mound("brain_1", "A brain coral", 0.55, 0.42, bumps=(0.05, 1.0, 2))
    yield mound("brain_2", "A small brain coral", 0.28, 0.24, bumps=(0.04, 1.0, 2), subdiv=4)
    yield mound("lobes", "A lobed coral, many domes that grew together", 0.62, 0.50, 26)
    yield mound("crust", "A coral that covers the ground", 0.55, 0.14, 9, (0.12, 1.5, 3))
    yield cabbage("cabbage_1", 0.55, 15)
    yield cabbage("cabbage_2", 0.34, 11)
    yield fan("fan_1", 1.15, 3)
    yield fan("fan_2", 0.75, 8)
    yield tubes("tubes_1", 8, 0.72, 0.070)
    yield tubes("tubes_2", 5, 0.45, 0.055)
    yield barrel("barrel", 0.95, 0.55)
    yield puffs("puffs_1", 0.55, 5)
    yield puffs("puffs_2", 0.38, 9)
    yield whips("whips", 30, 1.25)
    yield leather("leather", 0.32)
    yield anemone("anemone_1", 0.30, 230, 0.25, 1.0)
    yield anemone("anemone_2", 0.22, 190, 0.24, 0)
    yield bubbles("bubbles", 0.17)
    yield rubble("rubble_1", 22)
    yield rubble("rubble_2", 13)
    yield rock("rock_1", (1.3, 1.0, 0.8), 11)
    yield rock("rock_2", (0.8, 0.9, 1.1), 23)
    yield rock("rock_3", (0.5, 0.4, 0.3), 31)
    yield arch("arch", 2.6, 3.4, 0.85)
    yield worms("worms", 9)
    yield feathers("feathers", 5)
