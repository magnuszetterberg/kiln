"""Makes the meshes of the lake: its fish, its plants, the jetty, and a boat.

    python3 tools/make_lake_meshes.py <sculta> [start of a name]

Needs numpy, and Sculta 0.5.1. Uses the helpers of games/reef/tools, where U goes along each part of a mesh, and the whole part
of V is its kind. Needed once, because the results are kept here. tools/lake.py places them.
"""
import concurrent.futures
import math
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent / "reef" / "tools"))
import kit  # noqa: E402
import fish as reef_fish  # noqa: E402
from kit import Piece  # noqa: E402

kit.MESHES = HERE / "meshes"
both = (-1, 1)


# --- Fish of a lake in the north ----------------------------------------------------------------------------------------
def fishes(fine=True):
    """Without fine, they are for shoals: the many small ones would else be most of the triangles in the lake."""
    fish = lambda *shape, **more: reef_fish.fish(*shape, fine=fine, **more)
    yield fish("lake_perch", "A perch: a high back with two fins on it", [(0, 0.0), (0.12, 0.075), (0.33, 0.150), (0.60, 0.118), (0.86, 0.052), (1, 0.040)],
               [(0, -0.022), (0.12, -0.075), (0.33, -0.130), (0.60, -0.115), (0.86, -0.052), (1, -0.040)], [(0, 0.020), (0.12, 0.058), (0.33, 0.076), (0.7, 0.045), (1, 0.013)],
               [(0.29, 0.60, (0.06, 0.13, 0.13, 0.09, 0.02)), (0.64, 0.86, (0.08, 0.09, 0.03))], [(0.64, 0.84, (0.05, 0.085, 0.03))], (0.17, 0.12, 0.32), 0.12, (0.115, 0.032, 0.019))
    yield fish("lake_roach", "A roach: silver and slim, with a forked tail", [(0, 0.0), (0.12, 0.066), (0.36, 0.138), (0.62, 0.108), (0.86, 0.048), (1, 0.036)],
               [(0, -0.016), (0.12, -0.070), (0.36, -0.140), (0.62, -0.110), (0.86, -0.048), (1, -0.036)], [(0, 0.014), (0.14, 0.048), (0.36, 0.060), (0.7, 0.036), (1, 0.011)],
               [(0.43, 0.60, (0.09, 0.12, 0.07, 0.03))], [(0.68, 0.85, (0.07, 0.07, 0.03))], (0.20, 0.14, 0.58), 0.11, (0.105, 0.018, 0.022))
    # Its fins are close to the tail, but there is a thin bare piece between them
    yield fish("lake_pike", "A pike: a long hunter, with its fins far back", [(0, 0.006), (0.08, 0.016), (0.17, 0.036), (0.42, 0.070), (0.70, 0.062), (0.86, 0.034), (0.94, 0.025), (1, 0.027)],
               [(0, -0.010), (0.08, -0.022), (0.17, -0.040), (0.42, -0.072), (0.70, -0.062), (0.86, -0.034), (0.94, -0.025), (1, -0.027)],
               [(0, 0.020), (0.08, 0.026), (0.20, 0.040), (0.45, 0.053), (0.8, 0.032), (1, 0.011)], [(0.71, 0.86, (0.030, 0.066, 0.076, 0.066, 0.034))], [(0.735, 0.86, (0.026, 0.058, 0.064, 0.050, 0.026))],
               (0.155, 0.100, 0.50), 0.075, (0.150, 0.024, 0.0105), belly=0.065, blunt=0.20, sweep=0.045)


# --- Plants -------------------------------------------------------------------------------------------------------------
LEAF, STEM, FLOWER, PLUME = 0, 1, 2, 3


