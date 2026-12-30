"""The other animals of the reef. Shapes only: shaders/creature.glsl moves and paints them, by the number of their kind."""
import math

from kit import Piece, add, polar

PI = math.pi
# Kinds of parts, which the shader knows as the whole part of V
BODY, LEG, SPECIAL, EYE, JAW = 0, 1, 2, 3, 4


def soft(points, at):
    """A smooth line through (place, value) points."""
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        if at <= x1:
            t = min(max((at - x0) / (x1 - x0), 0), 1)
            return y0 + (y1 - y0) * t * t * (3 - 2 * t)
    return points[-1][1]


def hull(p, y0, y1, wide, top, low, kind=BODY, rings=26, around=20, flat=1.0, u=None, at=(0, 0)):
    """A body from y0 to y1. Wide, top, and low are lines of (share of its length, meters)."""
    out = []
    for i in range(rings):
        s = 0.5 - 0.5 * math.cos(PI * i / (rings - 1))
        w, t, b = max(soft(wide, s), 0.0015), soft(top, s), soft(low, s)
        mid, tall = (t + b) / 2, max((t - b) / 2, 0.0015)
        ring = []
        for k in range(around):
            a = 2 * PI * k / around
            c, e = math.cos(a), math.sin(a)
            ring.append((at[0] + w * math.copysign(abs(c) ** flat, c), at[1] + mid + tall * math.copysign(abs(e) ** flat, e)))
        out.append((y0 + (y1 - y0) * s, ring))
    if y1 < y0:
        out.reverse()
    p.loft(out, kind, u or (lambda q: (q[:, 1] - y0) / (y1 - y0)))


def eyes(p, x, y, z, r):
    for sign in (-1, 1):
        p.ball((sign * x, y, z), r, EYE, 2)


def paddle(p, root, way, long, chord, kind, bend=0.0, thick=0.012, rows=12, columns=7, back=(0, -1, 0)):
    """A flipper or fin: from its root along way, with the width that chord says at each share of its length. It sweeps back by bend."""
    grid = []
    for j in range(rows):
        u = j / (rows - 1)
        middle = add(add(root, way, long * u), back, bend * u * u)
        w = soft(chord, u)
        grid.append([tuple(m + b * w * (k / (columns - 1) - 0.35) for m, b in zip(middle, back)) for k in range(columns)])
    p.sheet(grid, thick, kind)


def crab():
    p = Piece("crab", "A crab, 0.16 m wide with its legs", smooth=60)
    rng = p.rng
    hull(p, 0.026, -0.024, [(0, 0.014), (0.3, 0.036), (0.65, 0.033), (1, 0.012)], [(0, 0.036), (0.4, 0.048), (1, 0.034)], [(0, 0.028), (0.4, 0.022), (1, 0.028)])
    for i in range(18):  # knobs on the shell
        a, r = i * 2.4, 0.0062 * math.sqrt(i)
        p.ball((r * math.cos(a) * 1.15, r * math.sin(a) * 0.72, 0.046 - 0.35 * r), rng.uniform(0.0018, 0.0034), BODY, 1)
    for sign in (-1, 1):
        for i in range(4):
            y, out = 0.012 - 0.012 * i, 0.5 - 0.42 * i
            foot = (sign * (0.078 - 0.004 * abs(i - 1)), y + 0.030 * out, 0.001)
            knee = (sign * 0.056, y + 0.020 * out, 0.052 + 0.004 * rng.random())
            p.tube([(sign * 0.024, y, 0.032), knee, add(knee, (sign * 0.012, 0.006 * out, -0.022)), foot], 0.0050, 0.0012, LEG, 7)
        elbow = (sign * 0.052, 0.030, 0.036)
        hand = (sign * 0.034, 0.056, 0.030)
        p.tube([(sign * 0.026, 0.016, 0.032), elbow, hand], 0.0062, 0.0058, SPECIAL, 8, 0, 0.5)
        big = 1.25 if sign > 0 else 0.9
        p.ball(add(hand, (0, 0.005, 0)), 0.011 * big, SPECIAL, 3, (0.75, 1.25, 1.1), u=0.6)
        for up, lift in ((1, 0.006), (-1, -0.004)):
            p.tube([add(hand, (0, 0.010, lift)), add(hand, (-sign * 0.003, 0.024 * big, lift * 2.0)), add(hand, (-sign * 0.010, 0.034 * big, lift * 0.6))], 0.0055 * big, 0.0010, SPECIAL, 7, 0.7, 1)
        p.tube([(sign * 0.009, 0.022, 0.038), (sign * 0.011, 0.028, 0.050)], 0.0020, 0.0016, BODY, 6)
        p.ball((sign * 0.011, 0.029, 0.053), 0.0036, EYE, 2)
    return p


