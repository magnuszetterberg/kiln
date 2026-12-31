"""Writes the heights of the sea floor, and where seagrass grows, as images."""
import pathlib
import struct
import zlib

import numpy as np

from plan import DEEP, grid, ground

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
    y, grass, rock = ground(*grid())
    png(IMAGES / "heights.png", np.round((y / DEEP + 1) * 65535).astype("u2"))
    weights = np.zeros((*y.shape, 3), "u1")
    weights[..., 1] = np.round(grass * 255)
    weights[..., 2] = np.round(rock * (1 - grass) * 255)
    weights[..., 0] = 255 - weights[..., 1] - weights[..., 2]
    png(IMAGES / "weights.png", weights[::2, ::2])
    print(f"from {y.min():.1f} to {y.max():.1f} m")
