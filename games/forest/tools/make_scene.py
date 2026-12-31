"""Writes the scene, and the places of everything that is there many times."""
import json
import math
import pathlib
import random

import numpy as np

from plan import BED, BRIDGE, COTTAGE, END, FIRE, HIGH, LANTERN, LOW, NEAR, POINTS, POND, SIZE, SPRING, SUN, bed, ground, in_pond, middle, near_stream, path_way, scatter, stones, to_sun, wide

HOME = pathlib.Path(__file__).resolve().parent.parent
rng = random.Random(7)
E = {}  # the entities


def at(x, y, z, turn=None, size=None):
    out = {"position": [round(float(v), 3) for v in (x, y, z)]}
    if turn is not None:
        out["rotation"] = [round(float(v), 2) for v in (turn if isinstance(turn, (list, tuple)) else (0, turn, 0))]
    if size is not None:
        out["scale"] = [size] * 3 if isinstance(size, (int, float)) else list(size)
    return out


def mesh(name, material="", **more):
    return {"source": f"meshes/{name}.glb"} | ({"material": f"materials/{material}.material.json"} if material else {}) | more


def tilt(turn, rise, roll=0.0):
    """The rotation of a trunk along X that points turn degrees around Y, and goes up by rise. Kiln turns around Z last."""
    a, r = math.radians(turn), math.radians(rise)
    flat = math.copysign(math.sqrt(1 - (math.cos(r) * math.sin(a)) ** 2), math.cos(a))
    return (roll, math.degrees(math.atan2(math.cos(r) * math.sin(a), flat)), math.degrees(math.asin(math.sin(r) / flat)))


def h(x, z):
    return float(ground(x, z))


def copies(name, places):
    rows = ",\n  ".join(json.dumps([round(float(v), 3) for v in p]) for p in places)
    (HOME / "meshes" / f"{name}.copies.json").write_text('{"copies": [\n  ' + rows + "\n]}\n")
    return f"meshes/{name}.copies.json"


# ---------------------------------------------------------------- the land, the sky, and the air
E["land"] = {"transform": at(0, LOW, 0), "mesh": {"source": "meshes/land.terrain.json", "material": "materials/ground.material.json"}, "collider": {"shape": "mesh"}}
E["grass"] = {"parent": "land", "grass": {"layer": 1, "density": 130, "distance": 26, "height": 0.21, "width": 0.0045, "bend": 0.85, "clumping": 0.95, "clump_size": 0.55, "color": [0.018, 0.028, 0.007],
              "tip_color": [0.115, 0.135, 0.040], "dry": 0.3, "dry_color": [0.20, 0.145, 0.065], "wind": 1.2}}
E["berries"] = {"parent": "land", "ground_cover": {"source": "meshes/berries.glb", "material": "materials/berries.material.json", "density": 3.2, "distance": 24, "min_size": 0.7, "max_size": 1.35, "layer": 1}}
E["pebbles"] = {"parent": "land", "ground_cover": {"source": "meshes/pebble.glb", "material": "materials/pebble.material.json", "density": 75, "distance": 14, "min_size": 0.012, "max_size": 0.048, "layer": 4, "max_slope": 75}}
E["sky"] = {"atmosphere": {"time": 17.61, "day": 265, "latitude": 58, "north": -122, "clouds": 0.25, "haze": 2.6, "sunlight": 0.055, "shadow_distance": 45}, "environment": {"occlusion_radius": 0.6}}
E["fog"] = {"transform": at(0, 0.6, 0), "fog": {"color": [0.48, 0.74, 1.0], "density": 0.05, "falloff": 0.22, "shafts": 0.7}}

# ---------------------------------------------------------------- the water, and what it feels
E["stream"] = {"transform": at(0, 1.45, -1.25), "fluid": {"size": [3.4, 3.4, 12.7], "detail": 0.04, "count": 260000, "color": [0.045, 0.050, 0.028], "clarity": 1.8, "foam": 0.8}}
E["spring"] = {"transform": at(middle(-6.45), 2.70, -6.45, (-30, 180, 0)), "fluid_source": {"flow": 30, "radius": 0.13}}
E["pond"] = {"transform": at(POND[0], 0, POND[1]), "water": {"width": 8, "length": 6.6, "wind": 0.7, "waves": 0.6, "color": [0.020, 0.028, 0.018], "clarity": 1.3, "foam": 0}}

