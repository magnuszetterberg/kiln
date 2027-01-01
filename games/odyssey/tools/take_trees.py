"""Takes the trees of benchmarks/tree_road into this game. Needed once, because the result is kept here.

    python3 tools/take_trees.py <folder that benchmarks/tree_road/make.py made> <LICENSE of TreeGen>

Needs ImageMagick. The level for less than 12 meters is large, so only the three kinds that stand
beside the path at the start have it. Textures become half as wide. Afterwards, tools/match_trees.py makes the billboards.
"""
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
FROM, LICENSE = Path(sys.argv[1]), Path(sys.argv[2])
CLOSE = ("spruce_b", "spruce_c", "birch_b")
TREES = ("spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b")

for folder in ("meshes", "images", "textures", "shaders"):
    (HERE / folder).mkdir(exist_ok=True)
for tree in TREES:
    for level in (("close", "close_leaf") if tree in CLOSE else ()) + ("near", "near_leaf", "mid", "mid_leaf"):
        shutil.copyfile(FROM / "meshes" / f"treegen_{tree}_{level}.glb", HERE / "meshes" / f"treegen_{tree}_{level}.glb")
shutil.copyfile(LICENSE, HERE / "meshes" / "treegen_LICENSE.txt")

for kind in ("spruce", "birch"):
    for image in ("bark_color", "bark_normal", "bark_rough", "leaf_color", "leaf_normal", "leaf_rough", "leaf_close_color", "leaf_close_normal", "leaf_close_rough"):
        # Only the color of the leaves has a shape in its alpha
        end = "png" if image in ("leaf_color", "leaf_close_color") else "jpg"
        source = FROM / "textures" / f"treegen_{kind}_{image}.png"
        flat = ["-alpha", "off", "-resize", "1024x1024"]
        # Color and shape one by one, or the color around the leaves would turn black, and then their edges
        more = ["(", source, "-alpha", "extract", "-resize", "1024x1024", ")", "-compose", "CopyOpacity", "-composite"] if end == "png" else ["-quality", "90"]
        subprocess.run(["magick", source, *flat, *more, HERE / "textures" / f"treegen_{kind}_{image}.{end}"], check=True)
for name in ("asphalt_02", "forest_leaves_02"):
    for image in ("color", "normal", "rough"):
        subprocess.run(["magick", FROM / "textures" / f"{name}_{image}.jpg", "-quality", "88", HERE / "textures" / f"{name}_{image}.jpg"], check=True)

billboard = (FROM / "shaders" / "billboard.glsl").read_text()
assert billboard.count("s.roughness = 0.75;") == 1
# Branches hide most of what the needles behind them mirror. A flat picture hides nothing, and would shine too much. Metal
# mirrors its own color, which is dark here, and not the 4% of white that everything else does.
(HERE / "shaders" / "tree_billboard.glsl").write_text(billboard.replace("s.roughness = 0.75;", "s.roughness = 1.0;\n    s.metallic = 0.7;"))
shutil.copyfile(FROM / "shaders" / "road.glsl", HERE / "shaders" / "road.glsl")
leaf = (FROM / "shaders" / "leaf.glsl").read_text()
assert leaf.count("2048.0") == 1
# The film drives toward the sun. There, needles on one flat sheet all shine at once, and a spruce looks as if it was
# covered with snow. So they are rough, and mostly face away from the trunk, as the crown as a whole does.
end = leaf.rstrip()
assert end.endswith("}")
leaf = end[:-1] + """    s.roughness = 1.0;
    vec3 out_ = at.position - at.middle;
    vec3 crown = normalize(vec3(out_.x, 0.45 * length(out_.xz) + 0.1, out_.z));
    // The sheets are seen from both sides, and light falls on the side that is seen
    if (dot(crown, at.view) < 0.0) crown = normalize(crown - 1.1 * dot(crown, at.view) * at.view);
    s.normal = normalize(mix(s.normal, crown, 0.75));
}
"""
(HERE / "shaders" / "tree_leaf.glsl").write_text(leaf.replace("2048.0", "1024.0"))
