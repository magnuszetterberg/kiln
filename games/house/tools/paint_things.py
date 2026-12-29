"""How the grounds, cloth, papers, and small things look. Painters work like those in tools/paint.py."""
import numpy as np

from noise import cells, cloud, dice, flat, layers, mix, smooth
from paint import Surface, dust, gray, mould, solid_seed, water_marks
from patterns import rgb


def stripe(d, half, px):
    """1 within half of a line at d = 0, with an edge as wide as a pixel."""
    return np.clip(0.5 - (np.abs(d) - half) / px, 0, 1)


def bark(at):
    p = at.p
    furrow = np.abs(cloud(p * rgb(1, 1, 0.22), 17, 3, 800))
    plates = smooth(0.02, 0.30, furrow)
    s = Surface(len(p), rgb(0.15, 0.125, 0.105), 0.95)
    s.c = mix(rgb(0.085, 0.07, 0.06), rgb(0.27, 0.245, 0.215), (plates * (0.75 + 0.35 * cloud(p, 6, 3, 801)))[:, None]).astype(np.float32)
    s.h = (0.0060 * plates + 0.0012 * cloud(p, 70, 2, 802)).astype(np.float32)
    lichen = smooth(0.15, 0.45, cloud(p, 4.5, 4, 803) + 0.22 * at.n[:, 1])
    s.put(lichen * 0.55, mix(rgb(0.33, 0.36, 0.28), rgb(0.21, 0.25, 0.13), smooth(-0.3, 0.3, cloud(p, 9, 2, 804))[:, None]), 0.98, thick=0.0006)
    s.tint(smooth(0.7, 0.0, p[:, 2]) * 0.4, (0.55, 0.60, 0.42))
    return s.done()


def grass(at):
    z = at.p[:, 2]
    seed, other = solid_seed(at), solid_seed(at, 1)
    dry = mix(rgb(0.33, 0.27, 0.15), rgb(0.60, 0.52, 0.33), seed[:, None])
    c = mix(dry, rgb(0.23, 0.25, 0.11), (smooth(0.70, 0.95, other) * 0.8)[:, None])
    s = Surface(len(z), (0, 0, 0), 0.82)
    s.c = (c * (0.42 + 0.62 * smooth(0.0, 0.30, z))[:, None] * (0.93 + 0.14 * flat(z * 60, seed * 90, 810))[:, None]).astype(np.float32)
    s.tint(smooth(0.35, 0.75, z) * 0.35, (1.12, 1.02, 0.85))
    return s.done()


def leaf(at):
    q, half = at.local()
    u, v = q[:, 1] / np.maximum(half[:, 1], 1e-4), q[:, 0] / np.maximum(half[:, 0], 1e-4)
    seed, other = solid_seed(at), solid_seed(at, 1)
    r, a = np.hypot(u, v), np.arctan2(u, v)
    oak = 0.70 + 0.17 * np.cos(7 * a) + 0.10 * np.cos(a)
    oval = 0.92 / np.hypot(np.cos(a), 1.65 * np.sin(a))
    rim = np.where(other > 0.45, oak, oval) - 0.05 * np.abs(np.sin(26 * a)) - r
    rim = np.maximum(rim, np.where((v < 0) & (np.abs(u) < 0.045), 1.0 - np.abs(v), -1))
    s = Surface(len(u), (0, 0, 0), 0.72)
    base = mix(mix(rgb(0.16, 0.085, 0.045), rgb(0.42, 0.22, 0.08), seed[:, None]), rgb(0.47, 0.35, 0.14), (smooth(0.7, 0.9, other))[:, None])
    s.c = (base * (0.85 + 0.35 * cloud(at.p, 60, 3, 820))[:, None]).astype(np.float32)
    vein = np.maximum(smooth(0.045, 0.015, np.abs(u)), smooth(0.10, 0.02, np.abs(((v - np.abs(u) * 0.7) * 3.2 + 8) % 1 - 0.5)) * 0.7)
    s.put(vein * 0.45, base * 1.5, 0.7, thick=0.0004)
    s.put(smooth(0.25, 0.5, cloud(at.p, 45, 2, 821)) * 0.7, rgb(0.08, 0.05, 0.035), 0.9)
    s.put(smooth(0.10, 0.0, rim) * 0.5, rgb(0.11, 0.07, 0.04), 0.9)
    return (*s.done(), smooth(-0.02, 0.02, rim))


def weave(s, a, b, size, deep):
    """Threads over and under each other."""
    s.h += (deep * np.sin(a * 2 * np.pi / size) * np.sin(b * 2 * np.pi / size)).astype(np.float32)


