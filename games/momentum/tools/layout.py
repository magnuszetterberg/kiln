"""Shapes that both the meshes and the scene need: the rail that the ball runs down, and the pieces of the glass."""
import math
import random

BALL = 0.25          # Radius of the steel ball in most sets
RAIL_GAP = 0.15      # Half the distance between the two rods
RAIL_ROD = 0.032     # Radius of a rod
RIDE = math.sqrt((BALL + RAIL_ROD) ** 2 - RAIL_GAP ** 2)  # Height of the ball's middle above the rods

HIT = 0.80           # Height at which the ball meets the first domino
HELIX = 2.0
TURNS = 2.25


def rail_path(steps=260):
    """Middle of the ball from the top of the rail to the first domino, in meters. Y is up."""
    points = []
    top, bottom = 4.2, 1.15
    for i in range(12):  # A straight start that leads into the helix
        points.append((-6.0 + i * 0.5, top + (6.0 - i * 0.5) * 0.09, -HELIX))
    count = steps - 60
    for i in range(count + 1):  # Down and around
        t = i / count
        turn = t * TURNS * 2 * math.pi
        points.append((HELIX * math.sin(turn), top + (bottom - top) * t, -HELIX * math.cos(turn)))
    # The helix ends at (2, bottom, 0), facing +Z. An arc turns it toward +X, and then it meets
    # the first domino near its top, because one that is hit low slides instead of falling
    for i in range(1, 21):
        t = i / 20 * math.pi / 2
        points.append((HELIX + 1.6 * (1 - math.cos(t)), bottom - 0.30 * i / 20, 1.6 * math.sin(t)))
    x0, y0, z0 = points[-1]
    for i in range(1, 26):
        t = i / 25
        ease = 1 - (1 - t) ** 2
        points.append((x0 + 3.0 * t, y0 + (HIT - y0) * ease, z0))
    return points


def even(points, spacing):
    """The same path with points at equal distances."""
    result, left = [points[0]], spacing
    for a, b in zip(points, points[1:]):
        length = math.dist(a, b)
        at = 0.0
        while length - at >= left:
            at += left
            result.append(tuple(p + (q - p) * at / length for p, q in zip(a, b)))
            left = spacing
        left -= length - at
    return result


def glass_pieces(width, height, hit, count, seed):
    """Splits a pane into Voronoi cells that get smaller toward the point where it is hit."""
    rng = random.Random(seed)
    seeds = [(hit[0], hit[1])]
    while len(seeds) < count:
        reach = rng.random() ** 1.7 * max(width, height) * 0.75
        angle = rng.random() * 2 * math.pi
        x, y = hit[0] + reach * math.cos(angle), hit[1] + reach * math.sin(angle)
        if abs(x) < width / 2 and abs(y) < height / 2 and all(math.dist((x, y), s) > 0.05 + reach * 0.09 for s in seeds):
            seeds.append((x, y))
    pieces = []
    for i, (sx, sy) in enumerate(seeds):
        cell = [(-width / 2, -height / 2), (width / 2, -height / 2), (width / 2, height / 2), (-width / 2, height / 2)]
        for j, (ox, oy) in enumerate(seeds):
            if i == j:
                continue
            nx, ny = ox - sx, oy - sy
            limit = (ox * ox + oy * oy - sx * sx - sy * sy) / 2
            cut = []
            for a, b in zip(cell, cell[1:] + cell[:1]):
                da, db = a[0] * nx + a[1] * ny - limit, b[0] * nx + b[1] * ny - limit
                if da <= 0:
                    cut.append(a)
                if (da < 0) != (db < 0) and da != db:
                    t = da / (da - db)
                    cut.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
            cell = cut
        clean = [p for k, p in enumerate(cell) if math.dist(p, cell[k - 1]) > 0.012]
        if len(clean) >= 3:
            cx, cy = sum(p[0] for p in clean) / len(clean), sum(p[1] for p in clean) / len(clean)
            pieces.append(((cx, cy), [(x - cx, y - cy) for x, y in clean]))
    return pieces


PANE = (3.4, 3.4)
PIECES = glass_pieces(*PANE, (0.0, 0.0), 84, 11)
