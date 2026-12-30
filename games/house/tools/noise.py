"""Random patterns in meters, for tools/paint.py. All of them take arrays of any shape and are the same on every run."""
import ctypes
import hashlib
import os
import pathlib
import shutil
import subprocess
import tempfile

import numpy as np

SIZE = 4096
_rng = np.random.default_rng(1907)
_TABLE = _rng.permutation(SIZE).astype(np.int32)
_ANGLE = _rng.uniform(0, 2 * np.pi, SIZE)
_GX, _GY = np.cos(_ANGLE).astype(np.float32), np.sin(_ANGLE).astype(np.float32)
_BALL = _rng.standard_normal((SIZE, 3))
_BALL = (_BALL / np.linalg.norm(_BALL, axis=1, keepdims=True)).astype(np.float32)
_VALUE = _rng.random(SIZE).astype(np.float32)


def _compile():
    """noise.c as a library, or None. It is about ten times as fast, and kept in the cache folder of the user."""
    source = pathlib.Path(__file__).with_suffix(".c")
    compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not compiler or os.environ.get("HOUSE_NOISE") == "numpy":
        return None
    folder = pathlib.Path(os.environ.get("XDG_CACHE_HOME", pathlib.Path.home() / ".cache")) / "kiln-house"
    path = folder / f"noise-{hashlib.sha256(source.read_bytes()).hexdigest()[:16]}.so"
    if not path.exists():
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as work:
            made = pathlib.Path(work) / "noise.so"
            if subprocess.run([compiler, "-O3", "-march=native", "-fno-math-errno", "-shared", "-fPIC", "-o", str(made), str(source), "-lm"], capture_output=True).returncode:
                return None
            made.replace(path)
    library = ctypes.CDLL(str(path))
    library.setup(*(ctypes.c_void_p(a.ctypes.data) for a in (_TABLE, _GX, _GY, _BALL, _VALUE)))
    return library


_C = _compile()


def _floats(*arrays):
    """The arrays as plain rows of floats, all of one length, and the shape they had."""
    arrays = np.broadcast_arrays(*(np.asarray(a, np.float32) for a in arrays))
    return [np.ascontiguousarray(a) for a in arrays], arrays[0].shape


def _at(a):
    return ctypes.c_void_p(a.ctypes.data)


def scramble(ix, iy, seed=0):
    return _TABLE[(_TABLE[(ix + seed * 131) & (SIZE - 1)] + iy) & (SIZE - 1)]


def dice(ix, iy=0, seed=0):
    """A random number from 0 to 1 for a pair of whole numbers."""
    return _VALUE[scramble(np.asarray(ix, np.int32), np.asarray(iy, np.int32), seed)]


def _fade(t):
    return t * t * t * (t * (t * 6 - 15) + 10)


def flat(x, y, seed=0, wrap=0):
    """Soft hills on a plane, about 1 apart and from -1 to 1. With wrap, they repeat after that many."""
    if _C:
        (x, y), shape = _floats(x, y)
        out = np.empty(shape, np.float32)
        _C.flat(_at(x), _at(y), _at(out), ctypes.c_int64(x.size), ctypes.c_int32(seed), ctypes.c_int32(int(wrap)))
        return out
    x, y = np.asarray(x, np.float32), np.asarray(y, np.float32)
    x0, y0 = np.floor(x), np.floor(y)
    fx, fy = x - x0, y - y0
    ix, iy = x0.astype(np.int32), y0.astype(np.int32)
    u, v = _fade(fx), _fade(fy)
    out = 0
    for dy, wy in ((0, 1 - v), (1, v)):
        for dx, wx in ((0, 1 - u), (1, u)):
            h = scramble((ix + dx) % wrap, (iy + dy) % wrap, seed) if wrap else scramble(ix + dx, iy + dy, seed)
            out = out + wx * wy * (_GX[h] * (fx - dx) + _GY[h] * (fy - dy))
    return out * 1.5


def solid(p, scale, seed=0):
    """The same in space. p has x, y, z in its last axis. scale is how many hills there are in a meter."""
    if _C:
        p = np.ascontiguousarray(p, np.float32)
        out = np.empty(p.shape[:-1], np.float32)
        _C.solid(_at(p), ctypes.c_float(scale), _at(out), ctypes.c_int64(out.size), ctypes.c_int32(seed))
        return out
    q = p * np.float32(scale)
    q0 = np.floor(q)
    f = q - q0
    i = q0.astype(np.int32)
    w = _fade(f)
    out = 0
    for dz in (0, 1):
        layer = _TABLE[(i[..., 2] + dz + seed * 57) & (SIZE - 1)]
        wz = w[..., 2] if dz else 1 - w[..., 2]
        for dy in (0, 1):
            row = _TABLE[(layer + i[..., 1] + dy) & (SIZE - 1)]
            wy = (w[..., 1] if dy else 1 - w[..., 1]) * wz
            for dx in (0, 1):
                g = _BALL[_TABLE[(row + i[..., 0] + dx) & (SIZE - 1)]]
                wx = (w[..., 0] if dx else 1 - w[..., 0]) * wy
                out = out + wx * (g[..., 0] * (f[..., 0] - dx) + g[..., 1] * (f[..., 1] - dy) + g[..., 2] * (f[..., 2] - dz))
    return out * 1.6


def layers(x, y, octaves=4, seed=0, gain=0.5):
    out, size, total = 0, 1.0, 0.0
    for i in range(octaves):
        out = out + size * flat(x * 2 ** i, y * 2 ** i, seed + i * 7)
        total += size
        size *= gain
    return out / total ** 0.75


def cloud(p, scale, octaves=3, seed=0, gain=0.5):
    out, size, total = 0, 1.0, 0.0
    for i in range(octaves):
        out = out + size * solid(p, scale * 2 ** i, seed + i * 7)
        total += size
        size *= gain
    return out / total ** 0.75


def cells(x, y, seed=0, jitter=0.9):
    """Cells around random points: distance to the border between two cells, distance to the point, and a number per cell."""
    if _C:
        (x, y), shape = _floats(x, y)
        border, nearest, number = (np.empty(shape, np.float32) for _ in range(3))
        _C.cells(_at(x), _at(y), _at(border), _at(nearest), _at(number), ctypes.c_int64(x.size), ctypes.c_int32(seed), ctypes.c_float(jitter))
        return border, nearest, number
    x0, y0 = np.floor(x), np.floor(y)
    ix, iy = x0.astype(np.int32), y0.astype(np.int32)
    first = np.full(np.shape(x), 9.0, np.float32)
    second = first.copy()
    label = np.zeros(np.shape(x), np.int32)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            h = scramble(ix + dx, iy + dy, seed)
            px = x0 + dx + 0.5 + jitter * (_VALUE[h] - 0.5) - x
            py = y0 + dy + 0.5 + jitter * (_VALUE[_TABLE[h]] - 0.5) - y
            d = np.sqrt(px * px + py * py)
            near = d < first
            second = np.where(near, first, np.minimum(second, d))
            first = np.where(near, d, first)
            label = np.where(near, h, label)
    return (second - first) * 0.5, first, _VALUE[_TABLE[label]]


def smooth(low, high, value):
    """0 below low, 1 above high, and a soft step between."""
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return a + (b - a) * t