def shrimp():
    p = Piece("shrimp", "A cleaner shrimp, 0.06 m long, with long white feelers", smooth=60)
    for i in range(9):  # overlapping rings of its shell
        t = i / 8
        a = 1.9 * max(t - 0.35, 0)
        y, z = 0.022 - 0.052 * t + 0.010 * a * a * 0.4, 0.016 + 0.006 * math.sin(PI * t) - 0.008 * a * a
        r = 0.0078 * (1 - 0.55 * t)
        p.ball((0, y, z), r, BODY, 3, (0.72, 1.25, 1), u=t)
    p.tube([(0, 0.026, 0.019), (0, 0.040, 0.024)], 0.0022, 0.0004, BODY, 6, 0, 0)
    for k in range(-2, 3):
        p.sheet([[(0.0016 * w + 0.0040 * k * u, -0.026 - 0.013 * u, 0.004 - 0.004 * u) for w in (-1, 0, 1)] for u in (0, 0.5, 1)], 0.0006, BODY, u=lambda q: q[:, 0] * 0 + 1)
    for sign in (-1, 1):
        for i in range(5):
            y = 0.017 - 0.007 * i
            p.tube([(sign * 0.004, y, 0.013), (sign * 0.012, y + 0.002, 0.012), (sign * 0.015, y - 0.002 + 0.002 * i, 0)], 0.0010, 0.0004, LEG, 5)
        for i in range(3):
            corners = [(sign * 0.002, 0.027, 0.018), (sign * (0.012 + 0.008 * i), 0.056, 0.034 + 0.008 * i), (sign * (0.036 + 0.014 * i), 0.082 - 0.014 * i, 0.038 + 0.012 * i), (sign * (0.056 + 0.016 * i), 0.066 - 0.040 * i, 0.026 + 0.010 * i)]
            weights = lambda t: ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3)
            p.tube([tuple(sum(w * q[c] for w, q in zip(weights(k / 12), corners)) for c in range(3)) for k in range(13)], 0.0006, 0.0003, SPECIAL, 5)
        p.ball((sign * 0.0045, 0.027, 0.021), 0.0019, EYE, 2)
    return p


def starfish(name, arms, long, thick, knobs):
    p = Piece(name, "A starfish, whose arms bend a little")
    rng = p.rng
    p.ball((0, 0, thick * 0.55), thick * 1.55, BODY, 3, (1, 1, 0.62), lambda q: (q[:, 0] ** 2 + q[:, 1] ** 2) ** 0.5 / long)
    for i in range(arms):
        a = 2 * PI * i / arms + rng.gauss(0, 0.07)
        turn, reach = rng.gauss(0, 0.45), long * rng.uniform(0.86, 1.1)
        path = [(reach * t * math.cos(a + turn * t * t), reach * t * math.sin(a + turn * t * t), thick * (0.62 - 0.40 * t + 0.30 * rng.random() * t)) for t in (0, 0.2, 0.4, 0.6, 0.8, 1)]
        p.tube(path, thick, thick * 0.36, BODY, 12)
        for k in range(knobs):
            t = (k + 0.7) / (knobs + 0.5)
            j = min(int(t * 5), 4)
            q = add(path[j], tuple(b - c for b, c in zip(path[j + 1], path[j])), t * 5 - j)
            for side in (-0.5, 0, 0.5):
                r = thick * (1 - 0.64 * t)
                p.ball((q[0] - side * r * math.sin(a), q[1] + side * r * math.cos(a), q[2] + r * (0.98 - 0.45 * abs(side))), r * rng.uniform(0.13, 0.24), SPECIAL, 1, u=t)
    return p


