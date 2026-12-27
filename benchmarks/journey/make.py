#!/usr/bin/env python3
"""Writes the journey project: python3 make.py <downloads> <sculta program> <project folder>.

The downloads come from fetch.py. Nothing of the result belongs in the repository: it is 4 GB.
"""

import json
import math
import shutil
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

import earth

HERE = Path(__file__).resolve().parent
RALLY = HERE.parent.parent / "games" / "rally" / "meshes"
DOWNLOADS, SCULTA, OUT = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
EARTH, MOON, WAY = earth.RADIUS, 1_737_400.0, 384_400_000.0

HANGAR = ["overhead_crane", "old_military_compressor", "flood_lights", "drill_press_01", "vintage_cabinet_01",
          "modular_pipes", "modular_airduct_rectangular_01", "vintage_radio_transceiver", "chemistry_set", "tool_cart",
          "portable_welding_cart", "ladder_sectioned_01", "portable_generator", "drawer_cabinet",
          "industrial_coffee_table", "CoffeeCart_01", "potted_plant_01", "wheelchair_01"]
BASE = ["gaming_console", "potted_plant_02", "pachira_aquatica_01", "Camera_01", "filmstrip_projector_8mm",
        "power_box_01", "vintage_microscope", "caged_hanging_light", "metal_jerrycan", "plastic_crate_03",
        "industrial_storage_cart", "old_drill_press", "dining_chair_02", "chess_set", "tea_set_01",
        "modular_electric_cables"]
WILD = ["fir_sapling", "boulder_01", "namaqualand_boulder_02", "namaqualand_boulder_05", "namaqualand_boulder_06",
        "coast_rocks_05", "namaqualand_cliff_02", "shrub_01"]


def write(path, value):
    (OUT / path).parent.mkdir(parents=True, exist_ok=True)
    (OUT / path).write_text(json.dumps(value) + "\n")


def write_png(path, pixels):
    """8 or 16 bits per channel."""
    kind = {1: 0, 3: 2, 4: 6}[1 if pixels.ndim == 2 else pixels.shape[2]]
    rows = pixels.astype(">u2" if pixels.dtype == np.uint16 else np.uint8).reshape(len(pixels), -1).view(np.uint8)
    data = np.zeros((len(rows), rows.shape[1] + 1), np.uint8)
    data[:, 1:] = rows

    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))

    header = struct.pack(">IIBBBBB", pixels.shape[1], len(pixels), 16 if pixels.dtype == np.uint16 else 8, kind, 0, 0, 0)
    (OUT / path).parent.mkdir(parents=True, exist_ok=True)
    (OUT / path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(data.tobytes(), 1))
                             + chunk(b"IEND", b""))


def noise(size, steepness, seed):
    """Hills of all sizes that repeat at the edges, from about -3 to 3."""
    rng = np.random.default_rng(seed)
    waves = np.fft.rfft2(rng.standard_normal((size, size)).astype(np.float32))
    y, x = np.fft.fftfreq(size)[:, None] * size, np.fft.rfftfreq(size)[None] * size
    strength = 1 / np.maximum(np.hypot(x, y), 1) ** steepness
    strength[0, 0] = 0
    hills = np.fft.irfft2(waves * strength, s=(size, size)).astype(np.float32)
    return hills / hills.std()


