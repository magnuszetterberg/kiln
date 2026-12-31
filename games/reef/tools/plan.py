"""The shape of the reef, which all other tools read: a ring of sand between two walls of coral, below a calm sea. On the side of the
open sea, the ground goes down from there in cliffs and terraces.

The surface of the sea is at height 0. X is east and Z south, as in Kiln.
"""
import math

import numpy as np

SIZE, DEEP, POINTS = 240.0, 56.0, 1537
SAND = -10.0


def route_radius(a):
    """The route of the diver, a closed line around the middle of the reef. scripts/diver.lua has the same."""
    return 21 + 4.0 * np.sin(2 * a + 0.5) + 2.2 * np.sin(3 * a + 2.0) + 0.8 * np.sin(5 * a)


def route(a):
    return route_radius(a) * np.cos(a), route_radius(a) * np.sin(a)


def eye_height(a):
    return -7.3 + 1.0 * np.sin(2 * a + 1.0) + 0.6 * np.sin(5 * a + 0.3)


def hash_(ix, iy, seed):
    n = (ix.astype(np.int64) * 374761393 + iy.astype(np.int64) * 668265263 + seed * 1274126177) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / 0xFFFFFF


def noise(x, y, seed=0):
    """Smooth hills about 1 wide, from -1 to 1."""
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    sx, sy = fx * fx * fx * (fx * (fx * 6 - 15) + 10), fy * fy * fy * (fy * (fy * 6 - 15) + 10)
    at = lambda i, j: hash_(ix + i, iy + j, seed)
    return 2 * ((at(0, 0) * (1 - sx) + at(1, 0) * sx) * (1 - sy) + (at(0, 1) * (1 - sx) + at(1, 1) * sx) * sy) - 1


def hills(x, y, layers=4, seed=0):
    total, share, whole = 0, 1.0, 0
    for i in range(layers):
        total = total + share * noise(x * 2 ** i + 17.3 * i, y * 2 ** i - 9.1 * i, seed + i)
        whole, share = whole + share, share * 0.5
    return total / whole