cuts = []
for (z0, _), (z1, _) in zip(BED, BED[1:]):
    n = math.ceil((z1 - z0) / 0.62)
    cuts += [z0 + (z1 - z0) * i / n for i in range(n)]
cuts.append(BED[-1][0])
for i, (z0, z1) in enumerate(zip(cuts, cuts[1:])):
    x0, x1, y0, y1 = float(middle(z0)), float(middle(z1)), float(bed(z0)), float(bed(z1))
    flat = math.hypot(x1 - x0, z1 - z0)
    yaw, pitch = math.degrees(math.atan2(x1 - x0, z1 - z0)), math.degrees(math.atan2(y0 - y1, flat))
    long, w = math.hypot(flat, y1 - y0), float(max(wide(z0), wide(z1)))
    up = (math.sin(math.radians(pitch)) * math.sin(math.radians(yaw)), math.cos(math.radians(pitch)), math.sin(math.radians(pitch)) * math.cos(math.radians(yaw)))
    x, y, z = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
    E[f"bed_{i}"] = {"transform": at(x - 0.15 * up[0], y - 0.15 * up[1], z - 0.15 * up[2], (pitch, yaw, 0)), "collider": {"size": [round(2 * w + 0.7, 3), 0.3, round(long + 0.09, 3)]}}
    for side, name in ((-1, "left"), (1, "right")):
        off = w + 0.14 + 0.40  # thick, or stones beside it push water through
        sx, sz = x + side * off * math.cos(math.radians(yaw)), z - side * off * math.sin(math.radians(yaw))
        # The pool behind the big log stands higher than the others
        least = 0.32 if -4.0 < z < -2.4 else 0.2
        top = min(max(y0, y1) + 0.45, max(h(sx - side * 0.05, sz) - 0.02, max(y0, y1) + least))
        E[f"bank_{name}_{i}"] = {"transform": at(sx, (top + y1 - 0.3) / 2, sz, yaw), "collider": {"size": [0.8, round(top - y1 + 0.3, 3), round(flat + 0.14, 3)]}}
x0, x1 = float(middle(cuts[0])), float(middle(cuts[1]))
yaw = math.atan2(x1 - x0, cuts[1] - cuts[0])
E["bank_top"] = {"transform": at(x0 - 0.12 * math.sin(yaw), 2.6, cuts[0] - 0.12 * math.cos(yaw), math.degrees(yaw)), "collider": {"size": [3.0, 1.1, 0.4]}}

balls = stones()
for k in (0, 1):
    E[f"stones_{k}"] = {"mesh": mesh(f"rock_{k + 1}", "stone_wet", copies=copies(f"stones_{k}", [(x, y, z, rng.uniform(0, 360), r * (1.03, 1.10)[k]) for x, y, z, r in balls[k::2]])),
                        "collider": {"shape": "sphere", "radius": (0.97, 0.90)[k]}}

# A hollow trunk leads the water over the first edge
fz, fx = -5.42, float(middle(-5.42))
fyaw = math.degrees(math.atan2(float(middle(-5.0) - middle(-5.9)), 0.9))
E["flume"] = {"transform": at(fx, 2.485, fz, (3.5, fyaw, 0)), "mesh": mesh("flume", "log_wet")}
E["flume_floor"] = {"parent": "flume", "transform": at(0, -0.05, 0), "collider": {"size": [0.16, 0.1, 1.3]}}
for s in (-1, 1):
    E[f"flume_side_{'left' if s < 0 else 'right'}"] = {"parent": "flume", "transform": at(s * 0.165, 0.09, 0, (0, 0, s * 62)), "collider": {"size": [0.26, 0.1, 1.3]}}
    # The dam goes right up to the trunk
    E[f"dam_{'left' if s < 0 else 'right'}"] = {"transform": at(fx + s * 0.56 * math.cos(math.radians(fyaw)), 2.60, fz - s * 0.56 * math.sin(math.radians(fyaw)), fyaw), "collider": {"size": [0.74, 0.56, 0.30]}}
