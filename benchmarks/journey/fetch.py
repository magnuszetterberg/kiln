#!/usr/bin/env python3
"""Downloads what the journey is made of, 2 GB: python3 fetch.py <folder>.

Models and textures are from polyhaven.com (CC0). The space station and the map of the moon are from
NASA. Files that are already there are kept.

The pictures of Earth are Sentinel-2 cloudless, https://s2maps.eu by EOX IT Services GmbH (contains
modified Copernicus Sentinel data 2016 and 2017), CC BY 4.0. The heights are the terrain tiles on AWS
by Mapzen, https://github.com/tilezen/joerd/blob/master/docs/attribution.md.
"""

import hashlib
import json
import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import earth

OUT = Path(sys.argv[1])
MODELS_4K = """overhead_crane old_military_compressor flood_lights drill_press_01 vintage_cabinet_01 modular_pipes
modular_airduct_rectangular_01 vintage_radio_transceiver chemistry_set tool_cart portable_welding_cart ladder_sectioned_01
portable_generator drawer_cabinet industrial_coffee_table CoffeeCart_01 potted_plant_01 wheelchair_01 gaming_console
potted_plant_02 pachira_aquatica_01 Camera_01 filmstrip_projector_8mm power_box_01 vintage_microscope caged_hanging_light
metal_jerrycan plastic_crate_03 industrial_storage_cart old_drill_press dining_chair_02 chess_set tea_set_01
modular_electric_cables""".split()
MODELS_2K = """fir_sapling boulder_01 namaqualand_boulder_02 namaqualand_boulder_05 namaqualand_boulder_06 coast_rocks_05
namaqualand_cliff_02 shrub_01""".split()
TEXTURES = """moon_01 moon_dusted_01 moon_macro_01 aerial_rocks_02 aerial_grass_rock leafy_grass gravel_floor
hangar_concrete_floor concrete_panels blue_metal_plate metal_plate_02 anti_skid_tiles large_floor_tiles_02
box_profile_metal_sheet metal_plate""".split()
NASA = "https://assets.science.nasa.gov/"
MAPS = NASA + "dynamicimage/assets/science/cds/svs/a000000/"
OTHERS = {"iss.glb": NASA + "content/dam/science/psd/solar/2023/09/i/ISS_stationary.glb",
          "maps/moon8.jpg": MAPS + "a004700/a004720/lroc_color_poles_8k.tif?w=8192&h=4096&fit=clip"}


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "asset-fetch/1.0"})
    return urllib.request.urlopen(request, timeout=60).read()


def save(path, url, md5=None):
    target = OUT / path
    if not target.resolve().is_relative_to(OUT.resolve()):
        return f"{path}: outside of the folder"
    if target.exists() and (md5 is None or hashlib.md5(target.read_bytes()).hexdigest() == md5):
        return None
    try:
        data = get(url)
    except OSError as error:
        return f"{path}: {error}"
    if md5 and hashlib.md5(data).hexdigest() != md5:
        return f"{path}: wrong checksum"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return None


def files_of(job):
    kind, name, size = job
    files = json.loads(get(f"https://api.polyhaven.com/files/{name}"))
    if kind == "texture":
        parts = {"diff": files["Diffuse"], "nor": files["nor_gl"], "arm": files["arm"]}
        return [(f"tex/{name}_{short}.jpg", part[size]["jpg"]["url"], part[size]["jpg"]["md5"]) for short, part in parts.items()]
    model = files["gltf"][size]["gltf"]
    return [(f"models/{name}/{name}.gltf", model["url"], model["md5"])] + [
        (f"models/{name}/{path}", part["url"], part["md5"]) for path, part in model["include"].items()]


with ThreadPoolExecutor(12) as pool:
    jobs = [("model", n, "4k") for n in MODELS_4K] + [("model", n, "2k") for n in MODELS_2K] + [("texture", n, "4k") for n in TEXTURES]
    wanted = [file for files in pool.map(files_of, jobs) for file in files] + [(path, url) for path, url in OTHERS.items()]
    wanted += [file for name in earth.HEIGHT_ZOOM for file in earth.heights(name)]
    problems = [problem for problem in pool.map(lambda file: save(*file), wanted) if problem]
# Each of these is made on demand, so fewer at a time.
with ThreadPoolExecutor(6) as pool:
    wide = [file for name in earth.PIECES for file in earth.pictures(name)]
    problems += [problem for problem in pool.map(lambda file: save(*file), wide) if problem]
    wanted += wide
print(f"{len(wanted)} files, {len(problems)} problems", *problems, sep="\n")
sys.exit(1 if problems else 0)
