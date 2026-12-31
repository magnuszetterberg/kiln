"""Downloads the surfaces from polyhaven.com that no other sample game has, all CC0. Needs ImageMagick. usage: fetch_textures.py"""
import concurrent.futures
import json
import pathlib
import subprocess
import urllib.request

TEXTURES = pathlib.Path(__file__).resolve().parent.parent / "textures"
SURFACES = {"mossy_rock": "2k", "bark_brown_02": "2k", "mud_forest": "2k", "leaves_forest_ground": "2k"}


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "asset-fetch/1.0"})
    with urllib.request.urlopen(request, timeout=300) as answer:
        return answer.read()


def surface(name, size):
    files = json.loads(get(f"https://api.polyhaven.com/files/{name}"))
    for kind, short in (("Diffuse", "color"), ("nor_gl", "normal"), ("arm", "rough")):
        if (name, short) == ("leaves_forest_ground", "rough"):
            continue  # moss grows over most of it, see make_materials.py
        path = TEXTURES / f"{name}_{short}.jpg"
        if not path.exists():
            path.write_bytes(get(files[kind][size]["jpg"]["url"]))
            subprocess.run(["magick", path, "-strip", "-quality", "84", path], check=True)


with concurrent.futures.ThreadPoolExecutor(5) as pool:
    for one in [pool.submit(surface, *item) for item in SURFACES.items()]:
        one.result()
