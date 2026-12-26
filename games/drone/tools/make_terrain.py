"""Turns USGS elevation and aerial images into the files in terrain/, and places the trees.

usage: make_terrain.py <folder from fetch.sh> <project>

The data comes from The National Map (3DEP elevation and NAIP Plus images), which is in the public
domain. Positions are in meters, with X to the east, Z to the south, and the middle of the square at
0. That is 545920 E, 4185960 N in UTM zone 10.
"""
import json
import pathlib
import struct
import subprocess
import sys
import zlib

import numpy as np

import bridge

SIZE = 6000.0
POINTS = 2049
SEA_FLOOR = -10.0  # everything the sea covers
TOP = 290.0
source, project = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])


def write_png16(path, values):
    rows = values.astype(">u2")
    raw = b"".join(b"\0" + row.tobytes() for row in rows)

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    header = struct.pack(">IIBBBBB", rows.shape[1], rows.shape[0], 16, 0, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                     chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


heights = np.fromfile(source / "height.raw", "<f4").reshape(POINTS, POINTS).astype(float)
sea = heights < 0.7
axis = np.linspace(-SIZE / 2, SIZE / 2, POINTS)
x, z = np.meshgrid(axis, axis)

# The survey shows the ground below the viaducts. Lift it to the road where that lies on land.
road = np.array(bridge.road())
near = (np.abs(x) < 700) & (np.abs(z) < 2000) & ~sea
distance = np.full(heights.shape, 1e9)
level = np.zeros(heights.shape)
for px, py, pz, _ in road:
    d = np.hypot(x[near] - px, z[near] - pz)
    closer = d < distance[near]
    distance[near] = np.where(closer, d, distance[near])
    level[near] = np.where(closer, py - 1.0, level[near])
close = np.clip((14.0 - np.abs(level - heights)) / 9.0, 0, 1)
blend = np.clip(1.4 - distance / 90.0, 0, 1) * close
heights = heights * (1 - blend) + level * blend

heights[sea] = SEA_FLOOR
scaled = (heights - SEA_FLOOR) / (TOP - SEA_FLOOR) * 65535.0
write_png16(project / "terrain/height.png", np.clip(scaled, 0, 65535).round())

tiles = [str(source / f"img_{a}{b}.jpg") for b in range(2) for a in range(2)]
aerial = project / "terrain/aerial.jpg"
subprocess.run(["magick", "(", *tiles[:2], "+append", ")", "(", *tiles[2:], "+append", ")",
                "-append", "-resize", "8192x8192!", "-modulate", "88,128,100", "-sigmoidal-contrast", "3,45%",
                "-channel", "R", "-evaluate", "multiply", "1.03",
                "-channel", "B", "-evaluate", "multiply", "0.84", "+channel", "-quality", "88",
                str(aerial)], check=True)

# Trees stand where the picture is dark green.
rgb = subprocess.run(["magick", str(aerial), "-resize", f"{POINTS}x{POINTS}!", "-depth", "8", "rgb:-"],
                     capture_output=True, check=True).stdout
r, g, b = np.moveaxis(np.frombuffer(rgb, np.uint8).reshape(POINTS, POINTS, 3).astype(float), 2, 0)
forest = (g > r * 0.99) & (g - b < 40) & (g > b * 1.15) & (r + g + b < 165) & (heights > 3) & ~sea & (distance > 26)
rng = np.random.default_rng(5)
cells = np.argwhere(forest)
rng.shuffle(cells)
taken = np.zeros((POINTS // 3 + 1, POINTS // 3 + 1), bool)
trees = []
for row, column in cells:
    if taken[row // 3, column // 3]:
        continue
    taken[row // 3, column // 3] = True
    trees.append([round(axis[column] + rng.uniform(-1.4, 1.4), 1),
                  round(heights[row, column] - 0.6, 1),
                  round(axis[row] + rng.uniform(-1.4, 1.4), 1),
                  int(rng.integers(360)), round(float(rng.uniform(0.6, 1.35)), 2)])
    if len(trees) == 14000:
        break
print(len(cells), "dark green cells,", len(trees), "trees")
(project / "terrain/trees.copies.json").write_text(json.dumps({"copies": trees}) + "\n")
