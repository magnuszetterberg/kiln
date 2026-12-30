"""Writes a Sculta script for every piece of the house from tools/plan.py, and builds them.

usage: make_meshes.py <sculta program> [name or start of a name...]
"""
import concurrent.futures
import json
import math
import pathlib
import random
import subprocess
import sys

from plan import *
from shapes import Piece, bar, box, num, points, prism, tup

MESHES = pathlib.Path(__file__).resolve().parent.parent / "meshes"
PIECES = {}
GAP = 0.0006  # between shapes that touch, so that each stays a solid of its own with its own grain


def piece(name, note, **options):
    PIECES[name] = Piece(name, note, **options)
    return PIECES[name]


def overlaps(a, b):
    return all(a[i] < b[i + 3] and b[i] < a[i + 3] for i in range(3))


# --- The linings: plaster on the walls and ceilings of each room ---------------------------------------------------------


def wall_hole(room, hole, depth=0.06):
    """A hole in a wall as a solid that cuts through the lining. Its outline is given along the wall and up from the floor."""
    xs, ys = [p[0] for p in room["poly"]], [p[1] for p in room["poly"]]
    loop = [(s, z + room["z"]) for s, z in hole["poly"]]
    at = {"east": max(xs), "west": min(xs), "north": max(ys), "south": min(ys)}[hole["on"]]
    if hole["on"] in ("east", "west"):
        return prism(loop, at - depth, at + depth, "yz")
    return prism(loop, at - depth, at + depth, "xz")


def cutters(bounds, more=0.03):
    return [box(*o) for o in openings(more) if overlaps(o, bounds)]


def lining(name, room, low, high, extra=()):
    """The walls of a room as one closed ring, with holes for doors, windows, and where the plaster is gone."""
    p = piece(f"lining_{name}", f"The plaster on the walls of the room '{name}'")
    outside = grow(room["poly"], LINING)
    p.line(f"_ring = extrude2d({points(outside)},{num(low)},{num(high)},holes=[{points(room['poly'])}])")
    xs, ys = [q[0] for q in outside], [q[1] for q in outside]
    cuts = cutters((min(xs), min(ys), low, max(xs), max(ys), high))
    cuts += [wall_hole(room, h) for h in HOLES if h["room"] == name and h["on"] != "ceiling"]
    if name == "living":
        cuts.append(box(BREAST[0] + 0.02, 4.55, -0.1, BREAST[2] - 0.02, 4.7, 1.15))
    whole = f"union([_ring,{','.join(extra)}])" if extra else "_ring"
    p.line(f"_walls = {whole}" + (f" | cut([{','.join(cuts)}])" if cuts else ""))
    p.use("wall", "_walls")


def ceiling(name, room, voids=()):
    p = piece(f"ceiling_{name}", f"The plaster ceiling of the room '{name}'")
    z = room["z"] + CEILING
    cuts = [box(v[0], v[1] - 0.1, z - 0.1, v[2] + 0.1, v[3], z + 0.1) for v in voids]
    cuts += [prism(h["poly"], z - 0.05, z + 0.05) for h in HOLES if h["room"] == name and h["on"] == "ceiling"]
    p.line(f"_slab = {prism(grow(room['poly'], LINING - 0.001), z, z + LINING)}" + (f" | cut([{','.join(cuts)}])" if cuts else ""))
    p.use("ceiling", "_slab")


def linings():
    band = [box(8.80, 0.18, 2.601, 8.82, 3.76, 2.85), box(7.88, 0.18, 2.601, 8.82, 0.20, 2.85)]
    for name, room in ROOMS.items():
        if name == "toilet":
            continue
        low = room["z"] - 0.02
        lining(name, room, low, room["z"] + CEILING, band if name == "landing" else ())
        ceiling(name, room, [WELL] if name == "hall" else ())
    lining("shaft", dict(poly=SHAFT, z=UPPER), UPPER - 0.02, ATTIC - 0.024)

    # The toilet is a small box below the stair, with a ceiling that follows it
    p = piece("lining_toilet", "Plaster of the toilet below the stair: walls, and a ceiling that slopes with it")
    x0, y0, x1, y1 = 7.9, 2.3, 8.78, 4.58
    under = lambda y, d: nosing(y) - d
    knee = lambda top, d: STAIR["turn_y"] + (top + d - nosing(STAIR["turn_y"])) * STAIR["going"] / RISER
    outer = [(y0 - 0.02, -0.02), (y1 + 0.018, -0.02), (y1 + 0.018, 2.598), (knee(2.598, 0.28), 2.598), (y0 - 0.02, under(y0 - 0.02, 0.28))]
    inner = [(y0, -0.5), (y1, -0.5), (y1, 2.58), (knee(2.58, 0.305), 2.58), (y0, under(y0, 0.305))]
    p.line(f"_box = {prism(outer, x0 - 0.018, x1 + 0.018, 'yz')} | cut([{prism(inner, x0, x1, 'yz')},{','.join(cutters((7.88, 2.28, 0, 8.8, 4.6, 2.6)))}])")
    p.use("wall", "_box")


def lath():
    """Strips behind every hole in the plaster, some of them broken."""
    for name, room in ROOMS.items():
        holes = [h for h in HOLES if h["room"] == name]
        if not holes:
            continue
        p = piece(f"lath_{name}", f"Wooden strips that held the plaster of the room '{name}', where it is gone")
        rng = random.Random(name)
        for hole in holes:
            low, high = min(q[1] for q in hole["poly"]), max(q[1] for q in hole["poly"])
            count = int((high - low + 0.02) / 0.044) + 1
            for i in range(count):
                v = low - 0.01 + 0.044 * i + 0.018
                cross = crossings(hole["poly"], v)
                if not cross:
                    continue
                a, b = cross[0] - 0.012, cross[-1] + 0.012
                spans = [(a, b)]
                if rng.random() > hole["lath"]:  # broken: a stump on one side, or on both
                    left = a + rng.uniform(0.03, 0.22) * min(1, (b - a))
                    right = b - rng.uniform(0.03, 0.22) * min(1, (b - a))
                    spans = [s for s in ((a, left), (right, b)) if rng.random() > 0.15]
                elif rng.random() < 0.12:
                    middle = rng.uniform(a, b)
                    spans = [(a, middle - 0.004), (middle + 0.004, b)]
                for s, e in spans:
                    if e - s < 0.02:
                        continue
                    bend = rng.uniform(-0.5, 0.5)
                    d0, d1 = 0.0125, 0.0190
                    if hole["on"] == "ceiling":
                        z = room["z"] + CEILING
                        p.add("lath", box(s, v - 0.0175, z + d0, e, v + 0.0175, z + d1, (0, 0, bend)))
                    else:
                        xs, ys = [q[0] for q in room["poly"]], [q[1] for q in room["poly"]]
                        z = room["z"] + v
                        side = hole["on"]
                        if side in ("north", "south"):
                            y = max(ys) if side == "north" else min(ys)
                            k = 1 if side == "north" else -1
                            p.add("lath", box(s, y + k * d0, z - 0.0175, e, y + k * d1, z + 0.0175, (0, bend, 0)))
                        else:
                            x = max(xs) if side == "east" else min(xs)
                            k = 1 if side == "east" else -1
                            p.add("lath", box(x + k * d0, s, z - 0.0175, x + k * d1, e, z + 0.0175, (bend, 0, 0)))


def crossings(loop, v):
    """Where a horizontal line at v crosses an outline."""
    out = []
    for i, a in enumerate(loop):
        b = loop[(i + 1) % len(loop)]
        if (a[1] > v) != (b[1] > v):
            out.append(a[0] + (v - a[1]) * (b[0] - a[0]) / (b[1] - a[1]))
    return sorted(out)


# --- Floors: one board at a time ----------------------------------------------------------------------------------------


def rows(poly, width, voids=()):
    """Splits an outline into rows of boards: (y0, y1, x0, x1), also around notches and holes."""
    ys = [p[1] for p in poly]
    y, top = min(ys), max(ys)
    breaks = sorted(set(ys + [v for box_ in voids for v in (box_[1], box_[3])]))
    while y < top - 1e-6:
        end = min(y + width, top)
        inner = [b for b in breaks if y + 0.012 < b < end - 0.012]
        for y0, y1 in zip([y, *inner], [*inner, end]):
            middle = (y0 + y1) / 2
            xs = crossings(poly, middle)
            for a, b in zip(xs[::2], xs[1::2]):
                spans = [(a, b)]
                for v in voids:
                    if v[1] < middle < v[3]:
                        spans = [s for a_, b_ in spans for s in ((a_, min(b_, v[0])), (max(a_, v[2]), b_)) if s[1] - s[0] > 0.02]
                yield from ((y0, y1, a_, b_) for a_, b_ in spans)
        y = end


def board(rng, x0, x1, y0, y1, top, thick, tilt=0.35, lift=0.0):
    """One floorboard. lift bends an end of it up by that many meters."""
    y0, y1 = y0 + 0.0015, y1 - 0.0015
    x0, x1 = x0 + 0.0008, x1 - 0.0008
    top -= rng.uniform(0, 0.0015)
    if lift:
        flip = rng.random() < 0.5
        steps = 10
        curve = [(x0 + (x1 - x0) * i / steps, top + lift * (((steps - i) if flip else i) / steps) ** 3) for i in range(steps + 1)]
        return prism([(x, z - thick) for x, z in curve] + curve[::-1], y0, y1, "xz")
    return box(x0, y0, top - thick, x1, y1, top, (rng.uniform(-tilt, tilt), 0, 0))


