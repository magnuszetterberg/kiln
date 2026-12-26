#!/usr/bin/env python3
"""Makes the garden: heights, a road, places for trees and rocks, and a sheet with holes. Needs numpy."""

import json
import struct
import zlib
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
SIZE, POINTS, HEIGHT = 160.0, 257, 16.0
random = np.random.default_rng(7)


def save_png(path, pixels):
    """Saves rows of gray (2 dimensions), RGB, or RGBA pixels with 8 or 16 bits per channel."""
    channels = 1 if pixels.ndim == 2 else pixels.shape[2]
    kind = {1: 0, 3: 2, 4: 6}[channels]
    depth = 8 * pixels.dtype.itemsize
    big = pixels.astype(pixels.dtype.newbyteorder(">"))
    rows = b"".join(b"\0" + row.tobytes() for row in big)

    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    header = struct.pack(">IIBBBBB", pixels.shape[1], pixels.shape[0], depth, kind, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, 9))
                     + chunk(b"IEND", b""))


def smooth_noise(cells):
    grid = random.random((cells + 1, cells + 1))
    at = np.linspace(0, cells, POINTS)
    low = np.minimum(at.astype(int), cells - 1)
    part = at - low
    part = part * part * (3 - 2 * part)
    rows = grid[low] * (1 - part)[:, None] + grid[low + 1] * part[:, None]
    return rows[:, low] * (1 - part)[None] + rows[:, low + 1] * part[None]


line = np.linspace(-SIZE / 2, SIZE / 2, POINTS)
x, z = np.meshgrid(line, line)
hills = 5 + 9 * smooth_noise(5) + 3 * smooth_noise(12) + 0.6 * smooth_noise(40)
distance = np.hypot(x, z)
# Flat where the car drives and where the museum stands, with a lake in the middle.
museum = np.hypot(np.maximum(np.abs(x) - 24, 0), np.maximum(np.abs(z + 32) - 9, 0)) + 26
ring = np.clip((np.minimum(distance, museum) - 28) / 25, 0, 1)
ring = ring * ring * (3 - 2 * ring)
height = 5.0 * (1 - ring) + hills * ring
lake = np.clip((13.5 - np.hypot(x, z * 1.15)) / 5, 0, 1)
height -= 3.2 * lake * lake * (3 - 2 * lake)
save_png(HERE / "terrain/heights.png", np.uint16(np.clip(height / HEIGHT, 0, 1) * 65535))

road = np.clip(1.6 - np.abs(distance - 21) / 2.2, 0, 1) + np.clip((13.8 - distance) / 1.5, 0, 1)
road = np.uint8(np.clip(road, 0, 1) * 255)
save_png(HERE / "terrain/weights.png", np.stack([255 - road, road, 0 * road], axis=-1))


def height_at(px, pz):
    column = (px / SIZE + 0.5) * (POINTS - 1)
    row = (pz / SIZE + 0.5) * (POINTS - 1)
    i, j = int(row), int(column)
    a, b = row - i, column - j
    return ((height[i, j] * (1 - b) + height[i, j + 1] * b) * (1 - a)
            + (height[i + 1, j] * (1 - b) + height[i + 1, j + 1] * b) * a)


def scatter(name, count, nearest, sizes):
    places = []
    while len(places) < count:
        px, pz = random.uniform(-76, 76, 2)
        if np.hypot(px, pz) < nearest or (abs(px) < 25 and pz < 0):
            continue
        places.append([round(float(v), 2) for v in
                       (px, height_at(px, pz) - 0.1, pz, random.uniform(0, 360), random.uniform(*sizes))])
    (HERE / f"terrain/{name}.copies.json").write_text(json.dumps({"copies": places}) + "\n")


scatter("pines", 260, 32, (0.7, 1.25))
scatter("rocks", 60, 27, (0.4, 1.4))

# A leaf, green in the middle.
v, u = np.mgrid[0:64, 0:64] / 31.5 - 1
leaf = np.clip((0.5 * (1 - np.abs(u) ** 1.5) - np.abs(v)) * 16, 0, 1) * (np.abs(u) < 0.95)
vein = np.clip(1.2 - np.abs(v) * 14, 0, 1) * 0.4
save_png(HERE / "textures/leaf.png", np.uint8(np.stack(
    [255 * np.ones_like(u), 235 - 60 * vein, 200 - 90 * vein, 255 * leaf], axis=-1)))

# Round holes for a sheet of metal.
size = 256
v, u = np.mgrid[0:size, 0:size] / size * 4 % 1 - 0.5
alpha = np.uint8(np.clip((np.hypot(u, v) - 0.33) * 30 + 0.5, 0, 1) * 255)
gray = np.uint8(20 + 0.75 * alpha)
save_png(HERE / "textures/holes.png", np.stack([gray, gray, gray, alpha], axis=-1))