places = [(fx + s * d, 2.55 + 0.02 * i, fz + 0.03 * i, 70 * i, r) for s in (-1, 1) for i, (d, r) in enumerate(((0.34, 0.17), (0.56, 0.20), (0.45, 0.13)))]
# The water comes out between these. They do not touch it, or they would push it through the wall behind
places += [(fx + 0.10, 2.86, -7.02, 40, 0.36), (fx - 0.48, 2.80, -6.92, 160, 0.27), (fx + 0.62, 2.82, -6.95, 250, 0.29), (fx + 0.22, 3.2, -7.25, 110, 0.33)]
E["dam_stones"] = {"mesh": mesh("rock_1", "stone", copies=copies("dam_stones", places))}

# Trunks that it falls over
for name, z, y, size in (("log_fall", -2.36, 1.425, 1.0), ("log_sill", 1.52, 0.65, 0.82), ("log_low", 3.55, 0.255, 0.86)):
    kind = "log_fall" if name == "log_fall" else "log_bridge"
    r, long = (0.17, 2.7) if kind == "log_fall" else (0.105, 2.7)
    E[name] = {"transform": at(middle(z), y, z, 4, size), "mesh": mesh(kind, "log_wet")}
    E[name + "_ends"] = {"parent": name, "mesh": mesh(kind + "_board", "rings")}
    E[name + "_body"] = {"parent": name, "transform": {"rotation": [0, 0, 90]}, "collider": {"shape": "cylinder", "radius": r, "height": long}}

# A flat stone on the big log. Water that leaves a sharp edge stays together, but it spreads and tears on the round side of a trunk
sz = -2.36
sx, syaw = float(middle(sz)), math.degrees(math.atan2(float(middle(sz + 0.3) - middle(sz - 0.3)), 0.6))
E["log_slab"] = {"transform": at(sx, 1.60, sz, (6, syaw, 0)), "collider": {"size": [0.76, 0.08, 0.62]}}
E["slab"] = {"parent": "log_slab", "transform": at(0, -0.02, 0, 0, 0.36), "mesh": mesh("slab", "stone_wet")}
# Smaller stones along both sides of it, with walls inside them, or the water would leave at the sides
for s, name in ((-1, "left"), (1, "right")):
    E[f"log_rim_{name}"] = {"parent": "log_slab", "transform": at(s * 0.36, 0.09, 0.0), "collider": {"size": [0.26, 0.18, 0.60]}}
    # And one inside the big stone, from the log up. The water would run under the stone
    E[f"log_dam_{name}"] = {"parent": "log_slab", "transform": at(s * 0.68, 0.0, -0.04), "collider": {"size": [0.70, 0.50, 0.34]}}
E["rim_stones"] = {"parent": "log_slab", "mesh": mesh("rock_2", "stone_wet", copies=copies("rim_stones", [
    (-0.36, 0.08, 0.17, 20, 0.135), (-0.38, 0.09, -0.07, 130, 0.15), (0.355, 0.075, 0.18, 250, 0.13), (0.38, 0.10, -0.05, 75, 0.155)]))}

# Trees that a storm has thrown over the stream. Each lies on both banks, or with one end in the water
def lay(name, kind, material, x, z, turn, rise, lift, size=1.0, reach=1.5, roll=0.0, ends=False, body=None):
    """Lifts the middle so that the trunk rests on the ground, reach meters to both sides of it."""
    a = math.radians(turn)
    if rise is None:
        rise = math.degrees(math.atan2(h(x + reach * math.cos(a), z - reach * math.sin(a)) - h(x - reach * math.cos(a), z + reach * math.sin(a)), 2 * reach))
    y = max(h(x + s * reach * math.cos(a), z - s * reach * math.sin(a)) - s * reach * math.tan(math.radians(rise)) for s in (-1, 1)) + lift
    E[name] = {"transform": at(x, y, z, tilt(turn, rise, roll), size), "mesh": mesh(kind, material)}
    if ends:
        E[name + "_ends"] = {"parent": name, "mesh": mesh(kind + "_board", "rings")}
    long, r = body
    E[name + "_body"] = {"parent": name, "transform": {"rotation": [0, 0, 90]}, "collider": {"shape": "cylinder", "radius": r, "height": long}}