def urchin():
    p = Piece("urchin", "A sea urchin with long thin spines")
    p.ball((0, 0, 0.045), 0.055, BODY, 3, (1, 1, 0.8), 0.0)
    for i in range(210):
        z = 1 - (i + 0.5) / 210 * 1.45
        a, r = i * 2.39996 + p.rng.gauss(0, 0.08), math.sqrt(1 - z * z)
        way = (r * math.cos(a), r * math.sin(a), max(z, -0.16))
        long = (0.21 if i % 3 else 0.11) * p.rng.uniform(0.75, 1.15)
        p.tube([add((0, 0, 0.045), way, 0.046), add((0, 0, 0.045), way, 0.05 + long)], 0.0021, 0.0003, LEG, 5, round_=False)
    return p


def clam():
    p = Piece("clam", "A giant clam: two wavy shells, and the bright mantle between them")
    waves = 5

    def edge(t, sign, over=0.0):
        """The rim of a shell at a share of its length, and how far something hangs over it."""
        fold = math.cos(2 * PI * waves * t)
        bow = math.sin(PI * t) ** 0.6
        return ((t - 0.5) * 0.60, sign * (0.030 + 0.085 * bow + 0.030 * fold * bow + over), 0.17 + 0.10 * bow + 0.018 * sign * fold)

    ts = [i / 60 for i in range(61)]
    for sign in (-1, 1):
        rows = []
        for j in range(9):
            u = j / 8
            row = []
            for t in ts:
                x, y, z = edge(t, sign)
                row.append((x * (0.42 + 0.58 * u ** 0.6), sign * 0.012 + (y - sign * 0.012) * math.sin(u * PI / 2) ** 0.8 + sign * 0.045 * math.sin(PI * u), -0.03 + (z + 0.03) * u))
            rows.append(row)
        p.sheet(rows, 0.011, BODY)
        rows = []
        for j in range(7):  # the mantle: from deep inside, over the rim
            u = j / 6
            row = []
            for t in ts:
                x, y, z = edge(t, sign, 0.0)
                inner = y * 0.10 + sign * 0.004
                row.append((x * (0.90 + 0.04 * u), inner + (y * 1.12 - inner) * u, z - 0.045 + 0.075 * math.sin(PI * (0.10 + 0.62 * u)) + 0.006 * math.sin(40 * t + 3 * u)))
            rows.append(row)
        p.sheet(rows, 0.009, SPECIAL)
    p.tube([(0.10, 0, 0.20), (0.10, 0, 0.292)], 0.018, 0.013, SPECIAL, 12, 0.2, 0.9, round_=False)
    return p


