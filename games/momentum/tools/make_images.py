"""Makes the dunes and the wind ripples on their sand. usage: make_images.py  (needs numpy)"""
import pathlib
import struct
import zlib

import numpy as np

root = pathlib.Path(__file__).parent.parent
rng = np.random.default_rng(3)


def png(path, pixels, bits):
    height, width = pixels.shape[:2]
    channels = 1 if pixels.ndim == 2 else pixels.shape[2]
    data = pixels.astype(">u2" if bits == 16 else "u1").reshape(height, -1)
    raw = b"".join(b"\0" + row.tobytes() for row in data)
    chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    header = struct.pack(">IIBBBBB", width, height, bits, {1: 0, 3: 2}[channels], 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def waves(size, low, high, slope):
    """Smooth noise that repeats at its edges, with this many waves across it."""
    fy, fx = np.meshgrid(np.fft.fftfreq(size) * size, np.fft.fftfreq(size) * size, indexing="ij")
    f = np.hypot(fx, fy)
    spectrum = np.where((f >= low) & (f <= high), 1 / np.maximum(f, 1) ** slope, 0)
    result = np.fft.ifft2(np.fft.fft2(rng.standard_normal((size, size))) * spectrum).real
    return result / np.abs(result).max()


# Dunes: long ridges, gentle on the side the wind comes from and steep behind, with a flat lane in the middle
N, SIZE = 1025, 1600.0
z, x = np.meshgrid(np.linspace(-SIZE / 2, SIZE / 2, N), np.linspace(-SIZE / 2, SIZE / 2, N), indexing="ij")
big = np.zeros((N, N))
warp = waves(1024, 1, 6, 1.2)
warp = np.pad(warp, (0, 1), mode="wrap")
warp2 = np.pad(waves(1024, 2, 12, 1.0), (0, 1), mode="wrap")
for length, height, turn, bend in ((210, 1.0, 0.35, 120), (118, 0.38, -0.2, 70)):
    phase = ((x * np.cos(turn) + z * np.sin(turn)) + warp * bend + warp2 * 22) / length % 1.0
    rise = np.where(phase < 0.72, np.sin(phase / 0.72 * np.pi / 2) ** 2, np.maximum(np.cos((phase - 0.72) / 0.28 * np.pi / 2), 0) ** 1.4)
    big += height * rise * (0.55 + 0.45 * np.pad(waves(1024, 1, 5, 1.0), (0, 1), mode="wrap"))
lane = np.clip((np.abs(x) - 26) / 130, 0, 1) ** 1.3
near = np.clip((np.abs(z) - 330) / 200, 0, 1)
big = big * np.maximum(lane, near * 0.8) + np.hypot(x, z) / SIZE * 0.15
big -= big.min()
png(root / "terrain" / "dunes.png", np.round(big / big.max() * 65535), 16)

# Ripples: 0.1 m apart on a tile of 3 meters
M = 1024
v, u = np.meshgrid(np.arange(M) / M, np.arange(M) / M, indexing="ij")
bend = waves(M, 1, 5, 1.0) * 0.045 + waves(M, 5, 14, 1.2) * 0.012
phase = (u + bend) * 26 % 1.0
ripple = np.where(phase < 0.65, np.sin(phase / 0.65 * np.pi / 2) ** 2, np.cos((phase - 0.65) / 0.35 * np.pi / 2) ** 2)
height = ripple * (0.75 + 0.5 * waves(M, 2, 9, 0.8)) * 0.010 + waves(M, 60, 400, 0.2) * 0.0022
step = 3.0 / M
dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * step)
dy = (np.roll(height, 1, 0) - np.roll(height, -1, 0)) / (2 * step)  # Green points up in the picture
normal = np.stack([-dx, -dy, np.ones_like(dx)], -1)
normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
png(root / "textures" / "ripples_normal.png", np.round(normal * 127.5 + 127.5), 8)
