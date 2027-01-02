"""Paints branches of many small twigs, from the twigs that TreeGen made, for the spruces that stand a bit away.

    python3 tools/make_sprays.py

Needs Pillow and NumPy. TreeGen makes simpler trees with fewer and larger sheets, each with the picture of one twig. So its needles
grow to 5 cm, and a branch looks like one broad leaf. Here each sheet gets about 50 twigs with needles of the right size.
Afterwards, tools/match_trees.py makes the billboards again.
"""
import math
import random
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent.parent / "textures"
SIDE, SMALL = 1024, 400  # pixels of one of the four branches, and of one twig on it
color = Image.open(HERE / "treegen_spruce_leaf_color.png").convert("RGBA")
normal = Image.open(HERE / "treegen_spruce_leaf_normal.jpg").convert("RGB")
half = color.width // 2
twigs = [(im.crop((x, y, x + half, y + half)) for im in (color, normal)) for x in (0, half) for y in (0, half)]
twigs = [(np.asarray(a, "f4") / 255, np.asarray(b, "f4") / 255 * 2 - 1) for a, b in twigs]


def lay(rgba, bumps, twig, x, y, turn, size, light, flip):
    """One twig whose stem begins at a place of the branch and points down, turned to the side by some degrees."""
    a, b = twig
    a = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], 2)  # or the color around the needles would show at their edges
    a, b = (np.concatenate([p, np.zeros((half, half, 4 - p.shape[2]), "f4")], 2) for p in (a, b * a[..., 3:]))
    c, s, k = math.cos(math.radians(turn)), math.sin(math.radians(turn)), half / size
    reach = int(size * 1.1)
    x0, x1, y0, y1 = max(0, int(x) - reach), min(SIDE, int(x) + reach), max(0, int(y) - reach), min(SIDE, int(y) + reach)
    if x0 >= x1 or y0 >= y1:
        return
    # From a pixel of the branch to one of the twig
    ox, oy = x0 - x, y0 - y
    f = (-1 if flip else 1) * k / 0.36  # slender, as twigs of spruces are
    numbers = (f * c, f * s, f * (c * ox + s * oy) + half / 2, -k * s, k * c, k * (-s * ox + c * oy))
    def turned(p):
        planes = [Image.fromarray(p[..., i]) for i in range(4)]
        return np.stack([np.asarray(q.transform((x1 - x0, y1 - y0), Image.AFFINE, numbers, Image.BICUBIC)) for q in planes], 2)
    a, b = turned(a), turned(b)
    share = a[..., 3:].clip(0, 1)
    part = (slice(y0, y1), slice(x0, x1))
    rgba[part] = rgba[part] * (1 - share) + np.concatenate([a[..., :3].clip(0, 1) * light, share], 2)
    nx, ny = b[..., 0] * (-1 if flip else 1), -b[..., 1]
    bumps[part] = bumps[part] * (1 - share) + np.stack([nx * c - ny * s, -(nx * s + ny * c), b[..., 2]], 2)


def branch(seed):
    rng = random.Random(seed)
    rgba, bumps = np.zeros((SIDE, SIDE, 4), "f4"), np.zeros((SIDE, SIDE, 3), "f4")
    stem = lambda t: (SIDE * (0.5 + 0.035 * math.sin(2.2 * t + seed)), SIDE * 0.87 * t)
    places = []
    for i in range(13):
        for side in (-1, 1):
            t = (i + rng.uniform(0.15, 0.85)) / 13.6
            x, y = stem(t)
            turn = side * (rng.uniform(50, 68) - 26 * t)
            # Longest a bit below the start, and then shorter and shorter, so that the branch ends in a point
            long = SIDE * 0.45 * min(1, 0.45 + 1.9 * t) * (1 - 0.78 * t) * rng.uniform(0.75, 1.2)
            # A side branch: twigs one after the other, which hang a bit
            for n in range(3):
                a = math.radians(turn)
                places.append((x - math.sin(a) * long * 0.40 * n, y + math.cos(a) * long * 0.40 * n, turn - side * 7 * n + rng.uniform(-9, 9), long * rng.uniform(0.60, 0.74)))
    for n in range(5):
        places.append((*stem(0.19 * n), rng.uniform(-10, 10), SMALL * (0.72 - 0.07 * n)))
    rng.shuffle(places)
    for i, (x, y, turn, size) in enumerate(places):
        # Those below are darker, because little light gets to them
        lay(rgba, bumps, rng.choice(twigs), x, y, turn, size, (0.50 + 0.62 * i / len(places)) * rng.uniform(0.9, 1.1), rng.random() < 0.5)
    return rgba, bumps


whole, bumps = np.zeros((2 * SIDE, 2 * SIDE, 4), "f4"), np.zeros((2 * SIDE, 2 * SIDE, 3), "f4")
for k in range(4):
    part = (slice(k // 2 * SIDE, (k // 2 + 1) * SIDE), slice(k % 2 * SIDE, (k % 2 + 1) * SIDE))
    whole[part], bumps[part] = branch(3 + k)
before, now = [float((np.asarray(p)[..., 3] > limit).mean()) for p, limit in ((color, 110), (whole, 0.43))]
print(f"needles cover {now:.2f} of the picture, and {before:.2f} of that of TreeGen")
seen = whole[..., 3:]
# The color of the needles goes on where there are none, or smaller images would have dark edges
mean = whole[..., :3].sum((0, 1)) / seen.sum()
rgb = np.where(seen > 0.02, whole[..., :3] / np.maximum(seen, 0.02), mean)
rgb = rgb * np.minimum(1, seen * 3) + mean * (1 - np.minimum(1, seen * 3))
bumps[..., 2] += 0.02 + (1 - seen[..., 0])
bumps /= np.linalg.norm(bumps, axis=2, keepdims=True)
Image.fromarray(np.round(np.concatenate([rgb, seen], 2).clip(0, 1) * 255).astype("u1")).save(HERE / "treegen_spruce_spray_color.png", optimize=True)
Image.fromarray(np.round((bumps * 0.5 + 0.5).clip(0, 1) * 255).astype("u1")).save(HERE / "treegen_spruce_spray_normal.jpg", quality=88)