def curtain(at):
    x, y, z = at.p.T
    low = z.min()
    s = Surface(len(x), rgb(0.43, 0.385, 0.30), 0.93)
    # Small flowers in rows, nearly faded
    i, j = np.floor(x / 0.075), np.floor(z / 0.09)
    u, v = (x / 0.075) % 1 - 0.5, ((z / 0.09 + 0.5 * (i % 2)) % 1) - 0.5
    r, a = np.hypot(u * 0.075, v * 0.09), np.arctan2(v, u)
    s.put(smooth(0.001, -0.001, r - 0.011 * (0.7 + 0.3 * np.cos(5 * a))) * 0.40, rgb(0.42, 0.27, 0.24))
    s.put(smooth(0.001, -0.001, np.abs(r - 0.0165) - 0.0012) * 0.25, rgb(0.32, 0.34, 0.24))
    s.c = (s.c * (0.88 + 0.22 * layers(x * 9, z * 1.2, 4, 830))[:, None]).astype(np.float32)
    damp = smooth(low + 0.75, low, z + 0.35 * layers(x * 5, z * 2, 3, 831))
    water_marks(s, damp * 0.95, at.p, 1.1)
    mould(s, damp * 0.5, at.p)
    s.tint(smooth(-0.10, 0.0, z) * 0.6, (0.45, 0.40, 0.33))
    weave(s, x, z, 0.0032, 0.00012)
    # Moths, sun, and its own weight tore it
    torn = 0.62 * layers(x * 7 + 3, z * 2.6, 4, 832) + 0.45 * smooth(low + 0.42, low - 0.02, z) + 0.10 * flat(x * 90, z * 12, 833)
    moth, _, chance = cells(x * 16, z * 16, 834)
    torn = np.maximum(torn, np.where(chance > 0.985, 0.36 + moth, 0))
    s.put(smooth(0.36, 0.46, torn) * 0.4, rgb(0.33, 0.28, 0.20), 0.98)
    return (*s.done(), smooth(0.475, 0.455, torn))


def web(at):
    x, y, z = at.p.T
    a, b = 0.46, 0.50
    v = np.clip(-z / b, 0, 1)
    u = x / np.maximum(x + y, 1e-4)
    # Around the hub: threads outward, and a spiral that sags between them
    hx, hy = (u - 0.46) * 0.72 * (1 - 0.45 * v), (v - 0.42) * 0.52
    r, t = np.hypot(hx, hy), np.arctan2(hy, hx) / (2 * np.pi) * 19
    t = t + 0.18 * np.sin(t * 1.7)
    part = (t % 1) - 0.5
    spoke = stripe((0.5 - np.abs(part)) * 2 * np.pi * r / 19, 0.0009, at.px)
    ring = (r * (1 + 0.16 * (part * 2) ** 2) + 0.004 * flat(np.floor(t) * 5.1, r * 9, 840)) / 0.017
    spiral = stripe((ring % 1 - 0.5) * 0.017, 0.0006, at.px) * (r > 0.016)
    lost = smooth(0.12, 0.30, layers(u * 4 + 9, v * 4, 3, 841))
    line = np.maximum(spoke * (1 - 0.55 * lost), spiral * (1 - lost) * 0.8)
    # Old webs hang together in dusty sheets, and close to the corner most of all
    veil = smooth(-0.1, 0.8, layers(u * 9, v * 5, 4, 842) + 0.75 * smooth(0.35, 0.0, v)) * 0.55
    rag = np.abs(flat(u * 14 + v * 5, v * 7, 843))
    veil = np.maximum(veil, smooth(0.06, 0.0, rag) * 0.55)
    side = np.minimum.reduce([u, 1 - u, (1 - v) * 0.8 + 0.02])
    s = Surface(len(x), rgb(0.74, 0.73, 0.69), 0.98)
    return (*s.done(), np.clip(np.maximum(line * 0.95, veil), 0, 0.95) * smooth(0.0, 0.03, side))