def cut_lengths(rng, x0, x1, low=1.6, high=3.4):
    out, x = [], x0
    while x1 - x > high:
        step = rng.uniform(low, high)
        if x1 - x - step < 0.7:
            step = (x1 - x) / 2
        out.append((x, x + step))
        x += step
    return out + [(x, x1)]


def floors():
    for name, room in ROOMS.items():
        p = piece(f"floor_{name}", f"The floorboards of the room '{name}', each a solid of its own")
        rng = random.Random("floor " + name)
        voids = [WELL] if name == "landing" else []
        poly = room["poly"]
        if name == "hall":
            poly = [(4.8, 0.2), (7.9, 0.2), (7.9, 4.6), (4.8, 4.6)]
        for y0, y1, a, b in rows(poly, 0.137, voids):
            for x0, x1 in cut_lengths(rng, a, b):
                near = math.hypot((x0 + x1) / 2 - RUIN[0], (y0 + y1) / 2 - RUIN[1]) if name in ("child", "kitchen") else 9
                if name == "child" and y1 - y0 > 0.1 and any(abs((y0 + y1) / 2 - gone) < 0.069 for gone in (7.42, 7.95)):
                    if x1 > 7.9:  # rotted away between two joists
                        for s, e in ((x0, 7.12 + rng.uniform(0, 0.2)), (7.98 + rng.uniform(0, 0.12), x1)):
                            if e - s > 0.1:
                                p.add("floor", board(rng, s, e, y0, y1, room["z"], 0.022, 0.9))
                        continue
                wet = near < 1.4
                lift = rng.uniform(0.006, 0.016) if rng.random() < (0.45 if wet else 0.05) else 0
                p.add("floor", board(rng, x0, x1, y0, y1, room["z"], 0.022, 1.1 if wet else 0.35, lift))

    p = piece("floor_attic", "The loose boards of the attic floor. Some are gone, so that the joists show")
    rng = random.Random("attic")
    gone = [(0.9, 6.9, 1.9), (3.9, 2.0, 1.5), (6.4, 5.7, 1.6), (6.4, 5.9, 0.9), (7.6, 2.6, 1.2)]  # x, y, length
    for y0, y1, a, b in rows(rect(0.21, 0.42, 8.79, 8.18), 0.182, [ATTIC_WELL, (2.06, 4.66, 2.94, 5.24)]):
        for x0, x1 in cut_lengths(rng, a, b, 2.2, 4.4):
            spans = [(x0, x1)]
            y = (y0 + y1) / 2
            holes = [(gx, gx + length) for gx, gy, length in gone if abs(y - gy) < 0.091]
            reach = 1 - ((y - RUIN[1]) / 0.62) ** 2
            if reach > 0:
                half = 0.62 * math.sqrt(reach)
                holes.append((RUIN[0] - half + rng.uniform(-0.12, 0.12), RUIN[0] + half + rng.uniform(-0.12, 0.12)))
            for h0, h1 in holes:
                spans = [s for s0, s1 in spans for s in ((s0, min(s1, h0)), (max(s0, h1), s1)) if s[1] - s[0] > 0.12]
            for s0, s1 in spans:
                p.add("attic_floor", board(rng, s0, s1, y0 + 0.001, y1 - 0.003, ATTIC, 0.024, 0.8, rng.uniform(0.008, 0.02) if rng.random() < 0.08 else 0))


# --- The frame: studs, plates, and joists --------------------------------------------------------------------------------


def frame():
    p = piece("frame", "Studs and plates in the walls, and the joists of all floors. They show wherever plaster or boards are gone")
    holes = openings()
    rng = random.Random("frame")
    chimneys = [(BREAST[0], 4.60, -1, BREAST[2], 5.2, 2.8), (STACK[0], 4.68, 2.7, STACK[2], 5.2, 12)]

    def stud_wall(axis, at, half, start, end, low, high):
        """Studs along one wall between two heights, which stop at openings."""
        place = lambda s0, s1, z0, z1: (box(s0, at - half, z0, s1, at + half, z1) if axis == "x" else box(at - half, s0, z0, at + half, s1, z1))
        spans = []
        for o in holes + chimneys:
            across = (o[1], o[4]) if axis == "x" else (o[0], o[3])
            along = (o[0], o[3]) if axis == "x" else (o[1], o[4])
            if across[0] < at < across[1] and o[2] < high and o[5] > low and along[0] < end and along[1] > start:
                spans.append((*along, o[2], o[5]))
        for z0, z1 in ((low, low + 0.045), (high - 0.045, high)):
            free = [(start, end)]
            for a, b, bottom, top in spans:
                if bottom < z1 and top > z0:
                    free = [s for f in free for s in ((f[0], min(f[1], a)), (max(f[0], b), f[1])) if s[1] - s[0] > 0.02]
            p.add("timber", *(place(a, b, z0, z1) for a, b in free))
        s = start
        marks = []
        while s < end - 0.045:
            marks.append(s)
            s += 0.4
        marks.append(end - 0.045)
        for a, b, _, _ in spans:
            marks += [a - 0.047, b + 0.002]
        used = []
        for s in sorted(marks):
            if s < start - 1e-6 or s + 0.045 > end + 1e-6 or any(abs(s - u) < 0.047 for u in used):
                continue
            used.append(s)
            free = [(low + 0.045 + GAP, high - 0.045 - GAP)]
            for a, b, bottom, top in spans:
                if a - 0.001 < s + 0.045 and b + 0.001 > s:
                    free = [f for g in free for f in ((g[0], min(g[1], bottom - 0.05)), (max(g[0], top + 0.05), g[1])) if f[1] - f[0] > 0.05]
            p.add("timber", *(place(s, s + 0.045, a, b) for a, b in free))
        for a, b, bottom, top in spans:
            for z0 in (bottom - 0.05 + GAP, top + GAP):
                if low + 0.05 < z0 < high - 0.1 and bottom > low - 5:
                    p.add("timber", place(a + GAP, b - GAP, z0, z0 + 0.049 - GAP))

    for base, top in ((0.0, 2.835), (UPPER - 0.02, 5.62)):
        for axis, at, start, end in (("x", 0.12, 0.06, 8.94), ("x", 8.48, 0.06, 8.94), ("y", 0.12, 0.19, 8.41), ("y", 8.88, 0.19, 8.41)):
            stud_wall(axis, at, 0.058, start, end, base, top)
    for args in (("x", 4.65, 0.029, 0.2, 7.85, 0, 2.61), ("y", 4.75, 0.029, 0.2, 4.6, 0, 2.61), ("y", 4.75, 0.029, 4.7, 8.4, 0, 2.61),
                 ("x", 3.65, 0.029, 0.2, 5.6, UPPER, 5.47), ("x", 4.65, 0.029, 0.2, 8.8, UPPER, 5.47), ("y", 4.75, 0.029, 0.2, 3.6, UPPER, 5.47),
                 ("y", 4.75, 0.029, 4.7, 8.4, UPPER, 5.47), ("y", 2.55, 0.029, 5.22, 8.4, UPPER, 5.47), ("x", 1.15, 0.029, 4.8, 5.6, UPPER, 5.47),
                 ("y", 5.65, 0.029, 1.122, 3.62, UPPER, 5.47)):
        stud_wall(*args)

    def joists(low, high, voids, y0=0.19, y1=8.41):
        x = 0.24
        while x < 8.8:
            spans = [(y0, y1)]
            for v in voids:
                if v[0] - 0.05 < x + 0.025 < v[2] + 0.05:
                    spans = [s for a, b in spans for s in ((a, min(b, v[1] - 0.06)), (max(a, v[3] + 0.06), b)) if s[1] - s[0] > 0.1]
            p.add("timber", *(box(x, a, low, x + 0.05, b, high, (0, rng.uniform(-0.4, 0.4), 0)) for a, b in spans))
            x += 0.4
        for v in voids:  # trimmers around the hole
            if v[1] > 0.4:
                p.add("timber", box(v[0] - 0.03, v[1] - 0.055, low, v[2] + (0.03 if v[2] < 8.7 else -0.01), v[1] - 0.005, high))
            p.add("timber", box(v[0] - 0.03, v[3] + 0.005 + (0.02 if v[2] > 8.7 else 0), low, v[2] + (0.03 if v[2] < 8.7 else -0.01), v[3] + 0.055, high))

    joists(-0.225, -0.0245, [(1.8, 4.55, 3.1, 5.2)])
    joists(2.622, 2.8355, [WELL, (1.75, 4.6, 3.15, 5.2)])
    joists(5.482, 5.674, [ATTIC_WELL, STACK])


# --- The roof ------------------------------------------------------------------------------------------------------------

DEGREES = math.degrees(PITCH)
RIDGE_V = RIDGE_Y / math.cos(PITCH)
EAVE_V = -OVERHANG / math.cos(PITCH)
HOLE = dict(x=RUIN[0], v=(DEPTH - RUIN[1]) / math.cos(PITCH) + 0.1, rx=0.62, rv=0.88)


def slope_point(north, x, v, w):
    """A point on the roof: v runs up the slope from the outside of the wall, and w away from the rafters."""
    y = v * math.cos(PITCH) - w * math.sin(PITCH)
    return x, DEPTH - y if north else y, RAFTER_FOOT + v * math.sin(PITCH) + w * math.cos(PITCH)