def step(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def look_up(field, wide, x, z):
    """A square field that is `wide` meters across, at places in meters from its middle, without steps."""
    n = len(field)
    u, v = np.clip((x / wide + 0.5) * (n - 1), 0, n - 1.001), np.clip((z / wide + 0.5) * (n - 1), 0, n - 1.001)
    i, j = u.astype(int), v.astype(int)
    a, b = step(0, 1, u - i) * 0.5 + (u - i) * 0.5, step(0, 1, v - j) * 0.5 + (v - j) * 0.5
    return ((field[j, i] * (1 - a) + field[j, i + 1] * a) * (1 - b)
            + (field[j + 1, i] * (1 - a) + field[j + 1, i + 1] * a) * b)


def grid(points, wide):
    line = np.linspace(-wide / 2, wide / 2, points, dtype=np.float32)
    return line[None, :].repeat(points, 0), line[:, None].repeat(points, 1)


def save_land(name, heights, wide):
    low, high = float(heights.min()), float(heights.max())
    write_png(f"terrain/{name}.png", ((heights - low) / (high - low) * 65535).round().astype(np.uint16))
    write(f"terrain/{name}.terrain.json", {"heights": f"terrain/{name}.png", "size": [wide, high - low, wide]})
    return low


NEAR, FAR, WIDE = 8192.0, 81920.0, 655360.0
STATION = (0, 400_000, -14_000)


def material(name, **fields):
    write(f"materials/{name}.material.json", fields)
    return f"materials/{name}.material.json"


def surface(name, texture, tiling, **more):
    for kind in ("diff", "nor", "arm"):
        target = OUT / "textures" / f"{texture}_{kind}.jpg"
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists():
            shutil.copy(DOWNLOADS / "tex" / target.name, target)
    fields = {"base_color": [1, 1, 1], "roughness": 1, "tiling": tiling, "base_color_texture": f"textures/{texture}_diff.jpg",
              "normal_texture": f"textures/{texture}_nor.jpg", "metallic_roughness_texture": f"textures/{texture}_arm.jpg"}
    return material(name, **{**fields, **more})


def model(name):
    """Copies a downloaded model, and returns its path."""
    folder = OUT / "models" / name
    if not folder.exists():
        shutil.copytree(DOWNLOADS / "models" / name, folder)
    return f"models/{name}/{name}.gltf"


def at(x, y, z, turn=0.0, scale=1.0):
    return {"position": [round(x, 3), round(y, 3), round(z, 3)], "rotation": turn if isinstance(turn, list) else [0, round(turn, 1), 0],
            "scale": scale if isinstance(scale, list) else [scale] * 3}


def zone(name, entities):
    """A prefab: everything of one place below one entity."""
    whole = {name: {"transform": {}}}
    for key, entity in entities.items():
        whole[key] = {"parent": name, **entity}
    write(f"zones/{name}.prefab.json", {"entities": whole})


def props(names, rows, start, length, seed, room):
    """Fills both sides of an aisle."""
    rng = np.random.default_rng(seed)
    placed = {}
    spots = [(side * x, start - (i + 0.5) * length / count) for x, count in rows for i in range(count) for side in (-1, 1)]
    for number, (x, z) in enumerate(spots):
        name = names[number % len(names)]
        turn = (90 if x < 0 else -90) + rng.uniform(-12, 12)
        height, size = room.get(name, (0.0, 1.0))
        placed[f"{name}_{number}"] = {"transform": at(x, height, z, turn, size), "mesh": {"source": model(name)}}
    return placed


def building():
    floor = surface("hangar_floor", "hangar_concrete_floor", 2)
    wall = surface("hangar_wall", "box_profile_metal_sheet", 3)
    roof = surface("hangar_roof", "concrete_panels", 2)
    door = surface("hangar_door", "blue_metal_plate", 2)
    e = {"hangar_probes": {"transform": at(0, 4.9, 0), "light_probes": {"size": [25, 10.4, 61], "spacing": 2}}}
    for i in range(5):
        z = 24 - 12 * i
        for side in (-1, 1):
            e[f"floor_{i}_{side}"] = {"transform": at(side * 6, 0, z, scale=[12, 1, 12]), "mesh": {"source": "plane", "material": floor}}
            e[f"roof_{i}_{side}"] = {"transform": at(side * 6, 10.2, z, scale=[12, 0.4, 12]), "mesh": {"source": "cube", "material": roof}}
            e[f"wall_{i}_{side}"] = {"transform": at(side * 12.2, 5, z, scale=[0.4, 10.4, 12]), "mesh": {"source": "cube", "material": wall}}
    e["back"] = {"transform": at(0, 5, 30.2, scale=[25, 10.4, 0.4]), "mesh": {"source": "cube", "material": wall}}
    for side in (-1, 1):
        e[f"front_{side}"] = {"transform": at(side * 8.25, 5, -30.2, scale=[8.5, 10.4, 0.4]), "mesh": {"source": "cube", "material": wall}}
    e["front_top"] = {"transform": at(0, 8.1, -30.2, scale=[8, 4.2, 0.4]), "mesh": {"source": "cube", "material": wall}}
    e["hangar_door"] = {"transform": at(0, 3, -30.45, scale=[8.2, 6, 0.1]), "mesh": {"source": "cube", "material": door}}
    write("trusses.copies.json", {"copies": [[0, 0, 27 - 6 * i] for i in range(10)]})
    e["trusses"] = {"mesh": {"source": "meshes/truss.glb", "copies": "trusses.copies.json"}}
    for i in range(8):
        side = -1 if i % 2 else 1
        e[f"lamp_{i}"] = {"transform": at(side * 5, 8.3, 26 - 7.4 * i, [-90, 0, 0]),
                          "light": {"type": "area", "width": 2.2, "height": 1.0, "intensity": 110, "range": 17, "color": [1, 0.94, 0.85]}}
        e[f"tube_{i}"] = {"transform": at(side * 5, 8.36, 26 - 7.4 * i, scale=[2.2, 0.05, 1.0]),
                          "mesh": {"source": "cube", "casts_shadows": False, "material": material("tube", base_color=[0, 0, 0], emissive=[9, 8.4, 7.6])}}
    room = {"modular_airduct_rectangular_01": (1.4, 1.0), "vintage_radio_transceiver": (0, 1.8), "chemistry_set": (0, 2.4)}
    small = [name for name in HANGAR if name != "overhead_crane"]
    e.update(props(small, ((3.2, 17), (5.6, 17), (8.2, 17), (10.4, 13)), 28, 54, 1, room))
    for i, z in enumerate((15, -14)):
        e[f"crane_{i}"] = {"transform": at(0, 8.4, z), "mesh": {"source": model("overhead_crane")}}
    return e


def to_linear(color):
    return np.where(color <= 0.04045, color / 12.92, ((color + 0.055) / 1.055) ** 2.4)


def to_srgb(light):
    return np.where(light <= 0.0031308, light * 12.92, 1.055 * np.maximum(light, 1e-9) ** (1 / 2.4) - 0.055)


# Satellite pictures are darker than the ground is, and bright deserts should not get white.
LIGHTER = to_srgb(np.minimum(2.2 * (_c := to_linear(np.arange(256) / 255)) / (1 + 1.2 * _c), 1)).astype(np.float32) * 255


def save_picture(path, pixels):
    (OUT / path).parent.mkdir(parents=True, exist_ok=True)
    kind = "gray" if pixels.ndim == 2 else "rgb24"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", kind, "-s", f"{pixels.shape[1]}x{pixels.shape[0]}", "-i", "-", "-q:v", "2",
                    "-pix_fmt", "gray" if pixels.ndim == 2 else "yuvj444p", OUT / path], input=pixels.tobytes(), check=True)