def rug(at):
    x, y, z = at.p.T
    w, d = {"rug_living": (2.70, 1.85), "rug_runner": (2.50, 0.78), "rug_main": (1.70, 1.10)}[at.piece]
    red, navy, gold, cream = rgb(0.29, 0.075, 0.06), rgb(0.075, 0.09, 0.15), rgb(0.46, 0.31, 0.13), rgb(0.55, 0.47, 0.34)
    if at.piece == "rug_main":
        red, navy = rgb(0.13, 0.19, 0.17), rgb(0.27, 0.10, 0.09)
    k = 0.012  # a knot: everything is drawn in steps of it, as on a loom
    gx, gy = (np.floor(np.abs(x) / k) + 0.5) * k, (np.floor(np.abs(y) / k) + 0.5) * k
    rim = np.minimum(w / 2 - gx, d / 2 - gy)
    s = Surface(len(x), (0, 0, 0), 0.97)
    border = min(0.24, d * 0.20)
    c = np.broadcast_to(red, (len(x), 3)).copy()
    # Field: diamonds with hooks, one inside the other, along the middle
    size = (d / 2 - border) * 1.05
    m = (gx + size) % (2 * size) - size
    diamond = np.abs(m) / size + gy / size
    ring = np.floor(diamond * 6)
    c[(ring == 5)] = gold
    c[(ring == 4) | (ring == 3)] = navy
    c[(ring == 2)] = cream
    c[(ring == 1)] = red
    c[(ring == 0)] = gold
    hook = (np.abs(np.abs(m) - gy) < k * 1.1) & (diamond > 1.05) & (diamond < 1.6)
    c[hook] = gold
    dots = ((np.floor(gx / k) % 6 == 2) & (np.floor(gy / k) % 6 == 2) & (diamond > 1.15))
    c[dots] = cream
    # Border: a band of stars between two lines
    edge = rim < border
    c[edge] = navy
    along = np.where(w / 2 - gx < d / 2 - gy, gy, gx)
    cell = border * 0.62
    sa, sb = np.abs((along % cell) - cell / 2), np.abs(rim - border * 0.52)
    star = (sa + sb < cell * 0.40) | ((np.maximum(sa, sb) < cell * 0.26))
    c[edge & star] = red
    c[edge & (sa + sb < cell * 0.16)] = cream
    for line, color in ((0.10, gold), (0.93, gold), (0.99, cream)):
        c[edge & (np.abs(rim - border * line) < k * 0.75)] = color
    c = c * (0.86 + 0.28 * dice(np.floor(x / k).astype(np.int32), np.floor(y / k).astype(np.int32), 85))[:, None]
    faded = mix(c, gray(c @ rgb(0.35, 0.50, 0.15)) * rgb(1.12, 1.0, 0.82) * 0.9 + 0.03, 0.50)
    s.c = (faded * (0.80 + 0.30 * layers(x * 1.4, y * 1.4, 4, 850))[:, None]).astype(np.float32)
    s.h = (0.0007 * np.sin(x * 2 * np.pi / 0.006) * np.sin(y * 2 * np.pi / 0.006) + 0.0005 * flat(x * 60, y * 60, 851)).astype(np.float32)
    # Where people walked, the threads show, and the worst places have holes
    worn = 0.60 * layers(x * 2.2 + 5, y * 2.2, 5, 852) + 0.32 * np.exp(-((y / (d * 0.30)) ** 2)) + 0.25 * smooth(0.06, 0.0, rim)
    s.put(smooth(0.10, 0.60, worn) * 0.68, rgb(0.34, 0.28, 0.20), 0.98, thick=-0.0012)
    s.c *= (1 - 0.18 * smooth(0.3, 0.6, worn) * (np.sin(x * 2 * np.pi / 0.004) > 0.2))[:, None]
    water_marks(s, smooth(0.0, 0.9, layers(x * 1.1 - 3, y * 1.1, 4, 853)) * 0.75, at.p, 0.8)
    s.tint(smooth(-0.5, 0.6, layers(x * 1.7 + 11, y * 1.7, 5, 857)) * 0.5, (0.62, 0.56, 0.48))
    dust(s, at, 0.55)
    # Fringe at the two ends
    out = np.abs(x) - (w / 2 - 0.045)
    threads = (np.abs(((y + 0.006 * flat(y * 30, x * 20, 854)) / 0.012) % 1 - 0.5) < 0.30) & (flat(y * 45, 3.0, 855) > -0.35)
    s.put((out > 0) * 1.0, cream * 0.72, 0.97)
    gone = smooth(0.84, 0.88, worn + 0.05 * flat(x * 90, y * 90, 856))
    return (*s.done(), np.where(out > 0, threads, 1.0) * (1 - gone))


def print_(at):
    """Newspapers and letters. Their own axes tell what is up on a page."""
    q, half = at.local()
    v, u, hv, hu = q[:, 0], q[:, 1], half[:, 0], half[:, 1]
    seed = solid_seed(at)
    s = Surface(len(u), rgb(0.60, 0.51, 0.35), 0.90)
    letter = hv < 0.13
    ink = np.zeros(len(u), np.float32)
    top = hv - v
    # Columns of text, a title, and a picture
    column = 0.052
    c = np.floor((u + hu) / column)
    inside = np.abs((u + hu) % column - column / 2) < column * 0.44
    line = np.floor(top / 0.0036)
    words = flat((u + hu) * 230, line * 7.7 + seed * 90, 860) + 0.35 * flat((u + hu) * 900, line * 3.1, 861)
    text = inside & (np.abs((top / 0.0036) % 1 - 0.5) < 0.27) & (words > -0.28) & (np.abs(u) < hu - 0.016) & (top > 0.088) & (top < 2 * hv - 0.02)
    ink = np.where(text & ~letter, 0.72, ink)
    title = (np.abs(top - 0.036) < 0.0125) & (np.abs(u) < hu - 0.03) & (flat(u * 85 + seed * 50, np.floor(top / 0.006) * 0.9, 862) > -0.12)
    ink = np.where(title & ~letter, 0.90, ink)
    rules = (np.abs(np.abs(top - 0.063) - 0.004) < 0.0007) & (np.abs(u) < hu - 0.016)
    ink = np.where(rules & ~letter, 0.75, ink)
    where = np.where(seed > 0.5, 0.16, 0.24)
    photo = (np.abs(u + 0.02 - 0.05 * seed) < 0.056) & (np.abs(top - where) < 0.042) & ~letter
    ink = np.where(photo, 0.45 + 0.35 * layers(u * 34 + seed * 70, top * 34, 3, 863), ink)
    # A hand wrote the letters
    row = np.floor(top / 0.0105)
    pen = top - (row + 0.55) * 0.0105 + 0.0022 * flat(u * 210, row * 5 + seed * 40, 864) + 0.0011 * np.sin(u * 900 + 3 * flat(u * 50, row, 865))
    script = (np.abs(pen) < 0.00042) & (flat(u * 62, row * 9, 866) > -0.34) & (np.abs(u) < hu - 0.012) & (top > 0.03) & (top < 2 * hv - 0.03)
    ink = np.where(letter & script, 0.75, ink)
    s.c = (s.c * (0.92 + 0.14 * seed)[:, None]).astype(np.float32)
    s.put(ink * 0.92, np.where(letter[:, None], rgb(0.10, 0.10, 0.17), rgb(0.075, 0.065, 0.055)), 0.88)
    edge = np.minimum(hu - np.abs(u), hv - np.abs(v))
    s.tint(np.exp(-np.maximum(edge, 0) / 0.022) * 0.55, (0.62, 0.48, 0.32))
    water_marks(s, smooth(-0.05, 0.75, cloud(at.p, 4.5, 4, 867)) * 0.85, at.p, 1.0)
    fold = np.minimum(np.abs(v), np.abs(u) + 0.3 * letter)
    s.tint(smooth(0.0022, 0.0, fold) * 0.35, (0.55, 0.48, 0.38))
    s.h = (0.0004 * cloud(at.p, 38, 3, 868)).astype(np.float32)
    dust(s, at, 0.25)
    return s.done()


