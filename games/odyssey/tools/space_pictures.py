"""Makes what the flight into space needs from things that others made: the space station, and pictures of the Earth and the moon.

    python3 tools/space_pictures.py <downloads>

Only needed again if one of them should look different, because the results are in the repository. The downloads come from
benchmarks/journey/fetch.py, and the README says who made them. Needs numpy, Pillow, and ffmpeg.
"""
import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent.parent / "benchmarks" / "journey"))
import earth  # noqa: E402

DOWNLOADS = Path(sys.argv[1])
Image.MAX_IMAGE_PIXELS = None


def station():
    """The model is 43 MB, nearly all of it images. Here they are smaller, and each is there only once."""
    data = (DOWNLOADS / "iss.glb").read_bytes()
    size = struct.unpack("<I", data[12:16])[0]
    model, blob = json.loads(data[20:20 + size]), data[28 + size:]
    views, parts, seen, place = [], [], {}, 0

    def keep(piece):
        nonlocal place
        piece += b"\0" * (-len(piece) % 4)
        parts.append(piece)
        place += len(piece)
        return place - len(piece)

    of_image = {image["bufferView"]: image for image in model["images"]}
    for number, view in enumerate(model["bufferViews"]):
        start = view.get("byteOffset", 0)
        piece = blob[start:start + view["byteLength"]]
        if number in of_image:
            picture = Image.open(io.BytesIO(piece))
            bumps = of_image[number]["name"].split(".")[0].endswith("_n")
            if picture.width > 1024:
                picture = picture.resize((1024, 1024 * picture.height // picture.width), Image.LANCZOS)
            out = io.BytesIO()
            if picture.mode == "RGBA" and picture.getextrema()[3][0] < 250:
                picture.save(out, "PNG", optimize=True)
            else:
                picture.convert("RGB").save(out, "JPEG", quality=92 if bumps else 86)
                of_image[number]["mimeType"] = "image/jpeg"
            piece = out.getvalue()
        length = len(piece)
        if piece not in seen:
            seen[piece] = keep(piece)
        views.append(view | {"byteOffset": seen[piece], "byteLength": length})
    model["bufferViews"], model["buffers"] = views, [{"byteLength": place}]
    write_glb("station.glb", model, b"".join(parts))


def furnish(name, size):
    """A free model of Poly Haven in one file, with images that are not larger than this."""
    folder = DOWNLOADS / "models" / name
    model = json.loads((folder / f"{name}.gltf").read_text())
    body = (folder / model["buffers"][0]["uri"]).read_bytes()
    for image in model.get("images", []):
        picture = Image.open(folder / image.pop("uri"))
        picture.thumbnail((size, size), Image.LANCZOS)
        out = io.BytesIO()
        see_through = picture.mode in ("RGBA", "LA") and picture.getextrema()[-1][0] < 250
        picture.save(out, "PNG", optimize=True) if see_through else picture.convert("RGB").save(out, "JPEG", quality=88)
        image["mimeType"] = "image/png" if see_through else "image/jpeg"
        body += b"\0" * (-len(body) % 4)
        image["bufferView"] = len(model["bufferViews"])
        model["bufferViews"].append({"buffer": 0, "byteOffset": len(body), "byteLength": len(out.getvalue())})
        body += out.getvalue()
    body += b"\0" * (-len(body) % 4)
    model["buffers"] = [{"byteLength": len(body)}]
    write_glb(f"base_{name.lower()}.glb", model, body)


def write_glb(name, model, body):
    text = json.dumps(model, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    (HERE / "meshes" / name).write_bytes(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(body)) + struct.pack("<II", len(text), 0x4E4F534A) + text
                                         + struct.pack("<II", len(body), 0x004E4942) + body)


def save(name, picture, quality=88):
    Image.fromarray(picture).save(HERE / "textures" / name, quality=quality, subsampling=0)


def lighter(picture):
    """The pictures are darker than land looks between white clouds."""
    return (255 * np.clip(picture / 255 * 1.15, 0, 1) ** 0.85).round().astype(np.uint8)


def from_above(name, wide, size):
    """The Earth below the film, as a plane that touches it there. What lies outside the picture with that name comes from that of the whole globe."""
    x, z = earth.grid(size, wide * (1 - 1 / size))
    lat, lon = earth.places(x, z)
    result = np.empty((size, size, 3), np.float32)
    globe = earth.load_picture(DOWNLOADS, "globe")
    west, south, east, north = earth.bounds(name)
    source = earth.load_picture(DOWNLOADS, name)
    for first in range(0, size, 256):
        part = slice(first, first + 256)
        a, b = lat[part], lon[part]
        far = earth.sample(globe, ((b + 180) % 360) / 360 * globe.shape[1], (90 - a) / 180 * globe.shape[0])
        u, v = (b - west) / (east - west), (north - a) / (north - south)
        inside = np.clip(np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v)) * 25, 0, 1)[..., None]
        result[part] = far * (1 - inside) + earth.sample(source, u * source.shape[1], v * source.shape[0]) * inside
    return lighter(result)


# What stands in the base, and the largest image of each
FURNITURE = {"industrial_storage_cart": 1024, "tool_cart": 1024, "plastic_crate_03": 512, "portable_generator": 512, "potted_plant_02": 1024, "pachira_aquatica_01": 1024,
             "chess_set": 1024, "CoffeeCart_01": 512}


def main():
    station()
    for name, size in FURNITURE.items():
        furnish(name, size)
    for name in ("hangar_concrete_floor_diff", "hangar_concrete_floor_nor", "hangar_concrete_floor_arm", "metal_plate_02_diff"):
        picture = Image.open(DOWNLOADS / "tex" / f"{name}.jpg").convert("RGB").resize((1024, 1024), Image.LANCZOS)
        picture.save(HERE / "textures" / f"base_{name}.jpg", quality=86)
    save("earth_country.jpg", from_above("land_2", 90e3, 2048))
    save("earth_region.jpg", from_above("land_3", 800e3, 2048))
    save("earth_continent.jpg", from_above("land_4", 5000e3, 4096))
    globe = Image.fromarray(earth.load_picture(DOWNLOADS, "globe")).resize((2048, 1024), Image.LANCZOS)
    save("earth_globe.jpg", lighter(np.asarray(globe, np.float32)))
    Image.open(DOWNLOADS / "maps" / "moon8.jpg").convert("RGB").resize((4096, 2048), Image.LANCZOS).save(HERE / "textures" / "moon_map.jpg", quality=88)


main()