def seen_from_above(name, source, size, wide, middle=0.0):
    """A satellite picture in the plane of the land, with pixels in the middle of what they cover."""
    west, south, east, north = earth.bounds(name)
    line = (np.arange(size) + 0.5) / size * wide - wide / 2
    result = np.empty((size, size, 3), np.uint8)

    def rows(first):
        z = line[first:first + 256, None].repeat(size, 1) + middle
        lat, lon = earth.places(np.broadcast_to(line, z.shape), z)
        result[first:first + 256] = LIGHTER[earth.sample(source, (lon - west) / (east - west) * source.shape[1], (north - lat) / (north - south) * source.shape[0]).round().astype(np.uint8)]

    with ThreadPoolExecutor(6) as pool:
        list(pool.map(rows, range(0, size, 256)))
    return result


def wet(picture):
    """Where a satellite picture shows water: dark, and more blue than green."""
    r, g, b = (picture[..., i].astype(np.float32) for i in range(3))
    return step(4, 14, b - np.maximum(r, g)) * step(150, 110, g)


NEAR_Z = -2000.0  # the middle of the most detailed square, because the flight goes that way


def off_route(x, z):
    return np.hypot(x, z - np.clip(z, -2600, 100))


def ground(heights, x, z):
    """How high the land is above the hangar. Along the route, there is a flat valley."""
    x, z = x.astype(np.float64), z.astype(np.float64)
    site = float(heights.at(np.zeros((1, 1)), np.zeros((1, 1)))[0, 0])
    sinks = EARTH - np.sqrt(EARTH**2 - x * x - z * z)
    return ((heights.at(x, z) - site) * step(120, 1500, off_route(x, z)) - sinks).astype(np.float32)


def save_copies(name, columns):
    """X, height, z, turn, and size of each."""
    text = "\n".join("[%.2f,%.2f,%.2f,%.0f,%.2f]," % row for row in zip(*(c.tolist() for c in columns)))
    (OUT / f"terrain/{name}.copies.json").write_text('{"copies": [\n' + text.rstrip(",") + "\n]}\n")
    return f"terrain/{name}.copies.json"


def square(name):
    """One of the squares of real land."""
    wide, points, pixels = earth.SQUARES[name]
    heights = earth.Heights(DOWNLOADS, name)
    x, z = grid(points, wide)
    land = ground(heights, x, z)
    # Below the next smaller square, so that only one of them shows.
    names = list(earth.SQUARES)
    inner, middle, depth = (NEAR, NEAR_Z, 60) if name == names[0] else (earth.SQUARES[names[names.index(name) - 1]][0], 0, 0)
    depth = depth or 3 * wide / points
    cell = wide / points
    inside = np.maximum(abs(x), abs(z - middle))
    land -= (depth * step(inner / 2 - 2 * cell, inner / 2 - 8 * cell, inside)).astype(np.float32)
    low = save_land(name, land, wide)
    picture = seen_from_above(name, earth.load_picture(DOWNLOADS, name), pixels, wide)
    save_picture(f"earth/{name}.jpg", picture)
    small = picture[::2, ::2]
    # Red is not used, green is how rough it is, and blue is for metal.
    rough = (255 * (0.95 - 0.7 * wet(small))).astype(np.uint8)
    save_picture(f"earth/{name}_rough.jpg", np.stack([rough, rough, np.zeros_like(rough)], -1))
    look = material(name, base_color=[1, 1, 1], roughness=1, base_color_texture=f"earth/{name}.jpg", metallic_roughness_texture=f"earth/{name}_rough.jpg")
    return {name: {"transform": at(0, low, 0), "mesh": {"source": f"terrain/{name}.terrain.json", "casts_shadows": False, "material": look}}}


