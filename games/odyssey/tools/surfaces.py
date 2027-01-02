"""Gives meshes of Sculta surfaces from photos.

    python3 tools/surfaces.py <downloads>

makes textures/skin_* from texture sets of Poly Haven (CC0), which have to be in <downloads>/tex/<name> as color.jpg, normal.jpg,
and rough.jpg. Needs Pillow and numpy. tools/make_world.py uses split(), and needs none of these files.

Sculta says which part is of which material, but not where a photo goes on it. split() makes one mesh of all parts of a material,
and looks at each triangle from the side that it faces most, so that one meter on it is 1 in the texture.
"""
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
# The new name, the one of Poly Haven, and how much of its color stays. The rest comes from the material, so that one photo
# of leather is enough for black plastic with a grain, and for a seat
SKINS = {"grain": ("leather_white", 0.0), "leather": ("brown_leather", 0.0), "wool": ("poly_wool_herringbone", 0.3), "linen": ("rough_linen", 0.0), "carpet": ("dirty_carpet", 0.8),
         "wood": ("rough_wood", 0.15), "rust": ("rusty_metal_02", 1.0), "stone": ("rock_pitted_mossy", 0.35)}


def read(path):
    data = path.read_bytes()
    long = struct.unpack("<I", data[12:16])[0]
    return json.loads(data[20:20 + long]), data[28 + long:]


def boards(p, n, uv):
    """Turns the photo along each piece, and gives each its own part of it. Returns the new places on the photo. Whole steps of 16 in
    them are the number of the piece, which shaders/hut_wood.glsl uses to give each its own color."""
    corners, index = np.unique(np.round(p.reshape(-1, 3) * 2e4).astype("i8"), axis=0, return_inverse=True)
    rows, piece = index.reshape(-1, 3), np.arange(len(corners))
    while True:  # corners that share a triangle get the same number
        low, before = piece[rows].min(1), piece.copy()
        for i in range(3):
            np.minimum.at(piece, rows[:, i], low)
        piece = piece[piece]
        if (piece == before).all():
            break
    own = piece[rows[:, 0]]
    out, random = uv.copy(), np.random.default_rng(3)
    for one in np.unique(own):
        mine = own == one
        size = np.ptp(p[mine].reshape(-1, 3), axis=0)
        long, face = int(size.argmax()), np.cross(p[mine][:, 1] - p[mine][:, 0], p[mine][:, 2] - p[mine][:, 0])
        side = np.abs(face / np.maximum(np.linalg.norm(face, axis=1, keepdims=True), 1e-12))
        side[:, long] *= 0.5  # only what really is an end of a board shows its end
        facing = side.argmax(1)
        across = np.array([next(k for k in range(3) if k not in (f, long)) for f in range(3)])[facing]
        q = p[mine] - p[mine].reshape(-1, 3).min(0)
        along = np.where(facing == long, np.array([k for k in range(3) if k != long])[1], long)
        across = np.where(facing == long, np.array([k for k in range(3) if k != long])[0], across)
        take = lambda axis: np.take_along_axis(q, axis[:, None, None].repeat(3, 1), 2)[:, :, 0]
        out[mine] = np.stack([take(across), take(along)], 2) + random.random(2) * 4 + random.integers(0, 16, 2) * 16
    return out