lay("trunk_over", "log_old", "log_old", 0.2, -3.2, 14, None, 0.13, 0.78, 1.7, ends=True, body=(5.1, 0.26))
lay("birch_over", "fallen_birch", "birch_fallen", 0.15, 0.05, -24, None, 0.10, 0.95, 1.9, body=(5.6, 0.09))
E["birch_over_curls"] = {"parent": "birch_over", "mesh": mesh("fallen_birch_leaf", "birch_curls")}
lay("trunk_jam", "log_bridge", "log_wet", float(middle(-1.45)) - 0.25, -1.45, 62, -19, -0.27, 0.95, 0.9, ends=True, body=(2.7, 0.105))
lay("spruce_pond", "fallen_spruce", "trunk_fallen", 4.0, 5.95, 214, -11, 0.02, 0.92, 2.2, body=(6.0, 0.16))

# ---------------------------------------------------------------- the bridge, the camp, and the lantern
bx = float(middle(BRIDGE))
by = max(h(bx - 1.25, BRIDGE), h(bx + 1.25, BRIDGE)) + 0.09
for i in range(5):
    E[f"bridge_{i}"] = {"transform": at(bx + rng.uniform(-0.06, 0.06), by + rng.uniform(-0.01, 0.01), BRIDGE + (i - 2) * 0.205, (rng.uniform(0, 360), rng.uniform(-1.5, 1.5), 0)), "mesh": mesh("log_bridge", "log")}
    E[f"bridge_{i}_ends"] = {"parent": f"bridge_{i}", "mesh": mesh("log_bridge_board", "rings")}
E["bridge_body"] = {"transform": at(bx, by, BRIDGE), "collider": {"size": [2.7, 0.2, 1.02]}}

fx, fz = FIRE
fy = h(fx, fz)
ring = [(fx + 0.44 * math.cos(a), h(fx + 0.44 * math.cos(a), fz + 0.44 * math.sin(a)) + 0.03, fz + 0.44 * math.sin(a), a * 200, rng.uniform(0.11, 0.155)) for a in (i * 2 * math.pi / 10 for i in range(10))]
E["fire_ring"] = {"mesh": mesh("rock_2", "stone_fire", copies=copies("fire_ring", ring))}
for i in range(5):
    a = i * 72 + rng.uniform(-12, 12)
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    E[f"fire_log_{i}"] = {"transform": at(fx + 0.13 * c, fy + 0.17, fz - 0.13 * s, (0, a, -38), 0.85), "mesh": mesh("log_fire", "embers")}
    E[f"fire_log_{i}_ends"] = {"parent": f"fire_log_{i}", "transform": {"scale": [1.01, 1.17, 1.17]}, "mesh": mesh("log_fire_board", "embers")}
E["fire_body"] = {"transform": at(fx, fy + 0.2, fz), "collider": {"shape": "cylinder", "radius": 0.6, "height": 0.6}}
E["fire"] = {"transform": at(fx, fy + 0.06, fz, 20), "mesh": mesh("flame", "flame", casts_shadows=False, decals=False)}
E["sparks"] = {"transform": at(fx, fy + 0.35, fz, (90, 0, 0)),
               "particles": {"look": "spark", "rate": 7, "life": 1.9, "speed": 0.9, "spread": 28, "radius": 0.1, "gravity": -0.05, "drag": 0.5, "size": 0.012, "end_size": 0.004, "stretch": 0.02, "color": [1.0, 0.5, 0.12], "end_color": [1.0, 0.15, 0.02], "opacity": 1, "glow": 30}}