def slope_box(north, x0, x1, v0, v1, w0, w1, twist=0.0, lean=0.0):
    c = slope_point(north, (x0 + x1) / 2, (v0 + v1) / 2, (w0 + w1) / 2)
    angle = (-DEGREES + lean) if north else (DEGREES - lean)
    h = (abs(x1 - x0) / 2, abs(v1 - v0) / 2, abs(w1 - w0) / 2)
    if twist:
        return (f"box({num(2 * h[0])},{num(2 * h[1])},{num(2 * h[2])},rot=(0,0,{num(twist)}))|rot({num(angle)},0,0)|move({','.join(num(v) for v in c)})")
    return box(c[0] - h[0], c[1] - h[1], c[2] - h[2], c[0] + h[0], c[1] + h[1], c[2] + h[2], (angle, 0, 0))


def hole_span(v, rng, more=0.0):
    """Where the hole in the roof is at this height, as (x0, x1)."""
    reach = 1 - ((v - HOLE["v"]) / (HOLE["rv"] + more)) ** 2
    if reach <= 0:
        return None
    half = (HOLE["rx"] + more) * math.sqrt(reach)
    return HOLE["x"] - half + rng.uniform(-0.13, 0.13), HOLE["x"] + half + rng.uniform(-0.13, 0.13)


def roof():
    p = piece("roof_frame", "Rafters, ridge, collar ties, purlins, and tie beams of the attic")
    rng = random.Random("roof frame")
    xs = [0.07 + 0.536 * i for i in range(17)]
    for i, x in enumerate(xs):
        x = min(x, 8.88)
        for north in (False, True):
            spans = [(EAVE_V + 0.03, RIDGE_V - 0.03)]
            if STACK[0] - 0.05 < x + 0.025 < STACK[2] + 0.05 and north:
                spans = [(EAVE_V + 0.03, (DEPTH - 5.26) / math.cos(PITCH))]
            if north and abs(x + 0.025 - HOLE["x"]) < 0.3:  # broken off below the hole
                spans = [(EAVE_V + 0.03, 0.75), (2.35, RIDGE_V - 0.03)]
            for a, b in spans:
                p.add("roof_board", slope_box(north, x, x + 0.05, a, b, 0, RAFTER - 0.001))
        if i % 2 == 1:
            z = ATTIC + 2.12
            half = (z + 0.11 - RAFTER_FOOT) / SLOPE + 0.10
            p.add("roof_board", box(x + 0.052, half, z, x + 0.085, DEPTH - half, z + 0.12))
    p.add("roof_board", box(0.06, RIDGE_Y - 0.0165, 9.10, 8.94, RIDGE_Y + 0.0165, 9.40))
    for north in (False, True):
        p.add("roof_board", slope_box(north, 0.06, 8.94, 2.84, 2.96, -0.122, -0.002))
        y = DEPTH - 2.90 * math.cos(PITCH) - 0.05 if north else 2.90 * math.cos(PITCH) + 0.05
        for x in (1.2, 3.46, 6.76):
            foot = ATTIC + (0.182 if x > 2 else 0.002)
            p.add("roof_board", box(x, y - 0.045, foot, x + 0.09, y + 0.045, RAFTER_FOOT + 2.90 * math.sin(PITCH) - 0.10))
    for x in (3.43, 6.73):
        p.add("roof_board", box(x, 0.35, ATTIC + 0.001, x + 0.15, 8.25, ATTIC + 0.18))

    p = piece("roof_boards", "The boards below the shingles, as the attic shows them, with the hole where the roof failed")
    rng = random.Random("roof boards")
    for north in (False, True):
        v = EAVE_V
        crest = RIDGE_V + RAFTER * SLOPE - 0.002  # where the boards of both slopes meet
        while v < crest - 0.03:
            end = min(v + rng.choice((0.15, 0.17, 0.19)), crest)
            for x0, x1 in cut_lengths(rng, -0.25, 9.25, 2.4, 5.0):
                spans = [(x0, x1)]
                cuts = []
                if north:
                    span = hole_span((v + end) / 2, rng)
                    cuts += [span] if span else []
                    if (DEPTH - 5.24) / math.cos(PITCH) < end and (DEPTH - 4.66) / math.cos(PITCH) > v:
                        cuts.append((STACK[0] - 0.03, STACK[2] + 0.03))
                for c0, c1 in cuts:
                    spans = [s for a, b in spans for s in ((a, min(b, c0)), (max(a, c1), b)) if s[1] - s[0] > 0.05]
                for a, b in spans:
                    p.add("roof_board", slope_box(north, a + 0.001, b - 0.001, v + 0.002, end - 0.002, RAFTER, RAFTER + 0.022))
            v = end
    # Splinters that hang into the hole
    for x, v, length, twist in ((7.52, 1.35, 0.5, 25), (8.35, 2.1, 0.45, -30), (7.75, 2.38, 0.36, 60)):
        p.add("roof_board", slope_box(True, x - length / 2, x + length / 2, v - 0.05, v + 0.05, 0.05, 0.07, twist, 14))

    for north in (False, True):
        name = "roof_shingles_" + ("north" if north else "south")
        p = piece(name, "Rows of shingles, with gaps where some blew away")
        rng = random.Random(name)
        exposure, long = 0.152, 0.205
        for course in range(int((RIDGE_V + 0.1 - EAVE_V) / exposure) + 1):
            v = EAVE_V - 0.03 + course * exposure
            cuts = []
            if north:
                span = hole_span(v + 0.1, rng, 0.06)
                cuts += [span] if span else []
                if (DEPTH - 5.22) / math.cos(PITCH) < v + long and (DEPTH - 4.68) / math.cos(PITCH) > v:
                    cuts.append((STACK[0] - 0.005, STACK[2] + 0.005))
            spans = [(-0.284, 9.284)]
            for c0, c1 in cuts:
                spans = [s for a, b in spans for s in ((a, min(b, c0)), (max(a, c1), b)) if s[1] - s[0] > 0.1]
            top = min(long, RIDGE_V + 0.135 - v)
            if top < 0.05:
                continue
            for a, b in spans:
                loop, x = [], a
                while x < b - 1e-6:
                    end = min(x + rng.uniform(0.13, 0.24), b)
                    end = b if b - end < 0.08 else end
                    near = north and math.hypot((x - HOLE["x"]) / 1.2, (v - HOLE["v"]) / 1.5) < 1.1
                    low = rng.uniform(-0.006, 0.006)
                    if course and rng.random() < (0.16 if near else 0.03):
                        low = min(exposure + 0.002, top - 0.02)
                    loop += [(x + 0.0005, low), (end - 0.0005, low)]
                    x = end
                loop += [(b, top), (a, top)]
                c = slope_point(north, 0, v, RAFTER + 0.032)
                turn = -DEGREES if north else DEGREES
                flat = [(x, -y) for x, y in loop][::-1] if north else loop
                lean = 2.6 if north else -2.6
                p.add("shingle", f"{prism(flat, -0.004, 0.004)}|rot({num(turn + lean)},0,0)|move({','.join(num(q) for q in c)})")

    p = piece("roof_trim", "Boards along the edges of the roof, the ridge, and the lead around the chimney")
    low_v, high_v = (DEPTH - STACK[3] + 0.03) / math.cos(PITCH), (DEPTH - STACK[1] - 0.02) / math.cos(PITCH)
    for x0, x1, v0, v1 in ((STACK[0] - 0.09, STACK[0] + 0.033, low_v - 0.27, high_v + 0.24), (STACK[2] - 0.033, STACK[2] + 0.09, low_v - 0.27, high_v + 0.24),
                           (STACK[0] + 0.0336, STACK[2] - 0.0336, low_v - 0.27, low_v + 0.12), (STACK[0] + 0.0336, STACK[2] - 0.0336, high_v - 0.16, high_v + 0.24)):
        p.add("iron", slope_box(True, x0, x1, v0, min(v1, RIDGE_V + 0.12), RAFTER + 0.050, RAFTER + 0.054))
        # And felt right on the boards, which closes the slot that the carpenter left around the bricks
        p.add("iron", slope_box(True, x0 - 0.06 * (x0 < STACK[0]), x1 + 0.06 * (x1 > STACK[2]), v0 - 0.03, min(v1 + 0.03, RIDGE_V + 0.10), RAFTER + 0.0224, RAFTER + 0.0254))
    for north in (False, True):
        for x0, x1 in ((-0.30, -0.272), (9.272, 9.30)):
            p.add("outside_paint", slope_box(north, x0, x1, EAVE_V - 0.02, RIDGE_V + 0.10, 0.02, RAFTER + 0.05))
        p.add("outside_paint", slope_box(north, -0.27, 9.27, EAVE_V - 0.03, EAVE_V - 0.002, 0.0, RAFTER + 0.02))
        p.add("shingle", slope_box(north, -0.30, 9.30, RIDGE_V + 0.0, RIDGE_V + 0.17, RAFTER + 0.056, RAFTER + 0.070))


# --- Outside -------------------------------------------------------------------------------------------------------------