def split(path, grain=()):
    """Writes <name>__<material>.glb for each material next to the mesh, and returns these materials. grain: those made of single
    boards, see boards()"""
    made = sorted(path.parent.glob(f"{path.stem}__*.glb"))
    if made and all(one.stat().st_mtime >= path.stat().st_mtime for one in made):
        return [one.stem.split("__")[1] for one in made]
    for one in made:
        one.unlink()
    model, body = read(path)

    def array(index):
        at = model["accessors"][index]
        view = model["bufferViews"][at["bufferView"]]
        kind, wide = {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[at["componentType"]], {"SCALAR": 1, "VEC3": 3}[at["type"]]
        start, step = view.get("byteOffset", 0) + at.get("byteOffset", 0), view.get("byteStride", wide * np.dtype(kind).itemsize)
        return np.ndarray((at["count"], wide), kind, body, start, (step, np.dtype(kind).itemsize)).copy()

    parts = {}
    for node in model["nodes"]:
        if "mesh" not in node:
            continue
        assert not {"matrix", "children"} & set(node), f"{path.name}: {node['name']} has a matrix"
        size = np.array(node.get("scale", (1, 1, 1)))
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        for piece in model["meshes"][node["mesh"]]["primitives"]:
            p = array(piece["attributes"]["POSITION"]).astype("f8") * size @ turn.T + node.get("translation", (0, 0, 0))
            rows = array(piece["indices"]).reshape(-1, 3)
            normals = array(piece["attributes"]["NORMAL"]) / size
            normals = normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9) @ turn.T
            parts.setdefault(model["materials"][piece["material"]]["name"], []).append((p[rows], normals[rows]))
    for name, pieces in parts.items():
        p, n = (np.concatenate([x[i] for x in pieces]) for i in (0, 1))
        facing = np.abs(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])).argmax(1)
        uv = np.stack([np.where(facing[:, None] == 0, p[:, :, 2], p[:, :, 0]), np.where(facing[:, None] == 1, p[:, :, 2], -p[:, :, 1])], 2)
        if name in grain:
            uv = boards(p, n, uv)
        rows, index = np.unique(np.concatenate([p, n, uv], 2).reshape(-1, 8).astype("<f4"), axis=0, return_inverse=True)
        write(path.with_name(f"{path.stem}__{name}.glb"), name, rows[:, :3], rows[:, 3:6], rows[:, 6:], index)
    return sorted(parts)


def write(path, name, p, n, uv, index):
    body, views, accessors = b"", [], []
    for data, kind, target in ((p, "VEC3", 34962), (n, "VEC3", 34962), (uv, "VEC2", 34962), (index.reshape(-1).astype("<u4"), "SCALAR", 34963)):
        data = np.ascontiguousarray(data)
        views.append({"buffer": 0, "byteOffset": len(body), "byteLength": data.nbytes, "target": target})
        accessors.append({"bufferView": len(views) - 1, "componentType": 5125 if kind == "SCALAR" else 5126, "count": len(data), "type": kind})
        body += data.tobytes()
    accessors[0] |= {"min": p.min(0).tolist(), "max": p.max(0).tolist()}
    text = json.dumps({"asset": {"version": "2.0", "generator": "tools/surfaces.py"}, "buffers": [{"byteLength": len(body)}], "bufferViews": views, "accessors": accessors, "scene": 0, "scenes": [{"nodes": [0]}],
                       "nodes": [{"mesh": 0, "name": name}], "meshes": [{"name": name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3}]}]}, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(body)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(body), 0x004E4942) + body)


