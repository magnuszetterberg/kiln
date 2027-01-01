"""Makes the billboards of the trees, and finds out how bright each level has to be, so that nobody sees when one takes over.

    python3 tools/match_trees.py <kiln>

Writes images/treegen_*_far_color.png and tools/trees.json. Run tools/make_world.py afterwards. Needed after any change to
shaders/tree_leaf.glsl, to the textures of the trees, or to the distances in tools/drive.py. benchmarks/tree_road makes its
billboards with the same program, and its README explains them. Takes about three minutes.

Each level is compared with the one before, from the distance where it takes over, with the sun at many places. An average of
these is not enough: in the drive, the sun is in front of the car, and billboards that were right on average were half as bright
as the trees. So their shader has a curve for where the sun is, and this finds its numbers.
"""
import concurrent.futures
import json
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(HERE / "tools"), str(HERE.parents[1] / "benchmarks" / "tree_road")]
import drive  # noqa: E402
import billboards  # noqa: E402
from make_ground import png  # noqa: E402  (of games/forest, which drive.py adds to the path)

TALL = {"spruce_a": 20, "spruce_b": 14, "spruce_c": 6, "birch_a": 13, "birch_b": 10.5}
LEAST = 160  # pixels of a picture in both directions
FEW = [(hour, north) for hour in (5.3, 9.5) for north in (20, 140, 260)]
MANY = [(hour, north) for hour in (4.7, 6, 8, 11) for north in (20, 80, 140, 200, 260, 320)]
LUMA = np.array([0.21, 0.72, 0.07])


def to_sun(hour, north, latitude=50, day=172):
    """The same as daylight() in src/kiln/assets/air.cpp."""
    hour, latitude, turn = math.radians((hour - 12) * 15), math.radians(latitude), math.radians(north)
    lean = math.radians(-23.44) * math.cos(2 * math.pi * (day + 10) / 365)
    east = -math.cos(lean) * math.sin(hour)
    up = math.sin(latitude) * math.sin(lean) + math.cos(latitude) * math.cos(lean) * math.cos(hour)
    far = math.cos(latitude) * math.sin(lean) - math.sin(latitude) * math.cos(lean) * math.cos(hour)
    return np.array([east * math.cos(turn) - far * math.sin(turn), up, -far * math.cos(turn) - east * math.sin(turn)])


def entities(parts, **more):
    return {f"tree{end}": {"mesh": mesh | more} for end, mesh in parts.items()}


def billboard(tree, numbers):
    return {"tree": {"transform": {"scale": [drive.PLANE] * 3}, "mesh": {"source": "plane", "material": f"materials/treegen_{tree}_far.material.json", "casts_shadows": False,
                                                                       "parameters": {name: float(v) for name, v in zip(drive.FAR_COLORS, numbers)}}}}


class Studio:
    """Takes pictures of one tree."""

    def __init__(self, kiln, folder, tree):
        self.kiln, self.folder, self.tree, self.count = kiln, folder, tree, 0

    def look(self, things, distance, hour, north, target="hdr"):
        tall = TALL[self.tree]
        wide = 1.25 * tall / distance
        scene = things | {
            "sky": {"atmosphere": {"time": hour, "day": 172, "latitude": 50, "north": north, "clouds": 0, "haze": 0.9, "moonlight": 4, "shadow_distance": drive.SHADOWS}, "environment": {"occlusion_radius": 0.6}},
            "camera": {"transform": {"position": [0, 0.52 * tall, distance]}, "camera": {"fov": math.degrees(2 * math.atan(wide / 2)), "near": 0.5, "far": 1000}}}
        self.count += 1
        path, file = self.folder / "scenes" / f"{self.tree}_{self.count}.scene.json", self.folder / f"{self.tree}_{self.count}.exr"
        path.write_text(json.dumps({"entities": scene}))
        pixels = max(round(wide * billboards.PIXELS / 8) * 8, LEAST)
        subprocess.run([self.kiln, "capture", file, f"scenes/{path.name}", "--target", target, "--size", f"{pixels}x{pixels}", "--project", self.folder], check=True, capture_output=True)
        found = billboards.read_exr(file)
        file.unlink()
        path.unlink()
        return found

    def outline(self, things, distance):
        depth = next(iter(self.look(things, distance, 9, 0, "depth").values()))
        tree = (depth > distance * 0.1) & (depth < distance * 3)
        tree[1:-1, 1:-1] &= np.all([tree[1 + y:tree.shape[0] - 1 + y, 1 + x:tree.shape[1] - 1 + x] for y in (-1, 0, 1) for x in (-1, 0, 1)], 0)
        assert tree.sum() > 60, f"{self.tree}: only {tree.sum()} pixels are tree"
        return tree

    def light(self, things, distance, suns):
        """The average color of the tree for each place of the sun."""
        tree = self.outline(things, distance)
        return np.array([[found[c][tree].mean() for c in "RGB"] for found in (self.look(things, distance, *sun) for sun in suns)])


