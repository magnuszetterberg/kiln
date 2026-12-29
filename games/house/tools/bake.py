"""Turns a mesh into its three images: color, normal, and roughness with metal.

Every pixel of the atlas belongs to a point in the house. tools/paint.py says what is there, as a height, a color, a
roughness, and how metallic it is, and all three images come from that one description.
"""
import concurrent.futures
import json
import pathlib
import struct
import subprocess

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent
BAND = 192   # rows at a time, to keep memory low
THREADS = 4  # bands that are painted at the same time


class Mesh:
    """What a .glb from Sculta holds, in the coordinates of the plan, where Z is up."""

    def __init__(self, path):
        data = path.read_bytes()
        length = struct.unpack("<I", data[12:16])[0]
        info, blob = json.loads(data[20:20 + length]), data[28 + length:]
        kinds = [m["name"] for m in info.get("materials", [])]

        def read(index):
            a = info["accessors"][index]
            view = info["bufferViews"][a["bufferView"]]
            kind = {5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1"}[a["componentType"]]
            width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
            return np.frombuffer(blob, kind, a["count"] * width, view.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, width)

        points, normals, uvs, corners, self.kinds, kind_of = [], [], [], [], kinds, []
        start = 0
        assert len(info["meshes"]) == 1, "a piece must be a single part"
        for part in info["meshes"][0]["primitives"]:
            at = part["attributes"]
            p = read(at["POSITION"])
            points.append(p), normals.append(read(at["NORMAL"])), uvs.append(read(at["TEXCOORD_0"]))
            t = read(part["indices"]).reshape(-1, 3).astype(np.int64) + start
            corners.append(t)
            kind_of.append(np.full(len(t), part["material"]))
            start += len(p)
        turn = lambda v: np.stack([v[:, 0], -v[:, 2], v[:, 1]], axis=1).astype(np.float64)
        self.p, self.n, self.uv = turn(np.concatenate(points)), turn(np.concatenate(normals)), np.concatenate(uvs).astype(np.float64)
        self.t, self.kind = np.concatenate(corners), np.concatenate(kind_of)
        e1, e2 = self.p[self.t[:, 1]] - self.p[self.t[:, 0]], self.p[self.t[:, 2]] - self.p[self.t[:, 0]]
        cross = np.cross(e1, e2)
        self.area = np.linalg.norm(cross, axis=1) / 2
        self.face = cross / np.maximum(2 * self.area, 1e-12)[:, None]
        u1, u2 = self.uv[self.t[:, 1]] - self.uv[self.t[:, 0]], self.uv[self.t[:, 2]] - self.uv[self.t[:, 0]]
        self.scale = np.sqrt(np.abs(u1[:, 0] * u2[:, 1] - u1[:, 1] * u2[:, 0]).sum() / 2 / self.area.sum())  # of the atlas for a meter
        self.solids()

    def solids(self):
        """Finds the separate shapes, and for each its own axes: longest first. That is how wood knows its grain."""
        _, same = np.unique(np.round(self.p / 5e-5).astype(np.int64), axis=0, return_inverse=True)
        same = same.reshape(-1)
        t = same[self.t]
        label = np.arange(same.max() + 1)
        while True:  # spread the lowest label over each shape
            low = label[t].min(axis=1)
            new = label.copy()
            for i in range(3):
                np.minimum.at(new, t[:, i], low)
            new = new[new]
            if (new == label).all():
                break
            label = new
        names, self.solid = np.unique(label[t[:, 0]], return_inverse=True)
        count = len(names)
        self.middle, self.half, self.axes, self.boxy = np.zeros((count, 3)), np.zeros((count, 3)), np.zeros((count, 3, 3)), np.zeros(count, bool)
        order = np.argsort(self.solid, kind="stable")
        ends = np.searchsorted(self.solid[order], np.arange(count + 1))
        for i in range(count):
            mine = order[ends[i]:ends[i + 1]]
            keys, group = np.unique(np.round(self.face[mine], 3) * np.where(np.abs(self.face[mine]).max(axis=1, keepdims=True) > 0, 1, 1), axis=0, return_inverse=True)
            size = np.bincount(group.reshape(-1), self.area[mine])
            first = keys[size.argmax()]
            across = np.where(np.abs(keys @ first) < 0.05, size, -1)
            second = keys[across.argmax()] if across.max() > 0 else np.cross(first, [0.3, 0.8, 0.5])
            first = first / np.linalg.norm(first)
            second = second - first * (second @ first)
            second /= np.linalg.norm(second)
            axes = np.stack([first, second, np.cross(first, second)])
            q = self.p[self.t[mine].reshape(-1)] @ axes.T
            low, high = q.min(axis=0), q.max(axis=0)
            rank = np.argsort(low - high, kind="stable")
            axes = axes[rank]
            self.axes[i], self.half[i] = axes, ((high - low) / 2)[rank]
            self.middle[i] = ((low + high) / 2)[rank] @ axes
            self.boxy[i] = len(mine) == 12


class Place:
    """The pixels that a painter fills: where they are, and what they belong to. All arrays have one entry per pixel."""

    def __init__(self, mesh, piece, ppm, tri, px, p, n):
        self.mesh, self.piece, self.ppm, self.tri, self.px = mesh, piece, ppm, tri, px  # px is the size of a pixel in meters
        self.p, self.n = p, n
        self.solid = mesh.solid[tri]

    def pick(self, mask):
        out = Place.__new__(Place)
        out.mesh, out.piece, out.ppm, out.px = self.mesh, self.piece, self.ppm, self.px
        out.tri, out.p, out.n, out.solid = self.tri[mask], self.p[mask], self.n[mask], self.solid[mask]
        return out

    def local(self):
        """Position in the axes of the own solid, from its middle, and half of its size."""
        axes = self.mesh.axes.astype(np.float32)[self.solid]
        d = self.p - self.mesh.middle.astype(np.float32)[self.solid]
        return np.einsum("nij,nj->ni", axes, d), self.mesh.half.astype(np.float32)[self.solid]

    def edge(self):
        """Meters to the nearest edge of the own solid, for boxes. Far away for other shapes."""
        q, half = self.local()
        d = np.sort(half - np.abs(q), axis=1)
        return np.where(self.mesh.boxy[self.solid], d[:, 1], 9).astype(np.float32)

    def facing(self):
        """The normal in the axes of the own solid."""
        return np.einsum("nij,nj->ni", self.mesh.axes.astype(np.float32)[self.solid], self.n)


def rasterize(mesh, size):
    """For every pixel, the triangle that covers it, or -1."""
    out = np.full((size, size), -1, np.int32)
    corners = mesh.uv[mesh.t] * size - 0.5
    for i, (a, b, c) in enumerate(corners):
        x0, y0 = np.maximum(np.floor(np.minimum(np.minimum(a, b), c)).astype(int), 0)
        x1, y1 = np.minimum(np.ceil(np.maximum(np.maximum(a, b), c)).astype(int) + 1, size)
        if x1 <= x0 or y1 <= y0:
            continue
        whole = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(whole) < 1e-9:
            continue
        x, y = np.arange(x0, x1)[None, :], np.arange(y0, y1)[:, None]
        w1 = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / whole
        w2 = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / whole
        # A little more than the triangle, so that no pixel along an edge is left out
        slack = 0.6 * max(np.hypot(*(b - a)), np.hypot(*(c - a)), np.hypot(*(c - b))) / abs(whole)
        inside = (w1 >= -slack) & (w2 >= -slack) & (w1 + w2 <= 1 + slack)
        exact = (w1 >= -1e-6) & (w2 >= -1e-6) & (w1 + w2 <= 1 + 1e-6)
        part = out[y0:y1, x0:x1]
        part[(inside & (part < 0)) | exact] = i
    return out


def charts(mesh):
    """Which triangles are neighbors in the atlas, so that heights are only compared within one chart."""
    _, same = np.unique(np.round(mesh.uv * 1e6).astype(np.int64), axis=0, return_inverse=True)
    t = same.reshape(-1)[mesh.t]
    label = np.arange(t.max() + 1)
    while True:
        low = label[t].min(axis=1)
        new = label.copy()
        for i in range(3):
            np.minimum.at(new, t[:, i], low)
        new = new[new]
        if (new == label).all():
            return label[t[:, 0]].astype(np.int32)
        label = new


def save(path, pixels, quality):
    height, width, depth = pixels.shape
    options = ["-define", "png:compression-level=6"] if path.suffix == ".png" else ["-sampling-factor", "4:4:4" if quality > 90 else "4:2:0", "-quality", str(quality)]
    subprocess.run(["magick", "-size", f"{width}x{height}", "-depth", "8", {3: "rgb:-", 4: "rgba:-"}[depth], *options, str(path)], input=pixels.tobytes(), check=True)


def bake(name, wanted, paint, limit=4096, folder=None):
    """Makes the images of a piece with about `wanted` pixels for a meter."""
    folder = folder or ROOT / "images"
    mesh = Mesh(ROOT / f"meshes/{name}.glb")
    size = int(min(limit, max(128, np.ceil(wanted / mesh.scale / 128) * 128)))
    ppm = size * mesh.scale
    tri = rasterize(mesh, size)
    chart = charts(mesh)

    # Position and normal are a linear function of the place in the atlas, one for each triangle
    base = np.concatenate([mesh.uv[mesh.t], np.ones((len(mesh.t), 3, 1))], axis=2)
    flat = np.abs(np.linalg.det(base)) < 1e-14
    base[flat] = np.eye(3)
    inverse = np.linalg.inv(base)
    to_p, to_n = inverse @ mesh.p[mesh.t], inverse @ mesh.n[mesh.t]

    color = np.zeros((size, size, 3), np.uint8)
    rough = np.zeros((size, size, 3), np.uint8)
    alpha = np.full((size, size), 255, np.uint8)
    height = np.zeros((size, size), np.float32)
    def fill(row):
        """Paints some rows. Returns whether anything is see-through."""
        see_through = False
        part = tri[row:row + BAND]
        y, x = np.nonzero(part >= 0)
        if not len(y):
            return False
        t = part[y, x]
        at = np.stack([(x + 0.5) / size, (y + row + 0.5) / size, np.ones(len(x))], axis=1)
        p = np.einsum("ni,nij->nj", at, to_p[t]).astype(np.float32)
        n = np.einsum("ni,nij->nj", at, to_n[t]).astype(np.float32)
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-6)
        out_c, out_r, out_m = np.zeros((len(t), 3), np.float32), np.zeros(len(t), np.float32), np.zeros(len(t), np.float32)
        out_h, out_a = np.zeros(len(t), np.float32), np.ones(len(t), np.float32)
        everything = Place(mesh, name, ppm, t, 1 / ppm, p, n)
        kinds = mesh.kind[t]
        for k in np.unique(kinds):
            mask = kinds == k
            result = paint(mesh.kinds[k], everything.pick(mask))
            out_c[mask], out_h[mask], out_r[mask], out_m[mask] = result[:4]
            if len(result) > 4:
                out_a[mask] = result[4]
                see_through = True
        color[y + row, x] = (np.clip(out_c, 0, 1) * 255 + 0.5).astype(np.uint8)
        rough[y + row, x, 1] = (np.clip(out_r, 0.03, 1) * 255 + 0.5).astype(np.uint8)
        rough[y + row, x, 2] = (np.clip(out_m, 0, 1) * 255 + 0.5).astype(np.uint8)
        alpha[y + row, x] = (np.clip(out_a, 0, 1) * 255 + 0.5).astype(np.uint8)
        height[y + row, x] = out_h
        return see_through

    # numpy lets go of the interpreter while it calculates, so threads are enough
    with concurrent.futures.ThreadPoolExecutor(THREADS) as pool:
        with_alpha = any(list(pool.map(fill, range(0, size, BAND))))
    rough[..., 0] = 255

    # Slopes between neighbors of one chart. Where there is only one neighbor, it counts alone
    label = np.where(tri >= 0, chart[tri], -1)
    slopes = []
    for axis in (1, 0):
        step = np.diff(height, axis=axis)
        same = (np.diff(label, axis=axis) == 0) & (np.take(label, range(1, size), axis=axis) >= 0)
        step = np.where(same, step, 0)
        pad = [(0, 0), (0, 0)]
        before, after = pad.copy(), pad.copy()
        before[axis], after[axis] = (1, 0), (0, 1)
        total = np.pad(step, before) + np.pad(step, after)
        number = np.pad(same.astype(np.float32), before) + np.pad(same.astype(np.float32), after)
        slopes.append(total / np.maximum(number, 1) * ppm)
        del step, same, total, number
    # Rows of an image go down, and green points up
    nx, ny = -slopes[0], slopes[1]
    length = np.sqrt(nx * nx + ny * ny + 1)
    normal = np.stack([nx / length, ny / length, 1 / length], axis=2)
    normal = ((normal * 0.5 + 0.5) * 255 + 0.5).astype(np.uint8)
    normal[tri < 0] = (128, 128, 255)

    # Colors run on past the edges of the charts, so that nothing else shows at seams and from far away
    filled = tri >= 0
    images = [color, rough, normal]
    for _ in range(6):
        for shift, axis in ((1, 0), (-1, 0), (1, 1), (-1, 1)):
            there = np.roll(filled, shift, axis) & ~filled
            for image in images:
                image[there] = np.roll(image, shift, axis)[there]
            alpha[there] = np.roll(alpha, shift, axis)[there]
            filled |= there
    for image in images[:2]:
        image[~filled] = image[filled][::97].mean(axis=0).astype(np.uint8)
    if with_alpha:
        save(folder / f"{name}_color.png", np.dstack([color, alpha]), 0)
    else:
        save(folder / f"{name}_color.jpg", color, 92)
    save(folder / f"{name}_normal.jpg", normal, 93)
    # Nobody sees that these are half as wide and high, and they take a quarter of the memory
    half = rough.reshape(size // 2, 2, size // 2, 2, 3).astype(np.float32).mean(axis=(1, 3))
    save(folder / f"{name}_rough.jpg", (half + 0.5).astype(np.uint8), 90)
    return size, ppm
