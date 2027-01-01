"""Fish. All are 1 meter long with the nose toward +Y, and the scene makes them as small as they are. Their colors come
from tools/shaders/paint.part, by the number of their species."""
import math

import numpy as np

from kit import Piece

BODY, FIN, TAIL, SIDE_FIN, EYE = 0, 1, 2, 3, 4


def curve(points, n):
    """A smooth line through (s, value), read at n places of s from 0 to 1."""
    xs, ys = zip(*points)
    fine = np.interp(np.linspace(0, 1, 201), xs, ys)
    wide = np.concatenate([2 * fine[0] - fine[30:0:-1], fine, 2 * fine[-1] - fine[-2:-32:-1]])
    wide = np.convolve(wide, np.hanning(55) / np.hanning(55).sum(), "same")[30:-30]
    wide[0], wide[-1] = ys[0], ys[-1]
    return lambda s: float(np.interp(s, np.linspace(0, 1, 201), wide))


def ragged(rng, n):
    """How much longer or shorter an edge is at n places. The shader adds what is finer than this."""
    a, b, c = (rng.uniform(0, 6.28) for _ in range(3))
    return [0.07 * math.sin(7 * i / n + a) + 0.05 * math.sin(13 * i / n + b) + 0.03 * math.sin(19 * i / n + c) for i in range(n)]


