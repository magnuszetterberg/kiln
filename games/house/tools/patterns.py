"""The wallpapers. Each takes a place on the wall in meters and gives a color, before it aged."""
import numpy as np

from noise import cells, dice, flat, layers, mix, smooth


def rgb(*v):
    return np.array(v, np.float32)


def ink(color, over, mask):
    """Prints a color where mask is 1."""
    return color + (over - color) * mask[:, None]


def petal(x, y, angle, length, width, ox=0.0, oy=0.0, blunt=0.7):
    """Distance to a leaf that starts at (ox, oy). Below 0 is inside. Angle 0 points up."""
    a = np.radians(angle)
    along = (x - ox) * np.sin(a) + (y - oy) * np.cos(a)
    across = (x - ox) * np.cos(a) - (y - oy) * np.sin(a)
    u = along / length
    half = width * np.sin(np.pi * np.clip(u, 0, 1)) ** blunt
    return np.maximum(np.abs(across) - half, np.maximum(-along, along - length))


def dot(x, y, r, ox=0.0, oy=0.0):
    return np.hypot(x - ox, y - oy) - r


def cell(x, y, w, h, drop=0.5):
    """Splits the wall into cells, with every other column moved down. Gives the place in the cell, and its numbers."""
    i = np.floor(x / w)
    y = y + (i % 2) * h * drop
    j = np.floor(y / h)
    return x - (i + 0.5) * w, y - (j + 0.5) * h, i.astype(np.int32), j.astype(np.int32)


