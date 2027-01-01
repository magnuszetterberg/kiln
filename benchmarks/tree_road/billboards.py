"""Takes 16 pictures around each tree with kiln capture, and puts them into one image for shaders/billboard.glsl.

Kiln takes them itself, so that they also show leaves that only a shader cuts out. All 16 stand in a square of 4 by 4, far away
before a lens that hardly has any perspective.
"""
import json
import math
import struct
import subprocess

import numpy as np

VIEWS, TILE, FINER = 16, 256, 2
LENS = 5.0


def bounds(path):
    data = path.read_bytes()
    head = json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])
    place = head["accessors"][head["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
    return np.array([place["min"], place["max"]])


def read_exr(path):
    """Those that Kiln writes: rows of floats without compression. Returns the channels by their names."""
    data = path.read_bytes()
    at, head = 8, {}
    while data[at]:
        name_end = data.index(0, at)
        kind_end = data.index(0, name_end + 1)
        size = struct.unpack_from("<I", data, kind_end + 1)[0]
        head[data[at:name_end].decode()] = data[kind_end + 5:kind_end + 5 + size]
        at = kind_end + 5 + size
    assert head["compression"] == b"\0", "only without compression"
    x0, y0, x1, y1 = struct.unpack("<4i", head["dataWindow"])
    wide, high = x1 - x0 + 1, y1 - y0 + 1
    names, rest = [], head["channels"]
    while rest[0]:
        end = rest.index(0)
        names.append((rest[:end].decode(), {1: "<f2", 2: "<f4"}[struct.unpack_from("<I", rest, end + 1)[0]]))
        rest = rest[end + 17:]
    row = np.dtype([("y", "<i4"), ("size", "<i4")] + [(name, kind, (wide,)) for name, kind in names])
    rows = np.frombuffer(data, row, high, at + 1 + 8 * high)
    return {name: rows[name].astype("f4") for name, _ in names}


def smaller(values, weights):
    """Averages squares of pixels, where those that are empty do not count."""
    shape = lambda v: v.reshape(v.shape[0] // FINER, FINER, v.shape[1] // FINER, FINER, -1)
    weight = shape(weights).sum((1, 3))
    return shape(values * weights[..., None]).sum((1, 3)) / np.maximum(weight, 1e-6), weight[..., 0] / FINER ** 2


def spread(values, solid):
    """Fills what is empty with what is close, so that no wrong color shows at the edges when the image gets smaller."""
    if values.shape[0] == 1:
        return values
    half = lambda v: v.reshape(v.shape[0] // 2, 2, v.shape[1] // 2, 2, -1)
    weight = half(solid).sum((1, 3))
    low = half(values * solid[..., None]).sum((1, 3)) / np.maximum(weight, 1e-6)
    low = spread(low, np.minimum(weight[..., 0], 1.0)).repeat(2, 0).repeat(2, 1)
    return values * solid[..., None] + low * (1 - solid[..., None])


def to_srgb(v):
    v = v.clip(0, 1)
    return np.where(v <= 0.0031308, 12.92 * v, 1.055 * v ** (1 / 2.4) - 0.055)


def to_linear(v):
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def inside(depth, reach, pixels_per_meter):
    """How much light comes to what is behind other branches: less, the farther it is behind the closest one around it."""
    step = 2 ** round(math.log2(1.0 * pixels_per_meter))  # squares of about a meter
    front = depth.reshape(depth.shape[0] // step, step, -1, step).min((1, 3))
    wider = np.pad(front, 1, mode="edge")
    front = np.min([wider[1 + y:front.shape[0] + 1 + y, 1 + x:front.shape[1] + 1 + x] for y in (-1, 0, 1) for x in (-1, 0, 1)], 0)
    # Smooth between the middles of the squares
    at = (np.arange(depth.shape[0]) + 0.5) / step - 0.5
    low, part = np.clip(np.floor(at).astype(int), 0, front.shape[0] - 2), None
    part = np.clip(at - low, 0, 1)
    rows = front[low] * (1 - part)[:, None] + front[low + 1] * part[:, None]
    front = rows[:, low] * (1 - part) + rows[:, low + 1] * part
    return 0.22 + 0.78 * np.exp(-np.maximum(depth - front, 0) / reach)


def bake(kiln, out, png, name, parts):
    """Returns how many meters a picture is wide, and the height of its lower edge."""
    box = np.array([bounds(out / part["mesh"]["source"]) for part in parts.values()])
    low, high = box[:, 0].min(0), box[:, 1].max(0)
    round_ = float(np.hypot(*np.maximum(-low, high)[[0, 2]])) * 0.86
    base = float(low[1]) - 0.1
    wide = max(float(high[1]) - base + 0.1, 2 * round_) * 1.02
    far = 2 * wide / math.tan(math.radians(LENS / 2))
    scene = {"camera": {"transform": {"position": [0, 0, far]}, "camera": {"fov": LENS, "near": far - 4 * wide, "far": far + 4 * wide}}}
    for view in range(VIEWS):
        x, y = (view % 4 - 1.5) * wide, (1.5 - view // 4) * wide
        for part, entity in parts.items():
            scene[f"{part}_{view}"] = entity | {"transform": {"position": [x, y - wide / 2 - base, 0], "rotation": [0, view * 360 / VIEWS, 0]}}
    (out / "scenes" / f"bake_{name}.scene.json").write_text(json.dumps({"entities": scene}))
    pixels = 4 * TILE * FINER
    images = {}
    for target in ("albedo", "normal", "depth"):
        file = out / f"bake_{name}_{target}.exr"
        subprocess.run([kiln, "capture", file, f"scenes/bake_{name}.scene.json", "--target", target, "--size", f"{pixels}x{pixels}", "--project", out], check=True, capture_output=True)
        images[target] = read_exr(file)
        file.unlink()
    (out / "scenes" / f"bake_{name}.scene.json").unlink()
    rgb = lambda target: np.stack([images[target][c] for c in "RGB"], 2)
    depth = next(iter(images["depth"].values())) if len(images["depth"]) == 1 else images["depth"]["R"]
    solid = ((depth > far - 2 * wide) & (depth < far + 2 * wide)).astype("f4")
    assert 0.02 < solid.mean() < 0.8, f"{name}: {solid.mean():.0%} of the picture is tree, distances {depth.min()} to {depth.max()}"
    hidden = inside(np.where(solid > 0, depth, far + 2 * wide), 0.07 * wide, pixels / (4 * wide))
    color, alpha = smaller(hidden[..., None] * to_linear(rgb("albedo")), solid)  # Kiln saves it as it is in an image
    normal, _ = smaller(rgb("normal"), solid)
    normal /= np.maximum(np.linalg.norm(normal, axis=2, keepdims=True), 1e-3)
    some = np.minimum(alpha * 2, 1)
    color, normal = spread(color, some), spread(normal, some)
    image = np.concatenate([np.dstack([to_srgb(color), alpha]), np.dstack([to_srgb(normal * 0.5 + 0.5), np.ones_like(alpha)])], 1)
    png(out / "images" / f"{name}_far_color.png", np.round(image * 255).astype("u1"))
    print(f"{name}: pictures of {wide:.1f} m, {solid.mean():.0%} solid, colors {color[alpha > 0.5].mean(0).round(3)}")
    return wide, base


PIXELS = 1080 / 2 / math.tan(math.radians(30))  # that a meter has at a distance of 1 m, in the benchmark


def match(kiln, out, name, tall, shadow, levels):
    """What to multiply the colors of each level with, so that on average it looks the same as the one that it takes over from.

    Each of the levels is its name, the distance at which it takes over, whether the shadow falls on it, and a function that returns its entities for a color.
    Both are seen from that distance, as large as in the benchmark, with the sun from three sides.

    What a surface mirrors does not depend on its color. So a black level tells how much that is, and the rest grows with the color.
    """
    def look(entities, distance, north, target):
        wide = 1.25 * tall / distance
        scene = entities | {"sky": {"atmosphere": {"time": 15.2, "day": 190, "latitude": 58, "north": north, "clouds": 0, "shadow_distance": 400}, "environment": {"occlusion_radius": 0.6}},
                            "camera": {"transform": {"position": [0, 0.52 * tall, distance]}, "camera": {"fov": math.degrees(2 * math.atan(wide / 2)), "near": 0.5, "far": 1000}}}
        path, file = out / "scenes" / f"match_{name}.scene.json", out / f"match_{name}.exr"
        path.write_text(json.dumps({"entities": scene}))
        pixels = max(round(wide * PIXELS / 8) * 8, 192)  # enough to measure the smallest trees
        subprocess.run([kiln, "capture", file, f"scenes/{path.name}", "--target", target, "--size", f"{pixels}x{pixels}", "--project", out], check=True, capture_output=True)
        found = read_exr(file)
        file.unlink()
        path.unlink()
        return found

    def pixels_of(entities, distance):
        """Which pixels show the tree, and how many these are."""
        depth = next(iter(look(entities, distance, 35, "depth").values()))
        # Where there is nothing, the distance is very small
        tree = (depth > distance * 0.1) & (depth < distance * 3)
        share = tree.mean()
        # At the edges, antialiasing mixes the color of the sky in
        tree[1:-1, 1:-1] &= np.all([tree[1 + y:tree.shape[0] - 1 + y, 1 + x:tree.shape[1] - 1 + x] for y in (-1, 0, 1) for x in (-1, 0, 1)], 0)
        assert tree.sum() > 60 and share < 0.7, f"{name}: {tree.sum()} pixels are tree, {share:.0%} of the picture"
        return tree, share

    def light(entities, distance, tree):
        return np.mean([[found[c][tree].mean() for c in "RGB"] for found in (look(entities, distance, north, "hdr") for north in (35, 155, 275))], 0)

    weight = np.array([0.21, 0.72, 0.07])
    gains = {levels[0][0]: np.ones(3)}
    better, before = levels[0][3](np.ones(3)) | shadow, None
    for level, distance, is_shaded, painted in levels[1:]:
        own = lambda color: painted(color) | (shadow if is_shaded else {})
        if distance != before:
            tree, seen = pixels_of(better, distance)
            real, before = light(better, distance, tree), distance
        tree, share = pixels_of(own(np.ones(3)), distance)
        black, full = light(own(np.zeros(3)), distance, tree), light(own(np.ones(3)), distance, tree)
        gain = (real - black) / np.maximum(full - black, 1e-6)
        # Dark needles mirror more blue than they have themselves. Then little is left to compare, and the result may not change the hue much
        middle = weight @ (real - black) / (weight @ (full - black))
        gains[level] = gain.clip(0.8 * middle, 1.25 * middle).clip(0.25, 4)
        found = light(own(gains[level]), distance, tree)
        print(f"{name} {level} at {distance} m: was {weight @ full / (weight @ real):.0%} as bright, now {weight @ found / (weight @ real):.0%}. It covers {share / seen:.0%} as much. Colors times {gains[level].round(2)}", flush=True)
        if is_shaded:
            better = own(gains[level])
    return gains