def turtle():
    p = Piece("turtle", "A green turtle, 1.1 m long", smooth=60)
    hull(p, 0.34, -0.40, [(0, 0.05), (0.18, 0.20), (0.42, 0.285), (0.7, 0.235), (0.92, 0.085), (1, 0.012)], [(0, 0.045), (0.2, 0.115), (0.45, 0.165), (0.75, 0.105), (1, 0.005)],
         [(0, 0.0), (0.2, -0.035), (0.6, -0.040), (1, -0.004)], BODY, 34, 40, 0.92)
    hull(p, 0.30, -0.33, [(0, 0.05), (0.2, 0.17), (0.5, 0.215), (0.85, 0.12), (1, 0.03)], [(0, 0.03), (1, 0.0)], [(0, -0.03), (0.25, -0.085), (0.7, -0.080), (1, -0.015)], SPECIAL, 18, 20)
    p.tube([(0, 0.24, 0.0), (0, 0.38, 0.018), (0, 0.46, 0.035)], 0.075, 0.058, LEG, 14, 0, 0)
    hull(p, 0.42, 0.605, [(0, 0.045), (0.3, 0.064), (0.65, 0.050), (0.9, 0.024), (1, 0.006)], [(0, 0.085), (0.35, 0.106), (0.7, 0.082), (1, 0.030)], [(0, -0.012), (0.5, -0.028), (0.85, -0.022), (1, 0.008)], LEG, 18, 18, u=lambda q: q[:, 0] * 0)
    eyes(p, 0.0545, 0.522, 0.048, 0.0135)
    for sign in (-1, 1):
        paddle(p, (sign * 0.17, 0.22, 0.0), (sign * 0.93, 0.16, -0.10), 0.50, [(0, 0.12), (0.25, 0.165), (0.6, 0.125), (0.9, 0.060), (1, 0.02)], LEG, 0.26, 0.017, 18, 9)
        paddle(p, (sign * 0.12, -0.30, -0.01), (sign * 0.62, -0.70, -0.08), 0.24, [(0, 0.07), (0.5, 0.125), (0.85, 0.09), (1, 0.03)], LEG, 0.04, 0.013, 10, 7)
    p.tube([(0, -0.34, -0.015), (0, -0.45, -0.03)], 0.022, 0.005, LEG, 8, 0, 0.1)
    return p


def wing(p, front, back, span, thick, middle, sweep, power, rings=44, around=56):
    """A ray: a flat body whose wings end at a place along it. The outline is cut across its length."""
    out = []
    for i in range(rings):
        s = 0.5 - 0.5 * math.cos(PI * i / (rings - 1))
        y = back + (front - back) * s
        # Wide at sweep, and narrower to both ends
        d = (s - sweep) / (1 - sweep) if s > sweep else (sweep - s) / sweep
        w = max(span * (1 - d ** power[0 if s > sweep else 1]), 0.012)
        fat = thick * math.sin(PI * min(max(s * 0.94 + 0.03, 0), 1)) ** 0.7
        ring = []
        for k in range(around):
            a = 2 * PI * k / around
            x = w * math.cos(a)
            tall = fat * (0.86 * math.exp(-(x / middle) ** 2) + 0.10 * (1 - (abs(x) / span) ** 2) + 0.02) * min(1, w / 0.1)
            ring.append((x, tall * math.sin(a) * (1 if math.sin(a) > 0 else 0.65)))
        out.append((y, ring))
    p.loft(out, BODY, lambda q: abs(q[:, 0]) / span)


def manta():
    p = Piece("manta", "A manta ray, 3.4 m from tip to tip")
    wing(p, 0.72, -0.62, 1.70, 0.19, 0.36, 0.42, (0.95, 0.80))
    for sign in (-1, 1):  # the horns that lead water into its mouth
        p.sheet([[(sign * (0.27 - 0.05 * u - 0.05 * u * w), 0.58 + 0.36 * u, 0.02 - 0.10 * w * (1 - 0.6 * u) + 0.03 * math.sin(PI * u)) for w in (-0.5, 0, 0.5, 1)] for u in (0, 0.2, 0.4, 0.6, 0.8, 1)], 0.022, SPECIAL)
    p.tube([(0, -0.55, 0.02), (0.02, -1.0, 0.03), (-0.02, -1.5, 0.01), (0, -1.95, 0.02)], 0.026, 0.004, LEG, 8)
    paddle(p, (0, -0.50, 0.03), (0, -0.4, 0.9), 0.10, [(0, 0.12), (1, 0.03)], LEG, 0.05, 0.010, 6, 5)
    eyes(p, 0.305, 0.555, 0.015, 0.022)
    return p


