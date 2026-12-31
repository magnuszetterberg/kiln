"""Writes the heights of the land, and which ground is where, as images."""
import pathlib
import struct
import zlib

import numpy as np

from plan import END, HIGH, LOW, NEAR, POND, SPRING, bed, grid, ground, middle, path_way, smooth, waves, wide

IMAGES = pathlib.Path(__file__).resolve().parent.parent / "images"
def png(path, pixels):
    """Pixels are rows of numbers of 8 or 16 bits, gray or with three colors, or four with how much they hide."""
    high, wide = pixels.shape[:2]
    deep = pixels.dtype.itemsize * 8
    # Each byte minus the one above it, which packs better
    raw = pixels.astype(">u2" if deep == 16 else "u1").reshape(high, -1).view("u1").astype(np.int16)
    raw = np.diff(raw, axis=0, prepend=0).astype("u1")
    rows = np.concatenate([np.full((high, 1), 2, "u1"), raw], 1).tobytes()
    block = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + block(b"IHDR", struct.pack(">IIBBBBB", wide, high, deep, 0 if pixels.ndim == 2 else {3: 2, 4: 6}[pixels.shape[2]], 0, 0, 0))
                     + block(b"IDAT", zlib.compress(rows, 9)) + block(b"IEND", b""))


if __name__ == "__main__":
    IMAGES.mkdir(exist_ok=True)
    x, z = grid()
    y = ground(x, z)
    # The bed, up to where water splashes, and the ground of the pond
    beside = np.abs(x - middle(z)) - wide(z)
    wet = (1 - smooth((beside - 0.10) / 0.22)) * smooth((z - SPRING + 0.42) / 0.25) * (1 - smooth((z - END) / 0.4))
    shore = 1 - smooth((np.hypot((x - POND[0]) / POND[2], (z - POND[1]) / POND[3]) - 0.98) / 0.16)
    wet = np.maximum(wet, shore)
    rough = 0.5 + 0.5 * np.sin(x * 3.1 + 2 * np.sin(z * 2.3)) * np.cos(z * 2.7 + np.sin(x * 1.9))
    path = (1 - smooth((path_way(x, z) - 0.28 - 0.14 * rough) / 0.30)) * (1 - wet)
    moss = smooth((waves(x * 1.7 + 5, z * 1.6) * 3 + 0.85 + 0.25 * rough - 0.045 * np.hypot(x, z)) / 0.7)
    moss = np.maximum(moss, 1 - smooth((beside - 0.3) / 0.9) * 1.0) * (1 - wet) * (1 - path)
    # Moss makes pillows as wide as a hand is long, or two. Each is round, with a narrow valley to the next
    pillows = np.zeros_like(y)
    for wide_, deep, turn in ((0.42, 0.11, 0.4), (0.21, 0.05, 1.3)):
        u, v = (x * np.cos(turn) + z * np.sin(turn)) / wide_, (z * np.cos(turn) - x * np.sin(turn)) / wide_
        # The closest of random middles, one in each square, so that they do not stand in rows
        best = np.full_like(y, 9.0)
        for i in (-1, 0, 1):
            for k in (-1, 0, 1):
                a, b = np.floor(u) + i, np.floor(v) + k
                mix = lambda c: np.modf(np.abs(np.sin(a * 127.1 + b * 311.7 + c) * 43758.5453))[0]
                best = np.minimum(best, np.hypot(u - a - mix(0.0), v - b - mix(7.0)))
        pillows += deep * (np.sqrt(np.maximum(0, 1 - best ** 2)) - 0.6)
    y = y + pillows * smooth((moss - 0.35) / 0.5)
    png(IMAGES / "heights.png", np.round((y - LOW) / (HIGH - LOW) * 65535).clip(0, 65535).astype("u2"))
    weights = np.stack([(1 - wet) * (1 - path) * (1 - moss), moss, path, wet], 2).clip(0, 1)
    weights /= weights.sum(2, keepdims=True)
    png(IMAGES / "weights.png", np.round(weights * 255).astype("u1"))
    # The same around the stream only, for moss that stands up
    left, back, wide_ = NEAR
    part = (slice(back, back + wide_), slice(left, left + wide_))
    png(IMAGES / "heights_near.png", np.round((y[part] - LOW) / (HIGH - LOW) * 65535).clip(0, 65535).astype("u2"))
    png(IMAGES / "weights_near.png", np.round(weights[part] * 255).astype("u1"))
    print(f"from {y.min():.2f} to {y.max():.2f} m")
