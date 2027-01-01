"""Makes the billboards of the trees, and finds out how bright each level has to be, so that nobody sees when one takes over.

    python3 tools/match_trees.py <kiln>

Writes images/treegen_*_far_color.png and tools/trees.json. Run tools/make_world.py afterwards. Needed after any change to
shaders/tree_leaf.glsl, to the textures of the trees, or to the distances in tools/drive.py. benchmarks/tree_road has the
steps that this uses, and its README explains them. Takes about a minute.
"""
import concurrent.futures
import json
import shutil
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(HERE / "tools"), str(HERE.parents[1] / "benchmarks" / "tree_road")]
import drive  # noqa: E402
import billboards  # noqa: E402
from make_ground import png  # noqa: E402  (of games/forest, which drive.py adds to the path)

KILN = Path(sys.argv[1]).resolve()
TALL = {"spruce_a": 20, "spruce_b": 14, "spruce_c": 6, "birch_a": 13, "birch_b": 10.5}


def entities(parts, **more):
    return {f"tree{end}": {"mesh": mesh | more} for end, mesh in parts.items()}


def match(folder, tree, size):
    plain = {"size": size, "far": [1, 1, 1], "far_lit": [1, 1, 1]}
    drive.tree_materials(writer(folder), {tree: plain})
    shadow = {f"shadow{end}": {"mesh": mesh | {"only_shadow": True}} for end, mesh in drive.level_parts(tree, "mid").items()}

    def flat(end):
        return lambda color: {"tree": {"transform": {"scale": [drive.PLANE] * 3}, "mesh": {"source": "plane", "material": f"materials/treegen_{tree}_far.material.json", "casts_shadows": False,
                                       "parameters": {end + c: float(v) for c, v in zip(("red", "green", "blue"), color)} | {"shadows": 1 if end else 1e6}}}}

    levels = [(level, least, True, lambda color, level=level: entities(drive.level_parts(tree, level, color), casts_shadows=False)) for level, least, _ in drive.levels_of(tree)]
    levels += [("far", drive.FAR, True, flat("")), ("far_lit", drive.FAR, False, flat("lit_"))]
    gains = billboards.match(KILN, folder, f"treegen_{tree}", TALL[tree], shadow, levels)
    return {"size": size} | {level: [round(float(v), 3) for v in gain] for level, gain in gains.items()}


def writer(folder):
    def write(name, data):
        (folder / name).write_text(json.dumps(data))
    return write


with tempfile.TemporaryDirectory() as temporary:
    # A game of its own with the trees only, so that nothing here changes while it runs
    folder = Path(temporary)
    for part in ("meshes", "textures", "shaders"):
        (folder / part).mkdir()
        for file in (HERE / part).glob("tree*"):
            (folder / part / file.name).symlink_to(file)
    for part in ("images", "materials", "scenes"):
        (folder / part).mkdir()
    writer(folder)("scenes/main.scene.json", {"entities": {}})
    writer(folder)("project.json", {"name": "Trees", "main_scene": "scenes/main.scene.json"})
    drive.tree_materials(writer(folder), {})
    trees = list(drive.SHARES)
    with concurrent.futures.ThreadPoolExecutor(5) as pool:
        sizes = pool.map(lambda tree: [round(float(v), 3) for v in billboards.bake(KILN, folder, png, f"treegen_{tree}", entities(drive.level_parts(tree, "mid")))], trees)
        looks = dict(zip(trees, pool.map(lambda job: match(folder, *job), zip(trees, sizes))))
    for image in (folder / "images").glob("*_far_color.png"):
        shutil.copyfile(image, HERE / "images" / image.name)
(HERE / "tools" / "trees.json").write_text("{\n" + ",\n".join(f'  "{tree}": {json.dumps(look)}' for tree, look in looks.items()) + "\n}\n")
