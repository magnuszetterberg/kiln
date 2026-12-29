"""Furniture and fittings. Each stands on z = 0 at its own origin, except for what is built into the kitchen."""
import math
import random

from plan import *
from shapes import bar, box, num, prism, tup

GAP = 0.0006


def soft(x0, y0, z0, x1, y1, z1, r, rot=None):
    turn = f"|rot({','.join(num(v) for v in rot)})" if rot else ""
    c = ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)
    return f"box({num(x1 - x0)},{num(y1 - y0)},{num(z1 - z0)})|bevel(all,{num(r)},segs=3){turn}|move({','.join(num(v) for v in c)})"


def rounded(sizes):
    """A loft through rectangles with round corners: (z, length, width, radius)."""
    return "loft([" + ",".join(f"({num(z)},rect2d({num(a)},{num(b)},r={num(r)},segs=8))" for z, a, b, r in sizes) + "])"


def oval(sizes):
    """A loft through ellipses: (z, rx, ry, y)."""
    return "loft([" + ",".join(f"({num(z)},ellipse2d({num(rx)},{num(ry)},at=(0,{num(y)}),segs=32))" for z, rx, ry, y in sizes) + "])"


def furniture(piece):
    p = piece("table", "A plain dining table")
    for i in range(5):
        p.add("dark_wood", box(-0.80, -0.44 + 0.176 * i, 0.725, 0.80, -0.44 + 0.176 * (i + 1) - 0.0015, 0.752))
    p.add("dark_wood", box(-0.70, -0.36, 0.63, 0.70, -0.338, 0.7245), box(-0.70, 0.338, 0.63, 0.70, 0.36, 0.7245), box(-0.70, -0.337, 0.63, -0.678, 0.337, 0.7245), box(0.678, -0.337, 0.63, 0.70, 0.337, 0.7245))
    for x in (-0.665, 0.665):
        for y in (-0.325, 0.325):
            p.add("dark_wood", f"loft([(0.0005,rect2d(0.040,0.040)),(0.45,rect2d(0.05,0.05)),(0.629,rect2d(0.062,0.062))])|move({num(x)},{num(y)},0)")

    p = piece("chair", "A wooden chair with a slatted back")
    p.add("dark_wood", box(-0.21, -0.20, 0.435, 0.21, 0.21, 0.457))
    for x in (-0.18, 0.18):
        p.add("dark_wood", box(x - 0.018, -0.19, 0.0005, x + 0.018, -0.154, 0.4345), bar((x, 0.215, 0.0205), (x, 0.232, 0.46), 0.036, 0.034), bar((x, 0.2325, 0.4615), (x, 0.31, 0.96), 0.034, 0.030))
        p.add("dark_wood", box(x - 0.009, -0.153, 0.18, x + 0.009, 0.200, 0.205))
    p.add("dark_wood", box(-0.161, -0.182, 0.375, 0.161, -0.164, 0.4345), box(-0.170, -0.012, 0.183, 0.170, 0.012, 0.202))
    p.add("dark_wood", box(-0.162, 0.292, 0.86, 0.162, 0.310, 0.945, (-9, 0, 0)), box(-0.162, 0.250, 0.59, 0.162, 0.265, 0.63, (-9, 0, 0)))
    p.add("dark_wood", *(bar((x, 0.2605, 0.634), (x, 0.297, 0.862), 0.026, 0.009) for x in (-0.09, 0.0, 0.09)))

    p = piece("armchair", "An old armchair with sagging cushions", smooth=50)
    p.add("cloth", soft(-0.36, -0.36, 0.14, 0.36, 0.34, 0.31, 0.03), soft(-0.262, -0.385, 0.312, 0.262, 0.20, 0.44, 0.05, (3, 0, 0)))
    p.add("cloth", soft(-0.42, -0.38, 0.13, -0.27, 0.36, 0.60, 0.055), soft(0.27, -0.38, 0.13, 0.42, 0.36, 0.60, 0.055), soft(-0.36, 0.21, 0.32, 0.36, 0.41, 0.98, 0.07, (-10, 0, 0)))
    p.add("dark_wood", *(box(x - 0.022, y - 0.022, 0.0005, x + 0.022, y + 0.022, 0.129) for x in (-0.33, 0.33) for y in (-0.31, 0.29)))

    p = piece("side_table", "A small round table")
    p.add("dark_wood", "cyl(0.26,0.022,segs=40)|move(0,0,0.589)", f"revolve([(0,0.07),(0.03,0.07),(0.022,0.14),(0.034,0.24),(0.018,0.33),(0.026,0.5),(0.05,0.576),(0,0.576)],segs=16)")
    p.add("dark_wood", *(f"box(0.24,0.03,0.035)|rot(0,14,0)|move(0.147,0,0.047)|rot(0,0,{a})" for a in (30, 150, 270)))

    p = piece("wardrobe", "A wardrobe. One door is gone from its hinges")
    w, d, h = 1.10, 0.52, 1.95
    p.add("dark_wood", box(-w / 2, -d / 2, 0.0005, -w / 2 + 0.022, d / 2, h), box(w / 2 - 0.022, -d / 2, 0.0005, w / 2, d / 2, h), box(-w / 2 + 0.0225, d / 2 - 0.012, 0.08, w / 2 - 0.0225, d / 2, h - 0.02),
          box(-w / 2 + 0.0225, -d / 2 + 0.024, 0.08, w / 2 - 0.0225, d / 2 - 0.0125, 0.10), box(-w / 2 + 0.0225, -d / 2 + 0.024, 1.62, w / 2 - 0.0225, d / 2 - 0.0125, 1.638), box(-w / 2 - 0.03, -d / 2 - 0.03, h + GAP, w / 2 + 0.03, d / 2, h + 0.03),
          box(-w / 2 - 0.05, -d / 2 - 0.05, h + 0.0305, w / 2 + 0.05, d / 2, h + 0.055), box(-w / 2 + 0.0225, -d / 2 + 0.002, 0.0005, w / 2 - 0.0225, -d / 2 + 0.02, 0.0795))
    p.add("iron", "cyl(0.011,1.05,segs=10,axis=x)|move(0,0,1.54)")
    p = piece("wardrobe_door", "A door of the wardrobe, with its hinge at the origin")
    a, b, low, high = 0.002, 0.526, 0.09, 1.94
    p.add("dark_wood", box(a, -0.011, low, a + 0.075, 0.011, high), box(b - 0.075, -0.011, low, b, 0.011, high), box(a + 0.0756, -0.011, low, b - 0.0756, 0.011, low + 0.10), box(a + 0.0756, -0.011, high - 0.09, b - 0.0756, 0.011, high),
          box(a + 0.0756, -0.005, low + 0.1006, b - 0.0756, 0.004, high - 0.0906))
    p.add("brass", f"sphere(0.014,segs=14)|move({num(b - 0.035)},-0.0245,1.0)")

    p = piece("bed_double", "The frame of a double bed, with its slats")
    for y, high in ((1.02, 1.12), (-1.02, 0.66)):
        p.add("dark_wood", box(-0.74, y - 0.03, 0.0005, -0.68, y + 0.03, high), box(0.68, y - 0.03, 0.0005, 0.74, y + 0.03, high), box(-0.6795, y - 0.012, 0.24, 0.6795, y + 0.012, high - 0.10), box(-0.6795, y - 0.022, high - 0.0995, 0.6795, y + 0.022, high - 0.03))
        p.add("dark_wood", *(f"sphere(0.034,segs=16)|move({x},{num(y)},{num(high + 0.0348)})" for x in (-0.71, 0.71)))
    p.add("dark_wood", box(-0.735, -0.9895, 0.22, -0.708, 0.9895, 0.36), box(0.708, -0.9895, 0.22, 0.735, 0.9895, 0.36))
    for i in range(12):
        if i not in (4, 9):
            p.add("pine", box(-0.7075, -0.95 + 0.16 * i, 0.262, 0.7075, -0.95 + 0.16 * i + 0.08, 0.28))
    p.add("pine", box(-0.62, -0.31, 0.03, 0.60, -0.23, 0.048, (0, 12, 5)))
    p = piece("mattress", "A sagging mattress with stains", smooth=60)
    p.line('_m = box(1.40,1.96,0.17)|bevel(all,0.045,segs=3)|subsurf(levels=2,crease=true)|deform("noise",amount=0.03,scale=2.2,octaves=2,seed=5)')
    p.use("cloth", "_m")

    p = piece("bed_child", "A child's bed, without a mattress")
    for y, high in ((0.82, 0.86), (-0.82, 0.58)):
        p.add("pine", box(-0.42, y - 0.022, 0.0005, -0.376, y + 0.022, high), box(0.376, y - 0.022, 0.0005, 0.42, y + 0.022, high), box(-0.3755, y - 0.012, high - 0.09, 0.3755, y + 0.012, high - 0.02), box(-0.3755, y - 0.012, 0.24, 0.3755, y + 0.012, 0.32))
        p.add("pine", *(box(-0.30 + 0.12 * i - 0.011, y - 0.008, 0.3206, -0.30 + 0.12 * i + 0.011, y + 0.008, high - 0.0906) for i in range(6) if (y, i) != (0.82, 3)))
    p.add("pine", box(-0.415, -0.7975, 0.22, -0.392, 0.7975, 0.33), box(0.392, -0.7975, 0.22, 0.415, 0.7975, 0.33))
    p.add("pine", *(box(-0.3915, -0.76 + 0.17 * i, 0.262, 0.3915, -0.76 + 0.17 * i + 0.07, 0.278) for i in range(9) if i not in (3, 7)))

    p = piece("bed_iron", "A narrow iron bed with its springs", smooth=50)
    pipe = lambda a, b, r: f"tube([{tup(a)},{tup(b)}],r={num(r)})"
    for y, high in ((0.95, 1.02), (-0.95, 0.78)):
        p.add("rust", f"tube([(-0.43,{y},0.0005),(-0.43,{y},{high - 0.12}),(-0.40,{y},{high - 0.04}),(-0.32,{y},{high}),(0.32,{y},{high}),(0.40,{y},{high - 0.04}),(0.43,{y},{high - 0.12}),(0.43,{y},0.0005)],r=0.015)")
        p.add("rust", pipe((-0.4145, y, 0.34), (0.4145, y, 0.34), 0.010), *(pipe((x, y, 0.3505), (x, y, high - 0.0155), 0.006) for x in (-0.24, -0.12, 0.0, 0.12, 0.24)))
    p.add("rust", pipe((-0.43, -0.934, 0.30), (-0.43, 0.934, 0.30), 0.012), pipe((0.43, -0.934, 0.30), (0.43, 0.934, 0.30), 0.012))
    p.add("rust", *(pipe((x, -0.90, 0.300 - 0.03 * math.cos(x * 3.6)), (x, 0.90, 0.300 - 0.03 * math.cos(x * 3.6)), 0.0028) for x in [-0.36 + 0.08 * i for i in range(10)]))
    p.add("rust", *(pipe((-0.4175, y, 0.306), (0.4175, y, 0.306), 0.0035) for y in [-0.85 + 0.17 * i for i in range(11)]))

    kitchen(piece)
    bathroom(piece)

    p = piece("lamp", "A bulb on a cord, below a small enamelled shade", smooth=50)
    p.add("wire", "cyl(0.0032,0.42,segs=8)|move(0,0,-0.225)", "cyl(0.045,0.018,segs=20)|move(0,0,-0.0095)", "cyl(0.018,0.06,segs=14)|move(0,0,-0.4655)")
    p.add("enamel", "revolve([(0.0205,-0.455),(0.05,-0.462),(0.13,-0.535),(0.132,-0.539),(0.127,-0.537),(0.048,-0.466),(0.0205,-0.459)],segs=36)")
    p.add("bulb", "revolve([(0,-0.4965),(0.013,-0.4965),(0.016,-0.512),(0.028,-0.545),(0.030,-0.562),(0.024,-0.582),(0,-0.592)],segs=20)")

    p = piece("picture", "A picture frame that fell off the wall")
    w, h = 0.46, 0.58
    p.add("dark_wood", box(-w / 2, -0.012, 0, -w / 2 + 0.045, 0.012, h), box(w / 2 - 0.045, -0.012, 0, w / 2, 0.012, h), box(-w / 2 + 0.0455, -0.012, 0, w / 2 - 0.0455, 0.012, 0.045), box(-w / 2 + 0.0455, -0.012, h - 0.045, w / 2 - 0.0455, 0.012, h))
    p.add("paper", box(-w / 2 + 0.0455, -0.002, 0.0455, w / 2 - 0.0455, 0.004, h - 0.0455))

    p = piece("trunk", "A travelling trunk")
    p.add("dark_wood", box(-0.42, -0.24, 0.0005, 0.42, 0.24, 0.34), box(-0.425, -0.245, 0.342, 0.425, 0.245, 0.45))
    p.add("rust", *(box(x - 0.02, -0.249, 0.02, x + 0.02, -0.2406, 0.335) for x in (-0.28, 0.28)), *(box(x - 0.02, -0.2485, 0.345, x + 0.02, -0.2456, 0.445) for x in (-0.28, 0.28)), box(-0.035, -0.252, 0.29, 0.035, -0.2406, 0.338))

    p = piece("crate", "A crate made of slats")
    for y in (-0.19, 0.19):
        p.add("pine", *(box(-0.28, y - 0.007, 0.005 + 0.105 * i, 0.28, y + 0.007, 0.095 + 0.105 * i) for i in range(3)))
    for x in (-0.272, 0.272):
        p.add("pine", *(box(x - 0.008, -0.1825, 0.005 + 0.105 * i, x + 0.008, 0.1825, 0.095 + 0.105 * i) for i in range(3)))
    p.add("pine", *(box(-0.2635, -0.18 + 0.092 * i, 0.006, 0.2635, -0.18 + 0.092 * i + 0.082, 0.018) for i in range(4)))

    p = piece("coat_rack", "A board with hooks for coats. Its back is on y = 0")
    p.add("dark_wood", box(-0.45, -0.022, 0, 0.45, -0.0005, 0.11))
    p.add("iron", *(f"tube([({x},-0.0225,0.075),({x},-0.05,0.07),({x},-0.075,0.09),({x},-0.08,0.115)],r=0.005)" for x in (-0.33, -0.11, 0.33)))

    p = piece("toy_blocks", "Wooden blocks that a child left on the floor")
    rng = random.Random(2)
    for x, y, z, turn in ((0, 0, 0, 12), (0.075, 0.02, 0, -20), (0.035, 0.012, 0.0505, 31), (0.21, -0.12, 0, 50), (-0.14, 0.10, 0, 5), (-0.02, -0.19, 0, 70), (0.30, 0.09, 0, 33)):
        p.add("pine", box(x - 0.025, y - 0.025, z + 0.0005, x + 0.025, y + 0.025, z + 0.0495, (0, 0, turn)))


