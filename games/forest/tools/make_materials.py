"""Writes the materials. Photos of real surfaces give color, bumps, and roughness, and shaders let moss grow over them."""
import json
import pathlib

HOME = pathlib.Path(__file__).resolve().parent.parent / "materials"


def photo(name, tiling, color=(1, 1, 1), rough=True, **more):
    out = {"base_color": list(color), "roughness": 1.0 if rough else 0.9, "base_color_texture": f"textures/{name}_{'color' if rough else 'diff'}.jpg",
           "normal_texture": f"textures/{name}_{'normal' if rough else 'nor_gl'}.jpg", "tiling": tiling}
    if rough:
        out["metallic_roughness_texture"] = f"textures/{name}_rough.jpg"
    return out | more


def grown(moss, **parameters):
    return {"shader": "shaders/overgrown.glsl", "parameters": {"moss": moss} | parameters}


def leaf(kind, **more):
    return {"base_color": [1, 1, 1], "roughness": 0.6, "transparency": "cutout", "cutoff": 0.5, "double_sided": True, "finish": "leaf",
            "shader": "shaders/foliage.glsl", "parameters": {"kind": kind}} | more


DARK = (0.62, 0.60, 0.56)
MATERIALS = {
    # The land is 56 m wide. Metal tells the shader where moss is, so that layer has no image that says otherwise
    "ground_floor": photo("forrest_ground_01", 26, (0.62, 0.55, 0.46), rough=False),
    "ground_moss": photo("leaves_forest_ground", 24, (0.36, 0.33, 0.24), metallic=1.0, metallic_roughness_texture=""),
    "ground_path": photo("mud_forest", 24, (0.55, 0.47, 0.40)),
    "ground_wet": photo("gravel_floor", 34, (0.23, 0.215, 0.175), rough=False, roughness=0.32),
    "ground": {"base_color": [1, 1, 1], "roughness": 1.0, "layers": [f"materials/ground_{n}.material.json" for n in ("floor", "moss", "path", "wet")],
               "layer_weights": "images/weights.png"} | grown(0.0),
    "stone": photo("mossy_rock", 3, DARK, **grown(0.62)),
    "stone_wet": photo("mossy_rock", 2, DARK, **grown(0.60, wet=0.30)),
    "pebble": photo("mossy_rock", 1, (0.5, 0.42, 0.32), roughness=0.4),
    "stone_fire": photo("mossy_rock", 2, (0.42, 0.40, 0.38), **grown(0.18)),
    "log": photo("bark_brown_02", 2.7, (0.7, 0.64, 0.56), **grown(0.55)),
    "post": photo("bark_brown_02", 2, (0.40, 0.36, 0.32), **grown(0.30, shade=0.62)),
    "log_wet": photo("bark_brown_02", 2.7, (0.42, 0.36, 0.30), roughness=0.35, **grown(0.42)),
    "log_old": photo("bark_brown_02", 5.2, (0.7, 0.64, 0.56), **grown(0.78)),
    "stump": photo("bark_brown_02", 1.0, (0.7, 0.64, 0.56), **grown(0.72)),
    "bench": photo("bark_brown_02", 1.7, (0.7, 0.6, 0.5), **grown(0.25)),
    "bench_board": photo("wood_table_worn", 0.8, (0.62, 0.50, 0.38), **grown(0.18)),
    "rings": {"base_color": [1, 1, 1], "roughness": 0.85, "shader": "shaders/rings.glsl"},
    "flame": {"base_color": [0, 0, 0], "roughness": 1.0, "transparency": "fade", "double_sided": True, "shader": "shaders/flame.glsl"},
    "embers": {"base_color": [1, 1, 1], "roughness": 0.95, "shader": "shaders/embers.glsl"},
    "spruce_leaf": leaf(0), "fern": leaf(1), "birch_leaf": leaf(2), "berries": leaf(3),
    "birch": {"base_color": [1, 1, 1], "roughness": 0.6, "shader": "shaders/birch.glsl"},
    # Red paint with copper, as on cottages in Sweden, and a roof that the forest has taken
    "walls": photo("wood_table_worn", 0.5, (0.50, 0.095, 0.055), **grown(0.12, planks=0.17)),
    "trim": photo("wood_table_worn", 0.7, (0.95, 0.90, 0.80)),
    "roof": photo("bark_brown_02", 0.7, (0.6, 0.55, 0.5), **grown(1.0)),
    "base": photo("mossy_rock", 0.6, (0.8, 0.78, 0.74), **grown(0.5)),
    "window": {"base_color": [0.05, 0.03, 0.02], "roughness": 0.15, "emissive": [2.2, 0.90, 0.24]},
}
MATERIALS["birch_fallen"] = MATERIALS["birch"] | {"shader": "shaders/birch_fallen.glsl", "parameters": {"moss": 0.46}}
MATERIALS["birch_curls"] = MATERIALS["birch"] | {"double_sided": True, "shader": "shaders/birch_fallen.glsl", "parameters": {"curls": 1.0}}
MATERIALS["trunk_fallen"] = photo("bark_brown_02", 6.2, (0.62, 0.55, 0.48), **grown(0.66))
# The shoots of moss, see shaders/moss.glsl. The one on the land asks its layers where moss is
MATERIALS["moss"] = {"base_color": [1, 1, 1], "roughness": 0.9, "transparency": "cutout", "cutoff": 0.5, "shader": "shaders/moss.glsl", "reach": 0.08}
MATERIALS["no_moss"], MATERIALS["all_moss"] = ({"base_color": [1, 1, 1], "roughness": 0.9, "metallic": m} for m in (0.0, 1.0))
MATERIALS["moss_land"] = MATERIALS["moss"] | {"layers": [f"materials/{n}_moss.material.json" for n in ("no", "all", "no", "no")], "layer_weights": "images/weights_near.png", "parameters": {"moss": 0.0}}
for n, tall in (("spruce_1", 9.5), ("spruce_2", 12.5), ("spruce_3", 4.2)):
    MATERIALS[n] = photo("bark_brown_02", tall, (0.62, 0.55, 0.48), **grown(0.45, low=1.5, shade=0.95))

for name, material in MATERIALS.items():
    (HOME / f"{name}.material.json").write_text(json.dumps(material, indent=2) + "\n")
