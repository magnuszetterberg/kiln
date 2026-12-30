"""The shape of the reef, which all other tools read: a ring of sand between two walls of coral, below a calm sea.

The surface of the sea is at height 0. X is east and Z south, as in Kiln.
"""
import math

import numpy as np

SIZE, DEEP, POINTS = 160.0, 32.0, 1025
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


def ground(x, z):
    """The height of the ground, and how much seagrass is there."""
    x, z = np.asarray(x, float), np.asarray(z, float)
    gap, outside = from_route(x + 1.6 * hills(x * 0.16, z * 0.16, 2, 5), z + 1.6 * hills(x * 0.16, z * 0.16, 2, 6))
    wide = 1.7 + 1.3 * hills(x * 0.10, z * 0.10, 2, 11)
    meadow, blue = sector(x, z, MEADOW, 0.62) * outside, sector(x, z, BLUE, 0.7) * outside
    high = np.where(outside, 5.3, 5.0) + 2.0 * hills(x * 0.085, z * 0.085, 3, 20)
    high = np.maximum(high, 1.0) * (1 - 0.93 * meadow) * (1 - 0.72 * blue)
    rise = smooth(0, 1, (gap - wide) / 6.8)
    rise = 0.62 * rise + 0.38 * smooth(0.12, 0.5, rise) * (0.55 + 0.45 * smooth(0.6, 0.95, rise))  # a ledge halfway up
    y = SAND + 0.35 * hills(x * 0.12, z * 0.12, 3, 30) + high * rise
    rough = np.clip(rise * high * 0.6, 0, 1)
    y = y + rough * (1.25 * hills(x * 0.36, z * 0.36, 3, 40) + 0.45 * hills(x * 1.1, z * 1.1, 2, 50))
    # Lone heads of coral in the sand
    heads = smooth(0.52, 0.80, hills(x * 0.23 + 3, z * 0.23, 2, 60)) * smooth(1.4, 2.6, gap) * (1 - smooth(0.05, 0.5, rise))
    y = y + heads * 1.7
    far = np.hypot(x, z)
    y = y - blue * 17 * smooth(9, 26, gap) - (1 - meadow) * 6 * smooth(48, 75, far)
    grass = meadow * smooth(3.5, 6, gap) * smooth(-0.25, 0.15, hills(x * 0.2, z * 0.2, 2, 70)) * (1 - smooth(0.05, 0.3, heads))
    return np.clip(y, -DEEP, -1.6), grass


def grid():
    line = (np.arange(POINTS) / (POINTS - 1) - 0.5) * SIZE
    x, z = np.meshgrid(line, line)
    return x, z
