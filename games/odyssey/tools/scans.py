"""Turns scanned plants, stones, and wood of Poly Haven (CC0) into single meshes that share a material for each scan.

    python3 tools/scans.py <downloads>

Needs numpy and Pillow, and for each scan a folder <downloads>/<name> with its glTF version at 1k, and the image for its alpha,
if it has one, as textures/alpha.png. Writes meshes/scan_*.glb, textures/scan_*, and materials/scan_*.material.json.
"""
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent.parent
# How much of the light leaves give back, and how much of their color is left. In photos, both are too strong for a sun
LEAF = {"finish": "leaf", "double_sided": True, "transparency": "cutout", "cutoff": 0.4}


class Scan:
    def __init__(self, folder, name):
        self.name, self.folder = name, folder / name
        self.model = json.loads((self.folder / f"{name}.gltf").read_text())
        self.data = (self.folder / self.model["buffers"][0]["uri"]).read_bytes()

    def read(self, index):
        at = self.model["accessors"][index]
        view = self.model["bufferViews"][at["bufferView"]]
        kind = {5123: "<u2", 5125: "<u4", 5126: "<f4", 5121: "u1"}[at["componentType"]]
        wide = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[at["type"]]
        assert "byteStride" not in view or view["byteStride"] == wide * np.dtype(kind).itemsize
        return np.frombuffer(self.data, kind, at["count"] * wide, view.get("byteOffset", 0) + at.get("byteOffset", 0)).reshape(-1, wide)

    def piece(self, end, middle=True):
        """Places, normals, texture places, and triangles of one thing in the scan, which stands at 0."""
        node = next(n for n in self.model["nodes"] if n.get("name", "") in (f"{self.name}_{end}", f"{self.name}_{end}_LOD0", end))
        assert not {"rotation", "matrix"} & set(node), f"{node['name']} is turned"
        points, normals, uvs, rows, count = [], [], [], [], 0
        for part in self.model["meshes"][node["mesh"]]["primitives"]:
            kinds = part["attributes"]
            p = self.read(kinds["POSITION"]).astype("f8") * node.get("scale", [1, 1, 1])
            points.append(p), normals.append(self.read(kinds["NORMAL"]).astype("f8")), uvs.append(self.read(kinds["TEXCOORD_0"]).astype("f8"))
            rows.append(self.read(part["indices"]).reshape(-1, 3).astype("i8") + count)
            count += len(p)
        p, n, uv, t = (np.concatenate(x) for x in (points, normals, uvs, rows))
        if middle:  # where it stands is the middle of what is close to the ground
            low = p[p[:, 1] < p[:, 1].min() + 0.15 * np.ptp(p[:, 1])]
            p = p - [low[:, 0].mean(), 0, low[:, 2].mean()]
        return p, n, uv, t

    def material(self, leaf, color=(1, 1, 1), size=1024, **more):
        images = {}
        for end, hint in (("color", "diff"), ("normal", "nor_gl"), ("rough", "arm")):
            found = sorted((self.folder / "textures").glob(f"*_{hint}_*")) or sorted((self.folder / "textures").glob("*_rough_*"))
            picture = Image.open(found[0]).convert("RGB")
            picture.thumbnail((size, size), Image.LANCZOS)
            alpha = self.folder / "textures" / "alpha.png"
            kind = "png" if end == "color" and alpha.exists() else "jpg"
            if kind == "png":
                mask = Image.open(alpha)
                mask = Image.fromarray((np.asarray(mask).astype("f4") / (65535 if mask.mode.startswith("I") else 255) * 255).astype("u1")) if mask.mode.startswith("I") else mask.convert("L")
                picture.putalpha(mask.resize(picture.size, Image.LANCZOS))
                picture.save(HERE / "textures" / f"scan_{self.name}_{end}.png", optimize=True)
            else:
                picture.save(HERE / "textures" / f"scan_{self.name}_{end}.jpg", quality=88, subsampling=0)
            images[end] = f"textures/scan_{self.name}_{end}.{kind}"
        text = {"base_color": list(color), "roughness": 1.0, "base_color_texture": images["color"], "normal_texture": images["normal"], "metallic_roughness_texture": images["rough"]}
        (HERE / "materials" / f"scan_{self.name}.material.json").write_text(json.dumps(text | (LEAF if leaf else {}) | more) + "\n")


