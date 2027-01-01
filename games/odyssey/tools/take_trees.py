"""Takes the trees of benchmarks/tree_road into this game. Needed once, because the result is kept here.

    python3 tools/take_trees.py <folder that benchmarks/tree_road/make.py made> <LICENSE of TreeGen>

Needs ImageMagick. The level for less than 12 meters stays behind: it is 60 MB, and the road is wider than that. Textures
become half as wide, because nobody gets close enough to see more.
"""
import json
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
FROM, LICENSE = Path(sys.argv[1]), Path(sys.argv[2])
TREES = ("spruce_a", "spruce_b", "spruce_c", "birch_a", "birch_b")

for folder in ("meshes", "images", "textures", "shaders"):
    (HERE / folder).mkdir(exist_ok=True)
for tree in TREES:
    for level in ("near", "near_leaf", "mid", "mid_leaf"):
        shutil.copyfile(FROM / "meshes" / f"treegen_{tree}_{level}.glb", HERE / "meshes" / f"treegen_{tree}_{level}.glb")
    shutil.copyfile(FROM / "images" / f"treegen_{tree}_far_color.png", HERE / "images" / f"treegen_{tree}_far_color.png")
shutil.copyfile(LICENSE, HERE / "meshes" / "treegen_LICENSE.txt")

for kind in ("spruce", "birch"):
    for image in ("bark_color", "bark_normal", "bark_rough", "leaf_color", "leaf_normal", "leaf_rough"):
        # Only the color of the leaves has a shape in its alpha
        end = "png" if image == "leaf_color" else "jpg"
        source = FROM / "textures" / f"treegen_{kind}_{image}.png"
        flat = ["-alpha", "off", "-resize", "1024x1024"]
        # Color and shape one by one, or the color around the leaves would turn black, and then their edges
        more = ["(", source, "-alpha", "extract", "-resize", "1024x1024", ")", "-compose", "CopyOpacity", "-composite"] if end == "png" else ["-quality", "90"]
        subprocess.run(["magick", source, *flat, *more, HERE / "textures" / f"treegen_{kind}_{image}.{end}"], check=True)
for name in ("asphalt_02", "forest_leaves_02"):
    for image in ("color", "normal", "rough"):
        subprocess.run(["magick", FROM / "textures" / f"{name}_{image}.jpg", "-quality", "88", HERE / "textures" / f"{name}_{image}.jpg"], check=True)

shutil.copyfile(FROM / "shaders" / "billboard.glsl", HERE / "shaders" / "tree_billboard.glsl")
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

# How bright each level has to be to look like the others, and how large the pictures of the billboards are
colors = json.loads((FROM / "images" / "colors.json").read_text())
sizes = json.loads((FROM / "images" / "sizes.json").read_text())[len(TREES):]  # those of Sculta come first
lines = [f'  "{tree}": ' + json.dumps({"size": [round(v, 3) for v in size]} | {level: colors[f"treegen_{tree}_{level}"] for level in ("near", "mid", "far", "far_lit")}) for tree, size in zip(TREES, sizes)]
(HERE / "tools" / "trees.json").write_text("{\n" + ",\n".join(lines) + "\n}\n")