def kitchen(piece):
    """The kitchen is built in, so these are in the place where they stand in the house."""
    top, deep = 0.88, 0.56
    p = piece("counter", "The kitchen cupboards along the north and east walls. Doors are missing, and one hangs askew")
    y0, y1, x0, x1 = 8.4 - deep, 8.383, 6.12, 8.783
    ex = 8.8 - deep  # the front of the part along the east wall
    # Worktop, with a hole for the sink
    sink = (6.88, 7.62)
    p.add("worktop", box(x0 - 0.02, y0 - 0.025, top - 0.032, sink[0] - 0.001, y1, top), box(sink[1] + 0.001, y0 - 0.025, top - 0.032, x1, y1, top), box(ex - 0.025, 6.08, top - 0.032, x1, y0 - 0.0265, top, (0, 0.0, 0)))
    p.add("cupboard", box(x0, y0, 0.09, x0 + 0.02, y1, top - 0.033), box(x0 + 0.03, y0 + 0.06, 0.001, ex + 0.06, y0 + 0.078, 0.0895), box(ex + 0.06, 6.12, 0.001, ex + 0.078, y0 + 0.0595, 0.0895), box(ex, 6.10, 0.09, x1, 6.12, top - 0.033))
    p.add("cupboard", box(x0 + 0.0205, y0 + 0.02, 0.09, x1, y1, 0.108), box(ex + 0.02, 6.1205, 0.09, x1, y0 + 0.0195, 0.108), box(x0 + 0.0205, y1 - 0.01, 0.1085, x1, y1, top - 0.033))
    rail = (top - 0.075, top - 0.0325)
    p.add("cupboard", box(x0 + 0.0205, y0, rail[0], ex - 0.0005, y0 + 0.02, rail[1]), box(ex, 6.1205, rail[0], ex + 0.02, y0 + 0.0195, rail[1]))
    posts = [x0 + 0.0205, 6.86, 7.62, ex - 0.045]
    p.add("cupboard", *(box(x, y0, 0.1085, x + 0.04, y0 + 0.02, rail[0] - GAP) for x in posts))
    side = [6.1205, 6.66, 7.22, y0 - 0.045]
    p.add("cupboard", *(box(ex, y, 0.1085, ex + 0.02, y + 0.04, rail[0] - GAP) for y in side))
    door = lambda a, b, rot=None, push=0.0, drop=0.0: (box(a + 0.003, y0 - 0.020 - push, 0.112 - drop, b - 0.003, y0 - 0.001 - push, rail[0] - 0.003 - drop, rot))
    p.add("cupboard", door(posts[0] + 0.04, posts[1]), door(posts[1] + 0.04, 7.258), door(7.262, posts[2], (0, 5.5, 0), 0.004, 0.022))
    p.add("cupboard", box(ex - 0.020, side[0] + 0.043, 0.112, ex - 0.001, side[1] - 0.003, rail[0] - 0.003), box(ex - 0.020, side[2] + 0.043, 0.112, ex - 0.001, side[3] - 0.003, rail[0] - 0.003))
    p.add("brass", *(f"sphere(0.013,segs=12)|move({num(x)},{num(y0 - 0.034)},0.62)" for x in (6.80, 7.20)), f"sphere(0.013,segs=12)|move({num(ex - 0.034)},6.62,0.62)")

    p = piece("sink", "The kitchen sink, with its tap", smooth=40)
    a, b, f, g = sink[0] + 0.002, sink[1] - 0.002, y0 - 0.045, y1 - 0.13
    p.line(f"_bowl = (box({num(b - a)},{num(g - f)},0.23)|bevel(all,0.014,segs=2)) | cut(loft([(-0.085,rect2d({num(b - a - 0.14)},{num(g - f - 0.14)},r=0.05,segs=6)),(-0.06,rect2d({num(b - a - 0.09)},{num(g - f - 0.09)},r=0.05,segs=6)),(0.2,rect2d({num(b - a - 0.07)},{num(g - f - 0.07)},r=0.05,segs=6))])) | cut(cyl(0.022,0.2,segs=20),at=(0,0,-0.09))")
    p.line(f"_bowl = _bowl | move({num((a + b) / 2)},{num((f + g) / 2)},{num(top + 0.022 - 0.115)})")
    p.use("porcelain", "_bowl")
    p.add("porcelain", box(a, g + 0.001, top - 0.02, b, y1 - 0.0, top + 0.018))
    m = (a + b) / 2
    p.add("chrome", f"tube([({num(m)},{num(g + 0.055)},{num(top + 0.0185)}),({num(m)},{num(g + 0.055)},{num(top + 0.15)}),({num(m)},{num(g + 0.03)},{num(top + 0.19)}),({num(m)},{num(g - 0.04)},{num(top + 0.20)}),({num(m)},{num(g - 0.12)},{num(top + 0.185)}),({num(m)},{num(g - 0.14)},{num(top + 0.15)})],r=0.011)")
    for s in (-0.10, 0.10):
        p.add("chrome", f"cyl(0.014,0.05,segs=14)|move({num(m + s)},{num(g + 0.055)},{num(top + 0.044)})", f"box(0.062,0.012,0.010)|rot(0,0,{20 if s < 0 else 65})|move({num(m + s)},{num(g + 0.055)},{num(top + 0.0747)})", f"box(0.012,0.062,0.010)|rot(0,0,{20 if s < 0 else 65})|move({num(m + s)},{num(g + 0.055)},{num(top + 0.0855)})")

    p = piece("stove", "A cast iron stove. Its back is toward +Y", smooth=40)
    p.add("stove", box(-0.36, -0.30, 0.20, 0.36, 0.28, 0.76), box(-0.40, -0.34, 0.7606, 0.40, 0.30, 0.795))
    p.add("stove", *(f"loft([(0.0005,rect2d(0.05,0.05)),(0.09,rect2d(0.035,0.035)),(0.1995,rect2d(0.075,0.075))])|move({x},{y},0)" for x in (-0.31, 0.31) for y in (-0.25, 0.23)))
    p.add("stove", box(-0.17, -0.324, 0.27, 0.33, -0.3006, 0.65), box(-0.33, -0.318, 0.46, -0.20, -0.3006, 0.65), box(-0.33, -0.318, 0.27, -0.20, -0.3006, 0.42))
    p.add("stove", *(f"cyl({r},0.010,segs=32)|move({x},{y},0.8006)" for x, y, r in ((-0.20, -0.17, 0.105), (0.17, -0.17, 0.12), (-0.20, 0.13, 0.095), (0.17, 0.13, 0.085))))
    p.add("chrome", "tube([(-0.12,-0.355,0.605),(0.28,-0.355,0.605)],r=0.009)", *(box(x - 0.006, -0.3455, 0.599, x + 0.006, -0.3246, 0.611) for x in (-0.09, 0.25)))
    p.add("rust", "cyl(0.062,1.20,segs=24)|move(0,0.20,1.3965)", "cyl(0.066,0.05,segs=24)|move(0,0.20,1.45)", "sphere(0.0645,segs=24)|move(0,0.20,2.062)", "cyl(0.060,0.16,segs=24,axis=y)|move(0,0.3455,2.062)", "cyl(0.10,0.008,segs=28,axis=y)|move(0,0.392,2.062)")

    p = piece("pantry", "The pantry cupboard, with bare shelves behind an open door")
    a0, a1, b0, b1, h = 4.803, 5.24, 4.95, 6.22, 2.12
    p.add("cupboard", box(a0, b0, 0.0005, a1, b0 + 0.022, h), box(a0, b1 - 0.022, 0.0005, a1, b1, h), box(a0, b0 + 0.0225, 0.08, a0 + 0.012, b1 - 0.0225, h - 0.001), box(a0, b0 - 0.02, h + GAP, a1 + 0.03, b1 + 0.02, h + 0.03))
    p.add("cupboard", *(box(a0 + 0.0125, b0 + 0.0225, z, a1 - 0.03, b1 - 0.0225, z + 0.02, (0, 0, 0)) for z in (0.08, 0.52, 0.92, 1.30, 1.68)), box(a1 - 0.02, b0 + 0.0225, 0.0005, a1, b1 - 0.0225, 0.0795))
    middle = (b0 + b1) / 2
    p.add("cupboard", box(a1 - 0.02, middle - 0.02, 0.0805, a1, middle + 0.02, h - 0.0406), box(a1 - 0.02, b0 + 0.0225, h - 0.04, a1, b1 - 0.0225, h - 0.0005))
    p = piece("pantry_door", "A door of the pantry, with its hinge at the origin", )
    w, low, high = middle - b0 - 0.045, 0.085, h - 0.045
    p.add("cupboard", box(0.002, -0.010, low, 0.07, 0.010, high), box(w - 0.068, -0.010, low, w, 0.010, high), *(box(0.0706, -0.010, z0, w - 0.0686, 0.010, z1) for z0, z1 in ((low, low + 0.09), (1.0, 1.07), (high - 0.08, high))),
          *(box(0.0706, -0.004, z0, w - 0.0686, 0.004, z1) for z0, z1 in ((low + 0.0906, 0.9994), (1.0706, high - 0.0806))))
    p.add("brass", f"sphere(0.013,segs=12)|move({num(w - 0.034)},-0.0235,1.12)", f"sphere(0.013,segs=12)|move({num(w - 0.034)},0.0235,1.12)")

    p = piece("jars", "Glass jars and tins that were left in the pantry", smooth=40)
    jar = lambda r, h: f"revolve([(0,0),({r},0),({r},{num(h * 0.78)}),({num(r * 0.75)},{num(h * 0.88)}),({num(r * 0.75)},{num(h)}),(0,{num(h)})],segs=20)"
    for x, y, z, r, h_ in ((5.02, 5.15, 0.9405, 0.045, 0.16), (4.98, 5.27, 0.9405, 0.04, 0.13), (5.05, 5.95, 1.3205, 0.05, 0.12), (5.0, 5.1, 1.7005, 0.05, 0.14), (4.95, 5.3, 1.7005, 0.045, 0.17)):
        p.add("rust", f"{jar(r, h_)}|move({x},{y},{num(z)})")