def stingray():
    p = Piece("stingray", "A small stingray with blue spots, 0.45 m wide")
    wing(p, 0.24, -0.20, 0.215, 0.085, 0.075, 0.50, (2.3, 2.1), 34, 48)
    p.tube([(0, -0.16, 0.005), (0.01, -0.36, 0.010), (-0.01, -0.62, 0.012)], 0.013, 0.002, LEG, 8)
    for sign in (-1, 1):
        p.ball((sign * 0.036, 0.105, 0.050), 0.019, BODY, 3, (1, 1.3, 0.9), 0.0)
        p.ball((sign * 0.046, 0.108, 0.055), 0.0125, EYE, 2)
        paddle(p, (sign * 0.03, -0.15, 0.0), (sign * 0.5, -0.8, 0), 0.075, [(0, 0.03), (0.6, 0.04), (1, 0.015)], LEG, 0.0, 0.005, 6, 5, back=(sign * -0.8, -0.5, 0))
    return p


def shark():
    p = Piece("shark", "A reef shark, 1.7 m long", smooth=70)
    hull(p, 0.85, -0.62, [(0, 0.010), (0.06, 0.066), (0.20, 0.112), (0.38, 0.122), (0.62, 0.082), (0.86, 0.030), (1, 0.016)], [(0, 0.012), (0.08, 0.052), (0.22, 0.096), (0.40, 0.118), (0.65, 0.074), (0.88, 0.032), (1, 0.030)],
         [(0, -0.004), (0.08, -0.040), (0.24, -0.090), (0.42, -0.100), (0.66, -0.058), (0.88, -0.022), (1, -0.016)], BODY, 46, 26, u=lambda q: (0.85 - q[:, 1]) / 1.7)
    eyes(p, 0.078, 0.705, 0.024, 0.0125)
    paddle(p, (0, 0.22, 0.10), (0, -0.42, 0.90), 0.22, [(0, 0.21), (0.4, 0.13), (0.85, 0.045), (1, 0.02)], LEG, 0.05, 0.011, 12, 9)
    paddle(p, (0, -0.36, 0.045), (0, -0.55, 0.83), 0.085, [(0, 0.10), (0.6, 0.04), (1, 0.012)], LEG, 0.02, 0.008, 7, 6)
    paddle(p, (0, -0.36, -0.025), (0, -0.55, -0.83), 0.080, [(0, 0.09), (0.6, 0.04), (1, 0.012)], LEG, 0.02, 0.008, 7, 6)
    for sign in (-1, 1):
        paddle(p, (sign * 0.085, 0.36, -0.05), (sign * 0.86, -0.36, -0.34), 0.36, [(0, 0.17), (0.4, 0.12), (0.85, 0.05), (1, 0.018)], LEG, 0.06, 0.012, 12, 8)
        paddle(p, (sign * 0.050, -0.10, -0.06), (sign * 0.66, -0.55, -0.50), 0.13, [(0, 0.10), (0.6, 0.05), (1, 0.015)], LEG, 0.02, 0.008, 7, 6)
    paddle(p, (0, -0.56, 0.005), (0, -0.66, 0.75), 0.40, [(0, 0.09), (0.3, 0.10), (0.85, 0.05), (1, 0.02)], LEG, 0.02, 0.010, 14, 8)
    paddle(p, (0, -0.57, 0.0), (0, -0.50, -0.86), 0.19, [(0, 0.10), (0.5, 0.07), (1, 0.015)], LEG, 0.02, 0.009, 9, 7)
    return p