E["fire_smoke"] = {"transform": at(fx, fy + 1.25, fz, (90, 0, 0)),
                   "particles": {"rate": 6, "life": 6, "speed": 0.55, "spread": 9, "radius": 0.08, "gravity": -0.012, "drag": 0.12, "size": 0.25, "end_size": 1.7, "color": [0.5, 0.5, 0.52], "end_color": [0.5, 0.5, 0.52], "opacity": 0.045}}
E["fire_light"] = {"transform": at(fx, fy + 0.55, fz), "light": {"type": "point", "color": [1.0, 0.45, 0.13], "intensity": 1.9, "range": 10.5, "radius": 0.12}, "script": {"source": "scripts/fire.lua"}}
E["bench"] = {"transform": at(4.75, h(4.75, 1.5), 1.5, 80), "mesh": mesh("bench", "bench"), "collider": {"shape": "box", "size": [1.7, 0.84, 0.4]}}
E["bench_top"] = {"parent": "bench", "mesh": mesh("bench_board", "bench_board")}

lx, lz = LANTERN
ly = h(lx, lz)
E["lantern_post"] = {"transform": at(lx - 0.36, ly + 0.80, lz, (0, 0, 88), (0.70, 0.36, 0.36)), "mesh": mesh("log_bridge", "post")}
E["lantern_arm"] = {"transform": at(lx - 0.10, ly + 1.62, lz, (0, 0, 6), (0.29, 0.22, 0.22)), "mesh": mesh("log_bridge", "post")}
E["lantern"] = {"transform": at(lx + 0.18, ly + 1.63, lz, 20), "mesh": mesh("lantern")}
E["lantern_light"] = {"parent": "lantern", "transform": at(0, -0.2, 0), "light": {"type": "point", "color": [1.0, 0.56, 0.22], "intensity": 0.75, "range": 4.5, "radius": 0.03}, "script": {"source": "scripts/fire.lua"}}
E["lantern"]["mesh"]["casts_shadows"] = False
# One more where the path comes to the bridge. It shows the lower falls, and the pond mirrors it
lx, lz = -1.25, 3.75
ly = h(lx, lz)
E["low_lantern_post"] = {"transform": at(lx - 0.36, ly + 0.55, lz, (0, 0, 86), (0.55, 0.36, 0.36)), "mesh": mesh("log_bridge", "post")}
E["low_lantern_arm"] = {"transform": at(lx - 0.13, ly + 1.20, lz, (0, 0, 8), (0.27, 0.22, 0.22)), "mesh": mesh("log_bridge", "post")}
E["low_lantern"] = {"transform": at(lx + 0.14, ly + 1.21, lz, 60), "mesh": mesh("lantern", casts_shadows=False)}
E["low_lantern_light"] = {"parent": "low_lantern", "transform": at(0, -0.2, 0), "light": {"type": "point", "color": [1.0, 0.56, 0.22], "intensity": 0.85, "range": 4.4, "radius": 0.03}, "script": {"source": "scripts/fire.lua"}}

# ---------------------------------------------------------------- the cottage
cx, cz, turn = COTTAGE
E["cottage"] = {"transform": at(cx, h(cx, cz) + 0.1, cz, turn), "collider": {"size": [9.2, 12, 6.2]}}
for part, material in (("base", "base"), ("walls", "walls"), ("roof", "roof"), ("glass", "window"), ("trim", "trim")):
    E["cottage_" + part] = {"parent": "cottage", "mesh": mesh("cottage_" + part, material)}
# Their shadows would cost 4 ms in each frame, and nobody sees them between the trees
for i, (x, z, a) in enumerate(((-2.7, 3.2, 180), (2.7, 3.2, 180), (4.7, 0, -90))):
    E[f"window_light_{i}"] = {"parent": "cottage", "transform": at(x, 1.9, z, a), "light": {"type": "area", "color": [1.0, 0.52, 0.20], "intensity": 1.5, "range": 13, "shadows": False, "width": 1.0, "height": 1.1}}
