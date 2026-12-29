"""Bakes the images of every piece of the house. usage: make_images.py [name or start of a name...]

Needs ImageMagick (magick) to write files. Takes a few minutes with all cores, and about 2 GB of memory for each of its
processes. It runs at low priority, and "taskset -c 0-7 make_images.py" leaves the other cores alone.
"""
import concurrent.futures
import os
import sys
import time

# Pixels for a meter, by the start of the name. What the player stands close to gets the most
DENSITY = [("lining_", 300), ("ceiling_", 210), ("floor_attic", 220), ("floor_", 290), ("lath_", 260), ("frame", 90), ("roof_frame", 170), ("roof_boards", 170), ("roof_shingles", 110), ("roof_trim", 80),
           ("siding_", 150), ("corners", 130), ("foundation", 140), ("chimney", 220), ("porch_", 220), ("patio", 230), ("doorframe_", 300), ("door_", 330), ("window_", 300), ("glass_", 260), ("boards_", 280),
           ("trim_", 300), ("stair_", 300), ("spandrel", 260), ("fireplace", 330), ("curl_", 330), ("rubble_", 300), ("pantry", 330),
           ("tree_old", 190), ("tree_", 130), ("wood_", 90), ("bush_", 150), ("grass_", 330), ("weed", 330), ("fence_", 220), ("gate", 260), ("swing", 420), ("curtain_rod", 330), ("curtain_", 560), ("cobweb", 1300), ("rug_", 520),
           ("papers", 1000), ("leaves", 560), ("dishes", 900), ("candle", 1200), ("kettle", 900), ("clock", 1100), ("books", 900), ("plant", 600), ("picture_", 1100), ("drawings", 1100), ("coat", 500), ("pillow", 600),
           ("blanket", 560), ("teddy", 1400), ("pan", 700)]
FURNITURE = 330


def one(name):
    os.environ["OPENBLAS_NUM_THREADS"] = "1"
    from bake import bake
    from paint import paint
    start = time.time()
    wanted = next((d for prefix, d in DENSITY if name.startswith(prefix)), FURNITURE)
    try:
        size, ppm = bake(name, wanted, paint)
    except Exception as mistake:
        import traceback
        return name, 0, f"{name}: FAILED {mistake}\n{traceback.format_exc()[-900:]}"
    return name, size, f"{name}: {size} x {size}, {ppm:.0f} pixels for a meter, {time.time() - start:.0f} s"


def ground(name="ground", cover_by=1.0):
    """Earth and dead grass around the house, as images that repeat every 3 meters. With cover_by 0 it is a trodden path."""
    import numpy as np
    from bake import ROOT, save
    from noise import cells, flat, mix, smooth
    size, wide = 1024, 3.0
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size

    def hills(count, octaves, seed):
        return sum(0.55 ** i * flat(x * count * 2 ** i, y * count * 2 ** i, seed + i, count * 2 ** i) for i in range(octaves))

    earth = hills(4, 6, 700)
    grass = smooth(-0.25, 0.35, hills(3, 4, 710)) * cover_by
    # Blades that lie in all directions: thin ridges of noise that is stretched along two diagonals
    blades = np.maximum.reduce([smooth(0.10, 0.0, np.abs(flat((x * a + y * b) * 1.0, (x * c + y * d) * 1.0, 720 + i, 512))) for i, (a, b, c, d) in enumerate(((160, 32, -8, 40), (-96, 128, 32, 16), (32, 176, 40, -8)))])
    color = mix(np.array([0.23, 0.19, 0.14], np.float32), np.array([0.36, 0.31, 0.23], np.float32), smooth(-0.8, 0.8, earth)[..., None])
    straw = mix(np.array([0.27, 0.28, 0.15], np.float32), np.array([0.50, 0.45, 0.28], np.float32), smooth(-0.5, 0.5, hills(24, 2, 730))[..., None])
    cover = (grass * (0.35 + 0.65 * blades))[..., None]
    color = mix(color, straw * (0.7 + 0.4 * blades[..., None]), cover)
    height = 0.020 * earth * (0.4 + 0.6 * cover_by) + 0.012 * blades * grass + 0.004 * hills(64, 2, 740)
    if cover_by < 1:  # pebbles, pressed into the soil
        border, near, chance = cells(x * 40, y * 40, 750)
        stone = smooth(0.42, 0.30, near) * (chance > 0.62)
        color = mix(color * (0.80 + 0.12 * hills(9, 3, 760))[..., None], (0.30 + 0.18 * chance[..., None]) * np.array([1.0, 0.95, 0.88], np.float32), (stone * 0.85)[..., None])
        height = height + 0.010 * stone * (1 - near)
    slope = lambda axis: (np.roll(height, -1, axis) - np.roll(height, 1, axis)) / 2 * size / wide
    nx, ny = -slope(1), slope(0)
    length = np.sqrt(nx * nx + ny * ny + 1)
    normal = np.stack([nx / length, ny / length, 1 / length], axis=2)
    byte = lambda v: (np.clip(v, 0, 1) * 255 + 0.5).astype(np.uint8)
    rough = np.dstack([np.ones_like(x), 0.90 + 0.08 * earth, np.zeros_like(x)])
    for part, pixels in (("color", color), ("normal", normal * 0.5 + 0.5), ("rough", rough)):
        save(ROOT / f"images/{name}_{part}.jpg", byte(pixels), 92)