def china(at):
    r = np.hypot(*at.local()[0][:, :2].T)
    s = Surface(len(at.p), rgb(0.70, 0.67, 0.59), 0.16)
    h = at.local()[1][:, 0]
    band = stripe(r - h * 0.90, 0.0016, at.px)
    s.put(band * 0.85, rgb(0.13, 0.19, 0.34))
    s.put(stripe(r - h * 0.84, 0.0006, at.px) * 0.7, rgb(0.13, 0.19, 0.34))
    x, y, _ = at.p.T
    border, _, _ = cells(x * 42 + 0.3 * flat(x * 90, y * 90, 870), y * 42, 871)
    s.put(smooth(0.035, 0.01, border) * smooth(0.05, 0.4, cloud(at.p, 9, 2, 872)) * 0.45, rgb(0.33, 0.25, 0.17), 0.5)
    crust = smooth(0.12, 0.42, cloud(at.p, 24, 4, 873) + 0.25 * smooth(0.6, 0.2, r / np.maximum(h, 0.01)))
    s.put(crust * (at.n[:, 2] > 0.3) * 0.75, rgb(0.17, 0.12, 0.075), 0.9, thick=0.0006)
    dust(s, at, 0.72)
    return s.done()


def kettle(at):
    s = Surface(len(at.p), rgb(0.085, 0.13, 0.20), 0.20)
    s.put(smooth(0.35, 0.45, cloud(at.p, 130, 2, 880)) * 0.8, rgb(0.42, 0.46, 0.50))  # speckled enamel
    chip = smooth(0.30, 0.34, 0.75 * cloud(at.p, 17, 4, 881))
    s.put(smooth(0.22, 0.32, 0.75 * cloud(at.p, 17, 4, 881)) * 0.6, rgb(0.30, 0.13, 0.06), 0.8)
    s.put(chip, mix(rgb(0.10, 0.06, 0.045), rgb(0.33, 0.15, 0.07), smooth(-0.3, 0.3, cloud(at.p, 60, 2, 882))[:, None]), 0.9, 0.2, -0.0006)
    s.tint(smooth(0.05, 0.0, at.p[:, 2]) * 0.8, (0.25, 0.22, 0.20))
    dust(s, at, 0.6)
    return s.done()


def wax(at):
    s = Surface(len(at.p), rgb(0.66, 0.59, 0.43), 0.45)
    s.c = (s.c * (0.93 + 0.12 * cloud(at.p, 60, 3, 885))[:, None]).astype(np.float32)
    dust(s, at, 0.5)
    return s.done()


def face(at):
    x, z = at.p[:, 0], at.p[:, 2] - 0.165
    r, a = np.hypot(x, z), np.arctan2(x, z) / (2 * np.pi)
    s = Surface(len(x), rgb(0.68, 0.62, 0.47), 0.35)
    ink = rgb(0.06, 0.05, 0.045)
    s.put(stripe(r - 0.074, 0.0006, at.px), ink)
    s.put(stripe(r - 0.069, 0.0004, at.px), ink)
    minute = np.abs((a * 60 + 0.5) % 1 - 0.5) / 60 * 2 * np.pi * r
    s.put(stripe(minute, 0.0005, at.px) * (r > 0.069) * (r < 0.074), ink)
    hour = (a * 12 + 0.5) % 1 - 0.5
    across, n = hour / 12 * 2 * np.pi * r, (np.round(a * 12).astype(int)) % 12
    bars = np.array([3, 1, 2, 3, 3, 2, 3, 4, 4, 3, 2, 3])[n]  # strokes of the Roman number
    near = np.abs(across) < bars * 0.0022
    stroke = np.abs((across / 0.0044 + bars / 2) % 1 - 0.5) * 0.0044
    s.put(stripe(stroke, 0.0009, at.px) * near * (r > 0.050) * (r < 0.064), ink)
    water_marks(s, smooth(-0.2, 0.7, layers(x * 16, z * 16, 4, 890)) * 0.8, at.p * 4, 0.9)
    return s.done()


def cover(at):
    seed = solid_seed(at)
    group = dice(np.round(at.mesh.middle[at.solid][:, 0] * 3 + at.p[:, 2] * 0).astype(np.int32), np.floor(at.mesh.middle[at.solid][:, 2] / 0.031).astype(np.int32), 91)
    shades = np.array([rgb(0.20, 0.055, 0.045), rgb(0.07, 0.10, 0.075), rgb(0.08, 0.08, 0.13), rgb(0.21, 0.13, 0.065), rgb(0.12, 0.10, 0.09)], np.float32)
    s = Surface(len(seed), (0, 0, 0), 0.72)
    s.c = shades[np.minimum((group * 5).astype(int), 4)].copy()
    q, half = at.local()
    e = np.minimum(half[:, 0] - np.abs(q[:, 0]), half[:, 1] - np.abs(q[:, 1]))
    s.put(stripe(e - 0.011, 0.0008, at.px) * 0.6, rgb(0.44, 0.33, 0.13), 0.4, 0.6)
    s.put(smooth(0.005, 0.0, e + 0.003 * cloud(at.p, 90, 2, 892)) * 0.7, rgb(0.42, 0.33, 0.23), 0.9)
    s.h = (0.00012 * flat(q[:, 0] * 900, q[:, 1] * 900, 893)).astype(np.float32)
    dust(s, at, 0.8)
    return s.done()