E["chimney_smoke"] = {"parent": "cottage", "transform": at(1.6, 5.95, -0.4, (80, 30, 0)),
                      "particles": {"rate": 6, "life": 9, "speed": 0.6, "spread": 8, "radius": 0.12, "gravity": -0.01, "drag": 0.1, "size": 0.35, "end_size": 3.0, "color": [0.7, 0.7, 0.74], "end_color": [0.6, 0.62, 0.68], "opacity": 0.20}}


# ---------------------------------------------------------------- what grows, and what lies around
def to_line(x, z, x0, z0, x1, z1):
    t = max(0.0, min(1.0, ((x - x0) * (x1 - x0) + (z - z0) * (z1 - z0)) / ((x1 - x0) ** 2 + (z1 - z0) ** 2)))
    return math.hypot(x - x0 - t * (x1 - x0), z - z0 - t * (z1 - z0))


def in_sun(x, z):
    far, beside = to_sun(x, z)
    return far > 6 and beside < 0.8 + 0.07 * far


def free(x, z, stream=2.3, path=0.9, camp=3.0, pond=1.5, view=1.9):
    """Nothing large stands in the water, on the path, in the camp, in the cottage, or before the camera."""
    return (near_stream(x, z) > stream and float(path_way(x, z)) > path and math.hypot(x - FIRE[0] - 0.6, z - FIRE[1]) > camp and not in_pond(x, z, pond)
            and math.hypot(x - cx, z - cz) > 7.2 and to_line(x, z, 1.5, 9.5, cx + 2, cz + 3) > view and to_line(x, z, 1.8, 13, 0.2, 4) > 2.0 and not in_sun(x, z))


taken = []


def trees(name, count, near_, far, gap, size, reach):
    out = []
    for x, z, a, b in scatter(name, count * 3, far, gap, lambda x, z: free(x, z, stream=reach, pond=1.35 + 0.25 * reach, view=0.5 if name.startswith("birch") else 1.9), near_):
        if len(out) < count and all((x - p[0]) ** 2 + (z - p[1]) ** 2 > (gap * 0.8) ** 2 for p in taken):
            taken.append((x, z))
            out.append((x, h(x, z) - 0.04, z, a * 360, size[0] + (size[1] - size[0]) * b))
    return out


for name, bark, needles, count, near_, far, gap, size, reach in (
        ("spruce_2", "spruce_2", "spruce_leaf", 95, 3, 30, 1.9, (0.85, 1.25), 2.9), ("spruce_1", "spruce_1", "spruce_leaf", 60, 2, 26, 1.7, (0.8, 1.2), 2.6),
        ("birch_1", "birch", "birch_leaf", 11, 2, 15, 2.6, (0.85, 1.15), 2.1), ("birch_2", "birch", "birch_leaf", 8, 2, 15, 2.6, (0.85, 1.1), 2.1), ("spruce_3", "spruce_3", "spruce_leaf", 42, 2, 20, 1.4, (0.35, 1.0), 1.9)):
    places = trees(name, count, near_, far, gap, size, reach)
    # Those that somebody can stand beside have branches with many small sprays
    close = [p for p in places if name.startswith("spruce") and (near_stream(p[0], p[2]) < 7.5 or path_way(p[0], p[2]) < 3.6)]
    print(name, len(places), "of which close:", len(close))
    for kind, some in ((name, [p for p in places if p not in close]), (name + "_near", close)):
        if some:
            path = copies(kind, some)
            E[kind] = {"mesh": mesh(kind, bark, copies=path), "collider": {"shape": "cylinder", "radius": 0.2, "height": 5}}
            E[kind + "_leaves"] = {"mesh": mesh(kind + "_leaf", needles, copies=path)}
            if kind != name:
                E[kind + "_leaves"]["mesh"]["casts_shadows"] = False  # nobody sees those of single sprays at dusk

big = {k: [] for k in (1, 2, 3)}
for i, (x, z, a, b) in enumerate(scatter("boulders", 85, 17, 0.75, lambda x, z: free(x, z, 1.25, 0.75, 1.7, 1.12), 0.5)):
    r = 0.14 + 0.62 * b ** 2.2 * min(1.0, max(0.25, (near_stream(x, z) - 0.9) / 1.4))
    big[1 + i % 3].append((x, h(x, z) + r * 0.12, z, a * 360, r))