def blade(p, root, turn, rise, long, wide, sag, kind=LEAF, steps=5, fold=0.25):
    """A leaf from its root: it gets wide fast, ends in a point, and hangs."""
    out = (math.cos(turn), math.sin(turn))
    side = (-out[1], out[0])
    rows = []
    for i in range(steps + 1):
        t = i / steps
        half = wide / 2 * (min(1, t * 5 + 0.25) * (1 - t ** 2.6) + 0.03)
        a = rise - sag * t
        far, up = long * t * math.cos(rise - sag * t * 0.5), long * t * math.sin(rise - sag * t * 0.5)
        rows.append([(root[0] + out[0] * far + side[0] * half * w - out[0] * fold * abs(w) * half * math.sin(a), root[1] + out[1] * far + side[1] * half * w - out[1] * fold * abs(w) * half * math.sin(a),
                      root[2] + up + fold * abs(w) * half * math.cos(a)) for w in (-1, 0, 1)])
    p.sheet(rows, 0.0012, kind)


def pondweed(name, stems, tall):
    p = Piece(name, "Pondweed: long stems with leaves that hang in the water", smooth=60)
    rng = p.rng
    for _ in range(stems):
        a, r, high = rng.uniform(0, 6.28), 0.28 * math.sqrt(rng.random()), tall * rng.uniform(0.55, 1.0)
        x, y = r * math.cos(a), r * math.sin(a)
        lean, way = rng.uniform(0.03, 0.16) * high, rng.uniform(0, 6.28)
        at = lambda t: (x + lean * t * t * math.cos(way) + 0.03 * math.sin(7 * t + a), y + lean * t * t * math.sin(way) + 0.03 * math.cos(6 * t + a), high * t)
        p.tube([at(t / 7) for t in range(8)], 0.0038, 0.0016, STEM, 5)
        count, turn = int(high / 0.085), rng.uniform(0, 6.28)
        for i in range(3, count):
            t = i / count
            turn += 2.4 + rng.uniform(-0.3, 0.3)
            size = (0.07 + 0.06 * math.sin(math.pi * min(1, t * 1.15))) * rng.uniform(0.8, 1.2)
            blade(p, at(t), turn, rng.uniform(0.25, 0.8), size, size * 0.27, rng.uniform(0.5, 1.2), steps=3)
    return p


def eelgrass(name, count, tall):
    p = Piece(name, "Ribbons that grow from the ground of a lake", smooth=60, seed="ribbons a")
    rng = p.rng
    for _ in range(count):
        a, r = rng.uniform(0, 6.28), 0.17 * math.sqrt(rng.random())
        blade(p, (r * math.cos(a), r * math.sin(a), 0), a + rng.uniform(-0.8, 0.8), rng.uniform(1.25, 1.5), tall * rng.uniform(0.45, 1.0), rng.uniform(0.007, 0.013), rng.uniform(0.2, 0.8), steps=5, fold=0.0)
    return p


def reeds(name, count):
    p = Piece(name, "Reeds at the shore, some with a plume", smooth=60)
    rng = p.rng
    for k in range(count):
        a, r, high = rng.uniform(0, 6.28), 0.42 * math.sqrt(rng.random()), rng.uniform(1.7, 2.9)
        x, y = r * math.cos(a), r * math.sin(a)
        lean, way = rng.uniform(0.02, 0.10) * high, rng.uniform(0, 6.28)
        at = lambda t: (x + lean * t * t * math.cos(way), y + lean * t * t * math.sin(way), high * t)
        p.tube([at(t / 5) for t in range(6)], 0.0055, 0.0022, STEM, 5)
        turn = rng.uniform(0, 6.28)
        for i in range(rng.randint(5, 7)):
            turn += 2.9 + rng.uniform(-0.6, 0.6)
            blade(p, at(0.30 + 0.10 * i), turn, rng.uniform(0.9, 1.25), rng.uniform(0.38, 0.62), rng.uniform(0.016, 0.026), rng.uniform(0.7, 1.7), steps=5)
        if k % 3 == 0:
            for i in range(9):
                blade(p, at(0.955 + 0.005 * i), way + rng.uniform(-0.9, 0.9), rng.uniform(0.7, 1.4), rng.uniform(0.12, 0.22), 0.022, rng.uniform(0.6, 1.5), PLUME, steps=3)
    return p


