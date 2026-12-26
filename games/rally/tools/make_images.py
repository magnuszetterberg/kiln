"""Makes the pictures of the pace notes and the display. usage: make_images.py <project>"""
import math
import pathlib
import subprocess
import sys

import numpy as np

out = pathlib.Path(sys.argv[1]) / "images"
SIZE = 192
y, x = np.mgrid[0:SIZE, 0:SIZE] - SIZE / 2 + 0.5


def save(name, alpha, color):
    pixels = np.zeros((*alpha.shape, 4), np.uint8)
    pixels[..., :3] = color
    pixels[..., 3] = np.clip(alpha * 255, 0, 255)
    subprocess.run(["magick", "-size", f"{alpha.shape[1]}x{alpha.shape[0]}", "-depth", "8", "rgba:-", str(out / name)],
                   input=pixels.tobytes(), check=True)


def stroke(points, thick):
    cover = np.zeros((SIZE, SIZE))
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        dx, dy = bx - ax, by - ay
        t = np.clip(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy + 1e-9), 0, 1)
        cover = np.maximum(cover, np.clip(thick / 2 + 0.5 - np.hypot(x - ax - t * dx, y - ay - t * dy), 0, 1))
    return cover


def polygon(points):
    inside = np.ones((SIZE, SIZE))
    for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
        d = math.hypot(bx - ax, by - ay)
        inside = np.minimum(inside, np.clip(((bx - ax) * (y - ay) - (by - ay) * (x - ax)) / d + 0.5, 0, 1))
    return inside


COLORS = {"hairpin": (255, 60, 48), "1": (255, 82, 48), "2": (255, 128, 40), "3": (255, 178, 40), "4": (250, 222, 60),
          "5": (190, 230, 80), "6": (120, 225, 120)}
for name, turn, radius in (("hairpin", 180, 30), ("1", 130, 32), ("2", 100, 40), ("3", 78, 50), ("4", 55, 70), ("5", 36, 110), ("6", 20, 200)):
    a = math.radians(turn)
    arc = [(radius * (1 - math.cos(a * i / 24)), -radius * math.sin(a * i / 24)) for i in range(25)]
    points = [(0, 60)] + arc
    end, way = arc[-1], (math.sin(a), -math.cos(a))
    points.append((end[0] + way[0] * 14, end[1] + way[1] * 14))
    left = min(p[0] for p in points) - 24
    right = max(p[0] for p in points) + 24
    top = min(p[1] for p in points) - 24
    shift = (-(left + right) / 2, -(top + 72) / 2)
    points = [(px + shift[0], py + shift[1]) for px, py in points]
    tip, side = points[-1], (-way[1], way[0])
    head = [(tip[0] + way[0] * 32, tip[1] + way[1] * 32), (tip[0] + side[0] * 28, tip[1] + side[1] * 28),
            (tip[0] - side[0] * 28, tip[1] - side[1] * 28)]
    alpha = np.maximum(stroke(points, 24), polygon(head))
    save(f"{name}_right.png", alpha, COLORS[name])
    save(f"{name}_left.png", alpha[:, ::-1], COLORS[name])
hill = [(px, 44 - 62 * math.exp(-(px / 30) ** 2)) for px in range(-78, 79, 3)]
save("crest.png", stroke(hill, 18), (230, 235, 245))
jump = [(-78, 44), (-30, 18), (-8, -8)]
drop = [(18, 44), (78, 44)]
flight = [(-2 + 7 * i, -30 + 0.055 * (7 * i - 26) ** 2 - 20) for i in range(10)]
save("jump.png", np.maximum.reduce([stroke(jump, 18), stroke(drop, 18), stroke(flight, 9)]), (255, 178, 40))
checks = ((np.floor(x / 20) + np.floor(y / 20)) % 2 == 0) * (np.abs(x) < 80) * (np.abs(y) < 60)
save("finish.png", checks.astype(float), (240, 240, 245))
wy, wx = np.mgrid[0:288, 0:512]
save("shade.png", np.clip(np.hypot((wx - 256) / 256, (wy - 144) / 144) - 0.6, 0, 1) ** 1.6 * 0.95, (0, 0, 0))
save("fade.png", (1 - wx / 512) ** 1.3, (4, 8, 14))
# The needle dial: marks from 0 to 9 thousand turns per minute.
dy, dx = np.mgrid[0:384, 0:384] - 191.5
r, angle = np.hypot(dx, dy), np.degrees(np.arctan2(dx, -dy))
ring = np.clip(2.5 - np.abs(r - 180), 0, 1) * (np.abs(angle) < 126)
marks = np.zeros_like(r)
for i in range(37):
    mark = -120 + 240 * i / 36
    off = np.abs((angle - mark + 180) % 360 - 180) * r * math.pi / 180
    marks = np.maximum(marks, np.clip((3.2 if i % 4 == 0 else 1.4) - off, 0, 1) * (r < 178) * (r > (150 if i % 4 == 0 else 164)))
red = np.clip(5.5 - np.abs(r - 172), 0, 1) * (angle > 80) * (angle < 121)
rgba = np.zeros((384, 384, 4), np.uint8)
rgba[..., :3] = 235
rgba[red > 0, :3] = (255, 60, 40)
back = np.clip(188 - r, 0, 1) * 0.45
alpha = np.maximum.reduce([ring, marks, red])
rgba[..., :3] = (rgba[..., :3] * np.clip(alpha, 0, 1)[..., None]).astype(np.uint8)
rgba[..., 3] = np.clip(np.maximum(alpha, back) * 255, 0, 255)
subprocess.run(["magick", "-size", "384x384", "-depth", "8", "rgba:-", str(out / "dial.png")], input=rgba.tobytes(), check=True)
needle = np.clip(3.2 - np.abs(dx), 0, 1) * (dy < 20) * (dy > -158)
save("needle.png", np.maximum(needle, np.clip(15 - r, 0, 1)), (255, 70, 40))
