"""The floor plan of the house, as one table of numbers. Every other tool reads it, so that walls, floors, doors, and
stairs agree.

Meters, with Z up as in Sculta: X is east, Y is north (the back of the house), and the front door is at Y = 0.
Kiln has Y up, so (x, y, z) here is (x, z, -y) there.
"""
import math
import random

LINING = 0.02            # plaster of a room, which lies behind the surface that the player sees
WIDTH, DEPTH = 9.0, 8.6  # outside of the house
OUTER, INNER = 0.2, 0.1  # thickness of finished walls
CEILING = 2.6            # height of a room
STOREY = 2.86            # from one floor to the next
UPPER = STOREY           # floor of the upper storey
ATTIC = 5.70             # floor of the attic
GROUND = -0.60           # the soil around the house
DECK = -0.10             # top of the porch
PATIO = -0.54            # top of the slabs

# The roof: a slope that starts at the wall and meets the other one over RIDGE_Y
PITCH = math.radians(40)
SLOPE = math.tan(PITCH)
RIDGE_Y = DEPTH / 2
RAFTER_FOOT = 5.62       # lower edge of the rafters above the outside of the walls
RAFTER = 0.14            # their depth, at a right angle to the slope
OVERHANG = 0.45

# Where the roof failed. Water ran down here through every storey
RUIN = (7.95, 7.45)


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


# Outlines are the finished surfaces, counterclockwise. Notches are the chimney
ROOMS = {
    "living": dict(z=0, poly=rect(0.2, 0.2, 4.7, 4.6), rail=2.14),
    "dining": dict(z=0, poly=[(0.2, 4.7), (1.75, 4.7), (1.75, 5.2), (3.15, 5.2), (3.15, 4.7), (4.7, 4.7), (4.7, 8.4), (0.2, 8.4)], rail=2.14),
    "kitchen": dict(z=0, poly=rect(4.8, 4.7, 8.8, 8.4), rail=0),
    "hall": dict(z=0, poly=rect(4.8, 0.2, 8.8, 4.6), rail=0),
    "toilet": dict(z=0, poly=rect(7.9, 2.3, 8.78, 4.58), rail=0),
    "main": dict(z=UPPER, poly=rect(0.2, 0.2, 4.7, 3.6), rail=2.14),
    "landing": dict(z=UPPER, poly=[(4.8, 0.2), (8.8, 0.2), (8.8, 4.6), (0.2, 4.6), (0.2, 3.7), (5.7, 3.7), (5.7, 1.1), (4.8, 1.1)], rail=0),
    "small": dict(z=UPPER, poly=[(0.2, 4.7), (2.1, 4.7), (2.1, 5.2), (2.5, 5.2), (2.5, 8.4), (0.2, 8.4)], rail=0),
    "bath": dict(z=UPPER, poly=[(2.9, 4.7), (4.7, 4.7), (4.7, 8.4), (2.6, 8.4), (2.6, 5.2), (2.9, 5.2)], rail=0),
    "child": dict(z=UPPER, poly=rect(4.8, 4.7, 8.8, 8.4), rail=0),
}
SHAFT = rect(4.8, 1.2, 5.6, 3.6)  # the stair to the attic is boxed in

# Boxes that floors and ceilings leave free: (x0, y0, x1, y1)
WELL = (7.9, 0.2, 8.8, 3.74)        # over the main stair
ATTIC_WELL = (4.8, 1.2, 5.6, 3.6)
STACK = (2.1, 4.7, 2.9, 5.2)        # chimney in the upper storey and above
BREAST = (1.75, 4.6, 3.15, 5.2)     # and in the ground floor

# The main stair: two steps to the east, a low landing in the corner, then a straight flight to the north
RISER = STOREY / 15
STAIR = dict(x0=7.9, x1=8.8, turn_y=1.1, going=0.24, risers=12, low=3, low_going=0.28)
STAIR_TOP = STAIR["turn_y"] + 11 * STAIR["going"]  # 3.74
# The attic stair: steep, along the west wall of the landing
ATTIC_STAIR = dict(x0=4.8, x1=5.6, y0=1.42, going=0.18, risers=13, rise=(ATTIC - UPPER) / 13)


def nosing(y):
    """Height of the line over the edges of the main flight."""
    return STAIR["low"] * RISER + RISER + (y - STAIR["turn_y"]) * RISER / STAIR["going"]