def lilies(name, pads, flowers):
    """The surface of the water is at 0. Long stems go down from it."""
    p = Piece(name, "Water lilies: leaves that float, and flowers", smooth=60)
    rng = p.rng
    spots = []
    while len(spots) < pads + flowers:
        a, r = rng.uniform(0, 6.28), 0.85 * math.sqrt(rng.random())
        size = rng.uniform(0.10, 0.17) if len(spots) < pads else 0.07
        spot = (r * math.cos(a), r * math.sin(a), size)
        if all(math.hypot(spot[0] - q[0], spot[1] - q[1]) > 0.92 * (size + q[2]) for q in spots):
            spots.append(spot)
    for i, (x, y, size) in enumerate(spots):
        end = (0.25 * x + rng.uniform(-0.1, 0.1), 0.25 * y + rng.uniform(-0.1, 0.1), -3.2)
        p.tube([(x, y, 0.0), (x * 0.95, y * 0.95, -0.35), ((x + end[0]) / 2 + 0.1, (y + end[1]) / 2, -1.5), end], 0.0042, 0.0042, STEM, 5)
        turn = rng.uniform(0, 6.28)
        if i < pads:
            # A round leaf that is open on one side, and a little bent at its edge
            rows = []
            for ring in (0.02, 0.35, 0.7, 0.93, 1.0):
                rows.append([(x + size * ring * (1 + 0.03 * math.sin(3 * a + i)) * math.cos(a + turn), y + size * ring * math.sin(a + turn),
                              0.012 + 0.016 * max(ring - 0.9, 0) * 10 * (0.5 + 0.5 * math.sin(4 * a + 2 * i)) + 0.003 * math.sin(2 * a)) for a in (0.17 + (2 * math.pi - 0.34) * k / 20 for k in range(21))])
            p.sheet(rows, 0.0022, LEAF)
        else:
            for layer, (count, long, rise) in enumerate(((7, 0.085, 0.35), (7, 0.075, 0.75), (6, 0.058, 1.1))):
                for k in range(count):
                    blade(p, (x, y, 0.014 + 0.004 * layer), turn + 6.28 * k / count + 0.45 * layer, rise, long, long * 0.42, -0.5, FLOWER, steps=4, fold=-0.5)
            p.ball((x, y, 0.032), 0.013, PLUME, 1)
    return p


# --- Things of wood -----------------------------------------------------------------------------------------------------
BOARD, POST = 0, 1


def plank(p, at, size, turn=(0, 0, 0), kind=BOARD):
    """U is 0 for those that lie across X, so that the shader knows the way of the grain, 1 for along X, and 2 for those that stand."""
    grain = max(range(3), key=lambda i: size[i])
    p.shape(f"box({','.join(kit.num(v) for v in size)},at=(0,0,0))|rot({kit.num(turn[0])},{kit.num(turn[1])},{kit.num(turn[2])})|move({','.join(kit.num(v) for v in at)})", kind,
            lambda q: __import__("numpy").full(len(q), (1, 0, 2)[grain]))


def jetty(long=21.0, wide=2.4):
    """It starts at 0, goes along +X, and the top of its boards is at 0."""
    p = Piece("lake_jetty", "An old jetty", smooth=30)
    rng = p.rng
    for side in both:
        for start in (0, 7, 14):
            plank(p, (start + 3.5, side * 0.82, -0.14 + rng.uniform(-0.01, 0.01)), (7.05, 0.085, 0.17), (0, rng.uniform(-0.1, 0.1), 0))
    x = 0.1
    while x < long - 0.1:
        w = rng.uniform(0.155, 0.19)
        bad = rng.random() < 0.07
        plank(p, (x + w / 2, rng.uniform(-0.03, 0.03), -0.022 + rng.uniform(-0.005, 0.003)), (w, wide + rng.uniform(-0.10, 0.06), 0.042), (rng.uniform(-0.25, 0.25), rng.uniform(-1.0, 1.0) * (3 if bad else 1), rng.uniform(-0.8, 0.8)))
        x += w + rng.uniform(0.012, 0.028)
    for i, post in enumerate((0.9, 4.6, 8.4, 12.3, 16.4, 20.5)):
        for side in both:
            # The last two are for boats
            high = 0.62 if post > 20 else rng.uniform(0.05, 0.16)
            lean = (rng.uniform(-0.05, 0.05), rng.uniform(-0.05, 0.05))
            y = side * (wide / 2 + 0.09)
            p.tube([(post + lean[0] * z, y + lean[1] * z, z) for z in (-6.0, -4.0, -2.0, -0.6, high)], 0.088, 0.076, POST, 12, round_=False)
        plank(p, (post + 0.13, 0, -0.30), (0.07, wide + 0.45, 0.15), (rng.uniform(-1.2, 1.2), 0, 0))
    return p


