"""What the surfaces of the house look like, in meters.

A painter gets the pixels of one kind of material (see bake.Place) and returns for each of them
    color (0 to 1, as in an image), height (meters above the bare surface), roughness, metal, and sometimes opacity.
Height, color, and roughness always follow from the same masks, so that a crack is dark, deep, and rough in the same place.
Nothing here is light or shadow: only paint, dirt, water, and wear.
"""
import json
import pathlib
import random

import numpy as np

import plan
from noise import cells, cloud, dice, flat, layers, mix, smooth, solid
from patterns import PAPERS, ink, rgb
from plan import ATTIC, CEILING, DOORS, HOLES, ROOMS, RUIN, UPPER, WINDOWS

MESHES = pathlib.Path(__file__).resolve().parent.parent / "meshes"


class Surface:
    """Layers of material that are put on each other."""

    def __init__(self, count, color, rough=0.8, metal=0.0):
        self.c = np.broadcast_to(np.asarray(color, np.float32), (count, 3)).copy()
        self.h = np.zeros(count, np.float32)
        self.r = np.full(count, rough, np.float32) if np.isscalar(rough) else rough.astype(np.float32)
        self.m = np.full(count, metal, np.float32)

    def put(self, mask, color=None, rough=None, metal=None, thick=0.0):
        """Covers what is there where mask is 1."""
        k = mask[:, None]
        if color is not None:
            self.c = self.c + (color - self.c) * k
        if rough is not None:
            self.r = self.r + (rough - self.r) * mask
        if metal is not None:
            self.m = self.m + (metal - self.m) * mask
        self.h = self.h + thick * mask

    def tint(self, mask, color):
        """Colors what is there, as water and dirt do."""
        self.c = self.c * (1 + (np.asarray(color, np.float32) - 1) * mask[:, None])

    def done(self, *more):
        return self.c, self.h, self.r, self.m, *more


def gray(value):
    return np.repeat(value[:, None], 3, axis=1).astype(np.float32)


def inside(poly, x, y):
    out = np.zeros(len(x), bool)
    for i, a in enumerate(poly):
        b = poly[(i + 1) % len(poly)]
        if a[1] != b[1]:
            out ^= ((a[1] > y) != (b[1] > y)) & (x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
    return out


def outline(poly, x, y, reach=0.6):
    """Distance to an outline, up to `reach`. Negative inside."""
    xs, ys = [q[0] for q in poly], [q[1] for q in poly]
    out = np.full(len(x), reach, np.float32)
    near = np.nonzero((x > min(xs) - reach) & (x < max(xs) + reach) & (y > min(ys) - reach) & (y < max(ys) + reach))[0]
    if len(near):
        px, py = x[near], y[near]
        best = np.full(len(near), reach, np.float32)
        for i, a in enumerate(poly):
            b = poly[(i + 1) % len(poly)]
            dx, dy = b[0] - a[0], b[1] - a[1]
            u = np.clip(((px - a[0]) * dx + (py - a[1]) * dy) / (dx * dx + dy * dy + 1e-12), 0, 1)
            best = np.minimum(best, np.hypot(px - a[0] - u * dx, py - a[1] - u * dy))
        out[near] = np.where(inside(poly, px, py), -best, best)
    return out


# --- Water: where it came in, and what it leaves ------------------------------------------------------------------------


def ruin(p):
    """How wet the column below the broken roof is, from 0 to 1. It spreads on its way down through the bedroom."""
    d = np.hypot(p[:, 0] - RUIN[0], p[:, 1] - RUIN[1])
    z = p[:, 2]
    reach = np.where(z > 5.3, 1.3, np.where(z > 2.7, 2.3, 1.9))
    return np.clip(1.15 - d / reach, 0, 1)


def leaks(p):
    """Smaller leaks: beside the chimney in the upper storey, and through the ceiling of the dining room."""
    a = np.clip(1 - np.hypot(p[:, 0] - 2.3, p[:, 1] - 5.35) / 1.1, 0, 1) * (p[:, 2] > 3.0) * (0.45 + 0.55 * smooth(3.4, 5.4, p[:, 2]))
    b = np.clip(1 - np.hypot(p[:, 0] - 3.9, p[:, 1] - 7.6) / 0.95, 0, 1) * ((p[:, 2] < 2.7) & (p[:, 2] > 2.0))
    return np.maximum(a, b)


def water_marks(s, wet, p, strength=1.0):
    """Brown tide lines where water stopped, and a stain inside of them."""
    edge = wet + 0.16 * cloud(p, 2.6, 4, 40)
    s.tint(smooth(0.26, 0.62, edge) * 0.55 * strength, (0.72, 0.60, 0.42))
    for level, width, force in ((0.30, 0.0055, 0.62), (0.45, 0.005, 0.36)):
        # Sharp where the water ended, and fading toward where it came from
        line = np.where(edge < level, np.exp(-(((edge - level) / width) ** 2)), 0.75 * np.exp(-(edge - level) / (width * 3)) + 0.25 * np.exp(-(edge - level) / (width * 9)))
        s.tint(np.clip(line, 0, 1) * force * strength * smooth(-0.6, 0.5, cloud(p, 1.7, 2, 44) + 0.5), (0.55, 0.40, 0.23))
    return edge


def mould(s, amount, p, seed=60):
    """Black and green spots, in colonies. amount is from 0 to 1."""
    colony = amount + 0.35 * cloud(p, 3.5, 3, seed)
    fine = cloud(p, 38, 3, seed + 3)
    spots = smooth(0.52, 0.80, colony + 0.42 * fine)
    haze = smooth(0.35, 1.0, colony + 0.15 * fine)
    s.put(haze * 0.45, rgb(0.33, 0.35, 0.27), 0.95)
    s.put(spots * 0.85, rgb(0.10, 0.11, 0.09), 0.98, thick=0.0002)


def cracks(x, y, size, seed, width=0.012, wander=0.10):
    """A net of cracks. Gives 1 in the crack. size is the width of the pieces in meters."""
    wx = x + wander * size * layers(x / size * 3, y / size * 3, 4, seed)
    wy = y + wander * size * layers(x / size * 3 + 31, y / size * 3, 4, seed + 1)
    border, _, _ = cells(wx / size, wy / size, seed)
    part = smooth(-0.25, 0.30, layers(x / size * 0.8, y / size * 0.8, 2, seed + 2))
    return smooth(width, width * 0.25, border) * part, border


# --- Wood -------------------------------------------------------------------------------------------------------------------


def grain(q, half, seed, ppm, rings=45):
    """Wood along the first axis: a tone from 0 to 1, its relief in meters, and knots."""
    a = q[:, 0] + seed * 37.0
    # Growth rings of a log somewhere below the board
    across, deep = q[:, 1] + 0.02 * np.sin(seed * 50), q[:, 2] + 0.05 + 0.10 * ((seed * 7.3) % 1)
    warp = 0.012 * flat(a * 1.3, across * 9, 3) + 0.004 * flat(a * 5, across * 30, 4)
    r = np.sqrt(across ** 2 + deep ** 2) + warp + 0.010 * flat(a * 0.45, seed * 91, 5)
    ring = (r * rings * (0.8 + 0.5 * ((seed * 3.7) % 1))) % 1
    late = smooth(0.35, 0.95, ring) * smooth(1.0, 0.93, ring)
    limit = min(1.0, ppm / 300)
    fiber = flat(a * 6, (across * 1.0 + deep) * 95 * limit, 7) * 0.6 + flat(a * 14, (across + deep) * 130 * limit, 8) * 0.4
    _, d, chance = cells(a * 1.4, across * 5.0 + seed * 11, 9)
    knot = smooth(0.13, 0.05, d) * (chance < 0.16)
    tone = np.clip(0.42 + 0.33 * late + 0.22 * fiber, 0, 1)
    relief = 0.00030 * late + 0.00022 * fiber + 0.0003 * knot
    return tone, relief, knot


def solid_seed(at, salt=0):
    return dice(at.solid.astype(np.int32), salt, 71)


def timber(at, dark, light, rough=0.85, rings=45, bump=1.0):
    q, half = at.local()
    seed = solid_seed(at)
    tone, relief, knot = grain(q, half, seed, at.ppm, rings)
    c = mix(rgb(*dark), rgb(*light), tone[:, None]) * (0.80 + 0.40 * solid_seed(at, 1))[:, None]
    s = Surface(len(q), (0, 0, 0), rough)
    s.c = c.astype(np.float32)
    s.h = relief.astype(np.float32) * bump
    s.put(knot * 0.8, rgb(*dark) * 0.45, rough - 0.1)
    end = np.abs(at.facing()[:, 0]) > 0.8  # the end of a board drinks dirt
    s.tint(end * 0.5, (0.55, 0.5, 0.45))
    return s, q, half, seed


def worn_edges(s, at, amount=0.0011, reach=0.0045):
    e = at.edge()
    s.h -= amount * smooth(reach, 0, e)
    return e


def dust(s, at, amount=1.0, color=(0.50, 0.47, 0.42)):
    """Lies on what faces up, thinner where air or hands move it."""
    up = smooth(0.55, 0.95, at.n[:, 2])
    k = np.clip(up * amount * (0.62 + 0.45 * cloud(at.p, 5, 3, 80)), 0, 0.92)
    s.put(k, rgb(*color), 0.97, 0.0)
    return k


def painted_wood(at, color, under=None, peel=0.0, gloss=0.42, scale=1.0, old=(0.36, 0.42, 0.36), weather=0.0, crackle=1.0):
    """Paint on wood: cracked along the grain, chipped at the edges, and with an older coat below."""
    s, q, half, seed = timber(at, *(under or ((0.32, 0.22, 0.14), (0.56, 0.42, 0.28))))
    if weather:
        s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(0.98, 0.97, 0.94), weather)
    a, b = q[:, 0] + seed * 40, q[:, 1] + q[:, 2] * 1.7 + seed * 13
    e = at.edge()
    field = 0.50 * layers(a * 3.0 * scale, b * 9 * scale, 4, 20) + 0.22 * layers(a * 14, b * 45, 3, 21) + 0.42 * smooth(0.012, 0.0, e) * (0.6 + flat(a * 9, b * 9, 22)) + peel
    gone = smooth(0.445, 0.475, field)
    first = smooth(0.375, 0.405, field) * (1 - gone)
    coat = 1 - gone
    paint = np.broadcast_to(np.asarray(color, np.float32), s.c.shape) * (0.95 + 0.07 * layers(a * 2, b * 6, 3, 24))[:, None]
    paint = paint * (1 + 0.035 * flat(a * 4, b * 80, 25))[:, None]  # strokes of the brush
    border, _, tone = cells(a * 52 * scale, b * 112 * scale, 26)
    old_cracks = smooth(0.13, 0.03, border) * smooth(0.05, 0.65, layers(a * 1.6, b * 5, 2, 27) + 0.30 * peel) * crackle
    s.put(coat, paint, gloss, 0.0, 0.0007)
    s.h += coat * 0.00006 * flat(a * 4, b * 80, 25)
    s.put(first * 0.9, np.asarray(old, np.float32), gloss + 0.1, thick=-0.0003)
    s.put(old_cracks * coat * 0.26, paint * 0.50, 0.75, thick=-0.0003)
    # Flakes about to fall stand up along the border
    s.h += 0.0006 * np.exp(-(((field - 0.42) / 0.02) ** 2)) * coat
    worn_edges(s, at, 0.0009)
    return s, q, half, seed, coat


# --- The walls of a room ---------------------------------------------------------------------------------------------------

# Pale places where pictures hung: wall, middle along it, middle above the floor, width, height
GHOSTS = {
    "living": [("east", 1.55, 1.55, 0.62, 0.48), ("west", 1.15, 1.58, 0.34, 0.44), ("west", 3.95, 1.52, 0.30, 0.38), ("north", 3.90, 0.0, 0, 0), ("south", 2.38, 1.50, 0.30, 0.40)],
    "dining": [("south", 0.95, 1.55, 0.72, 0.52), ("east", 5.65, 1.55, 0.44, 0.56), ("east", 8.0, 1.58, 0.30, 0.38), ("west", 8.0, 1.5, 0.36, 0.46)],
    "hall": [("west", 0.95, 1.62, 0.36, 0.46), ("west", 4.02, 1.60, 0.40, 0.50), ("north", 6.86, 1.70, 0.34, 0.26)],
    "landing": [("north", 5.45, 1.55, 0.50, 0.62), ("north", 2.95, 1.55, 0.30, 0.38), ("east", 2.40, 1.70, 0.70, 0.52), ("south", 5.55, 1.55, 0.40, 0.50)],
    "main": [("north", 0.95, 1.52, 0.56, 0.44), ("east", 1.10, 1.55, 0.42, 0.54), ("east", 2.30, 1.55, 0.30, 0.38), ("south", 2.38, 1.52, 0.32, 0.42)],
    "small": [("east", 7.55, 1.50, 0.34, 0.44), ("north", 2.12, 1.52, 0.26, 0.34)],
    "child": [("west", 7.35, 1.35, 0.48, 0.36), ("south", 5.55, 1.40, 0.36, 0.46)],
    "kitchen": [("west", 7.98, 1.70, 0.26, 0.36)],
}
# How torn the paper of each room is, how faded, and how dirty
STATE = dict(living=(0.07, 0.48, 0.8), dining=(0.10, 0.50, 0.8), hall=(0.10, 0.45, 0.9), landing=(0.09, 0.50, 0.8), main=(0.06, 0.52, 0.7), small=(0.13, 0.52, 0.7), child=(0.13, 0.50, 0.7), kitchen=(0.11, 0.40, 1.0))
TILED = dict(kitchen=1.36, bath=1.28)