def smooth(low, high, v):
    t = np.clip((v - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def from_route(x, z):
    """How far places are from the route, and whether they are outside of the ring."""
    turn = np.linspace(0, 2 * math.pi, 360, endpoint=False)
    px, pz = route(turn)
    best = np.full(np.shape(x), 1e9)
    for a, b in zip(px, pz):
        best = np.minimum(best, (x - a) ** 2 + (z - b) ** 2)
    return np.sqrt(best), np.hypot(x, z) > route_radius(np.arctan2(z, x))


def sector(x, z, middle, half):
    """1 in one direction from the middle of the reef, and 0 in the others."""
    a = np.arctan2(z, x) - middle
    return 1 - smooth(half * 0.6, half, np.abs((a + math.pi) % (2 * math.pi) - math.pi))


MEADOW, BLUE = 0.9, 3.9  # directions of the seagrass, and of the open sea


def ocean(x, z):
    """How far places are outside of the ring, in meters, and 1 on the side of the open sea."""
    turn = np.arctan2(z, x)
    away = np.abs((turn - BLUE + math.pi) % (2 * math.pi) - math.pi)
    return np.hypot(x, z) - route_radius(turn) - 13 - 2.5 * hills(x * 0.05, z * 0.05, 2, 100), 1 - smooth(1.15, 1.70, away + 0.12 * hills(x * 0.06, z * 0.06, 2, 101))


def bends(x, z, often, seed):
    """Hills without the straight edges that noise has along X and Z: two of them, turned, in places that wander."""
    a, b = 5.0 * noise(x * 0.09, z * 0.09, seed + 500), 5.0 * noise(x * 0.09 + 40, z * 0.09, seed + 501)
    a, b = x + a + 1.2 * noise(x * 0.31, z * 0.31, seed + 502), z + b + 1.2 * noise(x * 0.31 + 40, z * 0.31, seed + 503)
    turned = lambda angle, k: hills((a * math.cos(angle) + b * math.sin(angle)) * often, (b * math.cos(angle) - a * math.sin(angle)) * often, 3, seed + k)
    return 0.72 * (turned(0.5, 510) + turned(1.3, 520))


def slope_down(x, z, y):
    """The deep part: what is left of y, and a slope with three cliffs, terraces between them, and a canyon through all of it."""
    out, share = ocean(x, z)
    turn = np.arctan2(z, x)
    s = out + 4.0 * bends(x, z, 0.050, 110) + 1.6 * bends(x, z, 0.17, 111)
    # Ridges and channels in the edges of the cliffs, as higher up
    s = s + 2.2 * np.abs(np.sin(9 * turn + 2.0 * hills(x * 0.05, z * 0.05, 2, 112))) - 1.1
    easy = lambda seed: 4.0 + 13.0 * smooth(0.10, 0.45, noise(turn * 2.2, turn * 0 + 0.5, seed))  # how wide a cliff is: some are walls, others only steep
    fall = lambda start, high, seed: high * smooth(start, start + easy(seed), s)
    level = -8.5 - fall(0.5, 5.5, 120) - fall(17, 8.5, 121) - fall(40, 9.0, 122)
    level = level - 1.8 * smooth(4, 17, s) - 3.0 * smooth(21, 40, s) - 4.0 * smooth(45, 62, s) - 9 * smooth(62, 95, s)
    canyon = np.abs((turn - 4.35 + 0.10 * np.sin(out * 0.13) + math.pi) % (2 * math.pi) - math.pi) * np.hypot(x, z)
    floor_ = np.maximum(-10.5 - 0.60 * out, -37.0) + 5.5 * smooth(2.2, 5.5, canyon) + 40 * smooth(5.0, 9.0, canyon)
    level = np.minimum(level, floor_)
    # Old heads of coral on the terraces, and one mountain that nearly reaches the light
    heads = smooth(0.24, 0.50, bends(x, z, 0.095, 130)) * smooth(6, 10, s) * smooth(3, 7, canyon)
    level = level + heads * (2.0 + 2.5 * smooth(20, 30, s))
    middle = np.hypot(x - 62 * math.cos(3.45), z - 62 * math.sin(3.45)) + 1.8 * bends(x, z, 0.2, 131)
    level = np.maximum(level, -13.0 - 19.0 * smooth(2.0, 11.0, middle) - 60 * smooth(11.0, 14.0, middle))
    steep = lambda q: np.hypot(*np.gradient(q, abs(x[0, 1] - x[0, 0]))) if q.ndim == 2 else np.ones_like(q)
    rough = smooth(0.25, 0.9, steep(level))
    level = level + 0.4 * bends(x, z, 0.12, 140) + rough * (1.1 * hills(x * 0.30, z * 0.30, 3, 141) + 0.45 * hills(x * 1.1, z * 1.1, 2, 142))
    share = share * smooth(-1.0, 5.0, out)
    # Sand lies on what is flat, but not on top of the heads, where waves and fish keep it away
    rock = np.maximum(smooth(0.30, 0.62, steep(level)), np.maximum(smooth(0.15, 0.45, heads), 1 - smooth(9.0, 12.0, middle)))
    return y * (1 - share) + level * share, rock * smooth(0.3, 0.7, share)


def ground(x, z, deep=True):
    """The height of the ground, how much seagrass is there, and where the deep part is of rock. Without deep, only what is around
    the ring, where the shader finds out by itself what is rock."""
    x, z = np.asarray(x, float), np.asarray(z, float)
    gap, outside = from_route(x + 1.6 * hills(x * 0.16, z * 0.16, 2, 5), z + 1.6 * hills(x * 0.16, z * 0.16, 2, 6))
    wide = 1.7 + 1.3 * hills(x * 0.10, z * 0.10, 2, 11)
    meadow, blue = sector(x, z, MEADOW, 0.62) * outside, sector(x, z, BLUE, 0.7) * outside
    high = np.where(outside, 5.3, 5.0) + 2.0 * hills(x * 0.085, z * 0.085, 3, 20)
    high = np.maximum(high, 1.0) * (1 - 0.93 * meadow) * (1 - 0.72 * blue)
    rise = smooth(0, 1, (gap - wide) / 6.8)
    rise = 0.62 * rise + 0.38 * smooth(0.12, 0.5, rise) * (0.55 + 0.45 * smooth(0.6, 0.95, rise))  # a ledge halfway up
    # Ridges with channels of sand between them, across the way of the diver. On protected slopes of the Great Barrier Reef, ridges
    # are 3 to 12 m wide and 1.5 to 4 m high, and channels 1 to 10 m wide with steep walls (Duce et al. 2016)
    turn = np.arctan2(z, x)
    count = np.where(outside, 13, 9)
    wave = np.abs(np.sin(0.5 * (count * turn + 1.5 * hills(x * 0.09, z * 0.09, 2, 80) + 0.08 * gap)))  # 0 in the middle of a channel
    narrow = 0.20 + 0.16 * hills(x * 0.07, z * 0.07, 2, 90)
    channel = (1 - smooth(narrow, narrow + 0.24, wave)) * (1 - smooth(9, 17, gap))
    rise = rise * (1 - 0.92 * channel)
    y = SAND + 0.35 * hills(x * 0.12, z * 0.12, 3, 30) + high * rise
    rough = np.clip(rise * high * 0.6, 0, 1)
    y = y + rough * (1.25 * hills(x * 0.36, z * 0.36, 3, 40) + 0.45 * hills(x * 1.1, z * 1.1, 2, 50))
    # Lone heads of coral in the sand
    heads = smooth(0.52, 0.80, hills(x * 0.23 + 3, z * 0.23, 2, 60)) * smooth(1.4, 2.6, gap) * (1 - smooth(0.05, 0.5, rise))
    y = y + heads * 1.7
    far = np.hypot(x, z)
    y = y - blue * 17 * smooth(9, 26, gap) - (1 - meadow) * 6 * smooth(48, 75, far)
    grass = meadow * smooth(3.5, 6, gap) * smooth(-0.25, 0.15, hills(x * 0.2, z * 0.2, 2, 70)) * (1 - smooth(0.05, 0.3, heads))
    rock = np.zeros_like(y)
    if deep:
        y, rock = slope_down(x, z, y)
    return np.clip(y, -DEEP, -1.6), grass * (1 - rock), rock


def grid():
    line = (np.arange(POINTS) / (POINTS - 1) - 0.5) * SIZE
    x, z = np.meshgrid(line, line)
    return x, z