def country():
    """The land beyond the forest, up to a part of the globe, and the globe below it."""
    e = {}
    with ThreadPoolExecutor(2) as pool:
        for made in pool.map(square, earth.SQUARES):
            e.update(made)
    save_picture("maps/earth.jpg", LIGHTER[earth.load_picture(DOWNLOADS, "globe")].round().astype(np.uint8))
    look = material("earth", base_color=[1, 1, 1], roughness=0.9, base_color_texture="maps/earth.jpg", shader="shaders/planet.glsl",
                    parameters={"latitude": earth.SITE[0], "longitude": earth.SITE[1], "water": 1, "radius": EARTH}, reach=EARTH / 1000)
    # Just below the sea of the squares, so that it never shows through them.
    low = float(earth.Heights(DOWNLOADS, "land_1").at(np.zeros((1, 1)), np.zeros((1, 1)))[0, 0]) + 400
    e["earth_ball"] = {"transform": at(0, -EARTH - low, 0, scale=EARTH), "mesh": {"source": "meshes/globe.glb", "material": look, "casts_shadows": False}}
    return e


def land():
    """8 km around the route with a point every 2 m, and a forest that goes on beyond it."""
    heights = earth.Heights(DOWNLOADS, "land_1")
    x, z = grid(4097, NEAR)
    z = z + NEAR_Z
    detail = np.pad(noise(4096, 1.75, 6), ((0, 1), (0, 1)), mode="wrap")
    edge = step(NEAR / 2, NEAR / 2 - 500, np.maximum(abs(x), abs(z - NEAR_Z)))
    near = ground(heights, x, z)
    near += (detail * edge * (0.8 + 6 * step(90, 900, off_route(x, z))) * step(45, 130, np.hypot(x, np.maximum(abs(z), 0)))).astype(np.float32)
    lake = np.hypot((x - 60) / 330, (z + 1650) / 520) + 0.05 * detail
    near = near * step(0.95, 1.5, lake) - 16 * (1 - step(0.55, 1.08, lake))
    # The floor of the hangar is just above the ground.
    near = np.where((abs(x) < 24) & (abs(z) < 42), -0.12, near).astype(np.float32)
    near_low = save_land("near", near, NEAR)

    slope = np.hypot(*np.gradient(near[::2, ::2], 4.0))
    rock = step(0.45, 0.8, slope)
    gravel = np.maximum(1 - step(1.05, 1.2, lake[::2, ::2]), 0) * (1 - rock)
    grass = 1 - np.maximum(rock, gravel)
    weights = np.stack([grass, rock, gravel, np.zeros_like(rock)], -1)[:2048, :2048]
    write_png("terrain/weights.png", (weights * 255).astype(np.uint8))
    # From above, the ground has the colors of the satellite picture around it.
    layers = [surface("grass", "leafy_grass", 1600), surface("rock", "aerial_rocks_02", 160), surface("gravel", "gravel_floor", 1200)]
    mean = to_linear(earth.load([OUT / "textures" / "leafy_grass_diff.jpg"], 4096)[0, ::8, ::8] / 255).mean((0, 1))
    above = to_linear(seen_from_above("land_1", earth.load_picture(DOWNLOADS, "land_1"), 2048, NEAR, NEAR_Z) / 255)
    share = step(250, 1300, off_route(x, z))[:-1:2, :-1:2, None]
    tint = np.clip(0.8 * (1 - share) + above / mean * share, 0, 1)
    save_picture("terrain/tint.jpg", (to_srgb(tint) * 255).round().astype(np.uint8))

    rng = np.random.default_rng(9)
    clearings = np.pad(noise(1024, 1.5, 21), ((0, 1), (0, 1)), mode="wrap")

    def spread(count, reach, back, front, thin=None):
        """Random places on dry land in a box around the route: x, z, and height."""
        px, pz = rng.uniform(-reach, reach, count), rng.uniform(-front, back, count)
        i, j = ((px / NEAR + 0.5) * 2048).astype(int), (((pz - NEAR_Z) / NEAR + 0.5) * 2048).astype(int)
        inside = (abs(px) < NEAR / 2 - 4) & (abs(pz - NEAR_Z) < NEAR / 2 - 4)
        i, j = np.where(inside, i, 0), np.where(inside, j, 0)
        ok = inside & (lake[::2, ::2][j, i] > 1.1) & (slope[j, i] < 0.7) & ((abs(px) > 15) | (pz > 32) | (pz < -34))
        if thin is not None:
            ok &= rng.random(count) < thin(px, pz)
        px, pz = px[ok], pz[ok]
        return px, pz, look_up(near, NEAR, px, pz - NEAR_Z)

    def finish(name, spots, sizes, sunk=0.04):
        px, pz, height = spots
        return save_copies(name, (px, height - sunk, pz, rng.uniform(0, 360, len(px)), rng.uniform(*sizes, len(px))))

    for name in ("spruce", "spruce_far", "pine", "pine_far", "grass"):
        (OUT / "meshes").mkdir(exist_ok=True)
        shutil.copy(RALLY / f"{name}.glb", OUT / "meshes" / f"{name}.glb")
    e = {"near": {"transform": at(0, near_low, NEAR_Z),
                  "mesh": {"source": "terrain/near.terrain.json", "material": material("land", base_color=[1, 1, 1], base_color_texture="terrain/tint.jpg", layer_weights="terrain/weights.png", layers=layers)}},
         "lake": {"transform": at(60, -3.2, -1650), "water": {"width": 760, "length": 1150, "wind": 5, "clarity": 4}}}

    def forest(px, pz):
        """No trees in the way of the camera while it is low, and some clearings."""
        way = np.where(pz > -2200, 9 + 5 * np.sin(pz / 37) * np.sin(pz / 91), 0) + np.where(pz > -60, 17, 0)
        return np.where(abs(px) < way, 0, 0.35 + 0.65 * step(-0.9, 0.1, look_up(clearings, NEAR, px, pz - NEAR_Z)))

    wide = NEAR / 2 + 5000
    for kind, count, more in (("spruce", 700_000, 270_000), ("pine", 430_000, 160_000)):
        px, pz, height = spread(count, NEAR / 2, NEAR_Z + NEAR / 2, -(NEAR_Z - NEAR / 2), forest)
        # And farther apart, on the land around that.
        fx, fz = rng.uniform(-wide, wide, more), rng.uniform(-wide, wide, more) + NEAR_Z
        ok = np.maximum(abs(fx), abs(fz - NEAR_Z)) > NEAR / 2
        fx, fz = fx[ok], fz[ok]
        px, pz, height = np.concatenate([px, fx]), np.concatenate([pz, fz]), np.concatenate([height, ground(heights, fx[None], fz[None])[0]])
        copies = finish(kind, (px, pz, height), (0.7, 1.6))
        e[kind] = {"mesh": {"source": f"meshes/{kind}.glb", "copies": copies, "max_distance": 140}}
        e[kind + "_far"] = {"mesh": {"source": f"meshes/{kind}_far.glb", "copies": copies, "min_distance": 140}}
    # As far as one can see it, and in larger tufts where nobody comes close.
    e["grass"] = {"mesh": {"source": "meshes/grass.glb", "copies": finish("grass", spread(1_650_000, 700, 150, 1200), (0.8, 1.6)), "casts_shadows": False}}
    e["grass_far"] = {"mesh": {"source": "meshes/grass.glb", "casts_shadows": False,
                               "copies": finish("grass_far", spread(2_100_000, 1900, 700, 4300, lambda px, pz: (abs(px) > 700) | (pz > 150) | (pz < -1200)), (1.8, 3.0))}}

    def beside(gap):
        return lambda px, pz: (abs(px) > gap) & ((abs(px) > 26) | (pz < -44))

    for name, count, reach, front, sizes, gap in (("fir_sapling", 6000, 300, 1200, (1.0, 2.2), 6), ("shrub_01", 9000, 300, 1200, (0.8, 1.5), 5),
                                                  ("boulder_01", 2600, 900, 3500, (0.8, 2.4), 9), ("namaqualand_boulder_02", 2200, 900, 3500, (0.8, 3.0), 10),
                                                  ("coast_rocks_05", 300, 900, 3500, (0.8, 2.5), 16), ("namaqualand_cliff_02", 100, 1200, 3500, (0.8, 2.0), 60)):
        e[name] = {"mesh": {"source": model(name), "copies": finish(name, spread(count, reach, 0, front, beside(gap)), sizes)}}
    return e