def curls_on(room, wall):
    from make_meshes import CURLS
    return [c for c in CURLS if c["room"] == room and c["on"] == wall]


def raw_plaster(s, x, y, p):
    """Bare plaster: patches of old paste, hairline cracks, and the marks of the trowel."""
    n = layers(x * 3, y * 3, 4, 100)
    c = mix(rgb(0.66, 0.60, 0.50), rgb(0.79, 0.75, 0.67), smooth(-0.6, 0.6, n)[:, None])
    c = c * (0.97 + 0.05 * flat(x * 60, y * 60, 101))[:, None]
    crack, _ = cracks(x, y, 0.34, 102, 0.010, 0.16)
    return c, 0.00035 * layers(x * 7, y * 7, 4, 103) + 0.00012 * flat(x * 70, y * 70, 104) - 0.0011 * crack, crack


def brown_coat(x, y):
    """The coarse coat below the smooth one: sand, lime, and hair."""
    c = mix(rgb(0.42, 0.35, 0.27), rgb(0.57, 0.50, 0.41), smooth(-0.7, 0.7, layers(x * 8, y * 8, 4, 110))[:, None])
    grit = flat(x * 110, y * 110, 111)
    return c * (1 + 0.14 * grit)[:, None], 0.0006 * layers(x * 40, y * 40, 3, 112) + 0.0003 * grit


def wall_of(room, name, a, b, normal):
    """Which wall of the room this side of the outline is, or an empty name for the sides of a notch."""
    xs, ys = [q[0] for q in room["poly"]], [q[1] for q in room["poly"]]
    if abs(normal[1]) > 0.5:
        return "north" if a[1] == max(ys) else "south" if a[1] == min(ys) else ""
    return "east" if a[0] == max(xs) else "west" if a[0] == min(xs) else ""


def wall(at):
    name = at.piece.split("_", 1)[1]
    n = len(at.p)
    room = ROOMS.get(name) or dict(z=UPPER, poly=plan.SHAFT, rail=0)
    x, y, z = at.p.T
    s = Surface(n, (0.62, 0.57, 0.48), 0.95)
    # Broken edges and the back, which show through holes: brown plaster that was pressed between the strips of lath
    c, h = brown_coat(x + y, z)
    s.c, s.h = c, h
    squeeze = ((z % 0.044) / 0.044 - 0.5)
    s.tint(smooth(0.2, 0.4, np.abs(squeeze)) * 0.35, (0.6, 0.55, 0.5))
    out = list(s.done())
    done = np.zeros(n, bool)
    if name == "toilet":
        front = (x > 7.8995) & (x < 8.7805) & (y > 2.2995) & (y < 4.5805) & (np.abs(at.n[:, 2]) < 0.99) | ((at.n[:, 2] < -0.3) & (z > 0.3))
        part = at.pick(front)
        along = np.where(np.abs(part.n[:, 0]) > 0.5, part.p[:, 1], part.p[:, 0] + part.p[:, 1] * (np.abs(part.n[:, 2]) > 0.3))
        for i, v in enumerate(painted_wall(part, along, part.p[:, 2], (0.62, 0.66, 0.58), (0.74, 0.72, 0.62), 1.15, 0.35)):
            out[i][front] = v
        return tuple(out)
    for a, b, normal in plan.edges(room["poly"]):
        along_x = abs(normal[1]) > 0.5
        line = a[1] if along_x else a[0]
        off = np.abs((y if along_x else x) - line)
        s0, s1 = sorted((a[0], b[0]) if along_x else (a[1], b[1]))
        v = x if along_x else y
        mask = (off < 0.002) & (at.n[:, 0] * normal[0] + at.n[:, 1] * normal[1] > 0.7) & (v > s0 - 0.03) & (v < s1 + 0.03) & ~done
        if not mask.any():
            continue
        done |= mask
        part = at.pick(mask)
        which = wall_of(room, name, a, b, normal)
        if name == "shaft":
            result = painted_wall(part, v[mask], z[mask] - room["z"], (0.60, 0.57, 0.48), (0.66, 0.63, 0.54), 0.0, 0.3, v[mask] - s0, s1 - v[mask])
        elif name == "bath":
            result = tiled_wall(part, name, room, which, v[mask], z[mask] - room["z"], s0, s1)
        elif name == "kitchen":
            result = tiled_wall(part, name, room, which, v[mask], z[mask] - room["z"], s0, s1)
        else:
            result = papered_wall(part, name, room, which, v[mask], z[mask] - room["z"], s0, s1)
        for i, value in enumerate(result):
            out[i][mask] = value
    return tuple(out)


def openings_near(room, which, s, t):
    """Damp from the windows of this wall, and the wear of hands beside its doors."""
    damp, hands = np.zeros(len(s), np.float32), np.zeros(len(s), np.float32)
    for w in WINDOWS.values():
        side = ("south" if w["at"] == 0 else "north") if w["axis"] == "x" else ("west" if w["at"] == 0 else "east")
        if side != which or ROOMS.get(w["room"]) is not room:
            continue
        sill = w["z"] - room["z"]
        wide = w["w"] / 2 + 0.10
        fall = smooth(sill + 0.05, sill - 0.15, t) * (0.55 + 0.45 * smooth(0, sill, t))
        run = np.exp(-(np.maximum(np.abs(s - w["c"]) - wide * 0.55, 0) / (0.16 + 0.12 * (sill - t).clip(0, 1))) ** 2)
        damp = np.maximum(damp, fall * run * (0.42 + 0.16 * len(w["broken"])))
        beside = np.exp(-(np.maximum(np.abs(s - w["c"]) - wide, 0) / 0.07) ** 2) * smooth(sill - 0.1, sill + 0.1, t) * smooth(sill + w["h"] + 0.25, sill + w["h"], t)
        damp = np.maximum(damp, beside * (0.12 + 0.08 * len(w["broken"])))
    for d in DOORS.values():
        if d["axis"] != ("x" if which in ("north", "south") else "y") or abs(d["z"] - room["z"]) > 0.1:
            continue
        line = {"north": max, "south": min}.get(which)
        at = line(q[1] for q in room["poly"]) if line else (max if which == "east" else min)(q[0] for q in room["poly"])
        if abs(d["at"] - at) > 0.25:
            continue
        for edge in (d["a"] - 0.10, d["b"] + 0.10):
            hands = np.maximum(hands, np.exp(-((s - edge) / 0.10) ** 2 - ((t - 1.12) / 0.28) ** 2))
    return damp, hands


def taper(up):
    """How wide a loose strip of paper is, as a part of its width at the fold. It tore toward a point."""
    return 1 - 0.62 * up ** 1.6


def lean(place):
    """How far to the side the point of a strip lies. It differs with the place on the wall."""
    return 0.09 * np.sin(place * 37.0)


def pattern_on(name, s, t, px):
    """The wallpaper of a room. The hall and the landing share the walls of the stairwell, so there the rows go on."""
    return PAPERS[name](s, t + ROOMS[name]["z"] if name == "landing" else t, px)


def tears(room, name, which, s, t, p, bias, s0, s1, wet):
    """Where the paper is gone. Above 0.5 it is torn, and far above, the plaster went with it."""
    big = 0.42 * layers(s * 1.1 + len(name) * 9, t * 0.75, 3, 120)
    corner = np.minimum(s - s0, s1 - s)
    top = room["rail"] or CEILING - 0.05
    field = big + bias + 0.62 * smooth(0.30, 1.0, wet) + 0.20 * np.exp(-((corner / 0.10) ** 2)) * smooth(-0.1, 0.4, flat(t * 1.7, s0 * 7, 121)) + 0.16 * np.exp(-(((top - t) / 0.16) ** 2)) + 0.10 * np.exp(-((t - 0.16) / 0.12) ** 2)
    seam = (s / 0.53) % 1
    seam = np.minimum(seam, 1 - seam) * 0.53
    field += 0.13 * np.exp(-((seam / 0.035) ** 2)) * smooth(0.0, 0.5, flat(np.round(s / 0.53) * 3.3, t * 1.9, 122))
    # Torn paper has long, slanted edges with fine teeth
    slant = s * 0.9 + 0.22 * t
    jag = 0.085 * layers(slant * 11, t * 5.5, 4, 123) + 0.018 * flat(s * 70, t * 38, 124)
    field = field + jag
    for c in curls_on(name, which) if which else ():
        v = c["z"] - t
        up = np.clip(1 - v / c["l"], 0, 1)  # 0 at the fold, where the strip still holds on, and 1 at the upper end
        u = np.abs(s - c["s"] - lean(c["s"]) * up ** 1.5) - c["w"] / 2 * taper(up)
        d = np.maximum(u, np.maximum(-v, v - c["l"] * 0.97)) + 0.13 * layers(s * 4 + 3, t * 3.0, 4, 125) + 0.010 * flat(s * 60, t * 25, 126)
        field = np.maximum(field, 0.5 + np.clip(-d * 3.2, -0.6, 0.16))
    for h in HOLES:
        if h["room"] == name and h["on"] == which:
            d = outline(h["poly"], s, t, 0.8)
            field = np.maximum(field, 1.02 - d * 2.6 + jag * 1.6)
    return field, seam


def papered_wall(at, name, room, which, s, t, s0, s1):
    p, px = at.p, at.px
    bias, fade, grime = STATE[name]
    rail = room["rail"] or 9
    damp, hands = openings_near(room, which, s, t)
    column = ruin(p) * (0.65 + 0.35 * smooth(0.3, 2.4, t))
    ground_floor = room["z"] == 0
    outer = which and ((which == "south" and room["poly"][0][1] < 1) or which == "west" and s0 >= 0 and min(q[0] for q in room["poly"]) < 1 or which == "north" and max(q[1] for q in room["poly"]) > 8 or which == "east" and max(q[0] for q in room["poly"]) > 8.7)
    rising = smooth(0.55, 0.0, t + 0.16 * layers(s * 2, s0 + t, 3, 130)) * (0.62 if ground_floor and outer else 0.22 if ground_floor else 0.0)
    wet = np.maximum.reduce([damp, column, rising, leaks(p) * 0.8])

    c, h, crack = raw_plaster(None, s, t, p)
    out = Surface(len(s), (0, 0, 0), 0.92)
    out.c, out.h = c, h.astype(np.float32)
    out.tint(crack * 0.7, (0.35, 0.30, 0.25))
    field, seam = tears(room, name, which, s, t, p, bias, s0, s1, wet)
    # The smooth coat of plaster is lost where water stood longest
    deep = smooth(0.955, 0.965, field + 0.05 * layers(s * 9, t * 9, 4, 131))
    bc, bh = brown_coat(s, t)
    out.put(deep, bc, 0.98)
    out.h = out.h + deep * (bh - 0.0035)
    out.tint(np.exp(-(((field - 0.945) / 0.012) ** 2)) * 0.25, (0.7, 0.65, 0.6))

    # An older paper below the last one, in brown
    older = smooth(0.500, 0.506, field) * smooth(0.600, 0.594, field + 0.10 * layers(s * 4, t * 3, 3, 132))
    second = (0.96 + 0.06 * np.sign(np.sin(s * 2 * np.pi / 0.045)))[:, None] * rgb(0.52, 0.43, 0.31)
    out.put(older, second, 0.9, thick=0.0006)

    paper = smooth(0.506, 0.496, field)
    pattern = pattern_on(name, s, t, px)
    # Forty years of daylight, except where something hung in front of it
    ghost, rim, nail = np.zeros(len(s), np.float32), np.zeros(len(s), np.float32), np.zeros(len(s), np.float32)
    for wall_, gs, gt, gw, gh in GHOSTS.get(name, []):
        if wall_ == which and gw:
            d = np.maximum(np.abs(s - gs) - gw / 2, np.abs(t - gt) - gh / 2)
            ghost = np.maximum(ghost, smooth(0.004, -0.004, d))
            rim = np.maximum(rim, np.exp(-((d / 0.010) ** 2)) * (d > -0.004) + 0.6 * np.exp(-np.maximum(d, 0) / 0.05) * (d > 0) * smooth(gt, gt + gh / 2 + 0.05, t))
            hole = np.hypot(s - gs, t - gt - gh / 2 - 0.09)
            nail = np.maximum(nail, smooth(0.0045, 0.0025, hole))
    pale = gray(pattern @ rgb(0.35, 0.50, 0.15)) * rgb(1.10, 1.03, 0.88) * 0.86 + 0.06
    aged = mix(pattern, pale, (fade * (1 - 0.45 * ghost) * (0.85 + 0.30 * layers(s * 0.8, t * 0.8, 2, 133)))[:, None])
    aged = aged * (1 - 0.13 * (1 - ghost) * grime - 0.03 * flat(s * 40, t * 9, 134))[:, None]
    # Smoke and dust of all the years, in soft clouds and long streaks
    smoke = smooth(-0.7, 0.7, layers(s * 1.3, t * 0.8, 4, 143) + 0.35 * flat(s * 7, t * 0.6, 144)) * (0.55 + 0.45 * smooth(0.6, 2.4, t))
    aged = mix(aged, aged * rgb(0.66, 0.58, 0.47), (0.85 * grime * smoke * (1 - 0.60 * ghost))[:, None])
    aged = mix(aged, aged * 1.03 + 0.012, ghost[:, None])
    strip = dice(np.floor(s / 0.53).astype(np.int32), 5, 7)  # each roll was a little different
    aged = aged * (0.97 + 0.06 * strip)[:, None]
    bubble = smooth(0.25, 0.75, layers(s * 3.2, t * 2.0, 3, 135) + 0.5 * wet)
    wrinkle = 0.0016 * bubble * (0.5 + 0.5 * flat(s * 14 + 3 * flat(s * 3, t * 3, 137), t * 4, 136)) + 0.0014 * smooth(0.36, 0.50, field)
    out.put(paper, aged, 0.80 - 0.10 * ghost, thick=0.0010)
    out.h += paper * (wrinkle + 0.00012 * flat(s * 90, t * 90, 138))
    # The white core of the paper shows along a tear
    core = smooth(0.482, 0.492, field + 0.012 * flat(s * 45, t * 30, 139)) * smooth(0.512, 0.506, field)
    out.put(core * 0.85, rgb(0.76, 0.71, 0.60), 0.95)
    gap = smooth(0.0020, 0.0008, seam) * paper
    out.put(gap * 0.65, rgb(0.33, 0.27, 0.19), 0.9, thick=-0.0008)
    out.tint(np.exp(-((seam / 0.012) ** 2)) * paper * 0.18, (0.7, 0.62, 0.5))

    # Above the picture rail the wall was painted white
    frieze = t > rail + 0.02
    if frieze.any():
        k = at.pick(frieze)
        for own, new in zip((out.c, out.h, out.r, out.m), painted_wall(k, s[frieze], t[frieze], (0.72, 0.69, 0.60), (0.72, 0.69, 0.60), 0, 0.2)):
            own[frieze] = new
    hold = np.where(frieze, 0, 1)
    out.put(rim * 0.42 * paper * hold, rgb(0.25, 0.21, 0.16), 0.95)
    out.put(nail * hold, rgb(0.08, 0.07, 0.06), 0.9, thick=-0.003)

    water_marks(out, wet, p)
    out.r = mix(out.r, 0.62, smooth(0.55, 1.0, column + 0.2 * cloud(p, 4, 2, 141)) * 0.8)  # still damp below the roof
    mould(out, smooth(0.35, 1.0, wet) * 0.62, p)
    soil(out, s, t, s0, s1, p, grime, hands)
    if name == "living" and which == "north":
        soot = np.exp(-((s - 2.45) / 0.55) ** 2) * smooth(2.3, 1.15, t) * smooth(-0.8, 0.5, layers(s * 3, t * 1.5, 3, 142))
        out.put(soot * 0.55, rgb(0.10, 0.09, 0.08), 0.95)
    return out.done()