def outside():
    lap, proud = 0.118, 0.018
    low, high = -0.27, 5.80

    def profile(top):
        out, z = [(0.055, low)], low
        while z < top:
            end = min(z + lap, top)
            out += [(0.0, z), (proud, end)] if end - z > 0.01 else []
            z = end
        return out + [(0.055, top + (0.044 if top == high else 0))]  # up to the roof boards

    gable = [(0.056, low - 1), (DEPTH - 0.056, low - 1), (DEPTH - 0.056, high + 0.04), (RIDGE_Y, high + RIDGE_Y * SLOPE), (0.056, high + 0.04)]
    for name, plane, flip, start, end, top in (("front", "yz", 0, 0, WIDTH, high), ("back", "yz", DEPTH, 0, WIDTH, high),
                                               ("west", "xz", 0, 0.056, DEPTH - 0.056, high + 3.62), ("east", "xz", WIDTH, 0.056, DEPTH - 0.056, high + 3.62)):
        p = piece(f"siding_{name}", f"Clapboard on the {name} of the house. Its back shows in the attic, as bare boards")
        loop = profile(top)
        if flip:
            loop = [(flip - d, z) for d, z in loop][::-1]
        bounds = dict(front=(0, 0, low, WIDTH, 0.06, top), back=(0, DEPTH - 0.06, low, WIDTH, DEPTH, top),
                      west=(0, 0, low, 0.06, DEPTH, top), east=(WIDTH - 0.06, 0, low, WIDTH, DEPTH, top))[name]
        p.line(f"_boards = {prism(loop, start, end, plane)}")
        if plane == "xz":
            p.line(f"_shape = {prism(gable, bounds[0] - 1, bounds[3] + 1, 'yz')}")
            p.line("_boards = _boards | intersect(_shape)")
        p.line(f"_wall = _boards | cut([{','.join(cutters(bounds, 0.1))}])")
        p.use("siding", "_wall")

    p = piece("corners", "Boards over the corners of the siding, and along the top of the foundation")
    for x in (0, WIDTH):
        for y in (0, DEPTH):
            sx, sy = (1 if x == 0 else -1), (1 if y == 0 else -1)
            p.add("outside_paint", box(x - sx * 0.014, y - sy * 0.014, low - 0.02, x + sx * 0.10, y + sy * 0.004, high - 0.06))
            p.add("outside_paint", box(x - sx * 0.014, y + sy * (0.004 + GAP), low - 0.02, x + sx * 0.004, y + sy * 0.10, high + 0.02))
    for y in (-0.035, DEPTH + 0.005):
        p.add("outside_paint", box(-0.035, y, low - 0.11, WIDTH + 0.035, y + 0.03, low - 0.018))
    for x in (-0.035, WIDTH + 0.005):
        p.add("outside_paint", box(x, 0.0, low - 0.11, x + 0.03, DEPTH, low - 0.018))

    p = piece("foundation", "The stone foundation")
    p.line(f"_ring = extrude2d({points(rect(-0.02, -0.02, WIDTH + 0.02, DEPTH + 0.02))},-1.0,-0.292,holes=[{points(rect(0.28, 0.28, WIDTH - 0.28, DEPTH - 0.28))}])")
    p.use("stone", "_ring")
    p.add("timber", *(box(*b) for b in ((0.004, 0.004, -0.290, WIDTH - 0.004, 0.18, -0.232), (0.004, DEPTH - 0.18, -0.290, WIDTH - 0.004, DEPTH - 0.004, -0.232),
                                        (0.004, 0.181, -0.290, 0.18, DEPTH - 0.181, -0.232), (WIDTH - 0.18, 0.181, -0.290, WIDTH - 0.004, DEPTH - 0.181, -0.232),
                                        (0.281, 4.55, -0.38, WIDTH - 0.281, 4.75, -0.232))))
    p.add("stone", *(box(x, 4.5, -1.0, x + 0.3, 4.8, -0.382) for x in (1.2, 3.6, 5.9, 7.6)))

    porch()
    patio()

    p = piece("chimney", "The brick chimney from the attic floor to above the roof")
    x0, y0, x1, y1 = STACK[0] + 0.03, STACK[1] + 0.02, STACK[2] - 0.03, STACK[3] - 0.03
    top = 10.15
    p.line(f"_shaft = union([{box(x0, y0, 5.45, x1, y1, top)},{box(x0 - 0.04, y0 - 0.04, top - 0.30, x1 + 0.04, y1 + 0.04, top - 0.16)}])"
           f" | cut([{box(x0 + 0.12, y0 + 0.12, top - 0.6, x1 - 0.12, y1 - 0.12, top + 0.1)},{box(x1 - 0.25, y0 - 0.1, top - 0.075, x1 + 0.1, y0 + 0.13, top + 0.1)}])")
    p.use("brick", "_shaft")


def porch():
    x0, x1, front = 4.0, 9.0, -1.9
    rng = random.Random("porch")
    p = piece("porch_deck", "The planks of the porch, its beams, and the steps")
    x = x0
    while x < x1 - 0.02:
        end = min(x + 0.128, x1)
        lift = rng.uniform(-0.002, 0.002)
        p.add("deck", box(x + 0.003, front - 0.03 + rng.uniform(-0.006, 0.006), DECK - 0.028 + lift, end - 0.003, -0.042, DECK + lift, (0, rng.uniform(-0.6, 0.6), 0)))
        x = end
    p.add("timber", box(x0 + 0.01, front, DECK - 0.20, x1 - 0.01, front + 0.05, DECK - 0.031), box(x0 + 0.01, -0.10, DECK - 0.20, x1 - 0.01, -0.045, DECK - 0.031),
          box(x0 + 0.01, -1.0, DECK - 0.20, x1 - 0.01, -0.95, DECK - 0.031))
    for x in (x0 + 0.02, 5.32, 6.72, x1 - 0.16):
        p.add("stone", box(x, front + 0.02, -0.95, x + 0.14, front + 0.16, DECK - 0.202))
    for i in range(1, 4):  # the porch is 0.5 m above the ground: three steps of 0.167
        z = DECK - i * (DECK - GROUND) / 3
        if i < 3:
            y = front - 0.05 - i * 0.29
            p.add("deck", box(5.46, y, z - 0.035, 6.64, y + 0.30, z, (0, 0.8 if i == 2 else 0, 0)))
    side = [(front - 0.055, DECK - 0.04), (front - 0.055, -0.85), (front - 0.66, -0.85), (front - 0.66, DECK - 0.39), (front - 0.06, DECK - 0.21)]
    side = [(front - 0.06, -0.85), (front - 0.66, -0.85), (front - 0.66, DECK - 2 * 0.1667 - 0.037), (front - 0.345, DECK - 2 * 0.1667 - 0.037), (front - 0.345, DECK - 0.1667 - 0.037), (front - 0.06, DECK - 0.1667 - 0.037)]
    p.add("deck", prism(side, 5.48, 5.52, "yz"), prism(side, 6.58, 6.62, "yz"))

    p = piece("porch_rail", "Posts and railing of the porch. Some balusters are gone, and one hangs loose")
    posts = (4.12, 5.36, 6.74, 8.88)
    beam = 2.42
    for x in posts:
        p.add("outside_paint", box(x - 0.055, front + 0.045, DECK + 0.001, x + 0.055, front + 0.155, beam), box(x - 0.075, front + 0.025, DECK + 0.0012, x + 0.075, front + 0.044, DECK + 0.16),
              box(x - 0.075, front + 0.156, DECK + 0.0012, x + 0.075, front + 0.175, DECK + 0.16))
    lost = {2, 3, 9, 14, 21}
    count = 0

    def rail(a, b, along_x, at):
        nonlocal count
        place = lambda s0, s1, d0, d1, z0, z1, rot=None: box(s0, at + d0, z0, s1, at + d1, z1, rot) if along_x else box(at + d0, s0, z0, at + d1, s1, z1, rot)
        p.add("outside_paint", place(a, b, -0.03, 0.03, DECK + 0.80, DECK + 0.84), place(a, b, -0.02, 0.02, DECK + 0.10, DECK + 0.14))
        s = a + 0.07
        while s < b - 0.05:
            if count not in lost:
                p.add("outside_paint", place(s - 0.014, s + 0.014, -0.014, 0.014, DECK + 0.14 + GAP, DECK + 0.80 - GAP))
            elif count == 9:
                p.add("outside_paint", place(s - 0.014, s + 0.014, -0.014, 0.014, DECK + 0.36, DECK + 0.795, (0, 9, 0) if along_x else (9, 0, 0)))
            count += 1
            s += 0.125

    rail(4.176, 5.304, True, front + 0.10)
    rail(6.796, 8.824, True, front + 0.10)
    rail(front + 0.156, -0.05, False, 4.12)
    rail(front + 0.156, -0.05, False, 8.88)

    p = piece("porch_roof", "The frame of the porch roof, its boards, and its shingles")
    low, high = beam + 0.12, 3.02
    p.add("timber", box(x0 + 0.02, front + 0.04, beam + 0.001, x1 - 0.02, front + 0.16, low))
    p.add("timber", box(x0 + 0.02, -0.05, high - 0.13, x1 - 0.02, -0.002, high - 0.01))
    run = -front + 0.25
    angle = math.degrees(math.atan2(high - low, -front - 0.1))
    slant = math.tan(math.radians(angle))
    length = run / math.cos(math.radians(angle))
    for i in range(10):
        x = x0 + 0.03 + i * (x1 - x0 - 0.11) / 9
        z = high - 0.02 - run / 2 * slant
        p.add("timber", box(x, -run / 2 - length / 2 - 0.004, z, x + 0.05, -run / 2 + length / 2 - 0.004, z + 0.09, (angle, 0, 0)))
    v = 0.0
    while v < length - 0.02:
        end = min(v + rng.choice((0.14, 0.17)), length)
        middle = (v + end) / 2
        y, z = -middle * math.cos(math.radians(angle)), high - middle * math.sin(math.radians(angle)) + 0.0855
        for a, b in cut_lengths(rng, x0 - 0.12, x1 + 0.12, 2, 4):
            if not (6.9 < (a + b) / 2 < 8.4 and 0.9 < v < 1.2):
                p.add("roof_board", box(a + 0.001, y - (end - v) / 2 + 0.002, z, b - 0.001, y + (end - v) / 2 - 0.002, z + 0.02, (angle, 0, 0)))
        v = end
    p.add("shingle", *(box(x0 - 0.14, -(i + 0.5) * 0.15 - 0.03, high - (i + 0.5) * 0.15 * slant + 0.1115 - 0.004, x1 + 0.14, -(i + 0.5) * 0.15 + 0.15, high - (i + 0.5) * 0.15 * slant + 0.1115 + 0.004,
                          (angle - 2.4, 0, 0)) for i in range(1, 15)))