def craters(heights, wide, count, smallest, largest, seed, keep):
    """Adds bowls with a rim, small ones far more often than large ones."""
    rng = np.random.default_rng(seed)
    n, meter = len(heights), (len(heights) - 1) / wide
    for size in np.sort(smallest * (1 - rng.random(count) * (1 - (smallest / largest) ** 1.6)) ** (-1 / 1.6))[::-1]:
        x, z = rng.uniform(-wide / 2, wide / 2, 2)
        if math.hypot(x, z - np.clip(z, -60, 700)) < keep + size * 1.7:
            continue
        reach = 2.2 * size
        i0, i1 = (int(np.clip((v / wide + 0.5) * (n - 1), 0, n - 1)) for v in (x - reach, x + reach))
        j0, j1 = (int(np.clip((v / wide + 0.5) * (n - 1), 0, n - 1)) for v in (z - reach, z + reach))
        if i1 - i0 < 3 or j1 - j0 < 3:
            continue
        gx = np.arange(i0, i1 + 1) / meter - wide / 2 - x
        gz = np.arange(j0, j1 + 1) / meter - wide / 2 - z
        r = np.hypot(gx[None], gz[:, None]) / size
        bowl = np.where(r < 1, (r * r - 1) * 0.2 + 0.045, 0.045 * np.exp(-(np.maximum(r - 1, 0) / 0.32) ** 1.4))
        heights[j0:j1 + 1, i0:i1 + 1] += (size * min(1, (500 / size) ** 0.6) * bowl * step(2.2, 1.6, r)).astype(np.float32)