def pages(at):
    q, half = at.local()
    s = Surface(len(q), rgb(0.60, 0.51, 0.35), 0.93)
    leafs = flat(at.p[:, 2] * 1900, (q[:, 0] + q[:, 1]) * 4, 894)
    s.c = (s.c * (0.88 + 0.22 * leafs)[:, None]).astype(np.float32)
    s.h = (0.0002 * leafs).astype(np.float32)
    s.tint(smooth(0.0, 0.5, cloud(at.p, 14, 3, 895)) * 0.5, (0.62, 0.50, 0.36))
    return s.done()


def clay(at):
    s = Surface(len(at.p), rgb(0.36, 0.18, 0.105), 0.92)
    s.c = (s.c * (0.86 + 0.28 * cloud(at.p, 22, 4, 896))[:, None]).astype(np.float32)
    s.put(smooth(0.1, 0.5, cloud(at.p, 12, 4, 897)) * 0.45, rgb(0.55, 0.50, 0.42), 0.97)
    soil = (np.hypot(at.p[:, 0], at.p[:, 1]) < 0.0765) & (np.abs(at.p[:, 2] - 0.118) < 0.002)
    s.put(soil * 1.0, rgb(0.10, 0.08, 0.06) * (0.8 + 0.5 * cloud(at.p, 90, 3, 898))[:, None], 0.98)
    s.h += (soil * 0.003 * cloud(at.p, 70, 3, 899)).astype(np.float32)
    return s.done()


def sepia(tone):
    return mix(rgb(0.09, 0.065, 0.045), rgb(0.62, 0.53, 0.38), np.clip(tone, 0, 1)[:, None])


def person(tone, u, v, x, base, tall, coat, long=False, hat=False, blank=False):
    """A figure in an old photograph: place, height, and how light the clothes are."""
    k = tall
    def lay(d, shade, soft=0.010):
        nonlocal tone
        a = smooth(soft, -soft, d)
        tone = tone * (1 - a) + shade * a
    y = v - base
    wide = 0.115 * k * (1 + (0.9 * smooth(0.55 * k, 0.0, y) if long else 0.0))
    body = np.maximum(np.abs(u - x) - wide * smooth(-0.1, 0.18, (0.80 * k - y) / k + 0.02), np.maximum(-y, y - 0.80 * k))
    lay(body, coat + 0.05 * layers(u * 20, v * 9, 3, 905))
    lay(np.hypot((u - x) / 0.026, (y - 0.80 * k) / 0.05) * 0.03 - 0.03, 0.66)
    head = 0.80 * k + 0.095
    lay((np.hypot((u - x) / 0.062, (y - head - 0.014) / 0.080) - 1) * 0.05, 0.10, 0.006)
    lay((np.hypot((u - x) / 0.048, (y - head + 0.010) / 0.064) - 1) * 0.05, 0.70, 0.006)
    if hat:
        lay(np.maximum(np.abs(u - x) - 0.095, np.abs(y - head - 0.05) - 0.008), 0.07, 0.004)
        lay(np.maximum(np.abs(u - x) - 0.055, np.abs(y - head - 0.10) - 0.045), 0.08, 0.004)
    if not blank:
        for side in (-0.019, 0.019):
            lay((np.hypot((u - x - side) / 0.010, (y - head - 0.004) / 0.007) - 1) * 0.01, 0.14, 0.003)
        lay((np.hypot((u - x) / 0.016, (y - head + 0.040) / 0.0035) - 1) * 0.005, 0.32, 0.002)
    return tone