def soil(out, s, t, s0, s1, p, grime, hands=None):
    """Dirt of a wall: above the skirting, in corners, below the ceiling, and where hands were."""
    corner = np.minimum(s - s0, s1 - s)
    n = 0.75 + 0.6 * cloud(p, 4, 3, 145)
    low = np.exp(-np.maximum(t - 0.16, 0) / 0.10)
    out.tint(np.clip(low * n * 0.55 * grime + np.exp(-corner / 0.045) * n * 0.45 * grime, 0, 0.85), (0.42, 0.36, 0.29))
    drips = smooth(0.25, 0.7, flat(s * 24, t * 0.8, 146)) * smooth(0.2, 0.7, flat(s * 2.2, 3.3, 147)) * smooth(0.6, 2.5, t)
    out.tint(drips * 0.32 * grime, (0.55, 0.47, 0.36))
    out.tint(smooth(2.1, 2.6, t) * 0.18 * grime * n, (0.55, 0.50, 0.44))
    web = smooth(0.02, 0.004, np.abs(flat(s * 9, t * 9, 148))) * np.exp(-((corner / 0.16) ** 2)) * smooth(2.25, 2.55, t)
    out.put(web * 0.4, rgb(0.45, 0.42, 0.38), 0.98)
    if hands is not None:
        k = hands * (0.8 + 0.5 * cloud(p, 9, 2, 149))
        out.tint(np.clip(k, 0, 1) * 0.42, (0.48, 0.40, 0.30))
        out.r = mix(out.r, 0.52, np.clip(k, 0, 1) * 0.5)


def painted_wall(at, s, t, low, high, dado, peel, d0=None, d1=None):
    """Plaster with oil paint, in two colors with a dark line between them, and peeling."""
    p = at.p
    c, h, crack = raw_plaster(None, s, t, p)
    out = Surface(len(s), (0, 0, 0), 0.92)
    out.c, out.h = c, h.astype(np.float32)
    wet = np.maximum(ruin(p), leaks(p))
    field = 0.5 * layers(s * 2.4, t * 2.0, 4, 160) + 0.14 * layers(s * 16, t * 16, 3, 161) + peel * 0.35 + 0.5 * wet
    coat = smooth(0.42, 0.405, field)
    color = np.where((t < dado)[:, None], np.asarray(low, np.float32), np.asarray(high, np.float32))
    color = color * (0.96 + 0.06 * layers(s * 1.5, t * 1.5, 3, 162))[:, None]
    out.put(coat, color, 0.55, thick=0.0006)
    out.h += 0.0010 * np.exp(-(((field - 0.385) / 0.022) ** 2)) * coat + 0.00008 * flat(s * 60, t * 60, 163)
    if dado:
        out.put(smooth(0.014, 0.011, np.abs(t - dado)) * coat, rgb(0.27, 0.30, 0.25), 0.5)
    out.tint(crack * 0.6, (0.35, 0.30, 0.25))
    out.h -= 0.0008 * crack
    water_marks(out, wet, p)
    zero = np.full(len(s), 0.5, np.float32)
    soil(out, zero if d0 is None else d0, t, 0, 1 if d0 is None else d0 + d1, p, 0.6)
    return out.done()


def tiled_wall(at, name, room, which, s, t, s0, s1):
    """Tiles up to a line, and paper or paint above."""
    p, px = at.p, at.px
    line = TILED[name]
    if name == "kitchen":
        above = list(papered_wall(at, name, room, which, s, t, s0, s1))
        wide, high = 0.1525, 0.1525
        glaze, band = rgb(0.80, 0.78, 0.68), rgb(0.24, 0.34, 0.27)
    else:
        above = list(bath_wall(at, room, which, s, t, s0, s1))
        wide, high = 0.152, 0.076
        glaze, band = rgb(0.82, 0.82, 0.76), rgb(0.16, 0.20, 0.22)
    mask = t < line + 0.012
    if not mask.any():
        return above
    k = at.pick(mask)
    s, t, p = s[mask], t[mask], k.p
    row = np.floor((line - t) / high)  # counted from the upper edge
    shift = 0.5 * (row % 2) if name == "bath" else 0
    col = np.floor(s / wide + shift)
    u, v = (s / wide + shift - col - 0.5) * wide, ((line - t) / high - row - 0.5) * high
    d = np.maximum(np.abs(u) - wide / 2, np.abs(v) - high / 2)  # to the middle of the joint
    i, j = col.astype(np.int32), row.astype(np.int32)
    a, b = dice(i, j, 11), dice(i, j, 12)
    wet = np.maximum(ruin(p), openings_near(room, which, s, t)[0] * 0.8)
    damage = b - 0.55 * smooth(0.35, 0.9, wet) - 0.05 * (flat(s * 0.9, t * 0.9, 170) > 0.35)
    lost = (damage < 0.045) & (row >= 0)
    split = (damage < 0.16) & ~lost

    out = Surface(len(s), rgb(0.50, 0.46, 0.38), 0.95)  # mortar
    out.h[:] = -0.0016 + 0.0004 * flat(s * 80, t * 80, 171)
    comb = np.sin((u * 0.8 + v) * 2 * np.pi / 0.012)
    body = smooth(-0.0012, -0.0024, d) * (row >= 0)
    face = body * ~lost
    crown = 0.0010 * smooth(-0.0015, -0.011, d)  # tiles are a little round at their edges
    color = np.where((row == 1)[:, None] if name == "bath" else (row == 0)[:, None], band, glaze) * (0.95 + 0.07 * a)[:, None]
    craze, _, _ = cells(s * 75 + a * 9, t * 75, 172)
    fine = smooth(0.06, 0.015, craze) * smooth(0.35, 0.7, dice(i, j, 13))
    out.put(face, color, 0.13 + 0.10 * a, thick=0.0016)
    out.h += face * (crown + (a - 0.5) * 0.0008 + u * (dice(i, j, 14) - 0.5) * 0.012 + v * (dice(i, j, 15) - 0.5) * 0.012)
    out.tint(fine * face * 0.22, (0.55, 0.45, 0.33))
    slope = np.tan((a - 0.5) * 2.6)
    line_ = np.abs(u * slope + v + 0.012 * flat(s * 25, t * 25, 173) + (b - 0.08) * 0.1) / np.sqrt(1 + slope ** 2)
    crack = smooth(0.0016, 0.0006, line_) * split * face
    out.put(crack, rgb(0.20, 0.16, 0.12), 0.9, thick=-0.0012)
    chip = smooth(0.80, 0.87, flat(s * 45, t * 45, 174) + 0.62 * smooth(-0.010, -0.002, d) + 0.18 * flat(s * 1.7, t * 1.7, 168)) * face * (a > 0.6)
    out.put(chip, rgb(0.62, 0.54, 0.43), 0.9, thick=-0.0011)
    bed = lost & (row >= 0)
    out.put((bed * body).astype(np.float32), rgb(0.55, 0.50, 0.42), 0.97)
    out.h += bed * body * (0.0008 * comb - 0.0010)
    # Dirt stays in the joints, and grease on the tiles behind the stove
    out.tint(smooth(-0.004, 0.0, d) * (0.45 + 0.35 * layers(s * 3, t * 3, 2, 175)), (0.42, 0.36, 0.27))
    film = 0.45 + 0.5 * cloud(p, 3, 4, 176)
    if name == "kitchen":
        near = np.exp(-((p[:, 0] - 8.5) / 1.3) ** 2 - ((p[:, 1] - 5.3) / 0.95) ** 2)
        grease = np.clip(near * (0.75 + 0.6 * layers(s * 6, t * 1.6, 4, 177)), 0, 1)
        out.tint(grease * 0.80, (0.62, 0.45, 0.24))
        out.r = mix(out.r, 0.36, grease * face * 0.8)
        runs = smooth(0.15, 0.6, flat(s * 45, t * 1.6, 178)) * near
        out.put(runs * 0.55, rgb(0.30, 0.20, 0.10), 0.24, thick=0.0005)
    else:
        scum = smooth(-0.2, 0.7, layers(s * 9, t * 2.2, 4, 179)) * smooth(1.2, 0.3, t)
        out.put(scum * 0.32 * face, rgb(0.62, 0.60, 0.52), 0.62)
        mould(out, smooth(0.6, 0.0, t) * 0.35 + 0.30 * smooth(-0.006, 0.0, d) + 0.35 * np.exp(-np.minimum(s - s0, s1 - s) / 0.10), p, 63)
    out.put(np.clip(film, 0, 1) * 0.22, rgb(0.45, 0.40, 0.33), 0.55)
    water_marks(out, wet, p, 0.7)
    soil(out, s, t, s0, s1, p, 0.75)
    for own, new in zip(above, out.done()):
        own[mask] = new
    return above


def bath_wall(at, room, which, s, t, s0, s1):
    """Green oil paint over the tiles, with mould below the ceiling and in the corners at the outside."""
    p = at.p
    out = Surface(len(s), (0, 0, 0))
    out.c, out.h, out.r, out.m = painted_wall(at, s, t, (0.52, 0.62, 0.55), (0.55, 0.64, 0.57), 0, 0.45, s - s0, s1 - s)
    cold = np.exp(-((p[:, 1] - 8.4) / 0.9) ** 2)
    corner = np.exp(-np.minimum(s - s0, s1 - s) / 0.22)
    mould(out, 0.15 + 0.55 * smooth(1.5, 2.6, t) * (0.45 + 0.75 * cold) + 0.30 * corner * cold, p, 66)
    return out.done()


# --- Ceilings -------------------------------------------------------------------------------------------------------------------


