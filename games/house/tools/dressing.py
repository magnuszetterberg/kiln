"""What the family left behind, and what forty years added: curtains, rugs, papers, dishes, leaves, cobwebs."""
import math
import random

from garden import grow
from shapes import bar, box, num, prism, tup

NAMES = set()


def sheet(grid, thick):
    return "sheet([" + ",".join("[" + ",".join(tup(q) for q in line) + "]" for line in grid) + f"],t={num(thick)})"


def ripple(rng, count=4):
    """A soft, uneven height for cloth and paper: a sum of a few waves."""
    waves = [(rng.uniform(0.6, 2.2) * 2.2 ** (i / 2), rng.uniform(0, 6.28), rng.uniform(0, 6.28), 0.7 ** i) for i in range(count)]
    return lambda x, y: sum(k * math.sin(f * (x * math.cos(a) + y * math.sin(a)) + b) for f, a, b, k in waves) / 2.2


def dressing(piece):
    def new(name, note, **more):
        NAMES.add(name)
        return piece(name, note, **more)

    rng = random.Random("dressing")

    # Curtains. The rod is on z = 0, the wall is at y = 0, and the room is toward +y
    p = new("curtain_rod", "A rod for curtains, with a knob at each end", smooth=60)
    p.add("iron", "cyl(0.008,1.24,segs=12,axis=x)|move(0,0.075,0)", *(f"sphere(0.018,segs=16)|move({x},0.075,0)" for x in (-0.632, 0.632)), *(box(x - 0.006, 0.0, -0.006, x + 0.006, 0.0662, 0.006) for x in (-0.585, 0.585)))
    for name, x0, x1, long, folds, note in (("curtain_a", -0.57, -0.22, 1.66, 5, "A curtain, pushed to one side"), ("curtain_b", 0.18, 0.57, 1.60, 6, "A curtain, pushed to the other side"), ("curtain_c", -0.52, 0.30, 1.52, 8, "A curtain that is nearly closed")):
        p = new(name, note, smooth=80)
        wave, phase = ripple(rng), rng.uniform(0, 6)
        grid = []
        for i in range(folds * 10 + 1):
            u = i / (folds * 10)
            line = []
            for j in range(17):
                v = j / 16
                wide = 1 + 0.10 * math.sin(v * 2.6) - 0.10 * v
                x = (x0 + x1) / 2 + (u - 0.5) * (x1 - x0) * wide + 0.012 * wave(u * 3, v * 3)
                deep = (0.016 + 0.030 * v ** 0.6) * (0.75 + 0.35 * math.sin(u * 7 + phase))
                y = 0.085 + deep * math.sin(2 * math.pi * folds * u + phase + 0.9 * math.sin(v * 2.3 + u * 4)) + 0.02 * v * wave(u * 2, v * 2 + 5)
                line.append((x, max(0.045, y), 0.012 - v * long - 0.02 * wave(u * 4, 9) * v))
            grid.append(line)
        p.add("curtain", sheet(grid, 0.0016))

    p = new("cobweb", "A web across a corner. The corner is at the origin, below a ceiling, between the walls toward +x and +y", smooth=80)
    a, b = 0.46, 0.50
    grid = []
    for i in range(11):
        line = []
        for j in range(9):
            u, v = i / 10, j / 8
            reach = a * (1 - 0.62 * v)
            sag = 1 - 0.36 * math.sin(math.pi * u) * (0.5 + 0.5 * math.sin(math.pi * v))
            line.append((0.003 + reach * (1 - u) * sag, 0.003 + reach * u * sag, -0.004 - b * v * (1 - 0.15 * math.sin(math.pi * u)) - 0.05 * math.sin(math.pi * u) * (1 - v)))
        grid.append(line)
    p.add("web", sheet(grid, 0.0006))

    # Rugs lie on z = 0
    for name, w, d, note in (("rug_living", 2.70, 1.85, "The large rug of the living room"), ("rug_runner", 2.50, 0.78, "A narrow rug"), ("rug_main", 1.70, 1.10, "The rug beside the bed")):
        p = new(name, note, smooth=80)
        wave = ripple(rng, 6)
        fold = lambda x, y: 0.016 * math.exp(-(((x * 0.8 + y * 0.6 - 0.32 * w) / 0.055) ** 2)) + 0.012 * math.exp(-(((x * 0.6 - y * 0.8 + 0.2 * w) / 0.05) ** 2))
        n, m = int(w / 0.055), int(d / 0.07)
        grid = [[((i / n - 0.5) * w + 0.012 * wave(j / m * 3, 2), (j / m - 0.5) * d + 0.012 * wave(i / n * 3, 7), 0.009 + 0.0035 * abs(wave(i * 0.2, j * 0.2)) + fold((i / n - 0.5) * w, (j / m - 0.5) * d)) for j in range(m + 1)] for i in range(n + 1)]
        p.add("rug", sheet(grid, 0.005))

    p = new("papers", "Pages of newspapers and letters on the floor", smooth=80)
    for k, (x, y, turn, w, d) in enumerate(((0, 0, 12, 0.29, 0.39), (0.33, 0.12, -38, 0.29, 0.39), (-0.27, 0.24, 71, 0.29, 0.39), (0.10, 0.43, 150, 0.15, 0.21), (-0.12, -0.38, 33, 0.29, 0.39), (0.46, -0.30, 8, 0.15, 0.21), (-0.50, -0.11, 100, 0.15, 0.21), (0.17, -0.17, -64, 0.15, 0.21))):
        wave, c, s = ripple(rng, 5), math.cos(math.radians(turn)), math.sin(math.radians(turn))
        corner = rng.choice((-1, 1)), rng.choice((-1, 1))
        grid = []
        for i in range(9):
            line = []
            for j in range(11):
                u, v = (i / 8 - 0.5) * w, (j / 10 - 0.5) * d
                curl = max(0, (u * corner[0] / w + v * corner[1] / d) - 0.42)
                line.append((x + u * c - v * s, y + u * s + v * c, 0.0045 + 0.0011 * k + 0.0030 * (1 + wave(u * 9, v * 9)) * (0.3 + abs(v) / d) + 0.22 * curl ** 1.5))
            grid.append(line)
        p.add("print", sheet(grid, 0.0005))

    p = new("leaves", "Dry leaves that the wind carried in", smooth=80)
    for k in range(70):
        x, y, turn, size = rng.gauss(0, 0.42), rng.gauss(0, 0.34), rng.uniform(0, 6.28), rng.uniform(0.028, 0.048)
        curl, tilt, base = rng.uniform(-0.25, 0.55), rng.uniform(-0.35, 0.35), rng.uniform(0.003, 0.009) + 0.4 * size * 0.35
        grid = []
        for i in range(5):
            line = []
            for j in range(5):
                u, v = (i / 4 - 0.5) * 1.5 * size, (j / 4 - 0.5) * 2 * size
                z = base + curl * (u * u) / size * 1.6 + tilt * u + 0.25 * curl * v * v / size
                line.append((x + u * math.cos(turn) - v * math.sin(turn), y + u * math.sin(turn) + v * math.cos(turn), max(0.002, z)))
            grid.append(line)
        p.add("leaf", sheet(grid, 0.0005))

    p = new("glass_shards", "Glass from a broken pane")
    for k in range(34):
        x, y, size, turn = rng.gauss(0, 0.20), rng.gauss(0, 0.13), rng.uniform(0.012, 0.055), rng.uniform(0, 6.28)
        loop = [(size * rng.uniform(0.5, 1.2) * math.cos(turn + q), size * rng.uniform(0.5, 1.2) * math.sin(turn + q)) for q in (0, rng.uniform(1.5, 2.5), rng.uniform(3.4, 4.8))]
        p.add("glass", f"{prism(loop, 0, 0.003)}|rot({num(rng.uniform(-3, 3))},{num(rng.uniform(-3, 3))},0)|move({num(x)},{num(y)},{num(0.004 + 0.0001 * k)})")

    # On tables
    p = new("dishes", "Plates, a bowl, and cups of the last supper", smooth=50)
    plate = lambda r: f"revolve([(0,0.001),({num(r * 0.55)},0.001),({num(r * 0.62)},0.006),({num(r)},0.020),({num(r)},0.0225),({num(r * 0.6)},0.010),(0,0.006)],segs=40)"
    cup = "revolve([(0,0.001),(0.022,0.001),(0.036,0.03),(0.040,0.062),(0.0375,0.062),(0.033,0.031),(0.020,0.006),(0,0.006)],segs=32)"
    for x, y, r in ((-0.42, -0.24, 0.125), (0.36, 0.25, 0.125), (0.52, -0.18, 0.085)):
        p.add("china", f"{plate(r)}|move({x},{y},0)")
    p.add("china", f"{plate(0.12)}|rot(0,0,0)|move(-0.40,-0.235,0.0235)", f"{cup}|move(0.10,-0.27,0)", f"{cup}|rot(91,0,20)|move(-0.10,0.27,0.0405)", "revolve([(0,0.001),(0.04,0.001),(0.075,0.04),(0.088,0.07),(0.085,0.07),(0.07,0.042),(0.036,0.007),(0,0.007)],segs=40)|move(0.35,0.245,0.0118)")
    for x, y, turn in ((-0.25, -0.24, 4), (-0.58, -0.25, -7), (0.19, 0.24, 12)):
        p.add("chrome", f"box(0.012,0.17,0.002)|bevel(vertical,0.004)|rot(0,0,{turn})|move({x},{y},0.0025)")
    p = new("candle", "A candlestick with a candle that burned down", smooth=60)
    p.add("brass", "revolve([(0,0.0005),(0.055,0.0005),(0.056,0.006),(0.030,0.014),(0.012,0.024),(0.010,0.05),(0.017,0.062),(0.010,0.076),(0.011,0.112),(0.024,0.120),(0.024,0.124),(0,0.124)],segs=36)")
    p.add("wax", "revolve([(0,0.1245),(0.0135,0.1245),(0.012,0.14),(0.0118,0.168),(0.0085,0.171),(0.004,0.166),(0,0.166)],segs=24)", *(f"sphere(0.0042,segs=10)|scale(1,1,{num(k)})|move({num(0.0148 * math.cos(a))},{num(0.0148 * math.sin(a))},{num(z)})" for a, k, z in ((0.4, 3.2, 0.142), (2.2, 2.2, 0.150), (4.0, 3.6, 0.1405), (5.2, 1.8, 0.156))))
    p.add("wire", "cyl(0.0010,0.012,segs=6)|rot(0,14,0)|move(0,0,0.1725)")
    p = new("glass_bottle", "A bottle", smooth=60)
    p.add("glass", "revolve([(0,0.001),(0.034,0.001),(0.037,0.006),(0.037,0.17),(0.030,0.200),(0.0135,0.225),(0.0125,0.285),(0.0155,0.287),(0.0155,0.300),(0.0095,0.300),(0.0095,0.226),(0.026,0.198),(0.033,0.168),(0.033,0.010),(0,0.014)],segs=36)")
    p = new("kettle", "A kettle and a pan", smooth=60)
    p.add("kettle", "revolve([(0,0.001),(0.095,0.001),(0.108,0.018),(0.112,0.06),(0.098,0.112),(0.062,0.142),(0.058,0.146),(0.030,0.156),(0,0.159)],segs=44)", "revolve([(0,0.1595),(0.012,0.1595),(0.008,0.170),(0.014,0.182),(0,0.188)],segs=20)")
    p.add("kettle", "sweep([(0.020,0),(0.014,0.014),(0,0.020),(-0.014,0.014),(-0.020,0),(-0.014,-0.014),(0,-0.020),(0.014,-0.014)],[(0.104,0,0.05),(0.150,0,0.085),(0.172,0,0.135),(0.196,0,0.150)],scale_end=0.55)")
    p.add("kettle", "tube([(-0.078,0,0.135),(-0.086,0,0.20),(-0.04,0,0.245),(0.04,0,0.245),(0.086,0,0.20),(0.078,0,0.135)],r=0.0065)")
    p = new("pan", "An iron pan", smooth=60)
    p.add("iron", "revolve([(0,0.001),(0.10,0.001),(0.122,0.042),(0.118,0.042),(0.097,0.006),(0,0.006)],segs=44)", "box(0.17,0.022,0.007)|bevel(vertical,0.008,segs=2)|rot(0,-9,0)|move(0.202,0,0.050)")
    p = new("clock", "A clock for the mantel. It stopped", smooth=50)
    arch = [(-0.13, 0.0301), (0.13, 0.0301), (0.13, 0.17)] + [(0.13 * math.cos(a), 0.17 + 0.12 * math.sin(a)) for a in [math.pi * i / 16 for i in range(1, 16)]] + [(-0.13, 0.17)]
    p.add("dark_wood", box(-0.16, -0.065, 0.0005, 0.16, 0.065, 0.0295), prism(arch, -0.050, 0.055, "xz"))
    p.add("face", "cyl(0.082,0.004,segs=48,axis=y)|move(0,-0.0525,0.165)")
    p.add("brass", "torus(0.086,0.005,segs=48,rings=10)|rot(90,0,0)|move(0,-0.0555,0.165)", "box(0.004,0.0016,0.060)|move(0,-0.0560,0.186)|rot(0,0,0)", "box(0.042,0.0016,0.005)|move(0.0225,-0.0580,0.165)")
    p = new("books", "Books that slid off a pile", smooth=50)
    for k, (x, y, z, turn, w, d, h) in enumerate(((0, 0, 0, 8, 0.15, 0.22, 0.032), (0.008, 0.012, 0.0335, -14, 0.14, 0.20, 0.026), (-0.01, -0.006, 0.061, 27, 0.13, 0.19, 0.036), (0.24, -0.05, 0, 52, 0.14, 0.21, 0.028), (0.05, -0.29, 0, -22, 0.15, 0.22, 0.040))):
        turned = f"|rot(0,0,{turn})|move({num(x)},{num(y)},{num(z + 0.0006)})"
        p.add("cover", f"box({w},{d},0.003)|move(0,0,0.0015){turned}", f"box({w},{d},0.003)|move(0,0,{num(h - 0.0015)}){turned}", f"box(0.004,{d},{num(h - 0.0064)})|move({num(-w / 2 + 0.002)},0,{num(h / 2)}){turned}")
        p.add("pages", f"box({num(w - 0.0105)},{num(d - 0.012)},{num(h - 0.0068)})|move(0.0005,0,{num(h / 2)}){turned}")
    p = new("plant", "What was a plant, in a clay pot", smooth=60)
    p.add("clay", "revolve([(0,0.001),(0.060,0.001),(0.082,0.125),(0.092,0.125),(0.094,0.150),(0.084,0.150),(0.076,0.118),(0,0.118)],segs=40)")
    for k in range(7):
        a = k * 0.9
        grow(p, rng, (0.025 * math.cos(a), 0.025 * math.sin(a), 0.112), (math.cos(a) * 0.6, math.sin(a) * 0.6, 1), rng.uniform(0.22, 0.38), 0.0032, 1, -0.07, 0.16, kind="grass", most=(5,))

    # On walls: the back is on y = 0, and the picture looks toward -y, as the one that fell
    for name, w, h, note in (("picture_field", 0.62, 0.46, "A painting of the farm"), ("picture_pair", 0.36, 0.46, "A wedding picture"), ("picture_small", 0.24, 0.30, "A small portrait of a girl")):
        p = new(name, note)
        e = 0.05 if w > 0.5 else 0.036
        p.add("dark_wood", box(-w / 2, -0.026, 0, -w / 2 + e, -0.001, h), box(w / 2 - e, -0.026, 0, w / 2, -0.001, h), box(-w / 2 + e + 0.0005, -0.026, 0, w / 2 - e - 0.0005, -0.001, e), box(-w / 2 + e + 0.0005, -0.026, h - e, w / 2 - e - 0.0005, -0.001, h))
        p.add("art", box(-w / 2 + e + 0.0005, -0.016, e + 0.0005, w / 2 - e - 0.0005, -0.010, h - e - 0.0005))
    p = new("drawings", "What a child drew, pinned to the wall", smooth=80)
    for k, (x, z, w, h, turn) in enumerate(((0, 0, 0.30, 0.21, -4), (0.36, 0.10, 0.21, 0.30, 5), (-0.33, 0.13, 0.28, 0.20, 7))):
        c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        grid = [[(x + u * c - v * s, -0.0035 - 0.022 * max(0, -v / h - 0.2) ** 1.4 * (1.2 + u / w), z + u * s + v * c) for v in [(j / 8 - 0.5) * h for j in range(9)]] for u in [(i / 8 - 0.5) * w for i in range(9)]]
        p.add("art", sheet(grid, 0.0005))

    # Cloth
    p = new("coat", "A long coat on a hook, which is at the origin", smooth=80)
    loops = []
    for z, rx, ry, folds in ((0.0, 0.055, 0.035, 0), (-0.05, 0.10, 0.05, 0), (-0.10, 0.19, 0.065, 0.02), (-0.16, 0.215, 0.075, 0.03), (-0.35, 0.20, 0.080, 0.08), (-0.62, 0.205, 0.085, 0.13), (-0.90, 0.225, 0.090, 0.17), (-1.16, 0.245, 0.095, 0.20)):
        loop = []
        for i in range(56):
            a = 2 * math.pi * i / 56
            k = 1 + folds * math.sin(9 * a + 1.2) + folds * 0.5 * math.sin(14 * a + z * 3)
            loop.append((rx * k * math.cos(a), -0.10 + ry * k * math.sin(a)))
        loops.append(f"({num(z)},[{','.join(tup(q) for q in loop)}])")
    p.add("wool", "loft([" + ",".join(loops[::-1]) + "])")
    for side in (-1, 1):
        ring = "[" + ",".join(tup((0.052 * math.cos(a), 0.060 * math.sin(a))) for a in [2 * math.pi * i / 18 for i in range(18)]) + "]"
        p.add("wool", f"sweep({ring},[({num(side * 0.17)},-0.10,-0.13),({num(side * 0.245)},-0.105,-0.27),({num(side * 0.262)},-0.115,-0.48),({num(side * 0.255)},-0.135,-0.72)],scale_end=0.86)")
    p = new("pillow", "A flat pillow", smooth=80)
    p.line('_m = box(0.62,0.42,0.11)|bevel(all,0.045,segs=3)|subsurf(levels=1,crease=false)|deform("noise",amount=0.022,scale=4.5,octaves=3,seed=11)')
    p.use("linen", "_m")
    p = new("blanket", "A blanket that slid halfway off the bed. The middle of the mattress is at the origin, on its upper side", smooth=80)
    wave = ripple(rng, 6)
    grid = []
    for i in range(45):
        line = []
        for j in range(29):
            s, y = -0.50 + 1.72 * i / 44, (-0.95 + 1.05 * j / 28)
            y = -y
            y += 0.10 * math.sin(s * 2.4) + 0.03 * wave(s * 2, 3)
            bulge = 0.012 + 0.016 * (1 + wave(s * 4.2, y * 3.4)) + 0.010 * (1 + math.sin(y * 17 + 3 * math.sin(s * 3)))
            over = max(0, s - 0.66)  # what hangs over the edge
            bend = min(over / 0.10, math.pi / 2)
            x = min(s, 0.66) + 0.10 * math.sin(bend) * 0.7
            z = -max(0, over - 0.05)
            x += 0.022 * math.sin(y * 21 + 1.5) * min(1, over * 4)
            line.append((x + bulge * math.sin(bend), y, z + bulge * math.cos(bend)))
        grid.append(line)
    p.add("knit", sheet(grid, 0.005))
    p = new("teddy", "A bear that lost an eye. It sits on z = 0", smooth=80)
    ball = lambda r, x, y, z, k=(1, 1, 1): f"sphere({num(r)},segs=24)|scale({','.join(num(q) for q in k)})|move({num(x)},{num(y)},{num(z)})"
    p.line("_m = union([" + ",".join((ball(0.062, 0, 0, 0.066, (1, 0.85, 1.12)), ball(0.050, 0.010, -0.006, 0.166), ball(0.019, -0.034, 0.002, 0.208, (1, 0.6, 1)), ball(0.019, 0.050, 0.002, 0.205, (1, 0.6, 1)), ball(0.022, 0.011, -0.050, 0.155), ball(0.024, 0.042, -0.062, 0.028, (0.95, 2.0, 0.95)), ball(0.024, -0.044, -0.058, 0.026, (0.95, 2.0, 0.95)), ball(0.020, 0.070, -0.022, 0.090, (0.9, 1, 2.1)), ball(0.020, -0.068, -0.020, 0.084, (0.9, 1, 2.1)))) + "])")
    p.use("plush", "_m")
    p.add("wire", "sphere(0.0055,segs=12)|move(-0.007,-0.0580,0.181)", "sphere(0.0068,segs=12)|move(0.011,-0.0790,0.160)")