def art(at):
    x, y, z = at.p.T
    if at.piece == "drawings":
        return drawing(at)
    w, h = {"picture_field": (0.62, 0.46), "picture_pair": (0.36, 0.46), "picture_small": (0.24, 0.30)}[at.piece]
    u, v = x / h, (z - h / 2) / h
    if at.piece == "picture_field":
        # Dusk over the fields, with the house when it was new
        sky = mix(rgb(0.50, 0.38, 0.22), rgb(0.17, 0.20, 0.22), smooth(-0.05, 0.42, v + 0.05 * layers(u * 3, v * 7, 4, 900))[:, None])
        s = Surface(len(x), (0, 0, 0), 0.55)
        s.c = sky.astype(np.float32)
        s.put(smooth(0.1, 0.5, layers(u * 2.5, v * 9 + 4, 4, 901)) * 0.55 * smooth(0.0, 0.2, v), rgb(0.42, 0.33, 0.26))
        hill = v - (-0.02 + 0.05 * np.sin(u * 3 + 1) + 0.012 * flat(u * 30, 1.0, 902))
        s.put(smooth(0.006, -0.006, hill), rgb(0.11, 0.13, 0.085))
        field = v - (-0.10 + 0.03 * np.sin(u * 2.2 - 0.8))
        s.put(smooth(0.006, -0.006, field), mix(rgb(0.29, 0.22, 0.09), rgb(0.17, 0.16, 0.06), smooth(-0.3, 0.3, flat(u * 5, v * 45, 903))[:, None]))
        cx, cy = u - 0.16, v + 0.04
        s.put(smooth(0.004, -0.004, np.maximum(np.abs(cx) - 0.085, np.abs(cy) - 0.062)), rgb(0.55, 0.51, 0.42))
        s.put(smooth(0.004, -0.004, np.maximum(cy - 0.125 + np.abs(cx) * 0.62, 0.060 - cy)), rgb(0.13, 0.085, 0.07))
        for wx in (-0.05, 0.0, 0.05):
            for wy in (-0.028, 0.026):
                s.put(smooth(0.003, -0.003, np.maximum(np.abs(cx - wx) - 0.010, np.abs(cy - wy) - 0.014)), rgb(0.50, 0.32, 0.10) if (wx, wy) == (0.05, 0.026) else rgb(0.07, 0.07, 0.08))
        trunk = np.abs(u + 0.36 + 0.02 * np.sin(v * 9)) - 0.014 * (1.4 - v)
        s.put(smooth(0.003, -0.003, np.maximum(trunk, np.maximum(v - 0.2, -0.24 - v))), rgb(0.06, 0.05, 0.04))
        s.put(smooth(0.45, 0.6, layers(u * 11, v * 11, 4, 904) + 1.05 * np.exp(-(((u + 0.36) / 0.17) ** 2 + ((v - 0.20) / 0.13) ** 2))), rgb(0.10, 0.095, 0.05))
        s.h = (0.00015 * layers(u * 40, v * 40, 3, 906)).astype(np.float32)
        border, _, _ = cells(u * 26, v * 26, 907)
        s.put(smooth(0.05, 0.015, border) * 0.5, rgb(0.07, 0.055, 0.04), 0.6, thick=-0.00006)
    else:
        s = Surface(len(x), (0, 0, 0), 0.42)
        tone = 0.44 + 0.13 * layers(u * 2, v * 2, 3, 908) + 0.20 * smooth(0.6, 0.0, np.hypot(u, v - 0.1)) - 0.18 * smooth(-0.30, -0.36, v)
        if at.piece == "picture_pair":
            tone = person(tone, u, v, -0.105, -0.43, 0.76, 0.10, hat=False)
            tone = person(tone, u, v, 0.115, -0.43, 0.68, 0.80, long=True)
            veil = smooth(0.02, -0.02, np.maximum(np.abs(u - 0.115) - 0.085 - 0.10 * smooth(0.25, -0.35, v), np.abs(v + 0.02) - 0.27)) * (np.hypot((u - 0.115) / 0.06, (v - 0.20) / 0.075) > 1)
            tone = tone + veil * 0.16
            # Someone scratched out her face
            scratch = np.minimum.reduce([np.abs(flat(u * 9 + 40 * k, v * 9, 909 + k)) for k in range(3)])
            gone = smooth(0.05, 0.0, scratch) * np.exp(-(((u - 0.115) / 0.07) ** 2 + ((v - 0.185) / 0.08) ** 2))
            tone = tone + gone * 0.9
        else:
            tone = person(tone, u, v + 0.10, 0.0, -0.95, 1.45, 0.70, long=True)
        s.c = sepia(tone).astype(np.float32)
        frame = np.minimum(w / h / 2 - np.abs(u), 0.5 - np.abs(v)) - 0.115
        s.put(smooth(0.002, -0.002, frame), rgb(0.50, 0.43, 0.31), 0.9)
        s.put(stripe(frame, 0.004, 0.003) * 0.7, rgb(0.22, 0.16, 0.10))
    water_marks(s, smooth(0.0, 0.9, 0.7 * layers(u * 2.2, v * 2.2, 4, 912) + 0.75 * smooth(0.0, -0.5, v)) * 0.85, at.p * 1.7, 1.0)
    mould(s, 0.25 * smooth(0.0, -0.45, v), at.p)
    return s.done()