def moon_from_above(x, z):
    """The color of the globe below places in meters around the base, as planet.glsl shows it."""
    source = earth.load([DOWNLOADS / "maps" / "moon8.jpg"], 8192)[0]
    up = np.sqrt(MOON**2 - x * x - z * z)
    u, v = 0.5 + np.arctan2(x, up) / (2 * math.pi), np.arccos(-z / MOON) / math.pi
    return 0.9 * to_linear(earth.sample(source, u * source.shape[1], v * source.shape[0]) / 255)


def moon_wide():
    """The hills and colors around the ground of the base. They turn into the globe at the outside."""
    x, z = grid(4097, WIDE)
    away = np.hypot(x, z)
    hills = 200 * np.pad(noise(4096, 1.7, 23), ((0, 1), (0, 1)), mode="wrap") * step(15_000, 60_000, away)
    craters(hills, WIDE, 30_000, 900, 40_000, 24, 38_000)
    hills *= step(320_000, 180_000, away)
    sand = to_linear(earth.load([OUT / "textures" / "moon_dusted_01_diff.jpg"], 4096)[0, ::8, ::8] / 255).mean((0, 1))
    spots = 1 + 0.07 * np.pad(noise(4096, 1.2, 25), ((0, 1), (0, 1)), mode="wrap") * step(15_000, 60_000, away) * step(320_000, 180_000, away)
    share = step(12_000, 160_000, away)[..., None]
    return hills, (sand * (1 - share) + moon_from_above(x.astype(np.float64), z.astype(np.float64)) * share) * spots[..., None], sand


def moon():
    dusty = surface("moon_dust", "moon_dusted_01", 900)
    hills, colors, sand = moon_wide()
    wide = np.pad(noise(1024, 1.7, 15), ((0, 1), (0, 1)), mode="wrap")
    x, z = grid(1025, FAR)
    off = np.hypot(x, z - np.clip(z, -60, 700))
    far = 170 * wide * step(200, 3500, off)
    craters(far, FAR, 900, 500, 9000, 16, 5200)
    far = far * step(FAR / 2, FAR / 2 - 9000, np.maximum(abs(x), abs(z))) + look_up(hills, WIDE, x, z)
    tint = np.stack([look_up(colors[..., i], WIDE, x, z) for i in range(3)], -1)[:-1, :-1] / sand
    save_picture("terrain/moon_tint.jpg", (to_srgb(np.clip(tint, 0, 1)) * 255).round().astype(np.uint8))
    write_png("terrain/moon_weights.png", np.full((64, 64, 4), (255, 0, 0, 0), np.uint8))
    # Lower below the next smaller square, so that only one of them shows.
    x_wide, z_wide = grid(4097, WIDE)
    cell = WIDE / 4096
    hole = 3 * cell * step(FAR / 2 - 2 * cell, FAR / 2 - 8 * cell, np.maximum(abs(x_wide), abs(z_wide)))
    sinks = MOON - np.sqrt(MOON**2 - x_wide.astype(np.float64) ** 2 - z_wide.astype(np.float64) ** 2)
    wide_low = save_land("moon_wide", (hills - sinks - hole).astype(np.float32), WIDE)
    save_picture("terrain/moon_wide.jpg", (to_srgb(np.clip(colors[:-1, :-1], 0, 1)) * 255).round().astype(np.uint8))
    sunk = 40 * (1 - step(NEAR / 2 - 500, NEAR / 2 - 90, np.maximum(abs(x), abs(z))))
    far_low = save_land("moon_far", far - np.hypot(x, z) ** 2 / (2 * MOON) - sunk, FAR)
    plain = look_up(far, FAR, *grid(4097, NEAR))
    x, z = grid(4097, NEAR)
    off = np.hypot(x, z - np.clip(z, -60, 700))
    edge = step(NEAR / 2, NEAR / 2 - 700, np.maximum(abs(x), abs(z)))
    ground = np.zeros_like(x) + 2.2 * np.pad(noise(4096, 1.6, 17), ((0, 1), (0, 1)), mode="wrap") * step(25, 120, off)
    craters(ground, NEAR, 5200, 7, 420, 18, 22)
    ground = plain + ground * edge - np.hypot(x, z) ** 2 / (2 * MOON)
    ground = np.where((abs(x) < 16) & (abs(z) < 40), -0.15, ground)
    low = save_land("moon_near", ground, NEAR)
    rng = np.random.default_rng(19)
    e = {"moon_near": {"transform": at(0, low, 0), "mesh": {"source": "terrain/moon_near.terrain.json", "material": surface("moon_near", "moon_01", 700)}},
         "moon_far": {"transform": at(0, far_low, 0),
                      "mesh": {"source": "terrain/moon_far.terrain.json", "casts_shadows": False, "material": material("moon_far", base_color=[1, 1, 1], base_color_texture="terrain/moon_tint.jpg", layer_weights="terrain/moon_weights.png", layers=[dusty])}},
         "moon_wide": {"transform": at(0, wide_low, 0),
                       "mesh": {"source": "terrain/moon_wide.terrain.json", "casts_shadows": False, "material": material("moon_wide", base_color=[1, 1, 1], roughness=0.95, base_color_texture="terrain/moon_wide.jpg")}}}
    stone = surface("moon_stone", "moon_macro_01", 3)
    for name, count, reach, sizes in (("namaqualand_boulder_05", 9000, 1200, (0.3, 2.5)), ("namaqualand_boulder_06", 9000, 1200, (0.3, 2.5)), ("boulder_01", 3000, 2500, (0.5, 5))):
        px, pz = rng.normal(0, reach / 2, count), rng.normal(300, reach / 2, count)
        ok = (np.hypot(px, pz - np.clip(pz, -60, 900)) > 14) & (abs(px) < 4000) & (abs(pz) < 4000)
        height = look_up(ground, NEAR, px, pz)
        places = [[round(float(v), 2) for v in (px[c], height[c] - 0.05, pz[c], rng.uniform(0, 360), rng.uniform(0.3, 1) ** 2 * sizes[1])] for c in np.flatnonzero(ok)]
        write(f"terrain/moon_{name}.copies.json", {"copies": places})
        e[f"moon_{name}"] = {"mesh": {"source": model(name), "copies": f"terrain/moon_{name}.copies.json", "material": stone}}
    return e