def save(name, parts):
    """Each part is a piece with where it stands: X, Y, Z, turn in degrees, lean in degrees, and size."""
    points, normals, uvs, rows, count = [], [], [], [], 0
    for (p, n, uv, t), (x, y, z, turn, lean, size) in parts:
        a, b = math.radians(turn), math.radians(lean)
        m = np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]]) @ np.array([[1, 0, 0], [0, math.cos(b), -math.sin(b)], [0, math.sin(b), math.cos(b)]])
        points.append(p * size @ m.T + [x, y, z]), normals.append(n @ m.T), uvs.append(uv), rows.append(t + count)
        count += len(p)
    p, n, uv, t = (np.concatenate(x) for x in (points, normals, uvs, rows))
    body, views, accessors = b"", [], []
    for array, kind, target in ((p.astype("<f4"), "VEC3", 34962), (n.astype("<f4"), "VEC3", 34962), (uv.astype("<f4"), "VEC2", 34962), (t.reshape(-1, 1).astype("<u4"), "SCALAR", 34963)):
        views.append({"buffer": 0, "byteOffset": len(body), "byteLength": array.nbytes, "target": target})
        accessors.append({"bufferView": len(views) - 1, "componentType": 5125 if kind == "SCALAR" else 5126, "count": len(array), "type": kind})
        body += array.tobytes()
    accessors[0] |= {"min": p.astype("<f4").min(0).tolist(), "max": p.astype("<f4").max(0).tolist()}
    model = {"asset": {"version": "2.0", "generator": "tools/scans.py"}, "buffers": [{"byteLength": len(body)}], "bufferViews": views, "accessors": accessors, "scene": 0, "scenes": [{"nodes": [0]}],
             "nodes": [{"mesh": 0, "name": name}], "meshes": [{"name": name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3}]}]}
    text = json.dumps(model, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    (HERE / "meshes" / f"scan_{name}.glb").write_bytes(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(body)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(body), 0x004E4942) + body)
    print(f"scan_{name}: {len(t)} triangles, {np.ptp(p[:, 0]):.2f} x {np.ptp(p[:, 1]):.2f} x {np.ptp(p[:, 2]):.2f} m")


def moon_ground(folder):
    """The dust of the moon from close up, and the tracks in it. shaders/moon.glsl takes the color from a map of the moon, so this only
    keeps how light a place is compared with the rest, as the roughness of the ground, and in the tracks as their color."""
    def gray(name):
        a = np.asarray(Image.open(folder / "tex" / name / "color.jpg").convert("RGB")).astype("f4") / 255
        a = a @ np.array([0.30, 0.59, 0.11], "f4")
        return a / a.mean()

    light = np.clip(gray("moon_02") * 0.5, 0, 1)
    Image.fromarray((np.stack([light * 0, light, light * 0], 2) * 255).astype("u1")).save(HERE / "textures" / "moon_dust_light.jpg", quality=92, subsampling=0)
    Image.open(folder / "tex" / "moon_02" / "normal.jpg").convert("RGB").save(HERE / "textures" / "moon_dust_normal.jpg", quality=92, subsampling=0)
    for name, end, sides, ends in (("moon_track_01", "track", 0.10, 0.06), ("moon_footprints_02", "steps", 0.22, 0.12)):
        light = np.clip(gray(name) * 0.72, 0, 1)
        high, wide = light.shape
        x, y = np.minimum(np.arange(wide), wide - 1 - np.arange(wide)) / wide, np.minimum(np.arange(high), high - 1 - np.arange(high)) / high
        soft = lambda v, far: np.clip(v / far, 0, 1) ** 2 * (3 - 2 * np.clip(v / far, 0, 1))
        alpha = soft(y, ends)[:, None] * soft(x, sides)[None, :]
        Image.fromarray((np.stack([light, light, light, alpha], 2) * 255).astype("u1")).save(HERE / "textures" / f"moon_{end}_color.png", optimize=True)
        Image.open(folder / "tex" / name / "normal.jpg").convert("RGB").save(HERE / "textures" / f"moon_{end}_normal.jpg", quality=92, subsampling=0)