def drawing(at):
    """Three sheets of paper with wax crayon. The last one shows somebody else in the house."""
    q, half = at.local()
    place = at.mesh.middle[at.solid]
    which = np.where(place[:, 0] > 0.2, 1, np.where(place[:, 0] < -0.2, 2, 0))
    x, z = at.p[:, 0] - place[:, 0], at.p[:, 2] - place[:, 2]
    s = Surface(len(x), rgb(0.62, 0.55, 0.41), 0.88)
    grit = smooth(-0.55, 0.15, flat(x * 700, z * 700, 920))
    wobble = lambda k: 0.0022 * flat(x * 60 + k * 9, z * 60, 921)

    def line(ax, az, bx, bz, color, wide=0.0019, on=0):
        dx, dz = bx - ax, bz - az
        t = np.clip(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz), 0, 1)
        d = np.hypot(x - ax - t * dx + wobble(ax), z - az - t * dz + wobble(bz)) - wide
        s.put(smooth(0.0007, -0.0007, d) * grit * (which == on) * 0.92, rgb(*color), 0.55, thick=0.0002)

    def ring(cx, cz, r, color, on=0, wide=0.0018, fill=0.0):
        d = np.hypot(x - cx + wobble(cx), z - cz + wobble(cz)) - r
        s.put(np.maximum(smooth(0.0007, -0.0007, np.abs(d) - wide), smooth(0.001, -0.001, d) * fill) * grit * (which == on) * 0.92, rgb(*color), 0.55, thick=0.0002)

    def figure(cx, foot, tall, color, on, arms=0.6):
        ring(cx, foot + tall * 0.86, tall * 0.13, color, on)
        line(cx, foot + tall * 0.73, cx, foot + tall * 0.34, color, on=on)
        for side in (-1, 1):
            line(cx, foot + tall * 0.34, cx + side * tall * 0.15, foot, color, on=on)
            line(cx, foot + tall * 0.64, cx + side * tall * 0.24, foot + tall * (0.45 + 0.2 * arms), color, on=on)

    brown, blue, red, green, black, yellow = (0.20, 0.10, 0.05), (0.08, 0.13, 0.36), (0.42, 0.06, 0.05), (0.09, 0.22, 0.07), (0.025, 0.022, 0.022), (0.55, 0.38, 0.05)
    # The house, the sun, and the family
    for a in ((-0.10, -0.055, 0.0, -0.055), (0.0, -0.055, 0.0, 0.025), (0.0, 0.025, -0.10, 0.025), (-0.10, 0.025, -0.10, -0.055)):
        line(*a, brown)
    line(-0.112, 0.025, -0.05, 0.072, red), line(-0.05, 0.072, 0.012, 0.025, red)
    line(-0.058, -0.055, -0.058, -0.020, blue), line(-0.058, -0.020, -0.036, -0.020, blue), line(-0.036, -0.020, -0.036, -0.055, blue)
    for i in range(16):
        line(-0.135 + 0.018 * i, -0.075, -0.130 + 0.018 * i, -0.060, green, 0.0014)
    ring(0.115, 0.070, 0.015, yellow, fill=0.6)
    for k in range(7):
        line(0.115 + 0.020 * np.cos(k * 0.9), 0.070 + 0.020 * np.sin(k * 0.9), 0.115 + 0.030 * np.cos(k * 0.9), 0.070 + 0.030 * np.sin(k * 0.9), yellow, 0.0013)
    figure(0.035, -0.058, 0.066, blue, 0), figure(0.070, -0.058, 0.060, red, 0), figure(0.100, -0.058, 0.038, green, 0)
    # A dog, or what was meant to be one
    line(-0.055, -0.02, 0.035, -0.02, brown, 0.004, 1), ring(0.055, 0.0, 0.016, brown, 1, fill=0.5)
    for lx in (-0.05, -0.03, 0.015, 0.032):
        line(lx, -0.02, lx - 0.004, -0.062, brown, 0.0022, 1)
    line(-0.055, -0.018, -0.080, 0.018, brown, 0.0022, 1), line(0.045, 0.012, 0.040, 0.032, brown, 0.003, 1), line(0.062, 0.014, 0.068, 0.031, brown, 0.003, 1)
    # A bed at night. Somebody tall stands beside it
    for a in ((-0.11, -0.065, -0.11, -0.015), (-0.11, -0.040, -0.01, -0.040), (-0.01, -0.065, -0.01, -0.030)):
        line(*a, brown, 0.0024, 2)
    ring(-0.092, -0.026, 0.011, green, 2)
    for k in range(26):
        a = 2.4 * k
        line(0.060 + 0.013 * np.cos(a), 0.052 + 0.017 * np.sin(a), 0.060 + 0.013 * np.cos(a + 2.2), 0.052 + 0.017 * np.sin(a + 2.2), black, 0.0016, 2)
        f = k / 25
        line(0.060 - 0.020 - 0.004 * np.sin(k), 0.030 - 0.105 * f, 0.060 + 0.020 + 0.004 * np.cos(k * 2), 0.026 - 0.105 * f, black, 0.0022, 2)
    line(0.045, 0.020, -0.035, -0.012, black, 0.0024, 2), line(0.078, 0.018, 0.098, -0.050, black, 0.0024, 2)
    for ex in (0.054, 0.066):
        ring(ex, 0.055, 0.0022, (0.62, 0.55, 0.41), 2, fill=1.0)
    e = np.minimum(half[:, 0] - np.abs(q[:, 0]), half[:, 1] - np.abs(q[:, 1]))
    s.tint(np.exp(-np.maximum(e, 0) / 0.012) * 0.5, (0.62, 0.50, 0.35))
    water_marks(s, smooth(0.0, 0.8, cloud(at.p, 5, 4, 922)) * 0.7, at.p, 0.9)
    return s.done()


def wool(at):
    x, y, z = at.p.T
    s = Surface(len(x), rgb(0.060, 0.056, 0.055), 0.97)
    s.c = (s.c * (0.85 + 0.35 * cloud(at.p, 7, 4, 930))[:, None]).astype(np.float32)
    s.h = (0.0005 * cloud(at.p, 240, 2, 931) + 0.004 * cloud(at.p * rgb(1, 1, 0.3), 9, 2, 932)).astype(np.float32)
    front = y < -0.10
    s.put(stripe(x - 0.012, 0.0022, at.px) * front * (z < -0.10), rgb(0.012, 0.011, 0.011), 0.98, thick=-0.004)
    for b in (-0.22, -0.36, -0.50, -0.64):
        r = np.hypot(x + 0.018, z - b)
        s.put(smooth(0.0125, 0.0110, r) * front, rgb(0.16, 0.12, 0.08), 0.35, thick=0.003)
    collar = np.abs(np.abs(x) - 0.030 - (-(z + 0.05)) * 0.35)
    s.put(smooth(0.004, 0.0, collar) * front * (z > -0.24) * (z < -0.03), rgb(0.018, 0.017, 0.016), 0.98, thick=-0.004)
    s.put(smooth(0.30, 0.55, cloud(at.p, 38, 3, 933)) * 0.35, rgb(0.22, 0.20, 0.17), 0.98)
    dust(s, at, 0.9)
    s.tint(smooth(-0.95, -1.16, z) * 0.6, (1.5, 1.35, 1.1))
    return s.done()