def boat():
    """A rowing boat, 3.7 m long, with its bow toward +X. Its keel is at 0."""
    p = Piece("lake_boat", "An old rowing boat", smooth=50)
    rng = p.rng
    stations, around = 15, 11

    def hull(t, v, side):
        """t from stern to bow, and v from keel to rail."""
        x = -1.75 + 3.65 * t
        half = 0.62 * (1 - 0.30 * (1 - t) ** 2) * (1 - max(0, (t - 0.35) / 0.65) ** 2.3)
        rail = 0.44 + 0.20 * max(0, t - 0.35) ** 1.6 + 0.05 * (1 - t) ** 2
        keel = 0.30 * max(0, (t - 0.72) / 0.28) ** 2.2
        return (x + 0.16 * v * max(0, t - 0.8) * 5, side * (half * math.sin(0.5 * math.pi * min(1, 0.12 + 1.0 * v)) ** 0.9 * (0.0 if v == 0 else 1)), keel + (rail - keel) * (1 - math.cos(0.5 * math.pi * v)) ** 0.8)

    # Strakes that overlap, each a sheet of its own
    for side in both:
        for s in range(6):
            a, b = s / 6, (s + 1) / 6 + 0.02
            rows = [[tuple(c + d for c, d in zip(hull(i / stations, a + (min(b, 1) - a) * k / 2, side), (0, side * 0.010 * (k / 2), 0))) for k in range(3)] for i in range(stations + 1)]
            p.sheet(rows, 0.016, BOARD, u=lambda q: __import__("numpy").full(len(q), 1.0))
        p.tube([tuple(c + d for c, d in zip(hull(i / stations, 1, side), (0, 0, 0.012))) for i in range(stations + 1)], 0.022, 0.018, BOARD, 7)
        for t in (0.18, 0.34, 0.5, 0.66):
            p.tube([tuple(c * (1, 0.965, 1)[n] + (0, 0, 0.012)[n] for n, c in enumerate(hull(t, v / 6, side))) for v in range(0, 7)], 0.013, 0.012, BOARD, 6)
    rows = [[(x, y * k / 4, z) for k in range(-4, 5)] for x, y, z in (hull(0, v / 6, 1) for v in range(7))]
    p.sheet(rows, 0.026, BOARD)
    for t, wide in ((0.12, 0.26), (0.45, 0.24), (0.74, 0.22)):
        x, y, z = hull(t, 0.72, 1)
        plank(p, (x, 0, z), (wide, 2 * y * 0.97, 0.026), (0, 0, rng.uniform(-0.5, 0.5)))
    # Oars lie inside
    for side in both:
        p.tube([(-1.45, side * 0.16, 0.42), (0.95, side * 0.10, 0.47)], 0.021, 0.019, BOARD, 8)
        plank(p, (1.22, side * 0.09, 0.478), (0.62, 0.115, 0.014), (side * 8, 0, side * -1.4))
    return p


def pieces():
    yield from fishes()
    yield from (p for p in fishes(fine=False) if "pike" not in p.name)
    yield pondweed("lake_pondweed_1", 7, 2.6)
    yield pondweed("lake_pondweed_2", 5, 1.7)
    yield eelgrass("lake_eelgrass", 34, 0.95)
    yield reeds("lake_reeds", 20)
    yield lilies("lake_lilies_1", 9, 1)
    yield lilies("lake_lilies_2", 7, 0)
    yield jetty()
    yield boat()


if __name__ == "__main__":
    wanted = [p for p in pieces() if p.name.startswith(sys.argv[2] if len(sys.argv) > 2 else "")]
    with concurrent.futures.ThreadPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        for line in pool.map(lambda p: p.build(Path(sys.argv[1]).resolve()), wanted):
            print(line, flush=True)
