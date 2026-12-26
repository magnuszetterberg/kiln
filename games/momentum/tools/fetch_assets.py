"""Downloads the skies and surfaces, all CC0 from polyhaven.com. Needs ImageMagick. usage: fetch_assets.py"""
import concurrent.futures
import json
import pathlib
import subprocess
import urllib.request

root = pathlib.Path(__file__).parent.parent

# Sharp behind the action at 4K, and out of focus at 2K
SKIES = {"studio_small_09": "2k", "machine_shop_01": "2k", "workshop": "2k", "small_hangar_01": "2k", "burnt_warehouse": "2k",
         "machine_shop_02": "2k", "monochrome_studio_02": "2k", "shanghai_bund": "4k", "qwantani_sunset": "4k", "the_sky_is_on_fire": "4k"}
SURFACES = {"wood_table_worn": "4k", "dark_wood": "2k", "concrete_floor_worn_001": "2k", "concrete_wall_006": "2k", "asphalt_04": "2k",
            "metal_plate_02": "2k", "hangar_concrete_floor": "2k"}


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "asset-fetch/1.0"})
    with urllib.request.urlopen(request, timeout=300) as answer:
        return answer.read()


def save(path, url):
    if path.exists():
        return
    path.write_bytes(get(url))
    if path.suffix == ".jpg":
        shrink(path)


def shrink(path):
    """Quality 99 takes three times the space, and looks the same."""
    subprocess.run(["magick", str(path), "-strip", "-sampling-factor", "4:4:4", "-quality", "88", str(path)], check=True)


def sky(name, size):
    files = json.loads(get(f"https://api.polyhaven.com/files/{name}"))
    save(root / "skies" / f"{name}.hdr", files["hdri"][size]["hdr"]["url"])


def surface(name, size):
    files = json.loads(get(f"https://api.polyhaven.com/files/{name}"))
    for kind, short in (("Diffuse", "color"), ("nor_gl", "normal"), ("arm", "rough")):
        save(root / "textures" / f"{name}_{short}.jpg", files[kind][size]["jpg"]["url"])


with concurrent.futures.ThreadPoolExecutor(8) as pool:
    work = [pool.submit(sky, *item) for item in SKIES.items()] + [pool.submit(surface, *item) for item in SURFACES.items()]
    for one in work:
        one.result()