def take(source, name, nodes):
    """Writes <name>__<material>.glb with only these parts of a model, which stay where they are. Many plants of Poly Haven are four in a row in
    one file. Returns the materials, and writes them too: their images are files of their own, for all that is taken from this model."""
    model, body = read(HERE / "meshes" / f"{source}.glb")

    def raw(index):
        view = model["bufferViews"][index]
        return body[view.get("byteOffset", 0):view.get("byteOffset", 0) + view["byteLength"]]

    def array(index):
        at = model["accessors"][index]
        view = model["bufferViews"][at["bufferView"]]
        kind, wide = {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[at["componentType"]], {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[at["type"]]
        start, step = view.get("byteOffset", 0) + at.get("byteOffset", 0), view.get("byteStride", wide * np.dtype(kind).itemsize)
        return np.ndarray((at["count"], wide), kind, body, start, (step, np.dtype(kind).itemsize)).copy()

    parts = {}
    for node in (n for n in model["nodes"] if n["name"] in nodes):
        assert not {"matrix", "children", "rotation", "scale"} & set(node), f"{source}: {node['name']} is turned"
        for piece in model["meshes"][node["mesh"]]["primitives"]:
            a = piece["attributes"]
            # A plant stands at 0, and only its place in the row is lost
            parts.setdefault(piece["material"], []).append((array(a["POSITION"]), array(a["NORMAL"]), array(a["TEXCOORD_0"]), array(piece["indices"]), np.array(node.get("translation", (0, 0, 0)))))
    first = next(iter(parts.values()))[0][4]
    made = {}
    for number, pieces in parts.items():
        look = model["materials"][number]
        kind, count, rows = look["name"].split("_")[-1], 0, []
        for p, *_, t, _ in pieces:
            rows.append(t.astype("u4") + count)
            count += len(p)
        write(HERE / "meshes" / f"{name}__{kind}.glb", name, np.concatenate([p + (at - first) for p, *_, at in pieces]).astype("<f4"), np.concatenate([x[1] for x in pieces]).astype("<f4"),
              np.concatenate([x[2] for x in pieces]).astype("<f4"), np.concatenate(rows).reshape(-1, 3))
        plain, files = look["pbrMetallicRoughness"], {}
        for end, texture in (("color", plain["baseColorTexture"]), ("normal", look["normalTexture"]), ("rough", plain["metallicRoughnessTexture"])):
            image = model["images"][model["textures"][texture["index"]]["source"]]
            files[end] = f"textures/{source}_{kind}_{end}.{image['mimeType'].split('/')[1].replace('jpeg', 'jpg')}"
            (HERE / files[end]).write_bytes(raw(image["bufferView"]))
        made[kind] = f"materials/{source}_{kind}.material.json"
        leaf = {"finish": "leaf", "double_sided": True} | ({"transparency": "cutout"} if look.get("alphaMode") else {})
        (HERE / made[kind]).write_text(json.dumps({"base_color": [1, 1, 1], "roughness": 1.0, "base_color_texture": files["color"], "normal_texture": files["normal"], "metallic_roughness_texture": files["rough"]}
                                                  | (leaf if kind == "leaves" else {})) + "\n")
    return made


def own_looks(path):
    """The look that each material has in the mesh of Sculta."""
    looks = {}
    for one in read(path)[0]["materials"]:
        plain = one.get("pbrMetallicRoughness", {})
        looks[one["name"]] = {"base_color": [round(c, 4) for c in plain.get("baseColorFactor", [1, 1, 1, 1])[:3]], "metallic": round(plain.get("metallicFactor", 1), 3), "roughness": round(plain.get("roughnessFactor", 1), 3)}
        if any(one.get("emissiveFactor", [0])):
            strong = one.get("extensions", {}).get("KHR_materials_emissive_strength", {}).get("emissiveStrength", 1)
            looks[one["name"]]["emissive"] = [round(c * strong, 3) for c in one["emissiveFactor"]]
    return looks


# What the materials in the meshes of the ship and the base are made of: the photo, how many meters it shows, the shader, and its numbers.
# They keep the color that they have in Sculta
MADE_OF = {
    "soft": ("grain", 0.16, "worn", {"dust": 0.4, "wear": 0.6}), "rubber": ("grain", 0.10, "worn", {"dust": 0.5, "wear": 0.4}), "key": ("grain", 0.10, "worn", {"dust": 0.3, "wear": 0.5}),
    "leather": ("leather", 0.34, "worn", {"dust": 0.2, "wear": 0.8}), "pad": ("leather", 0.42, "worn", {"dust": 0.2, "wear": 0.22}), "fabric": ("wool", 0.22, "worn", {"dust": 0.3, "wear": 0.3}),
    "belt": ("linen", 0.05, None, {}), "rug": ("carpet", 0.60, None, {}), "wood": ("wood", 0.60, None, {}),
    "frame": (None, 0, "painted", {"chips": 0.34, "dust": 0.3}), "locker": (None, 0, "painted", {"chips": 0.22, "dust": 0.3}), "painted": (None, 0, "painted", {"chips": 0.5, "dust": 0.6}), "yellow": (None, 0, "painted", {"chips": 0.5, "dust": 0.3}),
    "hoop": (None, 0, "painted", {"chips": 0.26, "dust": 0.5, "gray": 1}), "orange": (None, 0, "painted", {"chips": 0.42, "dust": 0.4, "gray": 1}), "white": (None, 0, "painted", {"chips": 0.25, "dust": 0.8, "gray": 1}), "pipe": (None, 0, "painted", {"chips": 0.34, "dust": 0.6, "gray": 1}),
    "steel": (None, 0, "painted", {"chips": 0.40, "dust": 0.5, "gray": 1}), "dark": (None, 0, "painted", {"chips": 0.30, "dust": 0.4, "gray": 1}), "case": (None, 0, "painted", {"chips": 0.3, "dust": 0.5, "gray": 1}),
    "metal": (None, 0, "worn", {"dust": 0.2, "wear": 0.7}), "chrome": (None, 0, "worn", {"dust": 0.3, "wear": 0.7}), "burnt": (None, 0, "worn", {"dust": 0.3, "wear": 1.2})}


def dress(w, mesh, parent, name=None, boards=(), **more):
    """Adds a mesh of Sculta to the scene as one entity for each of its materials, with the surfaces of MADE_OF."""
    path = HERE / "meshes" / f"{mesh}.glb"
    looks = own_looks(path)
    for kind in split(path, boards):
        look = looks[kind]
        photo, wide, shader, numbers = MADE_OF.get(kind, (None, 0, None, {}))
        if photo:
            # The photos are a bit darker than white
            look |= {k: v for k, v in skin(photo, [min(1, round(c * 1.4, 4)) for c in look["base_color"]], wide).items()}
        if shader:
            look |= {"shader": f"shaders/{shader}.glsl", "parameters": numbers}
        w.write(f"materials/{mesh}_{kind}.material.json", look)
        w.add(f"{name or mesh}_{kind}", parent, mesh={"source": f"meshes/{mesh}__{kind}.glb", "material": f"materials/{mesh}_{kind}.material.json"} | more)


def skin(name, color, wide, **more):
    """A material with one of the photos. wide: how many meters it shows."""
    return {"base_color": list(color), "roughness": 1.0, "tiling": round(1 / wide, 4), "base_color_texture": f"textures/skin_{name}_color.jpg", "normal_texture": f"textures/skin_{name}_normal.jpg",
            "metallic_roughness_texture": f"textures/skin_{name}_rough.jpg"} | more


def instruments():
    """What is printed on the instruments of the car. shaders/gauges.glsl draws the marks and the needles."""
    from PIL import Image, ImageDraw, ImageFont

    wide, high = 2960, 800
    picture = Image.new("L", (wide, high), 0)
    draw = ImageDraw.Draw(picture)
    bold, plain = (lambda size, kind=kind: ImageFont.truetype(f"DejaVuSans{kind}.ttf", size) for kind in ("-Bold", ""))
    place = lambda x, y: (wide / 2 + x * 400, high / 2 - y * 400)

    def around(x, y, radius, words, size, last=1.0):
        for i, word in enumerate(words):
            a = (i / (len(words) - 1) * last * 2 - 1) * 2.3
            draw.text(place(x + radius * np.sin(a), y + radius * np.cos(a)), word, 255, bold(size), "mm")

    around(-1.85, 0, 0.53, [str(20 * i) for i in range(11)], 50)
    around(1.85, 0, 0.53, [str(i) for i in range(8)], 62)
    around(0, -0.15, 0.24, ["E", "", "F"], 44)
    for x, y, word, size in ((-1.85, -0.20, "km/h", 38), (1.85, -0.20, "1/min x 1000", 26), (0, -0.53, "UNLEADED", 20), (-1.85, 0.24, "ODYSSEY", 22)):
        draw.text(place(x, y), word, 190, plain(size), "mm")
    left, top = place(-2.10, -0.48)
    for i, digit in enumerate("187342"):  # the last one counts hundreds of meters, and is white
        box = (left + 34 * i, top, left + 34 * i + 31, top + 50)
        draw.rectangle(box, outline=90, fill=210 if i == 5 else 24)
        draw.text((left + 34 * i + 15, top + 25), digit, 20 if i == 5 else 230, bold(38), "mm")
    picture.save(HERE / "textures" / "car_instruments.png", optimize=True)


def road_map():
    """A map that lies on the dashboard, of a land that nobody knows."""
    from PIL import Image, ImageDraw

    random, size = np.random.default_rng(7), 1024
    y, x = np.mgrid[0:size, 0:size] / size * 2 * np.pi
    hills = sum(np.sin(a * x + b * y + c) / math.hypot(a, b) for a, b, c in zip(random.integers(1, 6, 14), random.integers(-5, 6, 14), random.random(14) * 7))
    paper = np.ones((size, size, 3)) * [0.86, 0.83, 0.72]
    paper[hills > 0.35] = [0.66, 0.74, 0.52]
    paper[hills < -1.9] = [0.58, 0.70, 0.78]
    paper[np.abs(hills * 4 % 1 - 0.5) > 0.47] *= 0.86
    picture = Image.fromarray((paper * 255).astype("u1"))
    draw = ImageDraw.Draw(picture)
    for color, wide, count in (((196, 60, 40), 9, 3), ((214, 160, 60), 6, 6), ((120, 110, 100), 2, 14)):
        for _ in range(count):
            a, b, c, d = random.integers(-2, 3), random.random() * 7, random.integers(20, 130), random.random() * size
            line = [(i, (d + a * i + c * math.sin(i / size * 4 * np.pi + b)) % size) for i in range(0, size + 1, 8)]
            for one, two in zip(line, line[1:]):
                if abs(one[1] - two[1]) < size / 2:
                    draw.line([one, two], color, wide)
    a = np.asarray(picture).astype("f4")
    fold = 1 - 0.22 * np.exp(-((np.arange(size) % 256 - 128) / 3.0) ** 2)
    Image.fromarray((a * fold[:, None, None] * fold[None, :, None]).astype("u1")).save(HERE / "textures" / "car_map.jpg", quality=90)


def marks():
    """What is written on the ship, inside and outside. shaders/ship_hull.glsl and ship_lining.glsl put each part of it where it belongs."""
    from PIL import Image, ImageDraw, ImageFont

    picture = Image.new("RGBA", (2048, 1024), (20, 20, 22, 0))
    draw = ImageDraw.Draw(picture)
    bold, plain = (lambda size, kind=kind: ImageFont.truetype(f"DejaVuSans{kind}.ttf", size) for kind in ("-Bold", ""))
    black, red, yellow, white = (20, 20, 22, 255), (170, 34, 18, 255), (222, 150, 16, 255), (225, 224, 216, 255)
    draw.text((1024, 200), "KILN 01", black, bold(390), "mm")
    draw.rectangle((10, 410, 1014, 650), fill=red)
    draw.polygon([(130, 440), (230, 620), (30, 620)], fill=white)
    draw.text((130, 560), "!", red, bold(130), "mm")
    draw.text((620, 490), "DANGER", white, bold(120), "mm")
    draw.text((620, 592), "ENGINE INTAKE", white, bold(70), "mm")
    draw.rectangle((1034, 410, 2038, 650), fill=yellow)
    draw.polygon([(1060, 530), (1200, 430), (1200, 490), (1330, 490), (1330, 570), (1200, 570), (1200, 630)], fill=black)
    draw.text((1680, 490), "RESCUE", black, bold(130), "mm")
    draw.text((1680, 600), "PULL HANDLE, TURN LEFT", black, bold(44), "mm")
    # A moon behind a flame
    draw.ellipse((20, 670, 360, 1010), fill=(24, 38, 62, 255))
    draw.ellipse((44, 694, 336, 986), outline=white, width=7)
    draw.ellipse((90, 730, 250, 890), fill=white), draw.ellipse((130, 715, 290, 875), fill=(24, 38, 62, 255))
    draw.polygon([(190, 770), (232, 860), (222, 935), (190, 955), (158, 935), (148, 860)], fill=(214, 92, 22, 255))
    draw.text((780, 730), "NO STEP", red, bold(110), "mm")
    draw.line((400, 800, 1160, 800), red, 10)
    for i, line in enumerate(("PRESSURE WALL  P/N 4417-A", "MAX 101 KPA    INSPECT EVERY 30 DAYS", "DO NOT DRILL   SEE MANUAL 12-3")):
        draw.text((400, 830 + 58 * i), line, black, plain(38))
    random = np.random.default_rng(5)
    draw.rectangle((1210, 680, 2030, 1010), fill=white, outline=black, width=6)
    draw.text((1240, 700), "STOWAGE 3B", black, bold(74))
    draw.text((1240, 800), "FILTERS / GLOVES / WATER", black, plain(38))
    x = 1240
    while x < 1990:
        wide = int(random.integers(3, 12))
        draw.rectangle((x, 870, x + wide, 980), fill=black)
        x += wide + int(random.integers(4, 12))
    picture.save(HERE / "textures" / "ship_marks.png", optimize=True)


def main():
    from PIL import Image

    instruments()
    marks()
    road_map()

    for name, (source, color) in SKINS.items():
        folder = Path(sys.argv[1]) / "tex" / source
        a = np.asarray(Image.open(folder / "color.jpg").convert("RGB")).astype("f4") / 255
        gray = a @ np.array([0.30, 0.59, 0.11], "f4")
        gray = np.clip(gray / gray.mean() * 0.72, 0, 1)[..., None]
        Image.fromarray((np.clip(gray + color * (a / a.mean() * 0.72 - gray), 0, 1) * 255).astype("u1")).save(HERE / "textures" / f"skin_{name}_color.jpg", quality=90, subsampling=0)
        for end in ("normal", "rough"):
            Image.open(folder / f"{end}.jpg").convert("RGB").save(HERE / "textures" / f"skin_{name}_{end}.jpg", quality=90, subsampling=0)


if __name__ == "__main__":
    main()
