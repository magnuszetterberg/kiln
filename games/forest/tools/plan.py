"""Where everything in the forest is: the slope, the bed of the stream, stones, trunks, trees, and the camp.

Y is up. The stream starts at a spring at Z -6.2 and runs along +Z into a pond around Z 6.8, whose water is at Y 0.
"""
import math
import random

import numpy as np

SIZE = 56.0    # meters of land
POINTS = 1025
LOW, HIGH = -1.0, 12.0  # of the image with the heights
SPRING, END = -6.3, 4.5
POND = (0.5, 6.9, 2.9, 2.3)  # middle, and half of its size
FIRE = (3.1, 1.3)
LANTERN = (-1.55, -1.7)
COTTAGE = (-8.5, -15.5, 28.0)  # and its turn
BRIDGE = 2.75
NEAR = (256, 230, 513)  # the part of the points, from the left and the back, where moss stands up: 28 m of the 56
SUN = (1.5, 9.6, 27.0)  # from where it can be seen, and how many degrees to the right of -Z

# The height of the bed along the stream: pools with an edge that the water runs over, as in a real forest. Two places that are
# close to each other are a fall. Trunks at Z -2.36 and 1.52 are edges too
BED = [(-6.7, 2.40), (-6.1, 2.40), (-5.35, 2.42), (-5.05, 1.86), (-4.3, 1.80), (-3.7, 1.74), (-3.25, 1.56), (-2.42, 1.52), (-2.30, 0.96),
       (-1.8, 0.92), (-0.95, 0.96), (-0.58, 1.08), (-0.50, 1.07), (-0.34, 0.62), (0.3, 0.58), (1.44, 0.58), (1.62, 0.20), (2.2, 0.15), (3.1, 0.18), (3.55, 0.27), (4.1, 0.10), (4.6, -0.06)]
WIDE = [(-6.6, 0.42), (-5.9, 0.46), (-5.3, 0.34), (-4.7, 0.42), (-3.7, 0.30), (-2.9, 0.44), (-2.4, 0.44), (-1.8, 0.52), (-0.7, 0.34), (0.1, 0.42),
        (0.9, 0.46), (1.5, 0.38), (2.1, 0.52), (3.2, 0.38), (4.5, 0.50)]
LAND = [(-40, 9.0), (-22, 5.6), (-12, 4.1), (-6.8, 3.02), (-5.4, 2.86), (-4.6, 2.42), (-3.0, 2.06), (-2.2, 1.80), (-1.0, 1.36), (0.2, 1.06), (1.2, 0.92), (2.2, 0.60), (4.2, 0.36), (6.0, 0.30),
        (10.0, 0.34), (16.0, 0.8), (40, 2.6)]


def line(points, z):
    return np.interp(z, [p[0] for p in points], [p[1] for p in points])


def bed(z):
    return line(BED, z)


def wide(z):
    return line(WIDE, z)


def middle(z):
    """The X of the stream."""
    return 0.42 * np.sin(0.62 * z + 0.5) + 0.12 * np.sin(1.7 * z + 1.0)


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def waves(x, z):
    return (0.10 * np.sin(x * 0.9 + 1.3 * np.sin(z * 0.5)) * np.cos(z * 0.8 + 0.4) + 0.05 * np.sin(x * 2.3 + z * 1.1) + 0.03 * np.sin(z * 3.7 - x * 2.9)
            + 0.35 * np.sin(x * 0.23 + 0.7) * np.cos(z * 0.19))


def to_sun(x, z):
    """How far a place is along the view to the sun, and how far beside it."""
    a = np.radians(SUN[2])
    return (x - SUN[0]) * np.sin(a) - (z - SUN[1]) * np.cos(a), np.abs((x - SUN[0]) * np.cos(a) + (z - SUN[1]) * np.sin(a))


def land(x, z):
    """The slope without the stream."""
    away = np.abs(x - middle(np.clip(z, -8, 6)))
    # Averages over some places make the steps of LAND soft
    h = sum(line(LAND, z + d) for d in (-0.8, -0.4, 0, 0.4, 0.8)) / 5
    side = np.maximum(away - 2.2, 0)
    near_ = smooth((np.hypot(x - FIRE[0], z - FIRE[1]) - 0.9) / 1.8)
    pond = smooth((np.hypot((x - POND[0]) / 1.5, (z - POND[1])) - 2.2) / 3.0)
    lumps = waves(x, z) * smooth((away - 0.5) / 2.0) * near_ * (0.25 + 0.75 * pond)
    h = h + 0.10 * side ** 1.15 * (0.35 + 0.65 * near_) * (0.3 + 0.7 * pond) + lumps
    # A dip in the slope, through which the evening sun shines. It goes up just enough to hide where the land ends
    far, beside = to_sun(x, z)
    k = smooth((far - 8.5) / 5) * (1 - smooth((beside - 1.0 - 0.09 * far) / (1.5 + 0.12 * far)))
    return h * (1 - k) + np.minimum(h, 0.80 + 0.019 * far + 0.4 * lumps) * k