def fish(name, note, top, low, wide, back=(), under=(), tail=(0.17, 0.16, 0.45), side=0.13, eye=(0.10, 0.045, 0.020), belly=0.10, end=0.84, streamer=0.0, spikes=False, blunt=0.75, fine=True, sweep=0.10):
    """Top and low are the outline of the body as (share of its length, height). Back and under are fins: start, end, and
    heights along them, and sweep is how far these lean back. Tail: length, half of its height, and how deep it is cut. Without fine, it is for shoals."""
    p = Piece(name if fine else f"{name}_shoal", note, smooth=80, seed=name)
    rng = p.rng
    lip_up, lip_low, half_ = curve(top, 0), curve(low, 0), curve(wide, 0)
    # A round forehead and chin instead of a cone, and lumps, because no outline is a clean curve
    lumps = [(rng.uniform(5, 16), rng.uniform(0, 6.28), rng.uniform(0.006, 0.014)) for _ in range(6)]
    bumpy = lambda s, which: 1 + sum(a * math.sin(f * s + o) for f, o, a in lumps[which::2]) * min(s * 8, 1)

    def rounded(line, which, much):
        def at(s):
            head = 0.20
            v = line(s)
            if s < head:
                v += much * (1 - s / head) * (line(head) * math.sqrt(s / head) - v)
            return v * bumpy(s, which)
        return at

    up, down, half = rounded(lip_up, 0, blunt), rounded(lip_low, 1, blunt * 0.8), rounded(half_, 0, blunt)
    y_at = lambda s: 0.5 - end * s
    rings, around = (34, 22) if fine else (12, 10)
    soft = lambda a, b, v: (lambda t: t * t * (3 - 2 * t))(min(max((v - a) / (b - a), 0), 1))

    def body(s):
        """How the outline of the body at a place differs from an oval: cheeks, a cover over the gills, a hollow behind it, and a flat rear."""
        cover = soft(0.13, 0.24, s) * (1 - soft(0.272, 0.285, s))
        return 1 + 0.10 * cover - 0.05 * soft(0.285, 0.30, s) * (1 - soft(0.30, 0.42, s))

    outline = []
    for i in range(rings):
        q = i / (rings - 1)
        s = q ** 1.35
        t, b, w = up(s), down(s), half(s) * (body(s) if fine else 1)
        mid, tall = (t + b) / 2, (t - b) / 2
        # The sharp edge of the back, the round belly, and flat flanks between them
        ring = []
        for k in range(around):
            a = 2 * math.pi * k / around
            c, e = math.cos(a), math.sin(a)
            thin = 1 - 0.34 * max(e, 0) ** 1.5 + 0.06 * max(-e, 0)
            ring.append((w * math.copysign(abs(c) ** 0.85, c) * thin, mid - 0.06 * tall * (1 - e * e) + tall * e))
        outline.append((y_at(s), ring))
    p.loft([(y, ring) for y, ring in reversed(outline)], BODY, lambda q: (0.5 - q[:, 1]) / end)
    if fine:  # lips
        for z, drop, r in ((lip_up(0.02) * 0.35 + 0.002, 0.0, 0.0085), (lip_low(0.02) * 0.75 - 0.003, 0.010, 0.0075)):
            w = half(0.045) * 0.95
            p.tube([(-w, y_at(0.055), z - 0.012 - drop * 0.3), (-w * 0.72, y_at(0.016), z - 0.003), (0, 0.5 + 0.003 - drop * 0.6, z), (w * 0.72, y_at(0.016), z - 0.003), (w, y_at(0.055), z - 0.012 - drop * 0.3)], r * (0.5 + 8 * half(0.06)), r * (0.5 + 8 * half(0.06)) * 0.97, BODY, 8)

    def fin(s0, s1, heights, line, sign):
        tall = curve([(i / (len(heights) - 1), h) for i, h in enumerate(heights)], 0)
        columns, rows = (29, 6) if fine else (9, 3)
        wave, wave2, torn = rng.uniform(0, 6), rng.uniform(0, 6), ragged(rng, columns)
        grid = []
        for j in range(rows):
            u = j / (rows - 1)
            row = []
            for k in range(columns):
                q = k / (columns - 1)
                s = s0 + (s1 - s0) * q
                sway = (0.010 * math.sin(6 * q + wave) + 0.002 * math.sin(11 * q + wave2)) * u * (0.4 + q)
                row.append((sway, y_at(s) - sweep * u * (0.4 + q) - 0.012 * u * u * math.sin(5 * q + wave), line(s) + sign * (-0.012 + (tall(q) + 0.012) * u * (1 + 0.6 * torn[k] * u * u))))
            grid.append(row)
        p.sheet(grid, 0.0032 if fine else 0.005, FIN)

    for s0, s1, heights in back:
        fin(s0, s1, heights, up, 1)
    for s0, s1, heights in under:
        fin(s0, s1, heights, down, -1)
    if streamer:
        x0 = y_at(0.38)
        ts = [i / 14 for i in range(15)]
        p.sheet([[(0.02 * math.sin(4 * t), x0 - 0.10 * t - 0.75 * streamer * t * t - w * 0.018 * (1 - t) + 0.02 * math.sin(6 * t), up(0.38) + 0.05 + streamer * (1.1 * t - 0.45 * t * t)) for w in (0, 1)] for t in ts], 0.003, FIN)

    long, span, cut = tail
    root_up, root_low, base = up(1), down(1), y_at(1)
    columns, rows = (25, 8) if fine else (7, 3)
    wave, torn = rng.uniform(0, 6), ragged(rng, columns)
    grid = []
    for j in range(rows):
        u = j / (rows - 1)
        row = []
        for k in range(columns):
            t = k / (columns - 1) * 2 - 1
            reach = long * (1 - cut * (1 - abs(t) ** 1.4))
            if fine:
                reach *= 1 + torn[k] * u ** 2
            z = (root_up + root_low) / 2 + t * ((root_up - root_low) / 2 * (1 - u) + span * u ** 0.75) + 0.012 * u * math.sin(wave)
            row.append((u * (0.016 * math.sin(3.5 * t + wave) + 0.003 * math.sin(8 * t + wave)), base + 0.02 - (reach + 0.02) * u, z))
        grid.append(row)
    p.sheet(grid, 0.0032 if fine else 0.005, TAIL)

    if side:
        many, along_ = ([i / 12 * 2 - 1 for i in range(13)], (0, 0.2, 0.4, 0.6, 0.8, 0.92, 1)) if fine else ((-1, 0, 1), (0, 0.5, 1))
        for sign in (-1, 1):
            s = 0.295
            root = (sign * half(s) * 0.90, y_at(s), (up(s) + down(s)) / 2 - 0.02)
            # A fan of rays that opens from a narrow root
            p.sheet([[(root[0] + sign * side * (u * 0.55 - 0.12 * u * u * t * t + 0.02 * math.sin(6 * t + 3 * u)), root[1] - side * u * (0.80 - 0.22 * abs(t) ** 1.5),
                       root[2] + side * (t * (0.09 + 0.46 * u ** 0.8 * (1 - 0.25 * u * u)) - 0.28 * u)) for t in many] for u in along_], 0.0026 if fine else 0.004, SIDE_FIN)
        for sign in (-1, 1):
            root = (sign * 0.012, y_at(0.36), down(0.36) + 0.010)
            p.sheet([[(root[0] + sign * (0.035 * u + 0.008 * math.sin(5 * u + 4 * w)), root[1] - belly * u * (1.05 - 0.25 * w) - w * 0.055 * (1 - 0.5 * u), root[2] - belly * 0.78 * u * (1 - 0.45 * w)) for w in ((0, 0.25, 0.5, 0.75, 1) if fine else (0, 1))]
                     for u in ((0, 0.25, 0.5, 0.75, 1) if fine else (0, 1))], 0.0026 if fine else 0.004, FIN)
    if spikes:  # the long rays of a lionfish
        for i in range(12):
            s = 0.20 + 0.045 * i
            tall = 0.30 * math.sin(math.pi * (0.25 + 0.6 * i / 11)) * rng.uniform(0.85, 1.1)
            sway = rng.gauss(0, 0.02)
            line = [(0, y_at(s), up(s) - 0.01), (sway * 0.4, y_at(s) - 0.05, up(s) + tall * 0.6), (sway, y_at(s) - 0.13, up(s) + tall)]
            p.tube(line, 0.006, 0.002, FIN, 6)
            p.sheet([[(q[0], q[1] - w * 0.030 * (1 - 0.7 * t), q[2] - w * 0.012) for w in (0, 0.5, 1)] for q, t in zip(line, (0, 0.5, 1))], 0.0025, FIN)
        for sign in (-1, 1):
            for i in range(12):
                a = -1.05 + 2.2 * i / 11 + rng.gauss(0, 0.04)
                root = (sign * half(0.28) * 0.9, y_at(0.28), -0.02)
                out = (sign * 0.62 * math.cos(a * 0.7), -0.62, 0.85 * math.sin(a))
                far = 0.34 * rng.uniform(0.86, 1.12)
                ts = (0, 0.2, 0.4, 0.6, 0.8, 1)
                line = [tuple(root[c] + out[c] * far * t * (1 if c < 2 else 1 - 0.25 * t) + (0.012 * math.sin(7 * t + i) if c == 0 else 0) for c in range(3)) for t in ts]
                p.tube(line, 0.005, 0.0015, SIDE_FIN, 6)
                p.sheet([[(q[0], q[1] - 0.004, q[2] + w * 0.024 * math.sin(math.pi * min(0.15 + 0.75 * t, 1)) * (1 + 0.2 * math.sin(20 * t + i))) for w in (-1, -0.5, 0, 0.5, 1)] for q, t in zip(line, ts)], 0.0022, SIDE_FIN)

    s, high, r = eye
    for sign in (-1, 1):
        x = half(s) * 0.86
        if fine:  # the ring of skin around the eye
            p.ball((sign * (x - 0.10 * r), y_at(s), high), 1.22 * r, BODY, 3, (0.5, 1, 1), lambda q, s=s: np.full(len(q), s))
        p.ball((sign * x, y_at(s), high), r, EYE, 3 if fine else 1, (0.6, 1, 1), lambda q, x=x, r=r: np.clip((np.abs(q[:, 0]) - x) / (0.6 * r), 0, 1))
    if not fine:
        p.shapes = [q for q in p.shapes if q[1] != EYE or name in SHOW_EYES]
    return p