def patio():
    p = piece("patio", "The slabs behind the kitchen, some of them cracked, and the steps to the back door")
    rng = random.Random("patio")
    size = 0.6
    for i in range(8):
        for j in range(5):
            x, y = 4.1 + i * size, DEPTH + 0.05 + j * size
            if (i, j) in ((7, 4), (0, 4)):
                continue
            a, b = 0.006, size - 0.006
            z = PATIO + rng.uniform(-0.010, 0.004)
            tilt = (rng.uniform(-0.9, 0.9), rng.uniform(-0.9, 0.9), rng.uniform(-0.5, 0.5))
            corners = [(a, a), (b, a), (b, b), (a, b)]
            if rng.random() < 0.38:  # cracked from one side to the other
                s, e = rng.uniform(0.15, 0.45), rng.uniform(0.15, 0.45)
                line = [(s + (e - s) * t + (rng.uniform(-0.035, 0.035) if 0 < t < 1 else 0), a + (b - a) * t) for t in (0, 0.17, 0.33, 0.5, 0.66, 0.84, 1)]
                halves = [[(a, a), *[(q[0] - 0.003, q[1]) for q in line], (a, b)], [(b, b), *[(q[0] + 0.003, q[1]) for q in line[::-1]], (b, a)]]
            else:
                halves = [corners]
            for loop in halves:
                extra = rng.uniform(-0.012, 0.006) if len(halves) > 1 else 0
                loop = loop if area(loop) > 0 else loop[::-1]
                p.add("slab", f"{prism([(q[0] - size / 2, q[1] - size / 2) for q in loop], -0.055, 0)}|rot({num(tilt[0] + rng.uniform(-0.8, 0.8))},{num(tilt[1])},{num(tilt[2])})|move({num(x + size / 2)},{num(y + size / 2)},{num(z + extra)})")
    p.add("stone", box(4.85, DEPTH + 0.045, -0.9, 6.20, DEPTH + 0.40, -0.18), box(4.75, DEPTH + 0.402, -0.9, 6.30, DEPTH + 0.74, -0.36))


def area(loop):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(loop, loop[1:] + loop[:1])) / 2


# --- Doors and windows ----------------------------------------------------------------------------------------------------


def door_frames():
    for name, d in DOORS.items():
        p = piece(f"doorframe_{name}", f"The lining, casing, and threshold of the door '{name}'")
        half = d["thick"] / 2
        a, b, z, top = d["a"], d["b"], d["z"], d["z"] + d["h"]
        outer = name in ("front", "back")

        def place(s0, s1, d0, d1, z0, z1, rot=None):
            return box(s0, d["at"] + d0, z0, s1, d["at"] + d1, z1, rot) if d["axis"] == "x" else box(d["at"] + d0, s0, z0, d["at"] + d1, s1, z1, rot)

        p.add("paint", place(a - JAMB + GAP, a, -half + GAP, half - GAP, z - 0.001, top), place(b, b + JAMB - GAP, -half + GAP, half - GAP, z - 0.001, top),
              place(a - JAMB + GAP, b + JAMB - GAP, -half + GAP, half - GAP, top + GAP, top + JAMB - GAP))
        for side in (-1, 1):
            face = (half, half + 0.017) if side > 0 else (-half - 0.017, -half)
            wide, kind = 0.085, "paint"
            if outer and side == (-1 if name == "front" else 1):
                face, wide, kind = ((-half - 0.03, -half) if side < 0 else (half, half + 0.03)), 0.11, "outside_paint"
            low = z - (0.0 if kind == "paint" else 0.02)
            right = wide
            if name == "toilet" and side > 0:
                right, wide = 0.075, 0.085
            roof = min(top + wide, z + CEILING - 0.02)
            p.add(kind, place(a - wide, a - 0.006, *face, low + 0.0005, top + 0.006), place(b + 0.006, b + right, *face, low + 0.0005, top + 0.006),
                  place(a - wide - (0.012 if right == wide else 0), b + right + (0.012 if right == wide else 0), *face, top + 0.006 + GAP, roof))
        # The stop that the door closes against, on the side away from the leaf
        stop = (-0.012, 0.012)
        leaf = d["side"] * (half - 0.02)
        s0, s1 = sorted((leaf - d["side"] * 0.024, leaf - d["side"] * 0.036))
        p.add("paint", place(a + GAP, a + 0.011, s0, s1, z + 0.001, top - GAP), place(b - 0.011, b - GAP, s0, s1, z + 0.001, top - GAP), place(a + 0.0115, b - 0.0115, s0, s1, top - 0.011, top - GAP))
        lip = 0.0
        if outer:
            out = -1 if name == "front" else 1
            d0, d1 = sorted((out * (half + 0.045), -out * half))
            p.add("floor", place(a - JAMB + 0.001, b + JAMB - 0.001, d0, d1, z - 0.045, z + 0.004))
        else:
            p.add("floor", place(a - JAMB + 0.001, b + JAMB - 0.001, -half - 0.001, half + 0.001, z - 0.0212, z + 0.003))


def door_leaf(name, d):
    """A door with four panels. The hinge is the origin, and the door reaches along +X."""
    p = piece(f"door_{name}", f"The door '{name}', with its hinge at the origin")
    w, h, t = d["b"] - d["a"] - 0.008, d["h"] - 0.012, 0.018
    x0, z0 = 0.003, 0.008
    stile, rails = 0.105, ((0, 0.20), (0.40, 0.55), (0.92, 1.0))
    kind = "door"
    p.add(kind, box(x0, -t, z0, x0 + stile, t, h), box(w - stile, -t, z0, w, t, h))
    heights = [z0 + (h - z0) * v for v in (0, 0.105, 0.42, 0.50, 0.945, 1)]
    a, b = x0 + stile + GAP, w - stile - GAP
    for low, high in ((heights[0], heights[1]), (heights[2], heights[3]), (heights[4], heights[5])):
        p.add(kind, box(a, -t, low, b, t, high))
    middle = (a + b) / 2
    for low, high in ((heights[1], heights[2]), (heights[3], heights[4])):
        p.add(kind, box(middle - 0.05, -t, low + GAP, middle + 0.05, t, high - GAP))
        for s0, s1 in ((a, middle - 0.05 - GAP), (middle + 0.05 + GAP, b)):
            p.add(kind, box(s0, -0.007, low + GAP, s1, 0.007, high - GAP))
            c, e = 0.045, 0.012  # the raised field in the middle of a panel
            for side in (-1, 1):
                y0, y1 = sorted((side * 0.0072, side * 0.0122))
                p.add(kind, box(s0 + c, y0, low + c, s1 - c, y1, high - c))
    if name not in ("attic",):
        knob = "[(0,0),(0.010,0),(0.010,0.020),(0.024,0.032),(0.028,0.044),(0.022,0.056),(0,0.060)]"
        p.add("brass", f"revolve({knob},segs=16)|rot(-90,0,0)|move({num(w - 0.055)},{num(t + 0.0025)},0.98)", f"revolve({knob},segs=16)|rot(90,0,0)|move({num(w - 0.055)},{num(-t - 0.0025)},0.98)")
        p.add("brass", box(w - 0.075, t + GAP, 0.90, w - 0.035, t + 0.0022, 1.05), box(w - 0.075, -t - 0.0022, 0.90, w - 0.035, -t - GAP, 1.05))
    else:
        p.add("iron", box(w - 0.07, -t - 0.02, 0.95, w - 0.05, -t - GAP, 1.07))