def ground(x, z):
    x, z = np.asarray(x, float), np.asarray(z, float)
    h = land(x, z)
    off = np.abs(x - middle(z)) - wide(z)
    k = 1 - smooth(off / 0.55)
    k = k * smooth((z - SPRING + 0.45) / 0.45) * (1 - smooth((z - END) / 0.6))
    low = bed(z) - 0.025 + 0.05 * np.clip(off / wide(z) + 1, 0, 1) ** 2
    h = h * (1 - k) + np.minimum(low, h) * k
    # The pond
    d = np.hypot((x - POND[0]) / POND[2], (z - POND[1]) / POND[3])
    edge = d + 0.05 * np.sin(5 * np.arctan2(z - POND[1], x - POND[0]) + 1) + 0.03 * np.sin(9 * np.arctan2(z - POND[1], x - POND[0]))
    k = 1 - smooth((edge - 0.72) / 0.42)
    return h * (1 - k) - 0.62 * k


def grid():
    side = np.linspace(-SIZE / 2, SIZE / 2, POINTS)
    return np.meshgrid(side, side)


def path_way(x, z):
    """How far a place is from the foot path, which comes from the pond, crosses the bridge, and goes past the fire up to the cottage."""
    way = [(-3.6, 12.0), (-3.0, 7.4), (-2.3, 4.6), (-1.2, 2.9), (0.4, BRIDGE), (1.8, 2.4), (2.6, 0.2), (2.9, -3.0), (2.4, -7.0), (0.0, -10.5), (-4.0, -12.0), (-7.2, -12.3)]
    best = np.full(np.shape(x), 1e9)
    for (x0, z0), (x1, z1) in zip(way, way[1:]):
        t = np.clip(((x - x0) * (x1 - x0) + (z - z0) * (z1 - z0)) / ((x1 - x0) ** 2 + (z1 - z0) ** 2), 0, 1)
        best = np.minimum(best, np.hypot(x - x0 - t * (x1 - x0), z - z0 - t * (z1 - z0)))
    return best


def stones():
    """Stones in the stream, as (x, y, z, radius). The water runs around them, so each is a ball."""
    # Two high ones stand on the big log at Z -2.34. All water has to go over the slab between them, or it breaks into drops
    out = []
    # Along the stream, from the middle in shares of its half width, the radius, and how much of that is above the bed
    for z, side, r, up in ((-6.25, -1.45, 0.24, 0.6), (-6.35, 1.45, 0.26, 0.6), (-5.0, -1.25, 0.24, 0.5), (-4.95, 1.3, 0.22, 0.5), (-4.3, 0.75, 0.13, 0.2),
                           (-3.95, -0.45, 0.14, 0.3), (-3.6, 0.55, 0.15, 0.35), (-3.3, -1.05, 0.20, 0.4), (-2.75, 0.9, 0.12, 0.3), (-2.36, -1.30, 0.32, 1.64), (-2.36, 1.30, 0.31, 1.68),
                           (-1.85, -0.35, 0.15, 0.1), (-1.8, 0.45, 0.12, 0.0), (-1.3, 1.05, 0.20, 0.3), (-0.95, -0.95, 0.17, 0.3), (-0.55, 0.85, 0.20, 0.45), (-0.5, -0.90, 0.21, 0.45),
                           (-0.52, 0.02, 0.10, 0.35), (-0.15, 0.35, 0.13, 0.2), (0.25, -0.55, 0.16, 0.35), (0.6, 0.85, 0.17, 0.3), (0.95, -0.95, 0.19, 0.3), (1.42, -1.1, 0.24, 0.7),
                           (1.45, 1.1, 0.25, 0.7), (1.50, 0.30, 0.12, 0.3), (1.95, -0.15, 0.12, 0.1), (2.05, 0.85, 0.18, 0.3), (2.3, -0.9, 0.16, 0.2), (3.25, 0.5, 0.13, 0.4),
                           (3.45, -0.6, 0.15, 0.4), (3.8, 0.95, 0.20, 0.3), (4.2, -0.1, 0.12, 0.35), (4.3, -0.95, 0.24, 0.3), (4.35, 1.0, 0.22, 0.3)):
        out.append((float(middle(z) + side * wide(z)), float(bed(z) + r * up), z, r))
    return out


def near_stream(x, z):
    return abs(x - float(middle(min(max(z, SPRING), END)))) if SPRING - 0.8 < z < END + 0.5 else math.hypot(x, z - (SPRING if z < 0 else END))


def in_pond(x, z, edge=1.15):
    return math.hypot((x - POND[0]) / POND[2], (z - POND[1]) / POND[3]) < edge


def scatter(name, count, far, gap, allowed, near_=0.0):
    """Random places on the land that are not too close to each other."""
    rng, out = random.Random(name), []
    for _ in range(count * 60):
        if len(out) == count:
            break
        r, a = near_ + (far - near_) * math.sqrt(rng.random()), rng.uniform(0, 2 * math.pi)
        x, z = r * math.cos(a), r * math.sin(a) - 2
        if max(abs(x), abs(z)) > SIZE / 2 - 1 or not allowed(x, z):
            continue
        if all((x - p[0]) ** 2 + (z - p[1]) ** 2 > gap * gap for p in out):
            out.append((x, z, rng.random(), rng.random()))
    return out
