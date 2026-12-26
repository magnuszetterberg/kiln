"""Makes the pictures of the flight display. usage: make_images.py <project>"""
import pathlib
import subprocess
import sys

import numpy as np

out = pathlib.Path(sys.argv[1]) / "images"


def save(name, alpha, color=(255, 255, 255)):
    height, width = alpha.shape
    pixels = np.zeros((height, width, 4), np.uint8)
    pixels[..., :3] = color
    pixels[..., 3] = np.clip(alpha * 255, 0, 255)
    subprocess.run(["magick", "-size", f"{width}x{height}", "-depth", "8", "rgba:-",
                    str(out / name)], input=pixels.tobytes(), check=True)


def grid(width, height):
    y, x = np.mgrid[0:height, 0:width]
    return x - width / 2 + 0.5, y - height / 2 + 0.5


def line(x, y, a, b, thick):
    """How much a pixel is covered by a line from a to b."""
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    s = np.clip(((x - a[0]) * d[0] + (y - a[1]) * d[1]) / (d @ d), 0, 1)
    return np.clip(thick / 2 + 0.5 - np.hypot(x - a[0] - s * d[0], y - a[1] - s * d[1]), 0, 1)


def union(*parts):
    return np.maximum.reduce(parts)


x, y = grid(512, 64)
save("horizon.png", union(line(x, y, (-250, 0), (-70, 0), 4), line(x, y, (70, 0), (250, 0), 4),
                          line(x, y, (-70, 0), (-70, 14), 4), line(x, y, (70, 0), (70, 14), 4)))
x, y = grid(96, 96)
save("cross.png", union(line(x, y, (-40, 0), (-14, 0), 4), line(x, y, (14, 0), (40, 0), 4),
                        line(x, y, (0, -28), (0, -12), 4), np.clip(3.5 - np.hypot(x, y), 0, 1)))
x, y = grid(128, 128)
inside = np.clip(np.minimum(y + 44 - np.abs(x) * 1.7, 34 - y + np.abs(x) * 0.45), 0, 1)
save("arrow.png", inside)
x, y = grid(128, 128)
r = np.abs(x) + np.abs(y)
save("marker.png", np.clip(3.5 - np.abs(r - 50), 0, 1) * (np.minimum(np.abs(x), np.abs(y)) < 26))
x, y = grid(512, 288)
save("shade.png", np.clip(np.hypot(x / 256, y / 144) - 0.62, 0, 1) ** 1.6 * 0.95, (0, 0, 0))
x, y = grid(16, 256)
save("fade.png", (y + 128) / 256, (0, 0, 0))