SHOW_EYES = ("damsel", "tang", "disk", "grouper")
SHOALS = ("wrasse", "angel", "tang", "disk", "damsel", "slim", "grouper")


def every(fish):
    yield fish("tang", "A surgeonfish: a high, flat oval", [(0, 0.0), (0.10, 0.11), (0.30, 0.22), (0.55, 0.225), (0.80, 0.11), (1, 0.035)], [(0, -0.02), (0.10, -0.09), (0.30, -0.20), (0.55, -0.21), (0.80, -0.11), (1, -0.035)],
               [(0, 0.012), (0.15, 0.055), (0.35, 0.068), (0.7, 0.04), (1, 0.012)], [(0.20, 0.93, (0.02, 0.07, 0.08, 0.075, 0.04))], [(0.42, 0.93, (0.02, 0.06, 0.065, 0.035))], (0.16, 0.17, 0.30), 0.15, (0.15, 0.075, 0.021))
    yield fish("clown", "A clownfish: short and round", [(0, 0.01), (0.12, 0.10), (0.35, 0.165), (0.6, 0.15), (0.85, 0.08), (1, 0.06)], [(0, -0.02), (0.12, -0.09), (0.35, -0.16), (0.6, -0.15), (0.85, -0.08), (1, -0.06)],
               [(0, 0.02), (0.12, 0.07), (0.35, 0.095), (0.7, 0.055), (1, 0.02)], [(0.24, 0.62, (0.03, 0.07, 0.07, 0.045)), (0.62, 0.92, (0.045, 0.10, 0.08))], [(0.58, 0.92, (0.03, 0.09, 0.07))], (0.17, 0.12, -0.18), 0.16, (0.14, 0.045, 0.026))
    yield fish("disk", "A butterflyfish: a high disk with a pointed mouth", [(0, 0.0), (0.09, 0.028), (0.22, 0.16), (0.45, 0.265), (0.70, 0.22), (0.9, 0.08), (1, 0.045)], [(0, -0.02), (0.09, -0.04), (0.22, -0.13), (0.45, -0.24), (0.70, -0.21), (0.9, -0.08), (1, -0.045)],
               [(0, 0.010), (0.12, 0.034), (0.35, 0.060), (0.7, 0.036), (1, 0.012)], [(0.28, 0.97, (0.03, 0.07, 0.085, 0.11, 0.05))], [(0.50, 0.97, (0.03, 0.08, 0.10, 0.05))], (0.14, 0.11, -0.05), 0.13, (0.19, 0.045, 0.023), blunt=0.2)
    yield fish("angel", "An angelfish: high, with long ends on its fins", [(0, 0.0), (0.12, 0.10), (0.32, 0.215), (0.6, 0.205), (0.86, 0.09), (1, 0.055)], [(0, -0.02), (0.12, -0.10), (0.32, -0.205), (0.6, -0.20), (0.86, -0.09), (1, -0.055)],
               [(0, 0.014), (0.15, 0.055), (0.35, 0.072), (0.7, 0.045), (1, 0.014)], [(0.24, 0.96, (0.03, 0.06, 0.08, 0.11, 0.09))], [(0.45, 0.96, (0.02, 0.07, 0.13, 0.08))], (0.16, 0.14, -0.12), 0.15, (0.17, 0.055, 0.020))
    yield fish("idol", "A Moorish idol, with a long streamer on its back", [(0, 0.0), (0.12, 0.03), (0.26, 0.21), (0.45, 0.275), (0.70, 0.20), (0.9, 0.07), (1, 0.04)], [(0, -0.025), (0.12, -0.05), (0.26, -0.17), (0.45, -0.25), (0.70, -0.19), (0.9, -0.07), (1, -0.04)],
               [(0, 0.010), (0.15, 0.036), (0.35, 0.058), (0.7, 0.034), (1, 0.011)], [(0.36, 0.95, (0.10, 0.17, 0.10, 0.05, 0.02))], [(0.52, 0.95, (0.10, 0.13, 0.06, 0.02))], (0.13, 0.12, 0.12), 0.13, (0.22, 0.075, 0.020), streamer=0.42, blunt=0.1)
    yield fish("damsel", "A small fish of the shoals, with a forked tail", [(0, 0.0), (0.12, 0.085), (0.35, 0.145), (0.62, 0.115), (0.86, 0.055), (1, 0.038)], [(0, -0.02), (0.12, -0.08), (0.35, -0.14), (0.62, -0.115), (0.86, -0.055), (1, -0.038)],
               [(0, 0.014), (0.15, 0.052), (0.35, 0.064), (0.7, 0.036), (1, 0.012)], [(0.26, 0.90, (0.03, 0.065, 0.06, 0.05, 0.03))], [(0.58, 0.90, (0.02, 0.07, 0.03))], (0.21, 0.16, 0.62), 0.13, (0.15, 0.030, 0.024))
    yield fish("slim", "A fast fish of open water", [(0, 0.0), (0.12, 0.05), (0.35, 0.088), (0.65, 0.07), (0.88, 0.03), (1, 0.020)], [(0, -0.012), (0.12, -0.052), (0.35, -0.092), (0.65, -0.075), (0.88, -0.03), (1, -0.020)],
               [(0, 0.012), (0.15, 0.040), (0.35, 0.052), (0.7, 0.032), (1, 0.009)], [(0.32, 0.88, (0.02, 0.045, 0.03, 0.015))], [(0.62, 0.88, (0.02, 0.035, 0.012))], (0.19, 0.14, 0.72), 0.10, (0.11, 0.012, 0.018))
    yield fish("parrot", "A parrotfish: long and strong, with a beak", [(0, 0.035), (0.07, 0.085), (0.3, 0.145), (0.62, 0.125), (0.86, 0.075), (1, 0.060)], [(0, -0.05), (0.07, -0.085), (0.3, -0.145), (0.62, -0.125), (0.86, -0.075), (1, -0.060)],
               [(0, 0.030), (0.10, 0.062), (0.3, 0.085), (0.7, 0.058), (1, 0.020)], [(0.24, 0.94, (0.03, 0.05, 0.05, 0.05, 0.035))], [(0.55, 0.94, (0.025, 0.045, 0.03))], (0.15, 0.13, 0.12), 0.15, (0.13, 0.055, 0.016))
    yield fish("wrasse", "A wrasse: slim and quick", [(0, 0.0), (0.10, 0.045), (0.3, 0.095), (0.62, 0.085), (0.86, 0.055), (1, 0.045)], [(0, -0.015), (0.10, -0.05), (0.3, -0.095), (0.62, -0.09), (0.86, -0.055), (1, -0.045)],
               [(0, 0.010), (0.12, 0.040), (0.3, 0.052), (0.7, 0.036), (1, 0.013)], [(0.22, 0.95, (0.03, 0.05, 0.05, 0.05, 0.03))], [(0.50, 0.95, (0.025, 0.045, 0.03))], (0.15, 0.11, 0.35), 0.13, (0.13, 0.025, 0.016))
    yield fish("trigger", "A triggerfish: an oval with its small mouth far in front", [(0, 0.012), (0.15, 0.085), (0.4, 0.19), (0.62, 0.175), (0.86, 0.065), (1, 0.040)], [(0, -0.03), (0.15, -0.105), (0.4, -0.20), (0.62, -0.18), (0.86, -0.065), (1, -0.040)],
               [(0, 0.022), (0.15, 0.060), (0.4, 0.085), (0.7, 0.055), (1, 0.018)], [(0.38, 0.50, (0.07, 0.05, 0.02)), (0.60, 0.92, (0.09, 0.09, 0.03))], [(0.60, 0.92, (0.09, 0.09, 0.03))], (0.15, 0.13, 0.05), 0.09, (0.30, 0.100, 0.019), belly=0.03)
    yield fish("grouper", "A grouper: a heavy hunter with a large mouth", [(0, 0.02), (0.12, 0.09), (0.35, 0.155), (0.62, 0.13), (0.86, 0.075), (1, 0.060)], [(0, -0.05), (0.12, -0.11), (0.35, -0.155), (0.62, -0.135), (0.86, -0.075), (1, -0.060)],
               [(0, 0.040), (0.12, 0.080), (0.35, 0.098), (0.7, 0.060), (1, 0.022)], [(0.28, 0.93, (0.04, 0.07, 0.06, 0.08, 0.05))], [(0.62, 0.92, (0.04, 0.08, 0.05))], (0.17, 0.12, -0.15), 0.16, (0.15, 0.075, 0.020))
    yield fish("lion", "A lionfish, with long striped rays", [(0, 0.02), (0.12, 0.075), (0.35, 0.125), (0.62, 0.105), (0.86, 0.055), (1, 0.040)], [(0, -0.04), (0.12, -0.085), (0.35, -0.125), (0.62, -0.105), (0.86, -0.055), (1, -0.040)],
               [(0, 0.030), (0.12, 0.070), (0.35, 0.085), (0.7, 0.048), (1, 0.015)], [(0.70, 0.95, (0.05, 0.11, 0.07))], [(0.62, 0.92, (0.04, 0.10, 0.06))], (0.18, 0.11, -0.2), 0, (0.14, 0.055, 0.019), spikes=True)
    small = fish("sprat", "A small silver fish, for shoals of a thousand", [(0, 0.0), (0.3, 0.085), (0.7, 0.05), (1, 0.018)], [(0, -0.012), (0.3, -0.095), (0.7, -0.055), (1, -0.018)], [(0, 0.012), (0.3, 0.045), (0.7, 0.03), (1, 0.008)],
                 tail=(0.18, 0.12, 0.7), side=0, eye=(0.12, 0.01, 0.020), fine=False)
    small.name = "sprat"
    small.shapes = [q for q in small.shapes if q[1] != EYE]
    yield small


def pieces():
    yield from every(fish)
    for p in every(lambda name, *all_, **more: fish(name, *all_, **{**more, "fine": False})):
        if p.name.removesuffix("_shoal") in SHOALS:
            yield p
