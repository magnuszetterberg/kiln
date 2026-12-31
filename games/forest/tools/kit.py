"""Shapes as Sculta scripts, and the step that turns what Sculta makes of them into meshes with texture coordinates.

A piece is made of many simple shapes that overlap, such as the branches of a tree. Uniting them exactly takes Sculta
seconds for each branch, and nobody sees the inside. So each stays a shape of its own, and join() puts those of one kind
into one mesh. Each kind has its own way to lay images on it:

  bark   around and along a path, in shares of the length of the piece. An image of weights fits once, and a tiling that
         is the length in meters gives images their real size
  rock   from six sides, each in its own part of the image, see rock_way()
  leaf   along a sheet, and across it
  board  from the nearest of six sides, in meters

In Sculta, Z is up and Y is forward. In the finished mesh, Y is up and -Z is forward.
"""
import json
import math
import pathlib
import random
import struct
import subprocess
import tempfile

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent
MESHES = ROOT / "meshes"


def num(v):
    text = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if text in ("", "-0") else text


def tup(p):
    return "(" + ",".join(num(c) for c in p) + ")"


def add(a, b, t=1.0):
    return tuple(x + y * t for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def length(a):
    return math.sqrt(sum(x * x for x in a))


def unit(a):
    size = length(a) or 1.0
    return tuple(x / size for x in a)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def across(way):
    """Two directions at right angles to a way."""
    side = unit(cross(way, (0, 0, 1) if abs(way[2]) < 0.9 else (1, 0, 0)))
    return side, cross(side, way)


def polar(angle, rise):
    """A direction from an angle around Z and an angle up from the ground, in radians."""
    return (math.cos(angle) * math.cos(rise), math.sin(angle) * math.cos(rise), math.sin(rise))


class Piece:
    def __init__(self, name, note, long=1.0, smooth=70, seed=None):
        self.name, self.note, self.long, self.smooth = name, note, long, smooth
        self.rng = random.Random(seed or name)
        self.shapes = []  # the text, the kind, and a function that gives u for points, or None

    def shape(self, text, kind, more=None):
        self.shapes.append((text, kind, more))

    def tube(self, path, r0, r1, segs=7, round_=True):
        """A branch from r0 to r1 meters thick."""
        cap = ',cap="round"' if round_ else ""
        self.shape(f"sweep(circle2d({num(r0)},segs={segs}),[{','.join(map(tup, path))}],scale_end={num(max(0.05, r1 / r0))}{cap})", "bark", (path, r0))

    def sheet(self, rows, thick, shift=0.0):
        """A thin surface through rows of points. A shift of u by 2 tells the shader that it is another kind of sheet."""
        grid = np.array(rows, float)
        text = "[" + ",\n     ".join("[" + ",".join(map(tup, row)) + "]" for row in rows) + "]"
        long, wide = grid.shape[:2]
        shares = np.stack([np.repeat(np.linspace(0, 1, long), wide), np.tile(np.linspace(0, 1, wide), long)], 1) + (shift, 0)
        self.shape(f"sheet({text},t={num(thick)})", "leaf", (grid.reshape(-1, 3), shares))

    def script(self):
        out = [f"# {self.note}", "# Written by tools/make_meshes.py. Change that program, not this file.", 'units("m")']
        out += [f"s{i} = {text} | smooth({self.smooth})" for i, (text, _, _) in enumerate(self.shapes)]
        return "\n".join(out) + "\n"

    def build(self, sculta):
        script = MESHES / f"{self.name}.sculta"
        script.write_text(self.script())
        with tempfile.TemporaryDirectory() as folder:
            raw = pathlib.Path(folder) / "raw.glb"
            done = subprocess.run([sculta, "eval", "--strict", "--scene", "--out", raw, script], capture_output=True, text=True)
            if done.returncode or not raw.exists():
                return f"{self.name}: FAILED {(done.stdout + done.stderr)[-600:]}"
            counts = join(raw, self)
        return f"{self.name}: {len(self.shapes)} shapes, triangles: {counts}"


def around(points, path, r, long):
    """How far around a path the corners of triangles are, and how far along. 0 is at the top, or toward +Y if it stands."""
    line = np.array(path, float)
    steps = np.diff(line, axis=0)
    sizes = np.linalg.norm(steps, axis=1)
    before = np.concatenate([[0], np.cumsum(sizes)])
    way = steps.sum(0) / np.linalg.norm(steps.sum(0))
    up = np.array([0, 1, 0]) if abs(way[2]) > 0.8 else np.array([0, 0, 1])
    up = up - way * (up @ way)
    up /= np.linalg.norm(up)
    side = np.cross(way, up)
    flat = points.reshape(-1, 3)
    best, share, gap = np.full(len(flat), 1e9), np.zeros(len(flat)), np.zeros((len(flat), 3))
    for i in range(len(steps)):
        t = np.clip((flat - line[i]) @ steps[i] / sizes[i] ** 2, 0, 1)
        off = flat - line[i] - t[:, None] * steps[i]
        size = np.linalg.norm(off, axis=1)
        closer = size < best
        best[closer], share[closer], gap[closer] = size[closer], (before[i] + t * sizes[i])[closer], off[closer]
    turn = (np.arctan2(gap @ side, gap @ up) / (2 * math.pi)).reshape(-1, 3)
    turn[:, 1:] -= np.round(turn[:, 1:] - turn[:, :1])  # triangles across the seam
    # Whole tiles around, so that the seam is not seen
    tiles = max(1, round(2 * math.pi * r))
    start = line[0][2] / long if abs(way[2]) > 0.8 else 0.0
    return np.stack([turn * tiles / long, (share.reshape(-1, 3)) / long + start], 2)


def rock_way(points):
    """The part of the image for each side of a stone. A stone is about 1 in size, and 1.5 from the middle to the edge of a part."""
    middle = points.mean(1)
    axis = np.abs(middle).argmax(1)
    front = np.take_along_axis(middle, axis[:, None], 1)[:, 0] > 0
    out = np.empty((len(points), 3, 2))
    for a, (u, v) in enumerate(((1, 2), (0, 2), (0, 1))):
        for f in (False, True):
            here = (axis == a) & (front == f)
            out[here] = (np.array([a, int(f)]) + 0.5 + points[here][:, :, [u, v]] / 3.0) / 3.0
    return out


def boards(points):
    normal = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    axis = np.abs(normal).argmax(1)
    out = np.empty((len(points), 3, 2))
    for a, (u, v) in enumerate(((1, 2), (0, 2), (0, 1))):
        out[axis == a] = points[axis == a][:, :, [u, v]]
    return out


def nearest(places, values):
    """What belongs to the closest of some places."""
    def u(points):
        out = np.empty((len(points), *values.shape[1:]))
        for start in range(0, len(points), 512):
            part = points[start:start + 512]
            out[start:start + 512] = values[((part[:, None] - places[None]) ** 2).sum(2).argmin(1)]
        return out
    return u


def read_glb(path):
    data = path.read_bytes()
    size = struct.unpack_from("<I", data, 12)[0]
    head, body = json.loads(data[20:20 + size]), data[28 + size:]

    def values(index):
        a = head["accessors"][index]
        view = head["bufferViews"][a["bufferView"]]
        kind = {5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1"}[a["componentType"]]
        wide = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        assert view.get("byteStride", 0) in (0, wide * np.dtype(kind).itemsize)
        return np.frombuffer(body, kind, a["count"] * wide, start).reshape(-1, wide)
    return head, values


def join(raw, piece):
    head, values = read_glb(raw)
    groups = {}
    nodes = {n["name"]: n for n in head["nodes"] if "mesh" in n}
    for i, (_, kind, more) in enumerate(piece.shapes):
        node = nodes[f"s{i}"]
        assert "matrix" not in node, node
        # Sculta keeps shapes that are the same only once, and turns and moves them
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        size, move = np.array(node.get("scale", (1, 1, 1))), np.array(node.get("translation", (0, 0, 0)))
        for part in head["meshes"][node["mesh"]]["primitives"]:
            place = values(part["attributes"]["POSITION"]) * size @ turn.T + move
            normal = values(part["attributes"]["NORMAL"]) / size @ turn.T
            corners = values(part["indices"]).astype(int).reshape(-1, 3)
            place, normal = place[corners], normal[corners]
            own = np.stack([place[..., 0], -place[..., 2], place[..., 1]], 2)  # as in Sculta
            if kind == "bark":
                uv = around(own, *more, piece.long)
            elif kind == "leaf":
                uv = nearest(*more)(own.reshape(-1, 3)).reshape(-1, 3, 2)
            else:
                uv = rock_way(own) if kind == "rock" else boards(own)
            groups.setdefault(kind, []).append(np.concatenate([place, normal, uv], 2).reshape(-1, 8).astype("f4"))
    first, counts = piece.shapes[0][1], {}
    for kind, parts in groups.items():
        points, corners = np.unique(np.concatenate(parts).round(5), axis=0, return_inverse=True)
        corners = corners.astype("u4").ravel()
        points = np.ascontiguousarray(points)
        write_glb(MESHES / (piece.name + ("" if kind == first else f"_{kind}") + ".glb"), *(np.ascontiguousarray(points[:, a:b]) for a, b in ((0, 3), (3, 6), (6, 8))), corners)
        counts[kind] = len(corners) // 3
    return counts


def write_glb(out, places, normals, uvs, corners):
    blocks, views, accessors = b"", [], []
    for data, kind, type_ in ((places, 5126, "VEC3"), (normals, 5126, "VEC3"), (uvs, 5126, "VEC2"), (corners, 5125, "SCALAR")):
        views.append({"buffer": 0, "byteOffset": len(blocks), "byteLength": data.nbytes})
        accessors.append({"bufferView": len(views) - 1, "componentType": kind, "count": len(data), "type": type_})
        blocks += data.tobytes()
    accessors[0].update(min=places.min(0).tolist(), max=places.max(0).tolist())
    head = {"asset": {"version": "2.0", "generator": "tools/kit.py, from shapes of Sculta"}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": out.stem}], "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blocks)}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3}]}]}
    text = json.dumps(head, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    out.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(blocks)) + struct.pack("<I4s", len(text), b"JSON") + text
                    + struct.pack("<I4s", len(blocks), b"BIN\0") + blocks)