def base():
    floor = surface("base_floor", "large_floor_tiles_02", 2)
    grate = surface("base_grate", "anti_skid_tiles", 2)
    panel = surface("base_panel", "metal_plate_02", 2)
    door = surface("base_door", "metal_plate", 2)
    write("ribs.copies.json", {"copies": [[0, 0, 28 - 4 * i] for i in range(15)]})
    e = {"base_probes": {"transform": at(0, 2.6, 0), "light_probes": {"size": [15, 6, 61], "spacing": 1.4}},
         "vault": {"mesh": {"source": "meshes/vault.glb"}},
         "ribs": {"mesh": {"source": "meshes/rib.glb", "copies": "ribs.copies.json"}},
         "base_back": {"transform": at(0, 2.9, -30.1, scale=[14.6, 6, 0.3]), "mesh": {"source": "cube", "material": panel}},
         "base_top": {"transform": at(0, 4.4, 30.1, scale=[14.6, 2.8, 0.3]), "mesh": {"source": "cube", "material": panel}},
         "base_door": {"transform": at(0, 1.5, 30.35, scale=[4.1, 3, 0.1]), "mesh": {"source": "cube", "material": door}}}
    for side in (-1, 1):
        e[f"base_front_{side}"] = {"transform": at(side * 4.65, 1.5, 30.1, scale=[5.3, 3, 0.3]), "mesh": {"source": "cube", "material": panel}}
    for i in range(10):
        z = 27 - 6 * i
        for column in (-1, 0, 1):
            e[f"base_floor_{i}_{column}"] = {"transform": at(column * 5, 0, z, scale=[5, 1, 6]), "mesh": {"source": "plane", "material": floor if column else grate}}
    for i in range(10):
        color = ([0.75, 0.88, 1], [1, 0.8, 0.6])[i % 3 == 2]
        e[f"base_lamp_{i}"] = {"transform": at(0, 5.0, 27 - 6 * i, [-90, 0, 0]),
                               "light": {"type": "area", "width": 0.5, "height": 3.0, "intensity": 32, "range": 10, "color": color}}
        e[f"base_strip_{i}"] = {"transform": at(0, 5.05, 27 - 6 * i, scale=[0.5, 0.04, 3.0]),
                                "mesh": {"source": "cube", "casts_shadows": False, "material": material(f"strip_{i % 3 == 2}", base_color=[0, 0, 0], emissive=[8 * c for c in color])}}
    room = {"gaming_console": (0, 2.2), "Camera_01": (0, 3), "vintage_microscope": (0, 2.5), "caged_hanging_light": (0.4, 1), "chess_set": (0, 1.8),
            "tea_set_01": (0, 3), "power_box_01": (0.8, 1.6), "modular_electric_cables": (0.6, 1.5), "filmstrip_projector_8mm": (0, 1.8), "metal_jerrycan": (0, 1.4)}
    e.update(props(BASE, ((2.1, 24), (3.6, 24), (5.3, 24)), 28, 56, 2, room))
    return e


def orbit():
    (OUT / "maps").mkdir(exist_ok=True)
    shutil.copy(DOWNLOADS / "maps" / "moon8.jpg", OUT / "maps" / "moon.jpg")
    shutil.copy(DOWNLOADS / "iss.glb", OUT / "models" / "iss.glb")
    return {"station": {"transform": at(*STATION, [12, 40, 0]), "mesh": {"source": "models/iss.glb"}}}