def ceiling(at):
    name = at.piece.split("_", 1)[1]
    room = ROOMS[name]
    x, y, z = at.p.T
    p = at.p
    lower = at.n[:, 2] < -0.7
    out = Surface(len(x), (0, 0, 0), 0.97)
    out.c, out.h = brown_coat(x + z, y)
    k = at.pick(lower)
    x, y, p = x[lower], y[lower], k.p
    c, h, _ = raw_plaster(None, x, y, p)
    s = Surface(len(x), (0, 0, 0), 0.93)
    s.c, s.h = c, h.astype(np.float32)
    wet = np.maximum(ruin(p), leaks(p))
    if name == "small":
        wet = np.maximum(wet, np.clip(1 - np.hypot(x - 1.75, y - 5.75) / 1.0, 0, 1) * 0.9)
    if name == "landing":
        wet = np.maximum(wet, 0.55 * np.clip(1 - np.hypot(x - 7.9, y - 1.6) / 1.3, 0, 1))
    if name == "living":
        wet = np.maximum(wet, 0.62 * np.clip(1 - np.hypot(x - 0.6, y - 0.8) / 1.2, 0, 1))
    if name == "main":
        wet = np.maximum(wet, 0.66 * np.clip(1 - np.hypot(x - 3.9, y - 0.7) / 1.1, 0, 1))
    hole = np.full(len(x), 0.8, np.float32)
    for i in HOLES:
        if i["room"] == name and i["on"] == "ceiling":
            hole = np.minimum(hole, outline(i["poly"], x, y, 0.8))
    paint = rgb(0.76, 0.74, 0.67) if name != "bath" else rgb(0.70, 0.74, 0.68)
    peel = dict(bath=0.34, kitchen=0.24, child=0.20, small=0.12).get(name, 0.02)
    field = 0.5 * layers(x * 2.0, y * 2.0, 4, 200) + 0.13 * layers(x * 15, y * 15, 3, 201) + peel + 0.42 * smooth(0.3, 1.0, wet) + 0.45 * smooth(0.30, 0.0, hole)
    coat = smooth(0.485, 0.470, field)
    s.put(coat, paint * (0.96 + 0.06 * layers(x * 1.2, y * 1.2, 3, 202))[:, None], 0.88, thick=0.0006)
    s.h += coat * 0.0014 * np.exp(-(((field - 0.44) / 0.03) ** 2))
    # Around the hole the finish broke away first
    chip = smooth(0.0, -0.01, hole - 0.035 - 0.05 * np.abs(layers(x * 8, y * 8, 3, 203)))
    bc, bh = brown_coat(x, y)
    s.put(chip, bc, 0.98)
    s.h += chip * (bh - 0.003)
    wide, _ = cracks(x, y, 0.95, 204, 0.0055, 0.12)
    net, _ = cracks(x, y, 0.30, 205, 0.0060, 0.16)
    net = net * smooth(0.55, 0.0, hole - 0.3 * wet)
    crack = np.maximum(wide, net)
    s.put(crack * 0.85, rgb(0.27, 0.23, 0.18), 0.97, thick=-0.0022)
    s.h += 0.0010 * layers(x * 0.9, y * 0.9, 2, 206)
    water_marks(s, wet, p, 1.15)
    mould(s, smooth(0.45, 1.0, wet) * 0.50 + (0.42 + 0.35 * np.exp(-((y - 8.4) / 1.0) ** 2) if name == "bath" else 0), p, 67)
    grime = 0.12 + 0.10 * layers(x * 1.6, y * 1.6, 3, 207)
    if name == "kitchen":
        over = np.exp(-((x - 8.4) ** 2 + (y - 5.35) ** 2) / 0.9)
        s.put(np.clip(over * (0.75 + 0.5 * layers(x * 4, y * 4, 3, 208)), 0, 1) * 0.72, rgb(0.24, 0.18, 0.11), 0.55)
        grime = grime + 0.12
    s.tint(np.clip(grime, 0, 1), (0.62, 0.55, 0.44))
    xs, ys = [q[0] for q in room["poly"]], [q[1] for q in room["poly"]]
    rim = np.minimum(np.minimum(x - min(xs), max(xs) - x), np.minimum(y - min(ys), max(ys) - y))
    s.tint(np.exp(-np.clip(rim, 0, 9) / 0.07) * 0.35, (0.55, 0.50, 0.42))
    result = list(out.done())
    for own, new in zip(result, s.done()):
        own[lower] = new
    return tuple(result)


# --- Floors ---------------------------------------------------------------------------------------------------------------------

# Where people walked, as lines between places in the plan
PATHS = dict(living=[((4.7, 2.97), (3.9, 3.0)), ((3.9, 3.0), (3.97, 4.6)), ((3.9, 3.0), (2.4, 3.3))], dining=[((3.97, 4.7), (4.0, 6.9)), ((4.0, 6.9), (4.7, 7.0))],
             kitchen=[((5.87, 4.7), (5.9, 7.0)), ((4.8, 7.02), (5.9, 7.0)), ((5.9, 7.0), (5.52, 8.4)), ((5.9, 7.0), (7.3, 7.5)), ((7.2, 7.2), (7.8, 5.5))],
             hall=[((6.05, 0.2), (6.1, 2.6)), ((4.8, 2.97), (6.1, 2.7)), ((6.1, 2.6), (5.87, 4.6)), ((6.1, 2.4), (7.3, 0.7)), ((6.1, 3.2), (7.8, 4.1))],
             landing=[((7.9, 4.2), (6.6, 4.2)), ((6.6, 4.2), (0.9, 4.15)), ((6.7, 4.0), (6.6, 0.7)), ((6.6, 0.7), (5.2, 0.7))], main=[((3.92, 3.6), (3.9, 2.0)), ((3.9, 2.0), (2.3, 1.4))],
             small=[((1.05, 4.7), (1.3, 6.4)), ((1.3, 6.4), (1.4, 8.0))], child=[((6.62, 4.7), (6.6, 6.0)), ((6.6, 6.0), (6.2, 7.6))], bath=[((3.92, 4.7), (4.0, 7.2))], toilet=[((7.9, 4.1), (8.3, 3.6))])


def path_wear(name, x, y):
    out = np.zeros(len(x), np.float32)
    for (ax, ay), (bx, by) in PATHS.get(name, []):
        dx, dy = bx - ax, by - ay
        u = np.clip(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1)
        out = np.maximum(out, np.exp(-((np.hypot(x - ax - u * dx, y - ay - u * dy) / 0.33) ** 2)))
    return out


def floor(at):
    name = at.piece.split("_", 1)[1] if at.piece.startswith("floor_") else ""
    x, y, z = at.p.T
    p = at.p
    s, q, half, seed = timber(at, (0.20, 0.135, 0.085), (0.40, 0.285, 0.185), 0.85, 38)
    top = at.n[:, 2] > 0.8
    wear = path_wear(name, x, y) + 0.35 * layers(x * 1.7, y * 1.7, 3, 220)
    wet = np.clip(ruin(p) * 1.05, 0, 1) if name in ("child", "kitchen") else np.zeros(len(x), np.float32)
    for w in WINDOWS.values():  # rain that blew in through broken panes
        if ROOMS.get(w["room"]) is ROOMS.get(name) and name and w["broken"]:
            wx, wy = (w["c"], 0.35 if w["at"] == 0 else 8.25) if w["axis"] == "x" else (0.35 if w["at"] == 0 else 8.65, w["c"])
            wet = np.maximum(wet, np.clip(1 - np.hypot(x - wx, y - wy) / 0.95, 0, 1) * (0.42 + 0.09 * len(w["broken"])))
    if name in ("kitchen", "bath", "toilet"):  # these floors were painted
        color = dict(kitchen=rgb(0.40, 0.43, 0.37), bath=rgb(0.55, 0.57, 0.52), toilet=rgb(0.40, 0.42, 0.36))[name]
        field = 0.55 * wear + 0.25 * layers(q[:, 0] * 6 + seed * 9, q[:, 1] * 30, 3, 221) + 0.30 * wet + 0.35 * smooth(0.006, 0, at.edge())
        coat = smooth(0.43, 0.41, field) * top
        s.put(coat, color * (0.94 + 0.10 * seed)[:, None], 0.42, thick=0.0005)
    else:  # and these varnished, until feet wore it off
        shine = smooth(0.62, 0.15, wear + 0.18 * layers(q[:, 0] * 5 + seed * 9, q[:, 1] * 40, 3, 222)) * top * (1 - smooth(0.3, 0.6, wet))
        s.c = mix(s.c, s.c * rgb(0.80, 0.68, 0.54), (0.75 * shine)[:, None])
        s.r = mix(s.r, 0.33, shine)
        s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(1.22, 1.13, 1.0) + 0.02, (0.55 * (1 - shine) * top)[:, None])
    # Scratches, nails over the joists, and dirt in the gaps
    scratch = smooth(0.030, 0.0, np.abs(flat(x * 7 + y * 2, y * 9 - x, 223))) * smooth(0.25, 0.5, flat(x * 3, y * 3, 224)) * top
    s.put(scratch * 0.35, s.c * 1.35 + 0.03, 0.8, thick=-0.0003)
    joist = np.abs((x - 0.265 + 0.2) % 0.4 - 0.2)
    nail = smooth(0.0042, 0.0028, np.hypot(joist, np.abs(np.abs(q[:, 1]) - 0.045))) * top
    s.tint(np.exp(-((np.hypot(joist, np.abs(np.abs(q[:, 1]) - 0.045)) / 0.012) ** 2)) * top * 0.5, (0.5, 0.42, 0.36))
    s.put(nail, rgb(0.16, 0.11, 0.08), 0.6, 0.3, -0.0008)
    e = worn_edges(s, at, 0.0016, 0.007)
    s.tint(smooth(0.007, 0.0, e) * 0.7, (0.30, 0.25, 0.20))
    s.tint((~top) * 0.75, (0.35, 0.30, 0.25))
    # Water turned the wood gray and black, and lifted its grain
    rot = smooth(0.35, 0.95, wet + 0.18 * cloud(p, 4, 3, 225))
    s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(0.74, 0.72, 0.66), (rot * 0.75)[:, None])
    s.put(smooth(0.60, 1.0, rot + 0.30 * cloud(p, 9, 3, 226)) * 0.7, rgb(0.07, 0.065, 0.055), 0.5)
    s.h *= 1 + 2.0 * rot
    water_marks(s, wet, p, 0.8)
    # Dust everywhere but on the way through the room, and thicker along the walls
    if name:
        poly = ROOMS[name]["poly"]
        d = -outline(poly, x, y, 1.2)
        lay = (0.46 + 0.42 * np.exp(-np.maximum(d, 0) / 0.20)) * (1 - 0.55 * np.clip(wear, 0, 1)) * (1 - 0.8 * rot)
        dust(s, at, np.clip(lay, 0, 1), (0.47, 0.44, 0.39))
        crumbs = smooth(0.72, 0.80, flat(x * 85, y * 85, 227) + 0.32 * np.exp(-np.maximum(d, 0) / 0.12)) * top
        s.put(crumbs * 0.8, rgb(0.60, 0.56, 0.48), 0.98, thick=0.0012)
    return s.done()


def attic_floor(at):
    s, q, half, seed = timber(at, (0.27, 0.20, 0.13), (0.50, 0.40, 0.28), 0.92, 32, 1.6)
    x, y, _ = at.p.T
    wet = ruin(at.p)
    s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(1.0, 0.96, 0.88), 0.35)
    top = at.n[:, 2] > 0.8
    joist = np.abs((x - 0.265 + 0.2) % 0.4 - 0.2)
    s.put(smooth(0.0045, 0.003, np.hypot(joist, np.abs(np.abs(q[:, 1]) - 0.06))) * top, rgb(0.14, 0.09, 0.06), 0.7, 0.2, -0.0008)
    e = worn_edges(s, at, 0.002, 0.008)
    s.tint(smooth(0.008, 0, e) * 0.6, (0.35, 0.30, 0.25))
    rot = smooth(0.25, 0.8, wet + 0.2 * cloud(at.p, 4, 3, 230))
    s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(0.52, 0.52, 0.46), (rot * 0.85)[:, None])
    s.put(smooth(0.6, 1.0, rot + 0.35 * cloud(at.p, 8, 3, 231)) * 0.6, rgb(0.13, 0.16, 0.08), 0.75, thick=0.0008)  # moss
    water_marks(s, wet, at.p, 0.8)
    dust(s, at, 0.78 * (1 - rot), (0.45, 0.42, 0.37))
    return s.done()


# --- Rough wood --------------------------------------------------------------------------------------------------------------


def beam(at):
    """Sawn timber of the frame."""
    s, q, half, seed = timber(at, (0.28, 0.20, 0.13), (0.54, 0.42, 0.29), 0.93, 30, 1.5)
    saw = np.sin((q[:, 0] + 0.12 * q[:, 1]) * 2 * np.pi / 0.011 + 2 * flat(q[:, 0] * 9, q[:, 1] * 9, 240))
    s.h += 0.00012 * saw * (at.ppm > 150)
    worn_edges(s, at, 0.002, 0.008)
    wet = np.maximum(ruin(at.p), leaks(at.p) * 0.7)
    water_marks(s, wet, at.p, 0.9)
    s.put(smooth(0.6, 1.0, wet + 0.3 * cloud(at.p, 6, 3, 241)) * 0.6, rgb(0.10, 0.09, 0.07), 0.7)
    dust(s, at, 0.6)
    return s.done()


def roof_board(at):
    """Rafters and boards of the roof: a hundred years darker, and stained from below every gap in the shingles."""
    s, q, half, seed = timber(at, (0.15, 0.115, 0.085), (0.35, 0.285, 0.215), 0.93, 30, 1.6)
    x, y, z = at.p.T
    outside = at.n[:, 2] > 0.3
    crack = smooth(0.025, 0.0, np.abs(flat(q[:, 0] * 0.9 + seed * 50, q[:, 1] * 24 + seed * 9, 245))) * smooth(0.1, 0.4, flat(q[:, 0] * 0.7, seed * 30, 246))
    s.put(crack * 0.8, s.c * 0.3, 0.95, thick=-0.0022)
    worn_edges(s, at, 0.002, 0.008)
    wet = np.maximum(ruin(at.p) * 1.1, np.clip(1 - np.hypot(x - 2.5, y - 5.0) / 1.0, 0, 1))
    drip = smooth(0.35, 0.75, layers(x * 1.3, (y - 4.3) * 0.5, 3, 247) + 0.25 * flat(x * 14, y * 1.5, 248))
    water_marks(s, np.maximum(wet, drip * 0.75), at.p, 0.9)
    s.put(smooth(0.5, 1.0, wet + 0.35 * cloud(at.p, 7, 3, 249)) * 0.65, rgb(0.08, 0.08, 0.06), 0.72)
    lime = smooth(0.45, 0.7, cloud(at.p, 5, 3, 250)) * ~outside
    s.put(lime * 0.22, rgb(0.55, 0.52, 0.45), 0.97)
    dust(s, at, 0.55)
    return s.done()


def lath(at):
    s, q, half, seed = timber(at, (0.36, 0.26, 0.16), (0.66, 0.52, 0.35), 0.92, 40, 1.4)
    worn_edges(s, at, 0.0012, 0.004)
    rest = smooth(0.18, 0.32, cloud(at.p, 26, 3, 255))
    s.put(rest * 0.85, rgb(0.62, 0.57, 0.48), 0.98, thick=0.0012)
    water_marks(s, ruin(at.p), at.p, 0.8)
    s.tint(smooth(0.5, 1.0, ruin(at.p)) * 0.5, (0.55, 0.50, 0.44))
    return s.done()