for k, places in big.items():
    E[f"boulders_{k}"] = {"mesh": mesh(f"rock_{k}", "stone", copies=copies(f"boulders_{k}", places)), "collider": {"shape": "sphere", "radius": 0.85}}

ferns = {1: [], 2: []}
for i, (x, z, a, b) in enumerate(scatter("ferns", 330, 14, 0.42, lambda x, z: free(x, z, 0.95, 0.65, 1.7, 1.12) and rng.random() < 1.5 / (0.6 + near_stream(x, z) * 0.45), 0.3)):
    ferns[1 + (i % 3 == 0)].append((x, h(x, z) - 0.02, z, a * 360, 0.65 + 0.65 * b))
for k, places in ferns.items():
    E[f"ferns_{k}"] = {"mesh": mesh(f"fern_{k}", "fern", copies=copies(f"ferns_{k}", places))}

for i, (x, z, a, size) in enumerate(((-2.75, 0.9, 72, 1.0), (4.9, -3.6, 28, 1.1), (-5.4, -5.8, -20, 1.15), (6.6, 6.0, 100, 0.9))):
    d = 2.2 * size
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    y0, y1 = h(x - d * c, z + d * s), h(x + d * c, z - d * s)
    E[f"trunk_{i}"] = {"transform": at(x, (y0 + y1) / 2 + 0.15, z, tilt(a, math.degrees(math.atan2(y1 - y0, 2 * d))), size), "mesh": mesh("log_old", "log_old"), "collider": {"size": [5.0, 0.5, 0.5]}}
    E[f"trunk_{i}_ends"] = {"parent": f"trunk_{i}", "mesh": mesh("log_old_board", "rings")}
stumps = [(-2.0, 4.9), (2.45, -1.2), (-3.4, -3.3), (5.6, 3.6)]
E["stumps"] = {"mesh": mesh("stump", "stump", copies=copies("stumps", [(x, h(x, z), z, i * 80, 1.0 - 0.08 * i) for i, (x, z) in enumerate(stumps)])), "collider": {"shape": "cylinder", "radius": 0.24, "height": 0.8}}
E["stump_tops"] = {"mesh": mesh("stump_board", "rings", copies="meshes/stumps.copies.json")}
for name, count in (("toadstools", 16), ("chanterelles", 26)):
    E[name] = {"mesh": mesh(name, copies=copies(name, [(x, h(x, z) - 0.01, z, a * 360, 0.8 + 0.6 * b) for x, z, a, b in scatter(name, count, 8, 0.5, lambda x, z: free(x, z, 0.95, 0.35, 1.2, 1.1), 0.5)]))}

# ---------------------------------------------------------------- moss that stands up, in layers above whatever it grows on
LAYERS = 6
def moss(name, amount, places=None, **more):
    for i in range(LAYERS):
        parent = {} if name in ("stones_0", "stones_1", "dam_stones", "stumps") or name.startswith("boulders") else {"parent": name}
        source = {k: v for k, v in E[name]["mesh"].items() if k in ("source", "copies")} | ({"copies": places} if places else {})
        E[f"moss_{name}_{i}"] = parent | {"mesh": source | {"material": "materials/moss.material.json", "casts_shadows": False, "decals": False, "parameters": {"moss": amount, "layer": round(i / (LAYERS - 1), 3)} | more}}


for name in ("stones_0", "stones_1"):
    moss(name, 0.60, wet=0.30)
moss("dam_stones", 0.62)
for k, places in big.items():
    # Nobody comes close enough to the others to see single shoots
    moss(f"boulders_{k}", 0.62, copies(f"boulders_{k}_near", [p for p in places if near_stream(p[0], p[2]) < 4.5 or path_way(p[0], p[2]) < 2.5]))
for name in ["trunk_over"] + [f"trunk_{i}" for i in range(4)]:
    moss(name, 0.78)