def report(studio, level, distance, found, real):
    share = (found @ LUMA) / (real @ LUMA)
    print(f"{studio.tree} {level} at {distance} m: {share.min():.0%} to {share.max():.0%} as bright as the level before", flush=True)


def match(kiln, folder, tree, size):
    studio = Studio(kiln, folder, tree)
    drive.tree_materials(lambda name, data: (folder / name).write_text(json.dumps(data)) if tree in name else None, {tree: {"size": size, "far": [1, 1, 1, 0, 0, 0, 0, 0]}})
    gains, before = {}, None
    for level, least, _ in drive.levels_of(tree):
        gain = np.ones(3)
        if before is not None:
            real = studio.light(before, least, FEW)
            for _ in range(2):
                found = studio.light(entities(drive.level_parts(tree, level, gain), casts_shadows=False), least, FEW)
                gain = (gain * (real / found).mean(0)).clip(0.25, 4)
            report(studio, level, least, studio.light(entities(drive.level_parts(tree, level, gain), casts_shadows=False), least, FEW), real)
        gains[level], before = gain, entities(drive.level_parts(tree, level, gain), casts_shadows=False)

    # How bright a billboard is depends on the sun in another way than for leaves. The logarithm of what is missing is a curve
    # with five numbers, the same for all colors, and the three colors are what remains on average
    real = studio.light(before, drive.FAR, MANY)
    suns = np.array([to_sun(*sun) for sun in MANY])
    facing = suns @ np.array([0, 0, 1.0])
    curve = np.stack([np.ones(len(MANY)), facing, facing ** 2, suns[:, 1], facing * (1 - suns[:, 1])], 1)
    numbers = np.array([1.0, 1, 1, 0, 0, 0, 0, 0])
    for _ in range(3):
        missing = np.log(real / studio.light(billboard(tree, numbers), drive.FAR, MANY))
        middle = missing @ LUMA
        hue = (missing - middle[:, None]).mean(0)
        numbers[:3] *= np.exp(hue)
        numbers[3:] += np.linalg.lstsq(curve, middle, rcond=None)[0]
    report(studio, "far", drive.FAR, studio.light(billboard(tree, numbers), drive.FAR, MANY), real)
    return {"size": size} | {level: [round(float(v), 3) for v in gain] for level, gain in (gains | {"far": numbers}).items()}


def main():
    kiln = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as temporary:
        # A game of its own with the trees only, so that nothing here changes while it runs
        folder = Path(temporary)
        for part in ("meshes", "textures", "shaders"):
            (folder / part).mkdir()
            for file in (HERE / part).glob("tree*"):
                (folder / part / file.name).symlink_to(file)
        for part in ("images", "materials", "scenes"):
            (folder / part).mkdir()
        (folder / "scenes" / "main.scene.json").write_text('{"entities": {}}')
        (folder / "project.json").write_text('{"name": "Trees", "main_scene": "scenes/main.scene.json"}')
        drive.tree_materials(lambda name, data: (folder / name).write_text(json.dumps(data)), {})
        trees = list(drive.SHARES)
        with concurrent.futures.ThreadPoolExecutor(5) as pool:
            sizes = list(pool.map(lambda tree: [round(float(v), 3) for v in billboards.bake(kiln, folder, png, f"treegen_{tree}", entities(drive.level_parts(tree, "mid")))], trees))
            looks = dict(zip(trees, pool.map(lambda job: match(kiln, folder, *job), zip(trees, sizes))))
        for image in (folder / "images").glob("*_far_color.png"):
            shutil.copyfile(image, HERE / "images" / image.name)
    (HERE / "tools" / "trees.json").write_text("{\n" + ",\n".join(f'  "{tree}": {json.dumps(look)}' for tree, look in looks.items()) + "\n}\n")


if __name__ == "__main__":
    main()