def linen(at):
    x, y, z = at.p.T
    s = Surface(len(x), rgb(0.58, 0.52, 0.41), 0.95)
    s.put(stripe(((x / 0.034) % 1 - 0.5) * 0.034, 0.0016, at.px) * 0.5, rgb(0.33, 0.35, 0.40))
    weave(s, x, y, 0.003, 0.00012)
    s.h += (0.004 * cloud(at.p, 14, 3, 940)).astype(np.float32)
    water_marks(s, smooth(-0.1, 0.8, 0.9 - np.hypot(x - 0.05, y) / 0.26 + 0.4 * cloud(at.p, 9, 3, 941)) * 0.9, at.p, 1.1)
    s.tint(smooth(0.03, -0.05, z) * 0.4, (0.55, 0.50, 0.42))
    return s.done()


def knit(at):
    # Squares of a checked blanket. The cloth hangs over an edge, so its length is counted along the fall
    x, y, z = at.p.T
    t = np.where(x > 0.68, 0.70 - np.minimum(z, 0), x)
    s = Surface(len(x), (0, 0, 0), 0.97)
    a, b = np.abs((t / 0.19) % 1 - 0.5), np.abs((y / 0.19) % 1 - 0.5)
    red, dark = rgb(0.25, 0.085, 0.075), rgb(0.085, 0.10, 0.12)
    c = mix(red, dark, (0.5 * (a < 0.17) + 0.5 * (b < 0.17))[:, None])
    c = mix(c, rgb(0.50, 0.41, 0.25), (0.45 * np.maximum(np.abs(a - 0.33) < 0.017, np.abs(b - 0.33) < 0.017))[:, None])
    s.c = (mix(c, gray(c.mean(axis=1)) + 0.05, 0.25) * (0.85 + 0.25 * cloud(at.p, 5, 4, 945))[:, None]).astype(np.float32)
    rib = np.sin(t * 2 * np.pi / 0.0062) * np.sin((y + 0.0015 * np.sin(t * 2 * np.pi / 0.0062)) * 2 * np.pi / 0.0062)
    s.h = (0.0006 * rib + 0.0004 * cloud(at.p, 120, 2, 946)).astype(np.float32)
    moth, _, chance = cells(t * 9, y * 9, 947)
    hole = np.where(chance > 0.93, moth, 0) + 0.10 * cloud(at.p, 50, 2, 948)
    dust(s, at, 0.55)
    water_marks(s, smooth(0.1, 0.9, cloud(at.p, 3, 3, 949)) * 0.6, at.p, 0.7)
    return (*s.done(), smooth(0.34, 0.31, hole))


def plush(at):
    s = Surface(len(at.p), rgb(0.19, 0.11, 0.055), 0.97)
    fur = cloud(at.p, 210, 2, 950)
    s.c = (s.c * (0.85 + 0.35 * fur)[:, None]).astype(np.float32)
    s.h = (0.0011 * fur).astype(np.float32)
    s.put(smooth(0.20, 0.45, cloud(at.p, 26, 3, 951)) * 0.65, rgb(0.29, 0.22, 0.14), 0.98, thick=-0.0008)
    x, y, z = at.p.T
    seam = np.abs(x) * (y < 0) * (z < 0.13) + 9 * ((y >= 0) | (z >= 0.13))
    s.put(smooth(0.0016, 0.0005, seam) * 0.9, rgb(0.07, 0.05, 0.035), 0.95, thick=-0.001)
    stitch = np.maximum(np.abs(np.abs(x - 0.027) - np.abs(z - 0.181)) - 0.001, np.abs(x - 0.027) - 0.008)
    s.put(smooth(0.0006, -0.0004, stitch) * (y < -0.03), rgb(0.05, 0.035, 0.03), 0.9)
    s.put(smooth(0.0011, 0.0004, np.hypot(np.maximum(np.abs(x - 0.011) - 0.010, 0), z - 0.146)) * (y < -0.055), rgb(0.05, 0.035, 0.03), 0.9)
    water_marks(s, smooth(0.10, 0.0, z) * 0.6, at.p * 3, 0.8)
    dust(s, at, 0.55)
    return s.done()


def rope(at):
    x, y, z = at.p.T
    a = np.arctan2(y, x - np.sign(x) * 0.24)
    twist = np.sin(3 * a + z * 260)
    s = Surface(len(x), rgb(0.27, 0.22, 0.15), 0.96)
    s.c = (s.c * (0.78 + 0.32 * twist)[:, None] * (0.9 + 0.2 * cloud(at.p, 20, 3, 955))[:, None]).astype(np.float32)
    s.h = (0.0018 * twist).astype(np.float32)
    return s.done()


THINGS = {"bark": bark, "grass": grass, "leaf": leaf, "curtain": curtain, "web": web, "rug": rug, "print": print_, "china": china, "kettle": kettle, "wax": wax, "face": face, "cover": cover, "pages": pages,
          "clay": clay, "art": art, "wool": wool, "linen": linen, "knit": knit, "plush": plush, "rope": rope}