for i in range(5):
    moss(f"bridge_{i}", 0.55, tall=0.016, bulge=0.016)
moss("stumps", 0.72)
moss("spruce_pond", 0.66)
moss("birch_over", 0.46, tall=0.018, bulge=0.012)
moss("log_fall", 0.42, tall=0.016, bulge=0.012)
step = SIZE / (POINTS - 1)
middle_of = [-SIZE / 2 + (n + (NEAR[2] - 1) / 2) * step for n in NEAR[:2]]
for i in range(LAYERS - 1):
    E[f"moss_land_{i}"] = {"transform": at(middle_of[0], LOW, middle_of[1]), "mesh": {"source": "meshes/land_near.terrain.json", "material": "materials/moss_land.material.json", "casts_shadows": False, "decals": False, "parameters": {"moss": 0.0, "layer": round(i / (LAYERS - 2), 3), "tall": 0.026, "bulge": 0.022}}}

E["fireflies"] = {"transform": at(0.3, 1.9, -0.5), "swarm": {"count": 110, "fill": True, "box": [11, 3.4, 15], "speed": 0.02, "turbulence": 0.7, "turbulence_size": 1.6, "turbulence_speed": 0.35, "size": 0.014, "color": [0.75, 1.0, 0.22], "brightness": 14}}
E["mist"] = {"transform": at(0.5, 0.12, 6.7, (90, 0, 0)), "particles": {"rate": 3, "life": 9, "speed": 0.05, "spread": 80, "radius": 2.2, "size": 1.0, "end_size": 2.6, "color": [0.8, 0.85, 0.9], "end_color": [0.8, 0.85, 0.9], "opacity": 0.05}}

E["camera"] = {"transform": at(0.9, 3.25, -3.9, (-20, 20, 0)), "camera": {"fov": 45, "near": 0.03, "far": 400, "bloom": 0.07, "exposure": 0.35, "sharpness": 0.4},
               "auto_exposure": {"strength": 0.75, "min": -3, "max": 7, "to_dark": 4, "to_bright": 2},
               "film": {"look": "film", "contrast": 1.06, "saturation": 0.94, "vignette": 0.28, "grain": 0.015, "shadows": [0.86, 1.0, 1.08], "highlights": [1.03, 1.0, 0.95]},
               "audio_listener": {}, "script": {"source": "scripts/visit.lua"}}
E["walker"] = {"transform": at(-1.75, h(-1.75, 5.4) + 1.1, 5.4), "collider": {"shape": "capsule", "radius": 0.22, "height": 1.2, "friction": 0}, "rigid_body": {"mass": 70, "lock_rotation": True, "gravity": 0}}
for name, clip, x, y, z, volume, near_ in (("sound_of_brook", "brook", 0.2, 0.8, 2.0, 0.55, 2.2), ("sound_of_fall", "fall", -0.35, 1.1, -2.1, 0.60, 1.3), ("sound_of_spring", "fall", -0.3, 2.1, -4.9, 0.35, 1.2), ("sound_of_fire", "fire", FIRE[0], fy + 0.3, FIRE[1], 0.75, 1.4)):
    E[name] = {"transform": at(x, y, z), "audio_source": {"clip": f"sounds/{clip}.ogg", "loop": True, "volume": volume, "spatial": True, "min_distance": near_, "max_distance": 45}}
E["sound_of_forest"] = {"audio_source": {"clip": "sounds/evening.ogg", "loop": True, "volume": 0.5}}
E["words"] = {"ui": {"anchor": "bottom", "y": -46}, "text": {"value": "W A S D  walk      C  back to the film", "size": 24, "color": [1, 0.93, 0.8], "opacity": 0, "shadow": 0.6, "align": "center"}}

boxes = sum("collider" in e and k.split("_")[0] in ("bed", "bank", "flume", "dam", "log", "bridge") for k, e in E.items()) + len(balls)
print(f"{len(E)} entities, {len(taken)} trees, about {boxes} colliders in the water")
(HOME / "scenes" / "main.scene.json").write_text(json.dumps({"entities": E}, indent=2) + "\n")