def pine(at):
    s, q, half, seed = timber(at, (0.27, 0.20, 0.135), (0.47, 0.375, 0.265), 0.84, 34)
    worn_edges(s, at)
    if at.piece.startswith("boards_"):
        for end in (-1, 1):  # nails, with rust below them
            for side in (-1, 1):
                d = np.hypot(q[:, 0] - end * (half[:, 0] - 0.05), q[:, 1] - side * half[:, 1] * 0.5)
                s.put(np.exp(-((d / 0.012) ** 2)) * 0.6, rgb(0.28, 0.14, 0.07), 0.9)
                s.put(smooth(0.0055, 0.004, d), rgb(0.20, 0.14, 0.11), 0.55, 0.5, 0.0008)
        s.c = mix(s.c, gray(s.c.mean(axis=1)) * rgb(1.06, 1.0, 0.92), 0.45)
        water_marks(s, 0.5 + 0.35 * cloud(at.p, 2.5, 2, 260), at.p, 0.7)
    if at.piece == "stair_attic":
        worn = np.exp(-((at.p[:, 0] - 5.2) / 0.17) ** 2) * (at.n[:, 2] > 0.8)
        s.c = mix(s.c, s.c * 1.18 + 0.03, (worn * 0.8)[:, None])
        s.r = mix(s.r, 0.55, worn)
        s.h -= 0.0012 * worn
        s.tint(np.exp(-np.minimum(at.p[:, 0] - 4.8, 5.6 - at.p[:, 0]) / 0.05) * 0.5, (0.45, 0.40, 0.34))
        dust(s, at, 0.70 * (1 - 0.6 * worn))
    else:
        s.tint(smooth(0.1, 0.6, cloud(at.p, 7, 3, 261)) * 0.35, (0.55, 0.48, 0.38))
        dust(s, at, 0.60)
    return s.done()


def varnished(at, dark=(0.13, 0.065, 0.035), light=(0.33, 0.18, 0.10)):
    """Dark, varnished wood: furniture, the handrail, and the mantel shelf."""
    s, q, half, seed = timber(at, dark, light, 0.8, 40, 0.5)
    a, b = q[:, 0] + seed * 30, q[:, 1] + q[:, 2] + seed * 9
    e = worn_edges(s, at, 0.0010)
    field = 0.5 * layers(a * 3, b * 8, 4, 270) + 0.5 * smooth(0.010, 0, e) * (0.7 + flat(a * 11, b * 11, 271))
    coat = smooth(0.46, 0.40, field)
    border, _, _ = cells(a * 60, b * 90, 272)
    s.r = mix(0.80, 0.27, coat) + 0.14 * smooth(0.10, 0.03, border) * coat
    s.h += coat * (0.00015 - 0.00012 * smooth(0.10, 0.02, border))
    s.c = mix(s.c * 1.55 + 0.03, s.c, coat[:, None])
    bloom = smooth(0.25, 0.75, cloud(at.p, 6, 3, 273))  # damp makes old varnish milky
    s.put(bloom * coat * 0.20, rgb(0.55, 0.50, 0.44), 0.55)
    dust(s, at, 0.72)
    return s.done()


def stair(at):
    """Treads of the main stair: worn hollow in the middle, with varnish left at the sides."""
    s, q, half, seed = timber(at, (0.19, 0.10, 0.06), (0.42, 0.26, 0.15), 0.8, 38)
    x, y, z = at.p.T
    top = at.n[:, 2] > 0.8
    middle = 8.30
    worn = np.where(z > 0.6, np.exp(-((x - middle) / 0.20) ** 2), np.exp(-((y - 0.66) / 0.22) ** 2))
    k = np.clip(worn + 0.3 * layers(x * 6, y * 9, 3, 275), 0, 1)
    s.c = mix(s.c * rgb(0.80, 0.68, 0.56), s.c * 1.28 + 0.05, k[:, None])
    s.r = mix(0.30, 0.68, smooth(0.2, 0.6, k)).astype(np.float32)
    s.h -= 0.002 * worn * top
    e = worn_edges(s, at, 0.0024, 0.009)
    s.put(smooth(0.010, 0.0, e) * worn * 0.6, rgb(0.52, 0.38, 0.25), 0.7)
    side = np.where(z > 0.6, np.minimum(np.abs(x - 7.9), np.abs(8.8 - x)), 0.2)
    dust(s, at, np.clip(0.35 + 0.55 * np.exp(-side / 0.09), 0, 1) * (1 - 0.6 * worn))
    return s.done()


# --- Painted wood ----------------------------------------------------------------------------------------------------------------

TRIM = dict(living=(0.70, 0.66, 0.54), dining=(0.68, 0.63, 0.52), hall=(0.68, 0.64, 0.53), landing=(0.68, 0.64, 0.53), main=(0.74, 0.71, 0.62), small=(0.66, 0.67, 0.62), child=(0.72, 0.72, 0.66), kitchen=(0.58, 0.62, 0.52), bath=(0.70, 0.72, 0.66), toilet=(0.62, 0.64, 0.56))
LEAF = dict(front=(0.24, 0.12, 0.10), back=(0.36, 0.42, 0.35), living=(0.68, 0.64, 0.53), dining=(0.68, 0.63, 0.52), kitchen=(0.62, 0.60, 0.49), toilet=(0.58, 0.60, 0.52), main=(0.72, 0.69, 0.60), small=(0.66, 0.67, 0.62), bath=(0.68, 0.70, 0.64), child=(0.62, 0.66, 0.66), attic=(0.52, 0.47, 0.38))
LEAF["pass"] = (0.64, 0.61, 0.50)


def trim(at):
    """Oil paint on skirting, casings, sashes, and risers."""
    piece = at.piece
    key = piece.split("_", 1)[1] if "_" in piece else piece
    if piece.startswith("window_"):
        key = WINDOWS[key]["room"]
    if piece.startswith("doorframe_") and key not in TRIM:
        key = {"front": "hall", "back": "kitchen", "pass": "dining", "attic": "landing"}[key]
    color = TRIM.get(key, (0.68, 0.64, 0.53))
    if piece == "window_attic":
        color = (0.55, 0.52, 0.45)
    wet = np.maximum(ruin(at.p), leaks(at.p))
    peel = 0.02 + 0.34 * smooth(0.2, 0.9, wet)
    if piece.startswith("window_"):  # sun and rain work on a window from both sides
        peel = peel + 0.14 + 0.03 * len(WINDOWS[piece[7:]]["broken"])
        if at.piece[7:] not in ("toilet", "attic"):
            sill = WINDOWS[piece[7:]]["z"]
            peel = peel + 0.12 * smooth(sill + 0.25, sill - 0.02, at.p[:, 2])
    s, q, half, seed, coat = painted_wood(at, color, peel=peel, gloss=0.40)
    e = at.edge()
    s.tint(smooth(0.008, 0.0, e) * 0.35, (0.50, 0.42, 0.32))
    z = at.p[:, 2] - np.where(at.p[:, 2] > 2.7, UPPER, 0)
    s.tint(np.exp(-np.maximum(z, 0) / 0.04) * 0.55, (0.42, 0.36, 0.29))  # what the broom left
    s.tint(smooth(0.0, 0.7, cloud(at.p, 3, 4, 280)) * 0.30, (0.66, 0.57, 0.42))
    water_marks(s, wet, at.p, 0.7)
    if key == "bath":
        mould(s, 0.22 + 0.25 * np.exp(-((at.p[:, 1] - 8.4) / 0.6) ** 2), at.p, 68)
    dust(s, at, 0.72)
    return s.done()


def door(at):
    name = at.piece[5:]
    d = DOORS[name]
    wide = d["b"] - d["a"]
    x, y, z = at.p.T
    peel = dict(front=0.12, back=0.16, attic=0.10, child=0.10, toilet=0.04).get(name, 0.0)
    if name in ("front", "back"):
        weathered = (y > 0) if name == "back" else (y < 0)
        peel = peel + 0.12 * weathered * smooth(1.2, 0.0, z)
    s, q, half, seed, coat = painted_wood(at, LEAF[name], peel=peel, gloss=0.36, old=(0.45, 0.30, 0.18) if name != "front" else (0.24, 0.32, 0.28))
    hand = np.exp(-((x - wide + 0.07) / 0.09) ** 2 - ((z - 1.02) / 0.16) ** 2) * (0.8 + 0.6 * layers(x * 9, z * 9, 3, 285))
    s.tint(np.clip(hand, 0, 1) * 0.60, (0.40, 0.31, 0.22))
    s.r = mix(s.r, 0.33, np.clip(hand, 0, 1) * coat * 0.6)
    kick = np.exp(-np.maximum(z - 0.02, 0) / 0.13) * (0.7 + 0.6 * layers(x * 6, z * 12, 3, 286))
    s.tint(np.clip(kick, 0, 1) * 0.55, (0.42, 0.36, 0.30))
    panel = half[:, 2] < 0.0075  # dirt runs down into the corners of the panels
    e = at.edge()
    s.tint(panel * smooth(0.03, 0.0, e) * 0.50, (0.48, 0.41, 0.32))
    s.tint(smooth(0.006, 0.0, e) * 0.35, (0.5, 0.42, 0.33))
    s.tint(smooth(-0.1, 0.8, layers(x * 14, z * 1.1, 3, 287)) * 0.22, (0.62, 0.54, 0.42))
    scratch = smooth(0.016, 0.0, np.abs(flat(x * 11 + z * 2.2, z * 4 - x * 3, 288))) * np.exp(-((z - 0.45) / 0.22) ** 2) * (name in ("child", "attic"))
    s.put(scratch * 0.8, rgb(0.55, 0.42, 0.29), 0.85, thick=-0.0008)
    dust(s, at, 0.6)
    return s.done()


def cupboard(at):
    color = (0.50, 0.58, 0.47) if at.piece != "bath_cabinet" else (0.70, 0.72, 0.66)
    s, q, half, seed, coat = painted_wood(at, color, peel=0.06 + 0.16 * (ruin(at.p) if at.piece == "counter" else 0), gloss=0.34, old=(0.66, 0.60, 0.44))
    e = at.edge()
    s.tint(smooth(0.010, 0.0, e) * 0.40, (0.45, 0.37, 0.26))
    grease = smooth(0.0, 0.8, cloud(at.p, 5, 4, 290) + 0.2)
    s.tint(grease * 0.42, (0.64, 0.50, 0.30))
    s.r = mix(s.r, 0.40, grease * 0.5)
    if at.piece == "counter":
        water_marks(s, ruin(at.p), at.p, 0.9)
        s.tint(np.exp(-np.maximum(at.p[:, 2] - 0.09, 0) / 0.10) * 0.5, (0.42, 0.36, 0.28))
    dust(s, at, 0.75)
    return s.done()


def worktop(at):
    s, q, half, seed = timber(at, (0.26, 0.16, 0.09), (0.50, 0.34, 0.20), 0.62, 36)
    x, y, _ = at.p.T
    worn_edges(s, at, 0.002, 0.008)
    knife = smooth(0.012, 0.0, np.abs(flat(x * 26 + y * 9, y * 14 - x * 5, 291))) * smooth(0.2, 0.5, flat(x * 4, y * 4, 292))
    s.put(knife * 0.5, s.c * 0.5, 0.8, thick=-0.0006)
    ring = np.minimum.reduce([np.abs(np.hypot(x - cx, y - cy) - r) for cx, cy, r in ((6.45, 8.10, 0.055), (6.62, 8.02, 0.05), (8.52, 6.9, 0.07), (8.42, 6.55, 0.05))])
    s.tint(smooth(0.006, 0.002, ring) * 0.6, (0.35, 0.27, 0.20))
    wet = ruin(at.p)
    s.put(smooth(0.35, 0.9, wet + 0.25 * cloud(at.p, 6, 3, 293)) * 0.65, rgb(0.11, 0.10, 0.08), 0.6)
    water_marks(s, wet, at.p)
    s.r = mix(s.r, 0.36, smooth(0.1, 0.6, cloud(at.p, 4, 3, 294)) * 0.6)
    dust(s, at, 0.55 * (1 - 0.5 * wet))
    fallen = smooth(0.66, 0.72, cloud(at.p, 48, 3, 295) + 0.42 * wet + 0.22 * cloud(at.p, 3.5, 2, 296) - 0.06) * (at.n[:, 2] > 0.8)
    s.put(fallen * 0.9, rgb(0.68, 0.65, 0.57), 0.98, thick=0.002)
    return s.done()


def beadboard(at):
    x, y, z = at.p.T
    bead = 0.092
    u = (y % bead) - bead / 2
    joint = bead / 2 - np.abs(u)
    s = Surface(len(x), (0, 0, 0), 0.4)
    q = np.stack([z, u, np.zeros_like(z)], axis=1)
    seed = dice(np.floor(y / bead).astype(np.int32), 3, 9)
    tone, relief, knot = grain(q, None, seed, at.ppm)
    s.c = mix(rgb(0.30, 0.21, 0.13), rgb(0.55, 0.42, 0.28), tone[:, None])
    s.h = relief.astype(np.float32)
    field = 0.52 * layers(z * 2.2 + seed * 30, y * 9, 4, 300) + 0.22 * layers(z * 14, y * 45, 3, 301) + 0.25 * smooth(0.5, 0.0, z) + 0.30 * smooth(0.004, 0, joint)
    coat = smooth(0.47, 0.45, field)
    color = rgb(0.43, 0.48, 0.40) * (0.95 + 0.08 * seed)[:, None]
    s.put(coat, color, 0.36, thick=0.0006)
    border, _, _ = cells(z * 32, y * 85, 302)
    s.put(smooth(0.10, 0.02, border) * coat * smooth(0.05, 0.6, layers(z * 1.5, y * 4, 2, 303)) * 0.3, color * 0.5, 0.8, thick=-0.0004)
    s.h += -0.0040 * smooth(0.0045, 0.0005, joint) + 0.0018 * np.exp(-(((joint - 0.0085) / 0.0032) ** 2))
    s.tint(smooth(0.007, 0.001, joint) * 0.7, (0.38, 0.32, 0.25))
    hand = np.exp(-((z - 1.05) / 0.25) ** 2) * smooth(-0.3, 0.6, layers(y * 2, z * 3, 3, 304))
    s.tint(hand * 0.35, (0.50, 0.42, 0.32))
    s.tint(np.exp(-np.maximum(z - 0.15, 0) / 0.12) * 0.55, (0.42, 0.36, 0.29))
    return s.done()