def windows():
    for name, w in WINDOWS.items():
        inward = 1 if w["at"] == 0 else -1
        a, b, z, top = w["c"] - w["w"] / 2, w["c"] + w["w"] / 2, w["z"], w["z"] + w["h"]
        rng = random.Random("window " + name)

        def place(s0, s1, d0, d1, z0, z1, rot=None):
            """d is the depth from the outside of the wall."""
            y0, y1 = w["at"] + inward * d0, w["at"] + inward * d1
            if w["axis"] == "x":
                return box(s0, min(y0, y1), z0, s1, max(y0, y1), z1, rot)
            turn = (rot[1], rot[0], rot[2]) if rot else None
            return box(min(y0, y1), s0, z0, max(y0, y1), s1, z1, turn)

        deep = OUTER if name != "attic" else 0.075
        if name == "toilet":
            deep = 0.22
        p = piece(f"window_{name}", f"The frame, sashes, and casing of the window '{name}'")
        kind = "outside_paint"
        p.add("paint", place(a - JAMB + GAP, a, 0.0, deep - GAP, z, top), place(b, b + JAMB - GAP, 0.0, deep - GAP, z, top), place(a - JAMB + GAP, b + JAMB - GAP, 0.0, deep - GAP, top + GAP, top + JAMB - GAP))
        p.add("paint", place(a - JAMB + GAP, b + JAMB - GAP, 0.0, deep - GAP, z - JAMB + GAP, z - GAP))
        p.add(kind, place(a - 0.11, a - 0.004, -0.028, 0.0 - GAP, z - 0.005, top + 0.005), place(b + 0.004, b + 0.11, -0.028, -GAP, z - 0.005, top + 0.005),
              place(a - 0.125, b + 0.125, -0.034, -GAP, top + 0.0055, top + 0.12), place(a - 0.125, b + 0.125, -0.07, -GAP, z - 0.045, z - 0.0055))
        if name != "attic":
            p.add("paint", place(a - 0.085, a - 0.005, deep, deep + 0.017, z + 0.0005, top + 0.005), place(b + 0.005, b + 0.085, deep, deep + 0.017, z + 0.0005, top + 0.005),
                  place(a - 0.097, b + 0.097, deep, deep + 0.020, top + 0.0055, top + 0.095), place(a - 0.11, b + 0.11, deep + GAP, deep + 0.055, z - 0.024, z),
                  place(a - 0.08, b + 0.08, deep, deep + 0.015, z - 0.105, z - 0.0245))
        # Two sashes of two rows of panes. The upper one is farther out
        glass = piece(f"glass_{name}", f"The panes that are left in the window '{name}'")
        half = w["h"] / 2
        f = 0.04
        shift = 0.03 if deep > 0.1 else 0.0
        for level, (d0, d1) in enumerate(((0.052 + shift, 0.080 + shift), (0.020 + shift, 0.048 + shift))):
            low, high = z + level * half + 0.001, z + (level + 1) * half - 0.001 + (0.0 if level else 0.02)
            if level:
                high = top - 0.001
            s0, s1 = a + 0.002, b - 0.002
            p.add("paint", place(s0, s0 + f, d0, d1, low, high), place(s1 - f, s1, d0, d1, low, high), place(s0 + f + GAP, s1 - f - GAP, d0, d1, low, low + f), place(s0 + f + GAP, s1 - f - GAP, d0, d1, high - f, high))
            inner = (s0 + f + GAP, s1 - f - GAP, low + f + GAP, high - f - GAP)
            bar_ = 0.009
            middle = (inner[2] + inner[3]) / 2
            p.add("paint", place(inner[0], inner[1], d0 + 0.004, d1 - 0.004, middle - bar_, middle + bar_))
            step = (inner[1] - inner[0]) / w["cols"]
            for c in range(1, w["cols"]):
                s = inner[0] + step * c
                p.add("paint", place(s - bar_, s + bar_, d0 + 0.004, d1 - 0.004, inner[2], middle - bar_ - GAP), place(s - bar_, s + bar_, d0 + 0.004, d1 - 0.004, middle + bar_ + GAP, inner[3]))
            depth = (d0 + d1) / 2
            for c in range(w["cols"]):
                for r in range(2):
                    g0, g1 = inner[0] + step * c - 0.002, inner[0] + step * (c + 1) + 0.002
                    h0, h1 = (inner[2] - 0.002, middle + 0.002) if r == 0 else (middle - 0.002, inner[3] + 0.002)
                    if (c, r + 2 * level) not in w["broken"]:
                        glass.add("glass", place(g0, g1, depth - 0.0015, depth + 0.0015, h0, h1))
                        continue
                    for corner in rng.sample(range(4), rng.randint(1, 3)):  # what is left sits in the corners
                        cx, cz = (g0, g1)[corner % 2], (h0, h1)[corner // 2]
                        dx, dz = (1, -1)[corner % 2] * (g1 - g0), (1, -1)[corner // 2] * (h1 - h0)
                        r1, r2, r3 = rng.uniform(0.3, 0.85), rng.uniform(0.25, 0.8), rng.uniform(0.12, 0.3)
                        loop = [(cx, cz), (cx + dx * r1, cz), (cx + dx * r3, cz + dz * r3 * rng.uniform(0.7, 1.2)), (cx, cz + dz * r2)]
                        loop = loop if area(loop) > 0 else loop[::-1]
                        y0, y1 = sorted((w["at"] + inward * (depth - 0.0015), w["at"] + inward * (depth + 0.0015)))
                        glass.add("glass", prism(loop, y0, y1, "xz" if w["axis"] == "x" else "yz"))
        if w.get("boards"):
            q = piece(f"boards_{name}", f"Planks that somebody nailed over the window '{name}' from the inside")
            count = w["boards"]
            step = (w["h"] + 0.06) / count
            for i in range(count):
                if (name, i) == ("small_w", 1):
                    continue
                low = z + 0.0 + i * step + rng.uniform(0, 0.03)
                s0, s1 = a - rng.uniform(0.05, 0.16), b + rng.uniform(0.05, 0.16)
                d0 = deep + 0.0225 + (0.024 if i % 2 else 0.0)
                q.add("pine", place(s0, s1, d0, d0 + 0.021, low, low + min(step - 0.02, rng.uniform(0.13, 0.19)), (0, rng.uniform(-3.5, 3.5), 0)))


# --- Trim: skirting, picture rails, and cornices ----------------------------------------------------------------------------


def trim():
    for name, room in ROOMS.items():
        if name == "toilet":
            continue
        p = piece(f"trim_{name}", f"Skirting, rails, and cornice of the room '{name}'")
        kind = "paint"
        z = room["z"]
        high = 0.16 if name not in ("kitchen", "bath") else 0.10
        profile = [("skirt", 0.0, high, 0.017), ("cap", high + GAP, high + 0.022, 0.011), ("top", CEILING - 0.055, CEILING - 0.001, 0.030), ("top2", CEILING - 0.09, CEILING - 0.0555, 0.014)]
        if room["rail"]:
            profile.append(("rail", room["rail"], room["rail"] + 0.045, 0.020))
        n = len(room["poly"])
        for i, (a, b, normal) in enumerate(edges(room["poly"])):
            before, after = room["poly"][i - 1], room["poly"][(i + 2) % n]
            cross = lambda p0, p1, p2: (p1[0] - p0[0]) * (p2[1] - p1[1]) - (p1[1] - p0[1]) * (p2[0] - p1[0])
            starts, ends = cross(before, a, b) > 0, cross(a, b, after) > 0  # whether the corner is one that sticks into the wall
            along_x = abs(b[0] - a[0]) > abs(b[1] - a[1])
            s0, s1 = (a[0], b[0]) if along_x else (a[1], b[1])
            way = 1 if s1 > s0 else -1
            for part, low, top, depth in profile:
                if name == "hall" and part in ("skirt", "cap", "top", "top2"):
                    if normal == (-1, 0) or (part.startswith("top") and normal == (-1.0, 0.0)):
                        continue  # the stair is there
                e0, e1 = s0, s1
                if along_x:
                    e0 += 0 if starts else -way * depth
                    e1 += 0 if ends else way * depth
                else:
                    e0 += way * (depth + GAP) if starts else 0
                    e1 -= way * (depth + GAP) if ends else 0
                lo, hi = min(e0, e1), max(e0, e1)
                spans = [(lo + 0.0004, hi - 0.0004)]
                if name == "hall" and abs(normal[0] + 1) < 0.01:
                    continue
                if name == "hall" and along_x:
                    limit = 7.33 if normal[1] > 0 else 7.80
                    if part.startswith("top"):
                        limit = 7.9 if normal[1] > 0 else 7.80
                    spans = [(lo + 0.0004, min(hi, limit))]
                if name == "landing" and normal[0] < -0.5 and part in ("skirt", "cap"):
                    spans = [(3.75, hi - 0.0004)]
                if name == "landing" and along_x and normal[1] > 0 and a[1] < 1 and part in ("skirt", "cap"):
                    spans = [(lo + 0.0004, 7.86)]
                for o in openings():
                    across = (o[1], o[4]) if along_x else (o[0], o[3])
                    at = a[1] if along_x else a[0]
                    if across[0] - 0.02 < at < across[1] + 0.02 and o[2] < z + top and o[5] > z + low:
                        c0, c1 = (o[0], o[3]) if along_x else (o[1], o[4])
                        room_for = 0.0615  # up to the casing
                        spans = [s for q in spans for s in ((q[0], min(q[1], c0 - room_for)), (max(q[0], c1 + room_for), q[1])) if s[1] - s[0] > 0.015]
                if name == "living" and along_x and normal[1] < 0 and top < 1.4:
                    spans = [s for q in spans for s in ((q[0], min(q[1], 1.645)), (max(q[0], 3.255), q[1])) if s[1] - s[0] > 0.015]
                for c0, c1 in spans:
                    at = a[1] if along_x else a[0]
                    toward = normal[1] if along_x else normal[0]
                    d0, d1 = sorted((at + toward * 0.0024, at + toward * depth))
                    p.add(kind, box(c0, d0, z + low, c1, d1, z + top) if along_x else box(d0, c0, z + low, d1, c1, z + top))
        if name == "landing":  # what closes the edge of the floor around the stairwell
            p.add(kind, box(7.882, 0.2005, 2.599, 7.902, 3.7375, 2.8365), box(7.882, 3.738, 2.599, 8.7995, 3.758, 2.8365))


# --- Stairs ----------------------------------------------------------------------------------------------------------------


def baluster(x, y, low, high):
    """A turned baluster, square at both ends."""
    h = high - low
    r = [(0.000, 0.0), (0.0125, 0.0), (0.0125, 0.16), (0.008, 0.18), (0.0145, 0.21), (0.0085, 0.25), (0.0135, 0.42), (0.0120, 0.60), (0.0075, 0.76), (0.0130, 0.79), (0.0080, 0.82), (0.0125, 0.84), (0.0125, 1.0), (0.0, 1.0)]
    return f"revolve([{','.join(f'({num(a)},{num(b * h)})' for a, b in r)}],segs=10)|move({num(x)},{num(y)},{num(low)})"


def newel(p, x, y, low, high):
    p.add("dark_wood", box(x - 0.045, y - 0.045, low, x + 0.045, y + 0.045, high), box(x - 0.058, y - 0.058, high + GAP, x + 0.058, y + 0.058, high + 0.022),
          f"sphere(0.042,segs=20)|move({num(x)},{num(y)},{num(high + 0.066)})")


def stairs():
    s = STAIR
    x0, x1, turn, going = s["x0"], s["x1"], s["turn_y"], s["going"]
    low = s["low"] * RISER
    p = piece("stair_main", "The main stair: two steps, a landing in the corner, and the long flight")
    a, b = x0 + 0.002, x1 - 0.002
    for i in range(1, 3):  # the two steps from the hall
        left = x0 - (3 - i) * s["low_going"]
        p.add("stair", box(left - 0.025, 0.204, i * RISER - 0.03, left + s["low_going"] - (0.0 if i == 1 else 0.001), turn + 0.02, i * RISER))
        p.add("paint", box(left, 0.206, (i - 1) * RISER + GAP, left + 0.018, turn, i * RISER - 0.03 - GAP))
        p.add("paint", box(left + 0.0185, turn - 0.02, (i - 1) * RISER * 0 + GAP, left + s["low_going"] - GAP, turn, i * RISER - 0.03 - GAP))
    p.add("paint", box(x0, 0.206, 2 * RISER + GAP, x0 + 0.018, turn - 0.002, low - 0.03 - GAP))
    for i in range(6):  # boards of the low landing
        y0 = 0.204 + i * (turn - 0.204) / 6
        p.add("stair", box(x0 - 0.025, y0 + 0.001, low - 0.03, b, y0 + (turn - 0.204) / 6 - 0.001, low))
    saw = []
    for i in range(1, s["risers"]):
        y = turn + (i - 1) * going
        z = low + i * RISER
        p.add("stair", box(a + 0.0, y - 0.025, z - 0.03, b, y + going - GAP, z, (0, 0, 0)))
        p.add("paint", box(a, y, z - RISER + GAP, b, y + 0.018, z - 0.03 - GAP))
        saw += [(y + 0.019, z - 0.0315), (y + going + 0.018, z - 0.0315)]
    y = STAIR_TOP
    p.add("paint", box(a, y - 0.016, UPPER - RISER + GAP, b, y - 0.0005, UPPER - 0.0305))
    p.add("stair", box(a, y - 0.025, UPPER - 0.03, b, y - 0.0012, UPPER - 0.0005))
    bottom = [(saw[-1][0] - 0.02, nosing(saw[-1][0] - 0.02) - 0.262), (turn + 0.12, nosing(turn + 0.12) - 0.262), (turn + 0.019, low - 0.05)]
    p.add("timber", prism([(q[0], q[1]) for q in saw[:-1]] + [(STAIR_TOP - 0.017, saw[-1][1]), (STAIR_TOP - 0.017, nosing(STAIR_TOP) - 0.27)] + bottom[1:], a + 0.01, b - 0.01, "yz"))
    # The string on the open side, which carries the balusters
    up = lambda y, d: nosing(y) + d
    y0, y1 = turn + 0.045, STAIR_TOP + 0.0
    p.add("dark_wood", prism([(y0, up(y0, -0.30)), (y1, up(y1, -0.30)), (y1, up(y1, 0.045)), (y0, up(y0, 0.045))], x0 - 0.044, x0, "yz"))

    p = piece("stair_rail", "Newels, handrails, and balusters of the main stair. One baluster is broken")
    x = x0 - 0.022
    newel(p, x - 0.03, turn, 0.0012, low + 1.02)
    newel(p, x - 0.024, STAIR_TOP + 0.045, UPPER + 0.0005, UPPER + 1.02)
    handrail = [(-0.026, -0.022), (0.026, -0.022), (0.031, 0.0), (0.024, 0.018), (0.010, 0.026), (-0.010, 0.026), (-0.024, 0.018), (-0.031, 0.0)]
    rail = lambda a, b: f"sweep([{','.join(tup(q) for q in handrail)}],[{tup(a)},{tup(b)}],up=(0,0,1))"
    start, end = turn + 0.047, STAIR_TOP - 0.002
    p.add("dark_wood", rail((x, start, up(start, 0.86)), (x, end, up(end, 0.86))))
    slope = RISER / going
    y = turn + 0.13
    count = 0
    while y < end - 0.05:
        low_z, high_z = up(y, 0.045) + 0.0125 * slope, up(y, 0.86) - 0.024 * math.sqrt(1 + slope * slope) - 0.0125 * slope
        if count == 7:  # snapped: a stump below, and the upper half hangs askew
            p.add("paint", box(x - 0.012, y - 0.012, low_z, x + 0.012, y + 0.012, low_z + 0.17), box(x - 0.012, y - 0.012, high_z - 0.36, x + 0.012, y + 0.012, high_z - 0.01, (6, -8, 0)))
        elif count != 13:
            p.add("paint", baluster(x, y, low_z, high_z))
        y += 0.118
        count += 1
    # The guard around the stairwell upstairs
    p.add("dark_wood", rail((x - 0.024, 0.202, UPPER + 0.90), (x - 0.024, STAIR_TOP - 0.002, UPPER + 0.90)))
    p.add("paint", box(x - 0.055, 0.202, UPPER + 0.0005, x + 0.012, STAIR_TOP - 0.002, UPPER + 0.03))
    y = 0.30
    count = 0
    while y < STAIR_TOP - 0.05:
        if count not in (11, 12):
            p.add("paint", baluster(x - 0.024, y, UPPER + 0.0306, UPPER + 0.875))
        y += 0.122
        count += 1

    p = piece("spandrel", "The panelled wall below the stair, with the door of the toilet")
    top = lambda y: nosing(y) - 0.18
    knee = turn + (2.598 + 0.18 - nosing(turn)) * going / RISER
    loop = [(turn + 0.046, 0.0), (4.598, 0.0), (4.598, 2.598), (min(knee, STAIR_TOP), 2.598), (turn + 0.046, top(turn + 0.046))]
    p.line(f"_wall = {prism(loop, 7.80, 7.8815, 'yz')} | cut([{box(*door_box(DOORS['toilet'], 0.05))}])")
    p.use("beadboard", "_wall")
    p.add("paint", box(7.785, turn + 0.05, 0.001, 7.7995, DOORS["toilet"]["a"] - 0.0866, 0.15))

    q = ATTIC_STAIR
    p = piece("stair_attic", "The steep stair to the attic")
    a, b = q["x0"] + 0.002, q["x1"] - 0.002
    for i in range(1, q["risers"]):
        y = q["y0"] + (i - 1) * q["going"]
        z = UPPER + i * q["rise"]
        p.add("pine", box(a, y - 0.03, z - 0.028, b, y + q["going"] - GAP, z), box(a, y, z - q["rise"] + GAP, b, y + 0.016, z - 0.028 - GAP))
    y = q["y0"] + 12 * q["going"]
    p.add("pine", box(a, y, ATTIC - q["rise"] + GAP, b, y + 0.016, ATTIC - 0.0265), box(a, y - 0.03, ATTIC - 0.026, b, 3.598, ATTIC - 0.001))



# --- The fireplace ---------------------------------------------------------------------------------------------------------


def fireplace():
    p = piece("fireplace", "The brick fireplace of the living room, with its hearth and mantel shelf")
    arch = [(2.02, -0.1), (2.88, -0.1), (2.88, 0.66), (2.72, 0.745), (2.45, 0.775), (2.18, 0.745), (2.02, 0.66)]
    p.line(f"_mass = union([{box(1.65, 4.44, 0.0005, 3.25, 4.625, 1.17)},{box(1.82, 4.60, -0.24, 3.08, 5.15, 1.14)}])")
    p.line(f"_inside = {prism(arch, 4.40, 5.02, 'xz')}")
    p.line(f"_flue = {box(2.2, 4.72, 0.5, 2.7, 4.98, 1.4)}")
    p.line("_brick = _mass | cut([_inside, _flue])")
    p.use("brick", "_brick")
    p.add("dark_wood", box(1.57, 4.385, 1.172, 3.33, 4.5995, 1.215), box(1.62, 4.41, 1.135, 3.28, 4.4395, 1.1715))
    p.add("slab", box(1.60, 4.02, 0.0045, 3.30, 4.4395, 0.032), box(2.0255, 4.445, -0.02, 2.8745, 5.015, 0.012))
    rng = random.Random("ash")
    q = piece("grate", "An iron grate with a few pieces of burnt wood")
    q.add("iron", *(box(2.2 + 0.07 * i, 4.55, 0.10, 2.212 + 0.07 * i, 4.82, 0.112) for i in range(8)), box(2.17, 4.5355, 0.09, 2.73, 4.5495, 0.17), box(2.17, 4.8205, 0.09, 2.73, 4.8345, 0.13))
    q.add("iron", *(box(x, y, 0.0125, x + 0.014, y + 0.014, 0.0895) for x in (2.18, 2.70) for y in (4.5355, 4.8205)))
    q.add("timber", "cyl(0.035,0.42,segs=9,axis=x)|rot(0,0,12)|move(2.45,4.66,0.150)", "cyl(0.028,0.36,segs=9,axis=x)|rot(4,0,-20)|move(2.47,4.735,0.147)")


# --- Loose things ----------------------------------------------------------------------------------------------------------


def rubble():
    """Pieces of the ceiling that lie below the hole they came from."""
    for name, room, count, seed in (("child", ROOMS["child"], 95, 4), ("kitchen", ROOMS["kitchen"], 34, 6)):
        hole = next(h for h in HOLES if h["room"] == name and h["on"] == "ceiling")
        cx = sum(q[0] for q in hole["poly"]) / len(hole["poly"])
        cy = sum(q[1] for q in hole["poly"]) / len(hole["poly"])
        p = piece(f"rubble_{name}", f"What fell from the ceiling of the room '{name}'")
        rng = random.Random(seed)
        z = room["z"]
        placed = []
        for i in range(count):
            r = rng.uniform(0.02, 0.13) * (1 if i > 8 else 1.7)
            far = abs(rng.gauss(0, 0.42 if name == "child" else 0.30))
            a = rng.uniform(0, 6.283)
            x, y = cx + far * math.cos(a), cy + far * math.sin(a)
            if not (4.9 + r < x < 8.76 - r and 4.8 + r < y < 8.36 - r) or (name == "kitchen" and (y > 7.72 or x > 8.1 and y < 7.4)):
                continue
            under = sum(1 for q in placed if math.hypot(q[0] - x, q[1] - y) < q[2] + r * 0.6)
            if under > 3:
                continue
            placed.append((x, y, r))
            sides = rng.randint(5, 8)
            loop = [(r * rng.uniform(0.6, 1) * math.cos(6.283 * k / sides), r * rng.uniform(0.6, 1) * math.sin(6.283 * k / sides)) for k in range(sides)]
            tilt = rng.uniform(2, 9) + 5 * under
            t = 0.013
            p.add("plaster", f"{prism(loop, -t / 2, t / 2)}|rot({num(rng.uniform(-tilt, tilt))},{num(rng.uniform(-tilt, tilt))},{num(rng.uniform(0, 360))})|move({num(x)},{num(y)},{num(z + 0.010 + 0.014 * under + r * 0.03)})")
        for i in range(16 if name == "child" else 5):
            x, y = cx + rng.gauss(0, 0.45), cy + rng.gauss(0, 0.4)
            length = rng.uniform(0.2, 0.7)
            if 5.2 < x < 8.3 and 5.1 < y < (7.9 if name == "child" else 7.4):
                c = (x, y, z + 0.035 + 0.007 * i % 0.03)
                p.add("lath", box(c[0] - length / 2, c[1] - 0.0175, c[2] - 0.0035, c[0] + length / 2, c[1] + 0.0175, c[2] + 0.0035, (rng.uniform(-4, 4), rng.uniform(-3, 3), rng.uniform(0, 180))))


# Strips of wallpaper that came loose at the top and fell forward, so that their back shows: the wall, the middle along
# it, the upper end of the bare place above the floor, its width and length, and how much the end rolls up.
CURLS = [
    dict(room="living", on="west", s=3.62, z=1.80, w=0.40, l=0.78, bow=0.20),
    dict(room="living", on="south", s=2.40, z=2.02, w=0.36, l=0.55, bow=0.13),
    dict(room="living", on="north", s=0.72, z=1.42, w=0.30, l=0.42, bow=0.12),
    dict(room="dining", on="west", s=5.55, z=1.95, w=0.44, l=0.95, bow=0.24),
    dict(room="dining", on="north", s=3.75, z=1.62, w=0.34, l=0.60, bow=0.15),
    dict(room="hall", on="west", s=1.55, z=1.75, w=0.34, l=0.52, bow=0.13),
    dict(room="hall", on="north", s=5.10, z=2.20, w=0.40, l=0.85, bow=0.20),
    dict(room="landing", on="north", s=2.25, z=2.05, w=0.38, l=0.62, bow=0.15),
    dict(room="landing", on="north", s=7.62, z=1.85, w=0.42, l=0.80, bow=0.18),
    dict(room="main", on="west", s=2.90, z=1.98, w=0.40, l=0.90, bow=0.22),
    dict(room="main", on="north", s=1.55, z=1.70, w=0.34, l=0.48, bow=0.12),
    dict(room="small", on="east", s=6.55, z=2.20, w=0.42, l=0.95, bow=0.22),
    dict(room="small", on="west", s=7.75, z=1.55, w=0.34, l=0.55, bow=0.14),
    dict(room="child", on="east", s=7.22, z=2.32, w=0.46, l=1.25, bow=0.34),
    dict(room="child", on="north", s=7.32, z=2.38, w=0.50, l=1.10, bow=0.30),
    dict(room="child", on="south", s=8.10, z=2.15, w=0.40, l=0.80, bow=0.19),
    dict(room="child", on="west", s=6.10, z=1.90, w=0.36, l=0.60, bow=0.14),
    dict(room="kitchen", on="east", s=7.72, z=2.42, w=0.42, l=0.70, bow=0.20),
]


def wall_frame(room, on):
    """Origin and directions of a wall: its place, whether it runs along X, and the way into the room."""
    xs, ys = [q[0] for q in room["poly"]], [q[1] for q in room["poly"]]
    if on in ("north", "south"):
        return True, (max(ys) if on == "north" else min(ys)), (-1 if on == "north" else 1)
    return False, (max(xs) if on == "east" else min(xs)), (-1 if on == "east" else 1)


def hang(curl):
    """How long the loose strip is. Its end stays above the floor, and some of it tore off."""
    return min(curl["l"] * 0.9, curl["z"] - curl["l"] - 0.10 + 0.04)


def curls():
    """Thin strips, which hang from the wall and roll up. The places on the paper that they came from are kept for the images."""
    table = {}
    for name, room in ROOMS.items():
        mine = [c for c in CURLS if c["room"] == name]
        if not mine:
            continue
        p = piece(f"curl_{name}", f"Strips of wallpaper that hang from the walls of the room '{name}'", smooth=80)
        kept = []
        for c in mine:
            along_x, at, into = wall_frame(room, c["on"])
            rng = random.Random(str(c["s"]))
            lean = rng.uniform(-0.10, 0.10)
            across, down = 7, 26
            fold = c["z"] - c["l"] + room["z"]
            long, bend = hang(c), rng.uniform(0.022, 0.036)
            grid = []
            for i in range(across + 1):
                line = []
                u = (i / across - 0.5) * c["w"]
                x, z, done = 0.0015, fold - 0.015, 0.0
                sag = 1 + 0.5 * (2 * i / across - 1) * lean * 10  # one corner hangs farther out than the other
                for j in range(down + 1):
                    t = (j / down) ** 1.5  # short steps at the fold
                    length = t * long
                    s = c["s"] + u * (1 - 0.12 * t) + lean * t * t * long
                    line.append((s, x, z))
                    kept.append([round(v, 5) for v in ((s, at + into * x, z) if along_x else (at + into * x, s, z))] + [round(c["s"] + u, 4), round(fold + length, 4)])
                    # The angle from straight up: over the fold, down with a little distance to the wall, and rolled up at the end
                    if j < down:
                        step = ((j + 1) / down) ** 1.5 * long - length
                        for _ in range(8):
                            done += step / 8
                            angle = min(done / (bend * sag), math.radians(172)) + math.radians(150 * c["bow"] / 0.2) * max(0, done / long - 0.62) ** 1.4
                            x += step / 8 * math.sin(angle)
                            z += step / 8 * math.cos(angle)
                            x = max(x, 0.0015)
                grid.append(line)
            rows_ = ",".join("[" + ",".join(tup((q[0], at + into * q[1], q[2]) if along_x else (at + into * q[1], q[0], q[2])) for q in line) + "]" for line in grid)
            p.add("paper", f"sheet([{rows_}],t=0.0009)")
        table[f"curl_{name}"] = kept
    (MESHES / "curls.json").write_text(json.dumps(table))


from dressing import dressing  # noqa: E402
from furniture import furniture  # noqa: E402
from garden import garden  # noqa: E402


def make_all():
    linings()
    lath()
    floors()
    frame()
    roof()
    outside()
    door_frames()
    for name, d in DOORS.items():
        door_leaf(name, d)
    windows()
    trim()
    stairs()
    fireplace()
    rubble()
    curls()
    furniture(piece)
    garden(piece)
    dressing(piece)


def build(program, name):
    done = subprocess.run([program, "eval", "--strict", "--scene", "--out", f"{name}.glb", f"{name}.sculta"], cwd=MESHES, capture_output=True, text=True)
    lines = [line for line in done.stdout.splitlines() if line.startswith("- ") or "charts" in line]
    return done.returncode == 0, f"{name}: " + (" ".join(lines)[:230] if done.returncode == 0 else "FAILED " + (done.stdout + done.stderr)[-900:])


if __name__ == "__main__":
    make_all()
    wanted = sys.argv[2:]
    names = [n for n in PIECES if not wanted or any(n.startswith(w) for w in wanted)]
    for name in names:
        (MESHES / f"{name}.sculta").write_text(PIECES[name].script())
    failed = 0
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for ok, line in pool.map(lambda n: build(sys.argv[1], n), names):
            failed += not ok
            print(line)
    print(f"{len(names)} meshes, {failed} failed")
    sys.exit(failed > 0)