def damask(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w, h = 0.265, 0.44
    ground, print_, light = rgb(0.30, 0.34, 0.24), rgb(0.49, 0.47, 0.31), rgb(0.58, 0.55, 0.37)
    x, y, _, _ = cell(s, t, w, h)
    ax = np.abs(x)
    c = np.broadcast_to(ground, (len(s), 3)).copy()
    # Fine lines in the ground, as in woven cloth
    c *= (1 + 0.05 * np.sign(np.sin(t * 2 * np.pi / 0.008)))[:, None] if px < 0.003 else 1
    frame = np.abs(ax - w / 2 * np.cos(np.pi * y / h) ** 2) - 0.0055
    c = ink(c, print_, aa(frame) * 0.9)
    c = ink(c, print_, aa(np.abs(ax - (w / 2 - 0.024) * np.cos(np.pi * y / h) ** 2) - 0.0018) * 0.8)
    # An artichoke in a halo, with a crown above and scrolls below
    middle = y - 0.010
    halo = np.abs(np.hypot(x / 0.050, middle / 0.076) - 1) * 0.050 - 0.0024
    body = (np.hypot(x / 0.035, middle / 0.058) - 1) * 0.035
    crown = np.minimum(petal(ax, y, 0, 0.052, 0.010, 0, 0.082, 0.45), petal(ax, y, 48, 0.040, 0.008, 0.002, 0.084, 0.45))
    scroll = np.minimum.reduce([np.abs(dot(ax, y, 0.022, 0.050, -0.086)) - 0.0036, dot(ax, y, 0.0085, 0.050, -0.086), np.abs(dot(ax, y, 0.0125, 0.036, 0.118)) - 0.0026, dot(ax, y, 0.0045, 0.036, 0.118)])
    stem = np.minimum(petal(x, y, 180, 0.090, 0.0065, 0, -0.064, 0.45), dot(x, y, 0.009, 0, -0.160))
    c = ink(c, print_, aa(np.minimum.reduce([halo, body, crown, scroll, stem])))
    scales = np.abs(((np.abs(x) / 0.021 + middle / 0.030) % 1) - 0.5)
    c = ink(c, ground * 0.9, aa(np.maximum((0.5 - scales) * 0.017 - 0.0017, body + 0.004)) * 0.75)
    return ink(c, light, aa(np.minimum(dot(x, y, 0.0075, 0, 0.202), dot(ax, y, 0.004, 0.020, 0.196))) * 0.9)


def stripes(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w = 0.176
    x = s - (np.floor(s / w) + 0.5) * w
    ax = np.abs(x)
    dark, red, gold = rgb(0.33, 0.13, 0.13), rgb(0.44, 0.21, 0.19), rgb(0.62, 0.50, 0.32)
    c = np.broadcast_to(dark, (len(s), 3)).copy()
    c = ink(c, red, aa(ax - 0.046))
    c = ink(c, gold, aa(np.abs(ax - 0.053) - 0.0022))
    c = ink(c, gold, aa(np.abs(ax - 0.060) - 0.0010) * 0.8)
    h = 0.21
    y = t - (np.floor(t / h) + 0.5) * h
    r, turn = np.hypot(x, y), np.arctan2(y, x)
    c = ink(c, gold, aa(r - 0.021 * (0.80 + 0.20 * np.cos(8 * turn))) * 0.85)
    c = ink(c, red * 0.85, aa(np.minimum(np.abs(r - 0.0105) - 0.0016, dot(x, y, 0.003))))
    c = ink(c, gold, aa(np.minimum(np.abs(r - 0.029) - 0.0011, (ax * 1.8 + np.abs(np.abs(y) - 0.058) - 0.016) * 0.5)) * 0.8)
    z = s / w - 0.5
    x2 = (z - np.floor(z) - 0.5) * w
    y2 = t / 0.07 - np.floor(t / 0.07) - 0.5
    return ink(c, red * 1.25, aa(np.abs(x2) + np.abs(y2 * 0.07) - 0.009) * 0.8)


def trellis(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w, h = 0.20, 0.27
    ground, line, leaf, bloom = rgb(0.69, 0.60, 0.42), rgb(0.47, 0.42, 0.28), rgb(0.37, 0.41, 0.27), rgb(0.62, 0.35, 0.22)
    x, y, _, _ = cell(s, t, w, h)
    ax, ay = np.abs(x), np.abs(y)
    c = np.broadcast_to(ground, (len(s), 3)).copy()
    lattice = np.abs(ax / w + ay / h - 0.5) * (w * h / np.hypot(w, h))
    c = ink(c, line, aa(lattice - 0.0045))
    c = ink(c, ground * 1.08, aa(lattice - 0.0012))
    c = ink(c, line, aa(np.minimum(dot(ax, y, 0.013, w / 2, 0), dot(x, ay, 0.013, 0, h / 2))))
    leaves = np.minimum.reduce([petal(ax, y, 55, 0.050, 0.010, 0.004, -0.012), petal(ax, y, 125, 0.045, 0.009, 0.004, -0.016), petal(x, y, 180, 0.062, 0.0028, 0, -0.012)])
    c = ink(c, leaf, aa(leaves))
    r, a = np.hypot(x, y - 0.012), np.arctan2(y - 0.012, x)
    c = ink(c, bloom, aa(r - 0.024 * (0.72 + 0.28 * np.cos(6 * a))))
    return ink(c, rgb(0.77, 0.64, 0.36), aa(r - 0.007))


def roses(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w, h = 0.33, 0.42
    c = np.broadcast_to(rgb(0.80, 0.74, 0.62), (len(s), 3)).copy()
    dx, dy = (s / 0.022) % 1 - 0.5, (t / 0.022) % 1 - 0.5
    c = ink(c, rgb(0.70, 0.62, 0.50), aa(np.hypot(dx, dy) * 0.022 - 0.0022) * 0.5)
    x, y, i, j = cell(s, t, w, h)
    stem = np.abs(x - 0.050 * np.sin(2 * np.pi * y / h + 0.6)) - 0.0024
    c = ink(c, rgb(0.42, 0.46, 0.32), aa(stem) * 0.9)
    green, deep = rgb(0.45, 0.50, 0.36), rgb(0.33, 0.39, 0.28)
    for ox, oy, angle, size in ((0.03, 0.005, 60, 1), (0.03, 0.01, 105, 0.9), (0.0, -0.02, -70, 1), (0.0, -0.02, -115, 0.8), (-0.03, 0.12, -40, 0.8), (0.045, -0.13, 70, 0.8), (-0.02, 0.17, 30, 0.6), (-0.045, 0.10, -100, 0.7)):
        c = ink(c, green, aa(petal(x, y, angle, 0.085 * size, 0.018 * size, ox, oy)))
        c = ink(c, deep, aa(petal(x, y, angle, 0.080 * size, 0.0018, ox, oy)) * 0.8)
    for ox, oy, size, turn in ((0.018, 0.018, 0.058, 0.0), (-0.052, -0.115, 0.034, 2.0), (0.058, 0.135, 0.026, 4.0)):
        r, a = np.hypot(x - ox, y - oy) / size, np.arctan2(y - oy, x - ox) + turn
        edge = 1 + 0.07 * np.cos(5 * a) + 0.03 * np.cos(9 * a)
        whorl = np.sin(r * 11 - a * 2 + 1.2 * np.sin(a * 3 + r * 4))
        tone = mix(rgb(0.72, 0.42, 0.40), rgb(0.86, 0.64, 0.58), (0.5 + 0.5 * whorl)[:, None])
        tone = mix(tone, rgb(0.56, 0.26, 0.27), (smooth(0.45, 0.05, r) * 0.7)[:, None])
        c = c + (tone - c) * aa((r - edge) * size)[:, None]
    return c


def sprigs(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w, h = 0.105, 0.15
    c = np.broadcast_to(rgb(0.50, 0.56, 0.59), (len(s), 3)).copy()
    x, y, i, j = cell(s, t, w, h)
    c = ink(c, rgb(0.43, 0.49, 0.53), aa(np.abs(np.abs(x) - w / 2) - 0.0011))
    pale, warm = rgb(0.72, 0.74, 0.70), rgb(0.66, 0.55, 0.44)
    flip = np.where(dice(i, j, 3) < 0.5, -1, 1) * x
    twig = np.minimum.reduce([np.abs(flip - 0.010 * np.sin(y * 40)) + np.maximum(np.abs(y + 0.005) - 0.030, 0) - 0.0014, petal(flip, y, 50, 0.026, 0.0052, 0.004, -0.022), petal(flip, y, -50, 0.026, 0.0052, -0.002, -0.010), petal(flip, y, 42, 0.022, 0.0045, 0.006, 0.002)])
    c = ink(c, pale, aa(twig))
    return ink(c, warm, aa(np.minimum.reduce([dot(flip, y, 0.0065, 0.009, 0.030), dot(flip, y, 0.0045, -0.007, 0.022), dot(flip, y, 0.0045, 0.020, 0.020)])))


def nursery(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w, h = 0.30, 0.34
    c = np.broadcast_to(rgb(0.60, 0.69, 0.71), (len(s), 3)).copy()
    x, y, i, j = cell(s, t, w, h)
    cream, red, navy, sand = rgb(0.84, 0.80, 0.68), rgb(0.66, 0.33, 0.27), rgb(0.27, 0.34, 0.43), rgb(0.78, 0.68, 0.45)
    boat = (i + j) % 2 == 0
    bx = np.where((i % 4) < 2, x, -x)
    hull = np.maximum.reduce([np.abs(bx) - 0.052 - (y + 0.045) * 0.55, y + 0.022, -(y + 0.052)])
    mast = np.maximum(np.abs(bx + 0.004) - 0.0022, np.abs(y - 0.028) - 0.052)
    sail = np.maximum.reduce([-(bx - 0.004), -(y + 0.012), (bx - 0.004) * 0.075 / 0.050 + (y + 0.012) - 0.078])
    jib = np.maximum.reduce([bx + 0.010, -(y + 0.008), -(bx + 0.010) * 0.055 / 0.036 + (y + 0.008) - 0.055])
    flag = np.maximum.reduce([-(bx + 0.004), bx - 0.020, np.abs(y - 0.075) - 0.0065])
    wave = np.maximum(np.abs(y + 0.060 + 0.005 * np.sin(x * 85)) - 0.0022, np.abs(x) - 0.080)
    for shape, color in ((sail, cream), (jib, red), (mast, navy), (hull, navy), (flag, red), (wave, cream)):
        c = ink(c, color, aa(np.where(boat, shape, 1)))
    c = ink(c, cream, aa(np.where(boat, np.maximum(np.abs(y + 0.029) - 0.0018, hull), 1)))
    r, a = np.hypot(x, y), np.arctan2(x, y)
    fold = np.abs((a / (2 * np.pi / 5) + 0.5) % 1 - 0.5) * 2 * np.pi / 5
    star = r * np.cos(fold) + r * np.sin(fold) * 1.9 - 0.030
    moon = np.maximum(dot(x, y, 0.036), -dot(x, y, 0.032, 0.016, 0.006))
    c = ink(c, sand, aa(np.where(~boat & (j % 3 != 0), star, 1)))
    c = ink(c, cream, aa(np.where(~boat & (j % 3 == 0), moon, 1)))
    for ox, oy in ((0.10, 0.10), (-0.11, 0.05), (0.09, -0.12), (-0.08, -0.13)):
        c = ink(c, cream, aa(dot(x, y, 0.0045, ox, oy)) * 0.8)
    return c


def gingham(s, t, px):
    aa = lambda d: np.clip(0.5 - d / px, 0, 1)
    w = 0.064
    c = np.broadcast_to(rgb(0.80, 0.77, 0.65), (len(s), 3)).copy()
    green = rgb(0.52, 0.60, 0.46)
    for v in (s, t):
        d = np.abs((v / w) % 1 - 0.5) * w - w / 4
        c = ink(c, green, aa(d) * 0.42)
    x, y, i, j = cell(s, t, 0.256, 0.256)
    c = ink(c, rgb(0.35, 0.42, 0.28), aa(np.minimum(np.abs(np.abs(x) - 0.012 - (0.02 - y) * 0.25) + np.maximum(np.abs(y - 0.012) - 0.018, 0) - 0.0014, petal(x, y, 70, 0.034, 0.007, 0, 0.030))))
    c = ink(c, rgb(0.63, 0.22, 0.18), aa(dot(np.abs(x), y, 0.0135, 0.019, -0.014)))
    return ink(c, rgb(0.82, 0.52, 0.44), aa(dot(np.abs(x) - 0.019, y, 0.003, -0.004 * np.sign(1), -0.009)) * 0.8)


PAPERS = dict(living=damask, dining=stripes, hall=trellis, landing=trellis, main=roses, small=sprigs, child=nursery, kitchen=gingham)