def outside_paint(at):
    s, q, half, seed, coat = painted_wood(at, (0.72, 0.72, 0.67), under=((0.30, 0.27, 0.23), (0.55, 0.51, 0.45)), peel=0.27, gloss=0.6, old=(0.56, 0.58, 0.52), weather=0.7, crackle=1.3)
    s.tint(smooth(0.010, 0, at.edge()) * 0.4, (0.45, 0.42, 0.36))
    s.tint(smooth(-0.1, 0.8, cloud(at.p, 2.5, 4, 310)) * 0.40, (0.60, 0.56, 0.46))
    moss = smooth(0.35, 0.8, cloud(at.p, 9, 3, 311) + 0.4 * np.exp(-np.maximum(at.p[:, 2] + 0.2, 0) / 0.25))
    s.put(moss * 0.4, rgb(0.26, 0.30, 0.18), 0.95)
    return s.done()


def siding(at):
    x, y, z = at.p.T
    west = at.piece in ("siding_west", "siding_east")
    along = y if west else x
    front = dict(siding_front=(1, -1), siding_back=(1, 1), siding_west=(0, -1), siding_east=(0, 1))[at.piece]
    shows = at.n[:, front[0]] * front[1] > 0.3
    # Outside: boards that overlap, white once
    row = np.floor((z + 0.27) / 0.118)
    up = (z + 0.27) / 0.118 - row  # 0 at the lower edge of a board
    joint_at = dice(row.astype(np.int32), 2, 31) * 3.6
    k = np.floor((along - joint_at) / 3.6)
    seed = dice(row.astype(np.int32), k.astype(np.int32), 32)
    joint = np.abs((along - joint_at) / 3.6 - np.round((along - joint_at) / 3.6)) * 3.6
    q = np.stack([along, up * 0.118 - 0.06, np.zeros_like(z)], axis=1)
    tone, relief, knot = grain(q, None, seed, at.ppm, 40)
    s = Surface(len(x), (0, 0, 0), 0.92)
    s.c = (mix(rgb(0.31, 0.29, 0.26), rgb(0.57, 0.54, 0.49), tone[:, None]) * (0.85 + 0.3 * seed)[:, None]).astype(np.float32)
    s.h = relief.astype(np.float32) * 2
    field = 0.48 * layers(along * 1.1 + seed * 7, z * 2.2, 4, 320) + 0.24 * layers(along * 5, z * 34, 3, 321) + 0.26 * smooth(0.22, 0.0, up) + 0.18 * smooth(1.2, -0.2, z) + (0.05 if at.piece != "siding_front" else 0.13)
    coat = smooth(0.46, 0.42, field)
    white = rgb(0.75, 0.75, 0.70) * (0.95 + 0.08 * seed)[:, None]
    s.put(coat, white, 0.62, thick=0.0010)
    border, _, _ = cells(along * 16, z * 60, 322)
    s.put(smooth(0.10, 0.02, border) * coat * smooth(0.0, 0.6, layers(along * 0.9, z * 1.3, 2, 323)) * 0.35, white * 0.5, 0.85, thick=-0.0005)
    s.put(smooth(0.004, 0.0015, joint), rgb(0.12, 0.11, 0.10), 0.95, thick=-0.004)
    stud = np.abs((along - 0.22 + 0.2) % 0.4 - 0.2)
    nail = np.hypot(stud, (up - 0.22) * 0.118)
    s.put(smooth(0.006, 0.004, nail), rgb(0.22, 0.13, 0.09), 0.8, 0.2, 0.0006)
    run = np.exp(-((stud / 0.006) ** 2)) * smooth(0.22, 0.10, up) * (dice(np.round(along / 0.4).astype(np.int32), row.astype(np.int32), 33) > 0.45)
    s.put(run * 0.55, rgb(0.42, 0.25, 0.14), 0.9)
    s.tint(smooth(-0.1, 0.9, layers(along * 0.7, z * 0.5, 4, 324)) * 0.35, (0.62, 0.60, 0.52))
    green = smooth(0.30, 0.9, layers(along * 1.5, z * 1.5, 4, 325) + 0.75 * smooth(0.9, -0.3, z) + 0.15 * (at.piece == "siding_back"))
    s.put(green * 0.32, rgb(0.27, 0.30, 0.20), 0.95)
    result = list(s.done())
    # Inside: bare boards, as the attic shows them
    b = ~shows
    if b.any():
        along, z = along[b], z[b]
        row = np.floor(z / 0.165)
        v = z / 0.165 - row
        seed = dice(row.astype(np.int32), 4, 34)
        tone, relief, knot = grain(np.stack([along, (v - 0.5) * 0.165, np.zeros_like(z)], axis=1), None, seed, at.ppm, 30)
        i = Surface(len(z), (0, 0, 0), 0.94)
        i.c = (mix(rgb(0.16, 0.125, 0.09), rgb(0.35, 0.285, 0.215), tone[:, None]) * (0.8 + 0.4 * seed)[:, None]).astype(np.float32)
        i.h = relief.astype(np.float32) * 2
        gap = np.minimum(v, 1 - v) * 0.165
        i.put(smooth(0.005, 0.002, gap), rgb(0.03, 0.025, 0.02), 0.98, thick=-0.006)
        i.put(knot * 0.7, rgb(0.13, 0.08, 0.05), 0.85)
        p = at.p[b]
        water_marks(i, np.maximum(ruin(p) * 1.1, 0.55 * smooth(0.2, 0.7, layers(along * 1.2, z * 0.5, 3, 326))), p, 0.9)
        dust(i, at.pick(b), 0.5)
        for own, new in zip(result, i.done()):
            own[b] = new
    return tuple(result)


def deck(at):
    s, q, half, seed, coat = painted_wood(at, (0.44, 0.46, 0.45), under=((0.30, 0.28, 0.25), (0.55, 0.52, 0.47)), peel=0.22 + 0.22 * np.exp(-((at.p[:, 0] - 6.05) / 0.5) ** 2), gloss=0.55, old=(0.42, 0.38, 0.32), weather=0.85)
    top = at.n[:, 2] > 0.8
    joist = np.minimum.reduce([np.abs(at.p[:, 1] - v) for v in (-1.875, -0.975, -0.07)])
    nail = np.hypot(joist, np.abs(np.abs(q[:, 1]) - 0.035))
    s.put(np.exp(-((nail / 0.012) ** 2)) * top * 0.6, rgb(0.25, 0.14, 0.08), 0.9)
    s.put(smooth(0.005, 0.0035, nail) * top, rgb(0.15, 0.10, 0.08), 0.7, 0.3, -0.0006)
    s.tint(smooth(0.009, 0, at.edge()) * 0.55, (0.35, 0.32, 0.27))
    moss = smooth(0.35, 0.75, cloud(at.p, 6, 4, 330) + 0.25 * smooth(0.012, 0, at.edge()) + 0.2 * np.exp(-((at.p[:, 1] + 1.8) / 0.35) ** 2))
    s.put(moss * 0.55, rgb(0.23, 0.28, 0.14), 0.96, thick=0.0012)
    return s.done()


# --- Stone, brick, and shingles ---------------------------------------------------------------------------------------------------


def side_place(at):
    """Two directions on a surface: along it, and up. On what faces up, both lie in the plan."""
    x, y, z = at.p.T
    n = np.abs(at.n)
    flat_ = n[:, 2] > 0.7
    along = np.where(flat_, x, np.where(n[:, 0] > n[:, 1], y, x))
    return along, np.where(flat_, y, z), flat_


def brick(at):
    x, y, z = at.p.T
    u, v, lying = side_place(at)
    long, high, joint = 0.225, 0.075, 0.010
    row = np.floor(v / high)
    shift = 0.5 * (row % 2)
    col = np.floor(u / long + shift)
    du, dv = (u / long + shift - col - 0.5) * long, (v / high - row - 0.5) * high
    d = np.maximum(np.abs(du) - (long - joint) / 2, np.abs(dv) - (high - joint) / 2) + 0.0022 * layers(u * 28, v * 28, 3, 340)
    i, j = col.astype(np.int32), row.astype(np.int32)
    a, b = dice(i, j, 41), dice(i, j, 42)
    s = Surface(len(x), rgb(0.55, 0.51, 0.44), 0.97)
    s.c = s.c * (0.88 + 0.16 * layers(u * 20, v * 20, 3, 341))[:, None]
    s.h[:] = 0.0010 * layers(u * 45, v * 45, 3, 342) - 0.0045 - 0.004 * smooth(0.2, 0.6, layers(u * 3, v * 3, 2, 343))
    clay = mix(rgb(0.36, 0.16, 0.12), rgb(0.60, 0.31, 0.21), a[:, None])
    clay = mix(clay, rgb(0.27, 0.15, 0.13), ((b > 0.8) * 0.7)[:, None]) * (0.93 + 0.14 * layers(u * 24, v * 24, 4, 344))[:, None]
    face = smooth(0.0012, -0.0012, d)
    s.put(face, clay, 0.90)
    s.h += face * (0.0045 + 0.0016 * smooth(0.0, -0.007, d) + 0.0012 * layers(u * 40, v * 40, 3, 345) + (a - 0.5) * 0.003)
    spall = smooth(0.42, 0.52, layers(u * 9, v * 9, 3, 346) + 0.25 * (b > 0.85)) * face
    s.put(spall * 0.8, clay * 1.18 + 0.03, 0.97, thick=-0.004)
    if at.piece == "fireplace":
        deep = y > 4.62
        above = np.exp(-((x - 2.45) / 0.42) ** 2) * smooth(1.25, 0.72, z) * smooth(0.5, 0.75, z) * (0.9 + 0.5 * layers(x * 5, z * 3, 3, 347))
        soot = np.where(deep, 0.96 - 0.25 * smooth(0.5, 0.0, z), np.clip(above, 0, 1) * 0.85 + 0.12)
        s.put(np.clip(soot, 0, 1), rgb(0.045, 0.040, 0.038), 0.93)
        ash = deep & (at.n[:, 2] > 0.5)
        s.put(ash * 0.7, rgb(0.42, 0.40, 0.38), 0.98)
    else:
        lime = smooth(0.3, 0.8, layers(u * 3, v * 1.2, 4, 348))
        s.put(lime * 0.30, rgb(0.66, 0.63, 0.57), 0.97)
        s.put(smooth(8.9, 10.1, z) * 0.45 * (0.8 + 0.4 * layers(u * 4, v * 4, 3, 349)), rgb(0.10, 0.09, 0.08), 0.95)
        water_marks(s, np.where(z < 9, 0.75 * smooth(7.6, 9.0, z) + 0.15, 0), at.p, 0.7)
    dust(s, at, 0.6)
    return s.done()


def stone(at):
    u, v, lying = side_place(at)
    border, d, tone = cells(u * 2.7 + 0.2 * layers(u * 4, v * 4, 2, 350), v * 5.2 + 0.2 * layers(u * 4, v * 4 + 9, 2, 351), 352, 0.8)
    s = Surface(len(u), rgb(0.46, 0.43, 0.37), 0.97)
    s.h[:] = 0.0015 * layers(u * 40, v * 40, 3, 353)
    face = smooth(0.030, 0.055, border + 0.012 * layers(u * 22, v * 22, 3, 354))
    rock = mix(rgb(0.33, 0.33, 0.32), rgb(0.53, 0.50, 0.45), tone[:, None]) * (0.95 + 0.20 * layers(u * 12, v * 12, 4, 355))[:, None]
    s.put(face, rock, 0.88, thick=0.010)
    s.h += face * (0.006 * layers(u * 9, v * 9, 4, 356) + 0.006 * smooth(0.05, 0.25, border))
    moss = smooth(0.15, 0.7, layers(u * 4, v * 4, 4, 357) + 0.3 * (1 - face) + 0.25 * lying)
    s.put(moss * 0.55, rgb(0.22, 0.27, 0.14), 0.97, thick=0.002)
    return s.done()