def main():
    folder = Path(sys.argv[1])
    random = np.random.default_rng(4)
    here = (0, 0, 0, 0, 0, 1)

    def tuft(name, scan, pieces, wide, sizes=(0.8, 1.2)):
        """Several pieces of a scan around one place."""
        parts = []
        for piece in pieces:
            away, angle = wide * math.sqrt(random.random()), random.random() * 2 * math.pi
            parts.append((scan.piece(piece), (away * math.cos(angle), 0, away * math.sin(angle), random.random() * 360, random.normal() * 5, random.uniform(*sizes))))
        save(name, parts)

    def alone(name, pieces):
        scan = Scan(folder, name)
        for i, piece in enumerate(pieces):
            save(name if len(pieces) == 1 else f"{name}_{i + 1}", [(scan.piece(piece), here)])
        return scan

    alone("fern_02", "bcad").material(True)
    grass = Scan(folder, "grass_medium_01")
    grass.material(True)
    tuft("meadow_1", grass, ["large_a", "tall_a", "tall_b", "mid_a", "tall_c", "small_a"], 0.16)
    tuft("meadow_2", grass, ["mid_b", "mid_c", "tall_c", "tall_a", "small_b"], 0.20)
    tuft("meadow_3", grass, ["tall_a", "tall_b", "tall_c", "tall_b", "tall_a", "mid_b"], 0.24)
    blades = Scan(folder, "grass_medium_02")
    blades.material(True)
    tuft("blades_1", blades, "dbc", 0.14)
    tuft("blades_2", blades, "eab", 0.18)
    alone("dandelion_01", "cde").material(True)
    alone("celandine_01", "cd").material(True)
    alone("nettle_plant", ["medium_a", "small_a", "tall_a"]).material(True)
    alone("weed_plant_02", "abc").material(True)
    alone("shrub_03", "abcd").material(True)
    alone("shrub_04", ["shrub_04"]).material(True)
    alone("rock_moss_set_01", [f"rock0{i}" for i in (1, 2, 4, 5, 6)]).material(False, size=2048)
    alone("rock_moss_set_02", ["rock07", "rock08", "rock10"]).material(False)
    for name in ("boulder_01", "tree_stump_01", "tree_stump_02", "dead_tree_trunk", "dead_tree_trunk_02"):
        alone(name, [name]).material(False)
    alone("pine_roots", "a")
    alone("dry_branches_medium_01", "abc").material(False)
    # Stones of the moon are from a model of a few centimeters. tools/make_world.py makes them larger
    for number, level in ((1, 3), (2, 0), (3, 0), (4, 0), (6, 0)):
        rock = Scan(folder, f"moon_rock_0{number}")
        save(rock.name, [(rock.piece(f"moon_rock_0{number}_LOD{level}"), (0, 0, 0, 0, 0, 10))])
        rock.material(False, (0.300, 0.325, 0.385))  # the dust there is darker than it looks
    moon_ground(folder)
    moss = Scan(folder, "moss_01")
    moss.material(True, (0.45, 0.47, 0.50))  # its tips would glow yellow in a torch
    for i in range(2):
        tuft(f"moss_{i + 1}", moss, [random.choice(list("abcdefgj")) for _ in range(60)], 0.14, (0.8, 1.4))


if __name__ == "__main__":
    main()
