"""Shapes as Sculta scripts, and the step that turns what Sculta makes of them into one mesh.

A piece is made of many simple shapes that overlap, such as the branches of a coral. Uniting them exactly takes Sculta
seconds for each branch, and nobody sees the inside. So each stays a shape of its own, and join() puts them into one mesh.
It also gives every point two numbers that the shaders use, as its UV:

  u: how far along its shape it is, from 0 where that is attached to 1 at its end
  v: the kind of the shape as a whole number, plus a random part from 0 to 0.9 that is the same for the whole shape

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
    def __init__(self, name, note, smooth=70, seed=None):
        self.name, self.note, self.smooth = name, note, smooth
        self.leans = {}  # degrees, for more meshes with these ends of their names
        self.rng = random.Random(seed or name)
        self.shapes = []  # the text, the kind, and a function that gives u for points, or None

    def shape(self, text, kind=0, u=None):
        self.shapes.append((text, kind, u))

    def tube(self, path, r0, r1, kind=0, segs=7, u0=0.0, u1=1.0, round_=True):
        """A branch from r0 to r1 meters thick. U goes from u0 to u1 along it."""
        cap = ',cap="round"' if round_ else ""
        self.shape(f"sweep(circle2d({num(r0)},segs={segs}),[{','.join(map(tup, path))}],scale_end={num(max(0.05, r1 / r0))}{cap})",
                   kind, along(path, u0, u1))

    def ball(self, at, r, kind=0, subdiv=1, squash=(1, 1, 1), u=0.5, bumps=None):
        text = f"icosphere({num(r)},subdiv={subdiv})"
        if bumps:
            text += f'|deform("noise",amount={num(bumps[0])},scale={num(bumps[1])},octaves={bumps[2]},seed={self.rng.randrange(999)})'
        if squash != (1, 1, 1):
            text += f"|scale({','.join(map(num, squash))})"
        self.shape(f"{text}|move({','.join(map(num, at))})", kind, u if callable(u) else lambda p: np.full(len(p), u))

    def sheet(self, rows, thick, kind=0, closed=False, u=None):
        """A thin surface through rows of points. U goes from the first row to the last, unless given."""
        grid = np.array(rows, float)
        text = "[" + ",\n     ".join("[" + ",".join(map(tup, row)) + "]" for row in rows) + "]"
        flat = grid.reshape(-1, 3)
        share = np.repeat(np.linspace(0, 1, grid.shape[0]), grid.shape[1])
        self.shape(f"sheet({text},t={num(thick)}{',closed=true' if closed else ''})", kind, u or nearest(flat, share))

    def loft(self, rings, kind=0, u=None):
        """A body through closed outlines at places along Y, each a list of (x, z)."""
        text = ",\n     ".join(f"({num(y)},[{','.join(tup((x, -z)) for x, z in ring)}])" for y, ring in rings)
        self.shape(f"loft([{text}])|rot(-90,0,0)", kind, u)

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
            count = join(raw, MESHES / f"{self.name}.glb", self)
            # Copies can only turn around Y. So what also grows on walls has a second mesh that leans toward +Z
            for end, lean in self.leans.items():
                join(raw, MESHES / f"{self.name}{end}.glb", self, math.radians(lean))
        return f"{self.name}: {len(self.shapes)} shapes, {count} triangles"


def along(path, u0, u1):
    """U from where on a line a point is."""
    line = np.array(path, float)
    steps = np.linalg.norm(np.diff(line, axis=0), axis=1)
    ends = np.concatenate([[0], np.cumsum(steps)]) / max(steps.sum(), 1e-9)

    def u(points):
        best, share = np.full(len(points), 1e9), np.zeros(len(points))
        for i in range(len(line) - 1):
            way = line[i + 1] - line[i]
            t = np.clip((points - line[i]) @ way / max(way @ way, 1e-12), 0, 1)
            gap = np.linalg.norm(points - line[i] - t[:, None] * way, axis=1)
            closer = gap < best
            best[closer], share[closer] = gap[closer], (ends[i] + t * (ends[i + 1] - ends[i]))[closer]
        return u0 + (u1 - u0) * share
    return u


def nearest(places, values):
    """U from the closest of some places."""
    def u(points):
        out = np.empty(len(points))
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


def join(raw, out, piece, lean=0.0):
    head, values = read_glb(raw)
    places, normals, uvs, corners, count = [], [], [], [], 0
    rng = random.Random(piece.name + " parts")
    nodes = {n["name"]: n for n in head["nodes"] if "mesh" in n}
    for i, (_, kind, u) in enumerate(piece.shapes):
        node = nodes[f"s{i}"]
        assert "matrix" not in node, node
        # Sculta keeps shapes that are the same only once, and turns and moves them
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        size, move = np.array(node.get("scale", (1, 1, 1))), np.array(node.get("translation", (0, 0, 0)))
        v = kind + 0.9 * rng.random()
        for part in head["meshes"][node["mesh"]]["primitives"]:
            place = (values(part["attributes"]["POSITION"]) * size @ turn.T + move).astype("f4")
            own = np.stack([place[:, 0], -place[:, 2], place[:, 1]], 1).astype(float)  # as in Sculta
            share = u(own) if u else np.zeros(len(own))
            places.append(place), normals.append((values(part["attributes"]["NORMAL"]) / size @ turn.T).astype("f4"))
            uvs.append(np.stack([share, np.full(len(own), v)], 1).astype("f4"))
            corners.append(values(part["indices"]).astype("u4").ravel() + count)
            count += len(place)
    tip = np.array([[1, 0, 0], [0, math.cos(lean), -math.sin(lean)], [0, math.sin(lean), math.cos(lean)]], "f4")
    write_glb(out, np.concatenate(places) @ tip.T, np.concatenate(normals) @ tip.T, np.concatenate(uvs), np.concatenate(corners))
    return sum(map(len, corners)) // 3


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