def slab(at):
    x, y, z = at.p.T
    u, v, lying = side_place(at)
    seed = solid_seed(at)
    hearth = at.piece == "fireplace"
    n = layers(u * 5 + seed * 20, v * 5, 5, 360)
    s = Surface(len(x), (0, 0, 0), 0.90)
    base = mix(rgb(0.41, 0.40, 0.37), rgb(0.60, 0.58, 0.53), smooth(-0.6, 0.6, n)[:, None]) * (0.85 + 0.25 * seed)[:, None]
    if hearth:
        base = base * rgb(0.62, 0.62, 0.64)
    s.c = base.astype(np.float32)
    pits = smooth(0.45, 0.7, flat(u * 60, v * 60, 361))
    s.h = (0.0018 * layers(u * 14, v * 14, 4, 362) - 0.0016 * pits + 0.0004 * flat(u * 100, v * 100, 363)).astype(np.float32)
    s.tint(pits * 0.35, (0.6, 0.58, 0.52))
    crack, _ = cracks(u + seed * 5, v, 0.55, 364, 0.007, 0.14)
    s.put(crack * 0.85, rgb(0.13, 0.13, 0.10), 0.97, thick=-0.005)
    if hearth:
        s.put(np.exp(-((x - 2.45) / 0.6) ** 2 - ((y - 4.45) / 0.22) ** 2) * (0.6 + 0.5 * layers(u * 6, v * 6, 3, 365)), rgb(0.07, 0.065, 0.06), 0.95)
        dust(s, at, 0.6)
        return s.done()
    q, half = at.local()
    rim = np.minimum((x - 4.1) % 0.6, 0.6 - (x - 4.1) % 0.6)
    rim = np.minimum(rim, np.minimum((y - 8.65) % 0.6, 0.6 - (y - 8.65) % 0.6))
    moss = smooth(0.25, 0.70, 0.55 * np.exp(-rim / 0.035) + 0.40 * crack + 0.55 * layers(u * 3, v * 3, 4, 366))
    s.put(moss * 0.8, mix(rgb(0.17, 0.22, 0.10), rgb(0.32, 0.36, 0.18), smooth(-0.5, 0.5, flat(u * 40, v * 40, 367))[:, None]), 0.98, thick=0.003)
    s.put(smooth(0.35, 0.6, layers(u * 7 + 9, v * 7, 3, 368)) * 0.4, rgb(0.66, 0.66, 0.60), 0.95)  # lichen
    s.tint((~lying) * 0.5, (0.45, 0.42, 0.36))
    return s.done()


def shingle(at):
    x = at.p[:, 0]
    q, half = at.local()
    row = at.solid.astype(np.int32)
    wide = 0.17
    offset = dice(np.round(at.mesh.middle[at.solid][:, 2] * 50).astype(np.int32), 1, 51)
    f = x / wide + offset * 7 + 0.25 * np.sin(np.floor(x / wide + offset * 7) * 12.9)
    col = np.floor(f)
    a = dice(col.astype(np.int32), row, 52)
    edge = np.minimum(f - col, 1 - (f - col)) * wide
    slope = np.abs(at.p[:, 1] - plan.RIDGE_Y) / 0.766
    s = Surface(len(x), (0, 0, 0), 0.94)
    fiber = flat(x * min(90, at.ppm * 0.4), slope * 3 + a * 40, 370)
    s.c = (mix(rgb(0.20, 0.18, 0.16), rgb(0.43, 0.40, 0.36), a[:, None]) * (1 + 0.22 * fiber)[:, None]).astype(np.float32)
    s.h = (0.0010 * fiber + 0.003 * (a - 0.5)).astype(np.float32)
    s.put(smooth(0.007, 0.003, edge), rgb(0.06, 0.055, 0.05), 0.98, thick=-0.006)
    split = smooth(0.05, 0.0, np.abs(flat(x * 16, a * 90 + slope * 0.6, 371))) * (a > 0.6)
    s.put(split * 0.7, rgb(0.10, 0.09, 0.08), 0.98, thick=-0.003)
    north = at.piece == "roof_shingles_north"
    moss = smooth(0.25, 0.85, cloud(at.p, 1.6, 5, 372) + (0.22 if north else -0.05) + 0.2 * smooth(0.02, 0, edge))
    s.put(moss * 0.8, rgb(0.24, 0.28, 0.14), 0.98, thick=0.004)
    s.put(smooth(0.5, 0.7, cloud(at.p, 7, 3, 373)) * 0.4, rgb(0.55, 0.56, 0.50), 0.95)
    return s.done()


def rubble(at):
    """Pieces of plaster. One side is painted, and the other is coarse."""
    p = at.p
    flip = at.facing()[:, 2] > 0
    u, v, _ = side_place(at)
    painted = (np.abs(at.n[:, 2]) > 0.6) & (flip == (solid_seed(at) > 0.45))
    c, h = brown_coat(p[:, 0] + p[:, 2], p[:, 1])
    s = Surface(len(p), (0, 0, 0), 0.98)
    s.c, s.h = c * 1.12, h
    n = layers(u * 9, v * 9, 4, 380)
    s.put(painted.astype(np.float32), mix(rgb(0.60, 0.56, 0.48), rgb(0.76, 0.73, 0.66), smooth(-0.6, 0.6, n)[:, None]), 0.9, thick=0.0005)
    water_marks(s, 0.45 + 0.4 * cloud(p, 6, 2, 381), p, 0.7)
    dust(s, at, 0.4, (0.60, 0.57, 0.50))
    return s.done()


# --- Metal, enamel, and china ----------------------------------------------------------------------------------------------------------


def rusting(at, color, rough, metal, amount, seed=400):
    """Metal that rusts in patches. amount is where they grow, from 0 to 1."""
    p = at.p
    s = Surface(len(p), color, rough, metal)
    s.c = s.c * (0.92 + 0.12 * cloud(p, 14, 3, seed))[:, None]
    s.h = (0.00025 * cloud(p, 55, 2, seed + 1)).astype(np.float32)
    field = amount + 0.42 * cloud(p, 9, 4, seed + 2) + 0.12 * cloud(p, 60, 2, seed + 3)
    rust = smooth(0.42, 0.55, field)
    tone = mix(rgb(0.24, 0.10, 0.05), rgb(0.50, 0.25, 0.11), smooth(-0.5, 0.6, cloud(p, 26, 3, seed + 4))[:, None])
    s.put(rust, tone, 0.92, 0.0, 0.0005)
    s.h += rust * 0.0004 * cloud(p, 70, 2, seed + 5)
    s.tint(np.exp(-(((field - 0.40) / 0.05) ** 2)) * 0.4, (0.65, 0.45, 0.30))
    return s, rust


def iron(at):
    s, _ = rusting(at, rgb(0.10, 0.10, 0.10), 0.52, 0.75, 0.22)
    dust(s, at, 0.6)
    return s.done()


def rusty(at):
    s, _ = rusting(at, rgb(0.17, 0.16, 0.15), 0.55, 0.6, 0.42)
    dust(s, at, 0.5)
    return s.done()


def stove(at):
    p = at.p
    low = 0.30 * smooth(0.30, 0.0, p[:, 2]) + 0.10
    s, rust = rusting(at, rgb(0.055, 0.055, 0.058), 0.36, 0.35, low + 0.05, 420)
    worn_edges(s, at, 0.002, 0.006)
    top = (p[:, 2] > 0.75) & (at.n[:, 2] > 0.8)
    for x, y, r in ((-0.20, -0.17, 0.105), (0.17, -0.17, 0.12), (-0.20, 0.13, 0.095), (0.17, 0.13, 0.085)):
        d = np.hypot(p[:, 0] - x, p[:, 1] - y)
        s.put(top * smooth(0.004, 0.0015, np.abs(d - r * 0.55)) * 0.9, rgb(0.03, 0.03, 0.03), 0.8, thick=-0.0015)
        s.put(top * smooth(0.05, 0.0, np.abs(d - r - 0.02)) * 0.45, rgb(0.26, 0.14, 0.08), 0.8)
    grease = smooth(-0.1, 0.7, layers((p[:, 0] + p[:, 1]) * 8, p[:, 2] * 2.5, 4, 421)) * smooth(0.2, 0.75, p[:, 2]) * (p[:, 2] < 1)
    s.put(grease * 0.45, rgb(0.15, 0.10, 0.06), 0.24, 0.0, 0.0004)
    dust(s, at, 0.55)
    return s.done()


def chrome(at):
    s, _ = rusting(at, rgb(0.52, 0.51, 0.49), 0.28, 0.9, 0.10, 430)
    s.put(smooth(0.0, 0.7, cloud(at.p, 30, 3, 431)) * 0.45, rgb(0.44, 0.46, 0.40), 0.75, 0.2)  # lime
    dust(s, at, 0.4)
    return s.done()


def brass(at):
    s = Surface(len(at.p), rgb(0.47, 0.34, 0.15), 0.40, 0.9)
    old = smooth(-0.35, 0.5, cloud(at.p, 34, 4, 435))
    s.put(old * 0.8, rgb(0.17, 0.13, 0.08), 0.66, 0.6)
    s.put(smooth(0.35, 0.7, cloud(at.p, 45, 3, 436)) * 0.5, rgb(0.22, 0.33, 0.25), 0.9, 0.0)
    return s.done()


def glazed(at, tone, rough, stain):
    p = at.p
    s = Surface(len(p), tone, rough)
    border, _, _ = cells(p[:, 0] * 45 + p[:, 2] * 21, p[:, 1] * 45 + p[:, 2] * 38, 440)
    s.tint(smooth(0.05, 0.01, border) * smooth(0.0, 0.4, cloud(p, 6, 2, 441)) * 0.30, (0.55, 0.45, 0.33))
    s.h = (0.00025 * cloud(p, 8, 2, 442)).astype(np.float32)
    film = smooth(-0.3, 0.8, cloud(p, 5, 4, 443))
    s.put(film * 0.32, rgb(0.52, 0.47, 0.38), 0.50)
    s.tint(np.clip(stain, 0, 1) * 0.85, (0.58, 0.36, 0.17))
    s.r = mix(s.r, 0.5, np.clip(stain, 0, 1) * 0.6)
    return s


def enamel(at):
    p = at.p
    x, y, z = p.T
    if at.piece == "lamp":
        s = glazed(at, rgb(0.78, 0.78, 0.72), 0.20, 0.25 * smooth(0, 0.6, cloud(p, 14, 3, 445)))
        chip = smooth(0.55, 0.62, 0.7 * cloud(p, 30, 3, 446) + 0.55 * smooth(-0.520, -0.538, z))
        s.put(chip, rgb(0.14, 0.09, 0.07), 0.85, thick=-0.0004)
        dust(s, at, 0.85)
        return s.done()
    # The tub: glazed inside, painted outside, and rusty where water stood or dripped
    out = (at.n[:, 0] * x * 0.5 + at.n[:, 1] * y) > 0
    inner = (~out & (z > 0.16)) | (z > 0.575)
    around = np.hypot(x - 0.40, y)
    trail = np.exp(-(((np.abs(y) - 0.05) / (0.020 + 0.03 * smooth(0.55, 0.2, z))) ** 2)) * smooth(0.25, 0.42, x) * inner
    pool = np.exp(-((around / 0.16) ** 2)) + 0.75 * smooth(0.26, 0.17, z + 0.02 * layers(x * 6, y * 6, 3, 447))
    line = np.exp(-(((z - 0.355 - 0.008 * layers(x * 4, y * 4, 3, 448)) / 0.012) ** 2)) * 0.5
    s = glazed(at, rgb(0.82, 0.81, 0.75), 0.11, np.where(inner, np.maximum.reduce([trail * (0.8 + 0.4 * flat(y * 90, z * 6, 449)), pool * 0.9, line]), 0))
    chip = smooth(0.50, 0.54, 0.62 * cloud(p, 11, 4, 450) + 0.28 * smooth(0.575, 0.592, z) + 0.25 * np.exp(-((around / 0.10) ** 2)))
    s.put(chip * inner, mix(rgb(0.10, 0.07, 0.06), rgb(0.42, 0.20, 0.09), smooth(-0.4, 0.4, cloud(p, 50, 2, 451))[:, None]), 0.90, thick=-0.0009)
    s.tint(np.exp(-((0.62 * cloud(p, 11, 4, 450) + 0.28 * smooth(0.575, 0.592, z) - 0.46) / 0.035) ** 2) * inner * 0.5, (0.70, 0.45, 0.26))
    drain = smooth(0.040, 0.036, around) * smooth(0.21, 0.19, z)
    s.put(drain, rgb(0.24, 0.17, 0.11), 0.6, 0.6)
    shell = ~inner
    if shell.any():
        k = at.pick(shell)
        o, _ = rusting(k, rgb(0.60, 0.61, 0.55), 0.45, 0.0, 0.16 + 0.30 * smooth(0.30, 0.12, k.p[:, 2]), 452)
        for own, new in zip((s.c, s.h, s.r, s.m), o.done()):
            own[shell] = new
    dust(s, at, 0.40)
    return s.done()


def porcelain(at):
    x, y, z = at.p.T
    if at.piece == "sink":
        mx = 7.25
        stain = np.exp(-(((x - mx) / (0.03 + 0.08 * smooth(0.88, 0.70, z))) ** 2)) * (z < 0.86) * smooth(7.85, 8.2, y) + 0.9 * np.exp(-((np.hypot(x - mx, y - 8.03) / 0.11) ** 2)) * (z < 0.75)
    elif at.piece == "basin":
        stain = np.exp(-(((np.abs(x) - 0.09) / 0.022) ** 2)) * (at.n[:, 1] < -0.1) * (z > 0.7) + np.exp(-((np.hypot(x, y + 0.244) / 0.07) ** 2)) * (z > 0.69) * (z < 0.80)
    else:
        r = np.hypot(x / 0.14, (y + 0.45) / 0.20)
        stain = (smooth(0.36, 0.22, z) + np.exp(-(((z - 0.30) / 0.02) ** 2))) * (r < 1.0) * (z > 0.17) * (at.n[:, 0] * x + at.n[:, 1] * (y + 0.45) < 0.02)
        stain = np.maximum(stain, 0.35 * smooth(0.10, 0.0, z))
    s = glazed(at, rgb(0.82, 0.81, 0.76), 0.12, stain * (0.85 + 0.4 * cloud(at.p, 16, 3, 460)))
    crack = smooth(0.012, 0.0, np.abs(solid(at.p, 3.2, 461))) * smooth(0.15, 0.3, solid(at.p, 2.1, 462))
    s.put(crack * 0.8, rgb(0.22, 0.17, 0.12), 0.8, thick=-0.0003)
    chip = smooth(0.60, 0.63, 0.75 * cloud(at.p, 16, 3, 463) + 0.10)
    s.put(chip, rgb(0.55, 0.50, 0.42), 0.9, thick=-0.0010)
    if at.piece == "sink":
        s.put(smooth(0.30, 0.62, 0.55 * cloud(at.p, 18, 3, 464) + 0.45 * ruin(at.p)) * (at.n[:, 2] > 0.6) * 0.75, rgb(0.40, 0.36, 0.29), 0.95, thick=0.0006)
    dust(s, at, 0.42)
    return s.done()