def bathroom(piece):
    p = piece("bathtub", "A tub on four feet. Its long side is along X", smooth=50)
    p.line("_shell = " + rounded([(0.13, 1.06, 0.40, 0.19), (0.15, 1.16, 0.48, 0.23), (0.22, 1.30, 0.58, 0.28), (0.40, 1.43, 0.67, 0.325), (0.545, 1.47, 0.70, 0.34), (0.552, 1.545, 0.775, 0.38), (0.570, 1.565, 0.795, 0.39), (0.588, 1.55, 0.78, 0.383), (0.594, 1.51, 0.74, 0.363)]))
    p.line("_shell = _shell | cut(" + rounded([(0.165, 0.98, 0.33, 0.155), (0.19, 1.10, 0.42, 0.20), (0.26, 1.24, 0.525, 0.25), (0.42, 1.37, 0.61, 0.295), (0.60, 1.42, 0.65, 0.315)]) + ") | cut(cyl(0.022,0.2,segs=18),at=(0.40,0,0.15))")
    p.use("enamel", "_shell")
    for x in (-0.46, 0.46):
        for y in (-0.19, 0.19):
            sx, sy = (1 if x > 0 else -1), (1 if y > 0 else -1)
            p.add("iron", f"loft([(0.0005,ellipse2d(0.034,0.030,segs=14)),(0.03,ellipse2d(0.030,0.026,segs=14)),(0.07,ellipse2d(0.018,0.016,segs=14)),(0.16,ellipse2d(0.036,0.030,segs=14))])|move({x + sx * 0.02},{y + sy * 0.015},0)")
    p.add("chrome", "tube([(0.79,-0.05,0.3),(0.79,-0.05,0.66),(0.755,-0.05,0.70),(0.70,-0.05,0.70),(0.67,-0.05,0.675)],r=0.011)", "tube([(0.79,0.05,0.0005),(0.79,0.05,0.66),(0.755,0.05,0.70),(0.70,0.05,0.70),(0.67,0.05,0.675)],r=0.011)")

    p = piece("basin", "A washbasin on a pedestal. Its back is on y = 0", smooth=45)
    p.line("_bowl = " + rounded([(0.66, 0.20, 0.18, 0.08), (0.72, 0.40, 0.32, 0.12), (0.79, 0.53, 0.42, 0.10), (0.815, 0.55, 0.44, 0.09), (0.822, 0.54, 0.43, 0.09)]) + "|cut(" + oval([(0.70, 0.08, 0.06, -0.02), (0.73, 0.17, 0.115, -0.02), (0.78, 0.205, 0.14, -0.02), (0.83, 0.215, 0.148, -0.02)]) + ")|move(0,-0.224,0)")
    p.use("porcelain", "_bowl")
    p.add("porcelain", oval([(0.0005, 0.125, 0.105, 0), (0.04, 0.115, 0.095, 0), (0.10, 0.075, 0.07, 0), (0.50, 0.07, 0.065, 0), (0.659, 0.095, 0.085, 0)]) + "|move(0,-0.224,0)", box(-0.265, -0.022, 0.823, 0.265, -0.001, 0.90))
    for x in (-0.17, 0.17):
        p.add("chrome", f"cyl(0.013,0.05,segs=14)|move({x},-0.052,0.8485)", f"box(0.05,0.011,0.010)|rot(0,0,{int(x * 200)})|move({x},-0.052,0.8791)")
        p.add("chrome", f"tube([({num(x * 0.55)},-0.055,0.8225),({num(x * 0.55)},-0.055,0.875),({num(x * 0.55)},-0.085,0.892),({num(x * 0.55)},-0.125,0.880)],r=0.008)")

    p = piece("lavatory", "A toilet with its cistern. Its back is on y = 0", smooth=45)
    p.line("_bowl = " + oval([(0.0005, 0.115, 0.17, 0.03), (0.05, 0.105, 0.155, 0.03), (0.16, 0.095, 0.14, 0.02), (0.27, 0.13, 0.19, 0), (0.36, 0.180, 0.235, 0), (0.395, 0.186, 0.242, 0), (0.402, 0.18, 0.236, 0)]) + "|cut(" + oval([(0.20, 0.045, 0.06, 0.02), (0.28, 0.09, 0.13, 0.0), (0.37, 0.140, 0.195, 0), (0.41, 0.145, 0.20, 0)]) + ")|move(0,-0.45,0)")
    p.use("porcelain", "_bowl")
    p.add("porcelain", soft(-0.215, -0.195, 0.46, 0.215, -0.008, 0.80, 0.02), soft(-0.23, -0.21, 0.801, 0.23, -0.002, 0.835, 0.010), box(-0.10, -0.206, 0.20, 0.10, -0.008, 0.459))
    p.add("dark_wood", "extrude2d(ellipse2d(0.190,0.246,segs=36),0.4035,0.421,holes=[ellipse2d(0.115,0.165,segs=36)])|move(0,-0.452,0)")
    p.add("chrome", "tube([(-0.2155,-0.15,0.74),(-0.235,-0.15,0.74),(-0.24,-0.19,0.735)],r=0.006)", "tube([(0.17,-0.05,0.0005),(0.17,-0.05,0.4595)],r=0.008)")

    p = piece("bath_cabinet", "A small cabinet over the basin. Its back is on y = 0")
    p.add("cupboard", box(-0.21, -0.13, 0, 0.21, -0.0005, 0.018), box(-0.21, -0.13, 0.50, 0.21, -0.0005, 0.518), box(-0.21, -0.13, 0.0186, -0.194, -0.0005, 0.4994), box(0.194, -0.13, 0.0186, 0.21, -0.0005, 0.4994), box(-0.1935, -0.008, 0.0186, 0.1935, -0.0005, 0.4994), box(-0.1935, -0.12, 0.25, 0.1935, -0.0085, 0.26))
    p.add("cupboard", "box(0.40,0.018,0.505)|move(0.20,0,0)|rot(0,3,-62)|move(-0.208,-0.142,0.258)")