def jellyfish():
    p = Piece("jellyfish", "A jellyfish: a bell, ruffled arms, and thin threads", smooth=80)
    rng = p.rng
    around = 48
    rows = []
    for j in range(16):
        u = j / 15
        a = 0.02 + u * 1.78
        r, z = 0.17 * math.sin(min(a, PI / 2)) * (1 - 0.12 * max(a - PI / 2, 0) * 4), 0.13 * math.cos(a)
        rows.append([((r + 0.007 * u ** 4 * math.cos(16 * b)) * math.cos(b), (r + 0.007 * u ** 4 * math.cos(16 * b)) * math.sin(b), z) for b in (2 * PI * k / around for k in range(around))])
    p.sheet(rows, 0.006, BODY, closed=True)
    for i in range(4):  # ruffled arms
        a, long = i * PI / 2 + 0.4, 0.42 * rng.uniform(0.85, 1.15)
        rows = []
        for j in range(22):
            u = j / 21
            w = 0.045 * math.sin(PI * min(0.2 + 0.8 * u, 1)) + 0.014
            turn = a + 1.2 + 5.5 * u + 0.5 * math.sin(11 * u + i)  # a ribbon that twists
            rows.append([(0.03 * math.cos(a) + w * t * math.cos(turn), 0.03 * math.sin(a) + w * t * math.sin(turn), 0.06 - long * u + 0.10 * w * t * t) for t in (-1, -0.5, 0, 0.5, 1)])
        p.sheet(rows, 0.0016, SPECIAL)
    for i in range(28):
        a, long = 2 * PI * i / 28, rng.uniform(0.35, 0.75)
        q = (0.157 * math.cos(a), 0.157 * math.sin(a))
        p.tube([(q[0] * (1 - 0.15 * t), q[1] * (1 - 0.15 * t), -0.025 - long * t) for t in (i / 9 for i in range(10))], 0.0016, 0.0007, LEG, 5)
    return p


def moray():
    p = Piece("moray", "A moray eel that looks out of its hole", smooth=70)
    long = 1.0
    hull(p, 0.36, -0.64, [(0, 0.012), (0.05, 0.026), (0.12, 0.038), (0.22, 0.047), (0.5, 0.046), (1, 0.030)], [(0, 0.012), (0.05, 0.036), (0.13, 0.078), (0.24, 0.098), (0.5, 0.092), (1, 0.06)],
         [(0, 0.0), (0.05, -0.006), (0.13, -0.030), (0.24, -0.058), (0.5, -0.062), (1, -0.05)], BODY, 48, 22, u=lambda q: (0.36 - q[:, 1]) / long)
    hull(p, 0.345, 0.20, [(0, 0.010), (0.4, 0.024), (1, 0.030)], [(0, -0.002), (1, -0.006)], [(0, -0.012), (0.4, -0.026), (1, -0.048)], JAW, 14, 16, u=lambda q: (0.345 - q[:, 1]) / 0.145)
    for sign in (-1, 1):
        p.tube([(sign * 0.012, 0.352, 0.012), (sign * 0.014, 0.366, 0.020)], 0.0032, 0.0022, BODY, 7, 0, 0)
    eyes(p, 0.0235, 0.303, 0.036, 0.0085)
    return p


def octopus():
    p = Piece("octopus", "An octopus that sits on a rock with curled arms", smooth=80)
    rng = p.rng
    p.ball((0, -0.075, 0.105), 0.075, BODY, 4, (0.88, 1.25, 0.92), 0.0, (0.010, 9, 3))
    p.ball((0, 0.015, 0.075), 0.052, BODY, 4, (1.05, 1, 0.95), 0.0, (0.006, 14, 3))
    for sign in (-1, 1):
        p.ball((sign * 0.034, 0.028, 0.112), 0.021, BODY, 3, u=0.0)
        p.ball((sign * 0.044, 0.034, 0.117), 0.0125, EYE, 2)
    for i in range(8):
        a = PI / 8 + i * PI / 4 + rng.gauss(0, 0.08)
        curl, long = rng.choice((-1, 1)) * rng.uniform(2.2, 4.6), rng.uniform(0.26, 0.36)
        path, x, y, way = [], 0.020 * math.cos(a), 0.02 + 0.020 * math.sin(a), a
        for k in range(17):
            t = k / 16
            path.append((x, y, 0.062 * (1 - t) ** 3 + 0.014 + 0.018 * math.sin(6 * t + i) * t))
            x, y, way = x + long / 16 * math.cos(way), y + long / 16 * math.sin(way), a + curl * t * t
        p.tube(path, 0.027, 0.0035, LEG, 10)
        for k in range(3, 15):  # suckers along one side
            q, n = path[k], path[k + 1]
            out = (n[1] - q[1], q[0] - n[0])
            size = math.hypot(*out) or 1
            r = 0.027 * (1 - 0.87 * k / 16)
            p.ball((q[0] + out[0] / size * r * 0.85, q[1] + out[1] / size * r * 0.85, q[2] - 0.2 * r), r * 0.30, SPECIAL, 1, u=k / 16)
    return p