def landscape():
    """The heights of the land, where it is bare, and the shape of puddles."""
    import subprocess

    import numpy as np
    from bake import ROOT, save
    from garden import LAND, LOW, bare, height
    from noise import layers, smooth
    from plan import DEPTH, WIDTH
    size = 513
    place = lambda i, n: ((i / (n - 1)) - 0.5) * LAND[0]
    high = np.array([[(height(WIDTH / 2 + place(i, size), DEPTH / 2 - place(j, size)) - LOW) / LAND[1] for i in range(size)] for j in range(size)])
    data = (np.clip(high, 0, 1) * 65535 + 0.5).astype("<u2")
    subprocess.run(["magick", "-size", f"{size}x{size}", "-depth", "16", "-endian", "LSB", "gray:-", "-depth", "16", str(ROOT / "images/land_height.png")], input=data.tobytes(), check=True)
    size, near = 2048, 60.0  # farther out than this, nothing is bare
    grid = np.zeros((size, size), np.float32)
    for j in range(size):
        y = DEPTH / 2 - place(j, size)
        if abs(y - DEPTH / 2) < near:
            for i in range(size):
                x = WIDTH / 2 + place(i, size)
                if abs(x - WIDTH / 2) < near / 2:
                    grid[j, i] = bare(x, y)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) * LAND[0] / size
    path = smooth(0.35, 0.65, grid + 0.28 * layers(x * 1.1, y * 1.1, 4, 770) * (grid > 0) * (grid < 1))
    byte = lambda v: (np.clip(v, 0, 1) * 255 + 0.5).astype(np.uint8)
    save(ROOT / "images/land_layers.png", byte(np.dstack([1 - path, path, np.zeros_like(path)])), 100)
    # A puddle: smooth and dark in the middle, and damp around it
    size = 768
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size * 2 - 1
    edge = 0.62 - np.hypot(x, y) + 0.40 * layers(x * 1.6 + 7, y * 1.6, 5, 780)
    water, damp = smooth(0.0, 0.05, edge), smooth(-0.22, 0.05, edge)
    border = smooth(1.0, 0.86, np.maximum(np.abs(x), np.abs(y)))
    save(ROOT / "images/puddle_color.png", byte(np.dstack([np.full_like(x, 0.052), np.full_like(x, 0.042), np.full_like(x, 0.030), (0.55 * damp + 0.33 * water) * border])), 100)
    save(ROOT / "images/puddle_rough.png", byte(np.dstack([np.ones_like(x), 0.55 - 0.52 * water, np.zeros_like(x)])), 100)


def main():
    sys.path.insert(0, str(os.path.dirname(os.path.abspath(__file__))))
    os.nice(15)
    from make_meshes import PIECES, make_all
    make_all()
    wanted = sys.argv[1:]
    names = [n for n in PIECES if not wanted or any(n.startswith(w) for w in wanted)]
    os.makedirs(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../images"), exist_ok=True)
    if not wanted or "ground" in wanted:
        ground()
        ground("path", 0.12)
        landscape()
    names.sort(key=lambda n: not n.startswith(("lining_", "siding_", "floor_")))  # the large ones first
    total = failed = 0
    with concurrent.futures.ProcessPoolExecutor(max(1, len(os.sched_getaffinity(0)) // 3)) as pool:
        for name, size, line in pool.map(one, names):
            print(line, flush=True)
            total += size * size
            failed += size == 0
    print(f"{len(names)} pieces, {failed} failed, {total / 1e6:.0f} million pixels in each of the three sets")
    sys.exit(failed > 0)


if __name__ == "__main__":
    main()