# Doors: the clear opening. axis is the direction the wall runs in, at is the middle of the wall, a and b are where the
# opening starts and ends along it. hinge is the end that holds the door, side is where it opens to (1 is north or east),
# open is how far it stands open now, and sag is how crooked it hangs, both in degrees.
DOORS = {
    "front": dict(axis="x", at=0.10, a=5.60, b=6.50, z=0, h=2.08, thick=OUTER, hinge="a", side=1, open=78, sag=0.4),
    "back": dict(axis="x", at=8.50, a=5.10, b=5.95, z=0, h=2.05, thick=OUTER, hinge="a", side=-1, open=96, sag=1.3),
    "living": dict(axis="y", at=4.75, a=2.55, b=3.40, z=0, h=2.05, thick=INNER, hinge="a", side=-1, open=100, sag=0.6),
    "dining": dict(axis="x", at=4.65, a=3.55, b=4.40, z=0, h=2.05, thick=INNER, hinge="b", side=1, open=84, sag=0.5),
    "kitchen": dict(axis="x", at=4.65, a=5.45, b=6.30, z=0, h=2.05, thick=INNER, hinge="b", side=1, open=93, sag=1.6),
    "pass": dict(axis="y", at=4.75, a=6.60, b=7.45, z=0, h=2.05, thick=INNER, hinge="b", side=-1, open=88, sag=0.7),
    "toilet": dict(axis="y", at=7.85, a=3.78, b=4.50, z=0, h=2.02, thick=0.10, hinge="b", side=-1, open=87, sag=0.8),
    "main": dict(axis="x", at=3.65, a=3.50, b=4.35, z=UPPER, h=2.05, thick=INNER, hinge="b", side=-1, open=86, sag=0.5),
    "small": dict(axis="x", at=4.65, a=0.62, b=1.47, z=UPPER, h=2.05, thick=INNER, hinge="a", side=1, open=95, sag=0.6),
    "bath": dict(axis="x", at=4.65, a=3.50, b=4.35, z=UPPER, h=2.05, thick=INNER, hinge="b", side=1, open=88, sag=1.0),
    "child": dict(axis="x", at=4.65, a=6.20, b=7.05, z=UPPER, h=2.05, thick=INNER, hinge="a", side=1, open=97, sag=2.4),
    "attic": dict(axis="x", at=1.15, a=4.86, b=5.56, z=UPPER, h=2.05, thick=INNER, hinge="a", side=-1, open=85, sag=0.9),
}

# Windows: the opening in the wall. broken lists panes without glass or with shards, as (column, row) from the lower left,
# and boards is how many planks are nailed over it from the inside.
WINDOWS = {
    "living_a": dict(room="living", axis="x", at=0.0, c=1.30, w=0.90, z=0.72, h=1.45, cols=3, broken=[(2, 0)]),
    "living_b": dict(room="living", axis="x", at=0.0, c=3.45, w=0.90, z=0.72, h=1.45, cols=3, broken=[]),
    "living_w": dict(room="living", axis="y", at=0.0, c=2.40, w=0.90, z=0.72, h=1.45, cols=3, broken=[(0, 1), (1, 1), (1, 2)], boards=6),
    "dining_w": dict(room="dining", axis="y", at=0.0, c=6.90, w=0.90, z=0.72, h=1.45, cols=3, broken=[(1, 3)]),
    "dining_n": dict(room="dining", axis="x", at=8.6, c=2.45, w=0.90, z=0.72, h=1.45, cols=3, broken=[(0, 0), (2, 2)], boards=5),
    "kitchen_n": dict(room="kitchen", axis="x", at=8.6, c=7.25, w=1.00, z=1.08, h=1.10, cols=3, broken=[(1, 0), (2, 0), (2, 3)]),
    "kitchen_e": dict(room="kitchen", axis="y", at=9.0, c=6.85, w=0.80, z=1.08, h=1.10, cols=2, broken=[(1, 1)]),
    "hall": dict(room="hall", axis="x", at=0.0, c=8.35, w=0.60, z=1.45, h=0.95, cols=2, broken=[]),
    "toilet": dict(room="toilet", axis="y", at=9.0, c=4.12, w=0.42, z=1.42, h=0.60, cols=2, broken=[]),
    "main_a": dict(room="main", axis="x", at=0.0, c=1.30, w=0.90, z=UPPER + 0.72, h=1.40, cols=3, broken=[]),
    "main_b": dict(room="main", axis="x", at=0.0, c=3.45, w=0.90, z=UPPER + 0.72, h=1.40, cols=3, broken=[(0, 2)]),
    "main_w": dict(room="main", axis="y", at=0.0, c=1.90, w=0.90, z=UPPER + 0.72, h=1.40, cols=3, broken=[]),
    "landing": dict(room="landing", axis="x", at=0.0, c=6.80, w=0.80, z=UPPER + 0.72, h=1.40, cols=2, broken=[(1, 1)]),
    "corridor": dict(room="landing", axis="y", at=0.0, c=4.15, w=0.56, z=UPPER + 0.85, h=1.20, cols=2, broken=[]),
    "small_w": dict(room="small", axis="y", at=0.0, c=6.90, w=0.80, z=UPPER + 0.72, h=1.40, cols=2, broken=[(0, 0), (0, 1)], boards=4),
    "small_n": dict(room="small", axis="x", at=8.6, c=1.30, w=0.80, z=UPPER + 0.72, h=1.40, cols=2, broken=[]),
    "bath": dict(room="bath", axis="x", at=8.6, c=3.75, w=0.60, z=UPPER + 1.20, h=0.95, cols=2, broken=[(0, 3)]),
    "child_n": dict(room="child", axis="x", at=8.6, c=6.30, w=0.90, z=UPPER + 0.72, h=1.40, cols=3, broken=[(2, 1), (2, 2), (1, 2)]),
    "child_e": dict(room="child", axis="y", at=9.0, c=6.50, w=0.90, z=UPPER + 0.72, h=1.40, cols=3, broken=[(2, 0), (2, 1), (1, 1), (2, 3)]),
    "attic": dict(room="attic", axis="y", at=0.0, c=4.30, w=0.60, z=ATTIC + 1.0, h=0.80, cols=2, broken=[(1, 2)]),
}
JAMB = 0.025  # boards that line an opening; the hole in the wall is larger by this