def eels():
    p = Piece("eels", "Garden eels that stand in the sand and catch what drifts by")
    rng = p.rng
    for i in range(22):
        a, r = i * 2.39996, 0.16 * math.sqrt(i) * rng.uniform(0.8, 1.2)
        x, y, high = r * math.cos(a), r * math.sin(a), rng.uniform(0.22, 0.42)
        p.tube([(x, y, -0.10), (x, y, 0.3 * high), (x + 0.010, y + 0.012, 0.65 * high), (x, y + 0.004, 0.90 * high), (x, y + 0.030, high), (x, y + 0.055, high - 0.004)], 0.0072, 0.0062, LEG, 9)
        for sign in (-1, 1):
            p.ball((x + sign * 0.0055, y + 0.040, high + 0.003), 0.0030, EYE, 1, u=1.0)
    return p


def cucumber():
    p = Piece("cucumber", "A sea cucumber: a fat, warty roll")
    p.tube([(0.02, 0.17, 0.028), (0.0, 0.08, 0.036), (-0.015, 0, 0.036), (0.0, -0.09, 0.035), (0.03, -0.17, 0.028)], 0.043, 0.036, BODY, 18)
    for i in range(90):
        t, a = p.rng.random(), p.rng.uniform(-0.3, PI + 0.3)
        y = 0.165 - 0.33 * t
        x = soft([(0, 0.02), (0.25, 0), (0.5, -0.015), (0.75, 0), (1, 0.03)], t)
        p.ball((x + 0.037 * math.cos(a), y, 0.034 + 0.035 * math.sin(a)), p.rng.uniform(0.004, 0.009), SPECIAL, 1, (1, 1, 1.3), t)
    return p


def slug():
    p = Piece("slug", "A sea slug with a ruffled skirt, horns, and a tuft of gills", smooth=80)
    hull(p, 0.034, -0.036, [(0, 0.004), (0.3, 0.0105), (0.7, 0.0095), (1, 0.002)], [(0, 0.007), (0.4, 0.0165), (0.8, 0.012), (1, 0.003)], [(0, 0.0), (1, 0.0)], BODY, 18, 16, u=lambda q: q[:, 0] * 0)
    rows = []
    for j in range(5):
        u = j / 4
        rows.append([((0.0085 + 0.0125 * u) * math.cos(b) * (1 - 0.1 * math.sin(b)), (0.026 + 0.014 * u) * math.sin(b), 0.0085 - 0.0045 * u + 0.0030 * u * math.sin(9 * b)) for b in (2 * PI * k / 72 for k in range(72))])
    p.sheet(rows, 0.0012, SPECIAL, closed=True)
    for sign in (-1, 1):
        p.tube([(sign * 0.0045, 0.024, 0.011), (sign * 0.0065, 0.028, 0.021)], 0.0018, 0.0010, LEG, 8)
    for i in range(7):
        a = 2 * PI * i / 7
        p.tube([(0, -0.018, 0.013), (0.005 * math.cos(a), -0.018 + 0.005 * math.sin(a), 0.020), (0.010 * math.cos(a), -0.018 + 0.010 * math.sin(a), 0.023)], 0.0016, 0.0005, LEG, 6)
    return p


def pieces():
    yield from (crab(), shrimp(), starfish("starfish_1", 5, 0.13, 0.019, 9), starfish("starfish_2", 5, 0.12, 0.034, 5), urchin(), clam(), turtle(), manta(), stingray(), shark(), jellyfish(), moray(), octopus(), eels(), cucumber(), slug())