def stars():
    """A sky without air, as an .hdr panorama."""
    rng = np.random.default_rng(3)
    picture = np.zeros((2048, 4096, 3), np.float32)
    count = 26000
    row = (np.arccos(rng.uniform(-1, 1, count)) / math.pi * 2047).astype(int)
    warm = rng.uniform(-0.3, 0.3, count)
    light = 0.35 * (1 - rng.random(count)) ** -0.75
    picture[row, rng.integers(0, 4096, count)] = np.minimum(light, 40)[:, None] * np.stack([1 + warm, np.ones(count), 1 - warm], -1)
    top = picture.max(-1)
    exponent = np.where(top > 1e-9, np.floor(np.log2(np.maximum(top, 1e-9))) + 1, 0)
    pixels = np.zeros((2048, 4096, 4), np.uint8)
    pixels[..., :3] = np.clip(picture * (256 / 2.0**exponent)[..., None], 0, 255)
    pixels[..., 3] = np.where(top > 1e-9, exponent + 128, 0)
    (OUT / "maps").mkdir(parents=True, exist_ok=True)
    (OUT / "maps" / "stars.hdr").write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2048 +X 4096\n" + pixels.tobytes())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "meshes").mkdir(exist_ok=True)
    for folder in ("scripts", "shaders"):
        shutil.copytree(HERE / folder, OUT / folder, dirs_exist_ok=True)

    def make_mesh(source):
        subprocess.run([SCULTA, "eval", "--no-strict", "--scene", "--out", OUT / "meshes" / (source.stem + ".glb"), source], check=True, capture_output=True)

    makers = {"hangar": building, "country": country, "land": land, "orbit": orbit, "moon": moon, "base": base}
    with ThreadPoolExecutor(8) as pool:
        waiting = [pool.submit(make_mesh, source) for source in sorted((HERE / "meshes").glob("*.sculta"))] + [pool.submit(stars)]
        (OUT / "models").mkdir(exist_ok=True)
        zones = {name: pool.submit(maker) for name, maker in makers.items()}
        zones = {name: made.result() for name, made in zones.items()}
        for one in waiting:
            one.result()
    moon_look = material("moon", base_color=[1, 1, 1], roughness=1, base_color_texture="maps/moon.jpg", shader="shaders/planet.glsl", parameters={"brightness": 0.9, "radius": MOON}, reach=MOON / 1000)
    # The moon hangs above the hangar with its base toward it, so its Y points down here.
    places = {"moon": at(0, WAY, 0, [180, 0, 0]), "base": at(0, WAY, 0, [180, 0, 0])}
    for name, entities in zones.items():
        zone(name, entities)
        # In this order, the script can also bring them one by one.
        lines = [f"{{name = {json.dumps(key)}, parts = {lua(entity)}}}" for key, entity in entities.items()]
        (OUT / "scripts" / f"zone_{name}.lua").write_text(
            f"-- Written by make.py.\nfunction start() shared.zones = shared.zones or {{}} shared.zones.{name} = {{\n" + ",\n".join(lines) + "\n} end\n")
    moon_ball = {"transform": at(0, WAY + MOON + 1500, 0, [180, 0, 0], MOON), "mesh": {"source": "meshes/globe.glb", "material": moon_look, "casts_shadows": False}}
    common = {
        "camera": {"transform": at(0, 1.8, 27), "camera": {"fov": 62, "near": 0.1, "far": 1_000_000_000, "bloom": 0.05},
                   "auto_exposure": {"strength": 0.6, "min": -2, "max": 1.5, "to_dark": 1.2, "to_bright": 0.6}, "script": {"source": "scripts/journey.lua"}},
        "air": {"transform": {}, "atmosphere": {"time": 9.5, "clouds": 0.35, "haze": 0.8, "latitude": earth.SITE[0], "moonlight": 0, "shadow_distance": 220, "air_before_land": 1}},
    }
    for mode in ("resident", "burst", "spread"):
        entities = {**common, "mode_" + mode: {}}
        for name in zones:
            if mode == "resident":
                entities[name] = {"prefab": f"zones/{name}.prefab.json", "transform": places.get(name, {})}
            elif mode == "spread":
                entities[f"list_{name}"] = {"script": {"source": f"scripts/zone_{name}.lua"}}
        if mode == "resident":
            entities["moon_ball"] = moon_ball
        write(f"scenes/{mode}.scene.json", {"entities": entities})
    # Parts of the flight, to look at them without waiting for what comes before.
    for second in range(0, 125, 5):
        look = {**common, "mode_burst": {}, "begin": {"transform": at(second, 1, 0)}}
        write(f"scenes/from_{second}.scene.json", {"entities": look})
    write("zones/moon_ball.prefab.json", {"entities": {"moon_ball": moon_ball}})
    write("project.json", {"name": "Journey", "main_scene": "scenes/resident.scene.json", "width": 1920, "height": 1080, "show_statistics": True})


def lua(value):
    if isinstance(value, dict):
        return "{" + ", ".join(f"[{json.dumps(k)}] = {lua(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list):
        return "{" + ", ".join(map(lua, value)) + "}"
    return json.dumps(value)


main()