def ragged(cx, cy, rx, ry, seed, points=30, rough=0.30):
    """An outline like that of plaster that broke off: roughly an ellipse, with corners."""
    rng = random.Random(seed)
    phases = [rng.uniform(0, 6.283) for _ in range(4)]
    out = []
    for i in range(points):
        a = 2 * math.pi * (i + rng.uniform(-0.3, 0.3)) / points
        r = 1 + rough * (0.5 * math.sin(2 * a + phases[0]) + 0.35 * math.sin(3 * a + phases[1]) + 0.3 * math.sin(5 * a + phases[2])) + rng.uniform(-0.09, 0.09)
        out.append((round(cx + rx * r * math.cos(a), 4), round(cy + ry * r * math.sin(a), 4)))
    return out


# Holes that go through the plaster, so that lath and timber behind it are real. The outline is in (x, y) for ceilings,
# and in (distance along the wall, height above the floor) for walls. lath is the share of strips that are still there.
HOLES = [
    dict(room="child", on="ceiling", poly=ragged(7.75, 7.35, 0.80, 0.72, 3), lath=0.25),
    dict(room="child", on="ceiling", poly=ragged(6.25, 6.75, 0.22, 0.17, 8, 18), lath=1.0),
    dict(room="kitchen", on="ceiling", poly=ragged(8.02, 7.62, 0.50, 0.46, 5), lath=0.72),
    dict(room="child", on="east", poly=ragged(7.80, 1.50, 0.33, 0.62, 11), lath=0.9),
    dict(room="child", on="north", poly=ragged(8.05, 1.10, 0.40, 0.45, 12), lath=0.95),
    dict(room="kitchen", on="north", poly=ragged(8.33, 1.95, 0.24, 0.40, 13), lath=0.95),
    dict(room="hall", on="west", poly=ragged(1.35, 1.05, 0.20, 0.24, 15, 20), lath=0.8),
    dict(room="landing", on="north", poly=ragged(2.35, 1.35, 0.26, 0.34, 16, 22), lath=0.95),
    dict(room="dining", on="ceiling", poly=ragged(3.9, 7.6, 0.24, 0.20, 17, 20), lath=1.0),
    dict(room="small", on="ceiling", poly=ragged(1.75, 5.75, 0.26, 0.30, 18, 22), lath=0.95),
]


def edges(poly):
    """(start, end, inward normal) of every side."""
    for i, a in enumerate(poly):
        b = poly[(i + 1) % len(poly)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        n = math.hypot(dx, dy)
        yield a, b, (-dy / n, dx / n)


def grow(poly, d):
    """The outline of a room with square corners, moved outward by d."""
    out = []
    n = len(poly)
    for i, p in enumerate(poly):
        q, r = poly[i - 1], poly[(i + 1) % n]
        n1 = (p[1] - q[1], -(p[0] - q[0]))
        n2 = (r[1] - p[1], -(r[0] - p[0]))
        sign = lambda v: (v > 0) - (v < 0)
        out.append((p[0] + d * (sign(n1[0]) + sign(n2[0])), p[1] + d * (sign(n1[1]) + sign(n2[1]))))
    return out


def door_box(door, more=0.0):
    """The hole that a door needs, as (x0, y0, z0, x1, y1, z1), deeper than the wall by `more` on both sides."""
    half = door["thick"] / 2 + more
    a, b, top = door["a"] - JAMB, door["b"] + JAMB, door["z"] + door["h"] + JAMB
    if door["axis"] == "x":
        return a, door["at"] - half, door["z"] - 0.03, b, door["at"] + half, top
    return door["at"] - half, a, door["z"] - 0.03, door["at"] + half, b, top


def window_box(window, more=0.0):
    a, b = window["c"] - window["w"] / 2 - JAMB, window["c"] + window["w"] / 2 + JAMB
    low, high = window["z"] - JAMB, window["z"] + window["h"] + JAMB
    inside = 1 if window["at"] == 0 else -1
    o, i = window["at"] - inside * more, window["at"] + inside * (OUTER + more)
    if window["axis"] == "x":
        return a, min(o, i), low, b, max(o, i), high
    return min(o, i), a, low, max(o, i), b, high


def openings(more=0.0):
    return [door_box(d, more) for d in DOORS.values()] + [window_box(w, more) for w in WINDOWS.values()]