# --- Cloth, paper, and glass -------------------------------------------------------------------------------------------------------------


def cloth(at):
    x, y, z = at.p.T
    if at.piece == "mattress":
        stripe = np.abs((x / 0.075) % 1 - 0.5) * 0.075
        s = Surface(len(x), rgb(0.66, 0.60, 0.49), 0.95)
        s.put(np.clip(0.5 - (stripe - 0.009) / at.px, 0, 1) * 0.65, rgb(0.33, 0.37, 0.42))
        s.put(np.clip(0.5 - (np.abs(stripe - 0.017) - 0.0016) / at.px, 0, 1) * 0.6, rgb(0.42, 0.30, 0.26))
        tuft = np.hypot((x / 0.35 + 0.5) % 1 - 0.5, (y / 0.39 + 0.5) % 1 - 0.5) * 0.36
        s.h -= (0.010 * np.exp(-((tuft / 0.035) ** 2))).astype(np.float32)
        s.put(smooth(0.011, 0.007, tuft), rgb(0.38, 0.31, 0.24), 0.9)
        pool = np.maximum.reduce([1.05 - np.hypot(x - 0.18, y - 0.10) / 0.62, 0.95 - np.hypot(x + 0.42, y + 0.55) / 0.42, 0.75 - np.hypot(x - 0.45, y - 0.80) / 0.35, np.zeros(len(x))]) * (z > 0)
        water_marks(s, pool, at.p, 0.9)
        s.tint(smooth(0.62, 1.0, pool + 0.22 * cloud(at.p, 6, 3, 470)) * 0.65, (0.42, 0.28, 0.18))
        s.tint(np.exp(-(((z + 0.08) / 0.03) ** 2)) * 0.4, (0.5, 0.45, 0.38))
    else:
        s = Surface(len(x), rgb(0.20, 0.175, 0.115), 0.97)
        s.c = s.c * (0.95 + 0.10 * cloud(at.p, 5, 3, 471))[:, None]
        bald = smooth(0.25, 0.85, 0.7 * cloud(at.p, 7, 3, 472) + 0.55 * smooth(0.52, 0.62, z) * (np.abs(x) > 0.26) + 0.35 * smooth(0.40, 0.46, z) * (np.abs(x) < 0.2) * (y < -0.1))
        s.put(bald * 0.6, rgb(0.33, 0.275, 0.19), 0.98)
        torn = smooth(0.50, 0.53, 0.72 * cloud(at.p, 6, 4, 473) + 0.10 * bald)
        s.put(torn, rgb(0.63, 0.57, 0.43), 0.99, thick=-0.004)
        s.h += torn * 0.002 * cloud(at.p, 60, 2, 474) + 0.0004 * np.sin((x + y) * 2 * np.pi / 0.005) * np.sin((z + 0.4 * y) * 2 * np.pi / 0.005)
        # A pattern of leaves, woven into the cover
        lx, lz = ((x + 0.3 * y) / 0.11) % 1 - 0.5, ((z + 0.7 * y) / 0.13) % 1 - 0.5
        s.tint(smooth(0.05, -0.05, np.hypot(lx * 1.9, lz) - 0.33 + 0.10 * np.cos(4 * np.arctan2(lx, lz))) * (1 - torn) * 0.55, (0.62, 0.66, 0.52))
        s.tint(smooth(0.1, 0.9, cloud(at.p, 4, 4, 475)) * 0.45, (0.60, 0.52, 0.40))
    weave = np.sin(x * 2 * np.pi / 0.007) * np.sin((y + z) * 2 * np.pi / 0.007)
    s.h += (0.00018 * weave + 0.0022 * cloud(at.p, 11, 3, 476)).astype(np.float32)
    dust(s, at, 0.42)
    return s.done()


_strips = {}


def curled(at):
    """A strip of wallpaper: its pattern goes on from the wall, and its edges are ragged."""
    room = at.piece[5:]
    if at.piece not in _strips:
        _strips[at.piece] = np.array(json.loads((MESHES / "curls.json").read_text())[at.piece], np.float32)
    table = _strips[at.piece]
    # The corners of the mesh are the points of the table, moved by half of the thickness of the paper
    corners = at.mesh.p[at.mesh.t].reshape(-1, 3)
    where = np.empty((len(corners), 2), np.float32)
    for i in range(0, len(corners), 2000):
        d = ((corners[i:i + 2000, None, :] - table[None, :, :3]) ** 2).sum(axis=2)
        where[i:i + 2000] = table[d.argmin(axis=1), 3:]
    where = where.reshape(-1, 3, 2)
    tri = at.mesh.p[at.mesh.t].astype(np.float32)[at.tri]
    e1, e2, d = tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0], at.p - tri[:, 0]
    a, b, c = (e1 * e1).sum(1), (e1 * e2).sum(1), (e2 * e2).sum(1)
    det = np.maximum(a * c - b * b, 1e-14)
    w1 = ((d * e1).sum(1) * c - (d * e2).sum(1) * b) / det
    w2 = ((d * e2).sum(1) * a - (d * e1).sum(1) * b) / det
    st = where[at.tri]
    place = st[:, 0] + (st[:, 1] - st[:, 0]) * w1[:, None] + (st[:, 2] - st[:, 0]) * w2[:, None]
    s_, z = place.T
    t = z - ROOMS[room]["z"]
    from make_meshes import CURLS
    from make_meshes import hang
    mine = [c for c in CURLS if c["room"] == room]
    # Middle along the wall, height of the end that came off, width, and length
    centers = np.array([[c["s"], c["z"] - c["l"] + hang(c), c["w"], hang(c)] for c in mine], np.float32)
    # Strips on different walls can share a place, so the nearest one in space decides
    spots = []
    for c in mine:
        from make_meshes import wall_frame
        along_x, line, into = wall_frame(ROOMS[room], c["on"])
        spots.append((c["s"], line, c["z"] - c["l"] + ROOMS[room]["z"] - hang(c) / 2) if along_x else (line, c["s"], c["z"] - c["l"] + ROOMS[room]["z"] - hang(c) / 2))
    own = ((at.mesh.middle[at.solid][:, None, :] - np.array(spots)[None]) ** 2).sum(axis=2).argmin(axis=1)
    cs, cz, cw, cl = centers[own].T
    side = np.array([dict(north=-1, south=1, east=-1, west=1)[c["on"]] for c in mine])[own]
    axis = np.array([1 if c["on"] in ("north", "south") else 0 for c in mine])[own]
    # The printed side faced the room before the strip fell forward
    u, v = (s_ - cs), (cz - t)
    ds = st[:, 1] - st[:, 0], st[:, 2] - st[:, 0]
    turn = ds[0][:, 0] * ds[1][:, 1] - ds[0][:, 1] * ds[1][:, 0]  # sign of the triangle on the wall
    seen = np.where(axis == 1, side * -1, side)
    printed = turn * seen > 0
    aged_c = pattern_on(room, s_, t, at.px)
    fade = STATE[room][1]
    pale = gray(aged_c @ rgb(0.35, 0.50, 0.15)) * rgb(1.10, 1.03, 0.88) * 0.86 + 0.06
    front = mix(aged_c, pale, fade) * 0.88
    back = rgb(0.62, 0.54, 0.40) * (0.90 + 0.16 * layers(s_ * 6, t * 6, 4, 480))[:, None]
    s = Surface(len(s_), (0, 0, 0), 0.86)
    s.c = np.where(printed[:, None], front, back).astype(np.float32)
    s.h = (0.0012 * layers(s_ * 9, t * 6, 3, 481)).astype(np.float32)
    glue = smooth(0.1, 0.6, layers(s_ * 8, t * 8, 3, 482)) * ~printed
    s.put(glue * 0.5, rgb(0.72, 0.67, 0.56), 0.95)
    s.tint(smooth(0.0, 0.8, layers(s_ * 3, t * 3, 3, 483)) * 0.45, (0.66, 0.54, 0.36))
    up = np.clip(1 - v / cl, 0, 1)
    rim = np.minimum(cw / 2 * taper(up) - np.abs(u - lean(cs) * up ** 1.5), v)
    cut = rim - 0.022 - 0.045 * layers(s_ * 7 + 5, t * 6, 4, 484) - 0.008 * flat(s_ * 60, t * 60, 485)
    cut = np.where(cl - v < 0.05, np.maximum(cut, cw / 2 - np.abs(u) - 0.02), cut)
    s.put(smooth(0.010, 0.002, cut) * 0.7, rgb(0.76, 0.71, 0.60), 0.95)
    return (*s.done(), smooth(-0.001, 0.001, cut))


def paper(at):
    if at.piece.startswith("curl_"):
        return curled(at)
    # The picture that fell: a portrait that damp has nearly taken
    x, y, z = at.p.T
    u, v = x / 0.185, (z - 0.29) / 0.245
    s = Surface(len(x), rgb(0.56, 0.47, 0.33), 0.75)
    oval = np.hypot(u / 0.86, v / 0.88)
    s.put(smooth(1.0, 0.96, oval), rgb(0.36, 0.29, 0.20))
    back = mix(rgb(0.30, 0.24, 0.17), rgb(0.47, 0.39, 0.28), smooth(-0.6, 0.6, v + 0.4 * layers(u * 2, v * 2, 3, 490))[:, None])
    s.put(smooth(0.95, 0.93, oval), back)
    shoulders = np.maximum(np.hypot(u / 0.70, (v + 0.95) / 0.72) - 1, oval - 0.94)
    s.put(smooth(0.03, -0.03, shoulders), rgb(0.12, 0.09, 0.07))
    collar = np.hypot(u / 0.17, (v + 0.27) / 0.13) - 1
    s.put(smooth(0.1, -0.1, collar), rgb(0.62, 0.54, 0.41))
    head = np.hypot(u / 0.225, (v - 0.12) / 0.33) - 1
    hair = np.hypot(u / 0.27, (v - 0.22) / 0.31) - 1
    s.put(smooth(0.06, -0.06, hair), rgb(0.10, 0.075, 0.055))
    s.put(smooth(0.06, -0.06, head) * smooth(0.42, 0.34, v), rgb(0.60, 0.50, 0.37))
    for ex in (-0.085, 0.085):
        s.put(smooth(1.3, 0.5, np.hypot((u - ex) / 0.045, (v - 0.16) / 0.030)) * 0.8, rgb(0.10, 0.08, 0.06))
    s.put(smooth(1.3, 0.6, np.hypot(u / 0.075, (v + 0.055) / 0.014)) * 0.6, rgb(0.24, 0.16, 0.12))
    rub = smooth(0.012, 0.0, np.abs(flat(u * 5 + v * 2, v * 2.4, 491))) * np.exp(-((np.hypot(u, v - 0.12) / 0.35) ** 2))
    s.put(rub * 0.8, rgb(0.66, 0.60, 0.47), 0.9, thick=-0.0004)
    water_marks(s, 0.62 - 0.9 * (z / 0.55) + 0.25, at.p + rgb(3, 1, 0), 1.2)
    mould(s, 0.30 * smooth(0.35, 0.0, z), at.p, 69)
    return s.done()


def glass(at):
    """Dirt decides how much one sees through a pane: it lies in the corners, and rain drew lines through it."""
    p = at.p
    x, y, z = p.T
    along = np.where(np.ptp(x) > np.ptp(y), x, y)
    q, half = at.local()
    e = np.minimum(half[:, 0] - np.abs(q[:, 0]), half[:, 1] - np.abs(q[:, 1]))
    run = smooth(0.0, 0.7, flat(along * 38, z * 1.6, 500) + 0.4 * flat(along * 90, z * 3, 501))
    dirt = np.clip(0.20 + 0.22 * layers(along * 4, z * 4, 4, 502) + 0.30 * np.exp(-np.maximum(e, 0) / 0.022) + 0.13 * run, 0.05, 0.9)
    s = Surface(len(x), rgb(0.40, 0.40, 0.34), 0.08)
    s.r = (0.06 + 0.55 * dirt).astype(np.float32)
    s.h = (0.0004 * flat(along * 6, z * 6, 503)).astype(np.float32)
    rim = np.abs(at.facing()[:, 2]) < 0.5
    return (*s.done(), np.where(rim, 0.75, dirt))


def plain(color, rough, metal=0.0):
    def painter(at):
        s = Surface(len(at.p), rgb(*color), rough, metal)
        s.c = s.c * (0.95 + 0.10 * cloud(at.p, 20, 3, 510))[:, None]
        dust(s, at, 0.7)
        return s.done()
    return painter


PAINTERS = dict(wall=wall, ceiling=ceiling, floor=floor, attic_floor=attic_floor, timber=beam, roof_board=roof_board, lath=lath, pine=pine, dark_wood=varnished, stair=stair,
                paint=trim, door=door, cupboard=cupboard, worktop=worktop, beadboard=beadboard, outside_paint=outside_paint, siding=siding, deck=deck, brick=brick, stone=stone, slab=slab, shingle=shingle,
                plaster=rubble, iron=iron, rust=rusty, stove=stove, chrome=chrome, brass=brass, enamel=enamel, porcelain=porcelain, cloth=cloth, paper=paper, glass=glass,
                wire=plain((0.06, 0.055, 0.05), 0.6), bulb=plain((0.62, 0.60, 0.52), 0.12))


from paint_things import THINGS  # noqa: E402, it needs what is above

PAINTERS.update(THINGS)


def paint(kind, at):
    return PAINTERS[kind](at)
