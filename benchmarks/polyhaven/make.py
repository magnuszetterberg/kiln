"""Makes a benchmark from a scene of Poly Haven (https://polyhaven.com/collections, CC0).

    python3 make.py <name> <file.blend> <output folder> [scenes | only <part of a material's name>]

Names are those in SCENES. Opens the file in Blender, which must be on the path or in the variable
BLENDER, and writes a Kiln project with every triangle of it. With "scenes", only the scene is
made again, and with "only", also the materials with this in their name.
"""

import json
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent

# Places are as in Blender: X to the right, Y ahead, and Z up, in meters.
SCENES = {
    "alley": {
        "title": "The Hidden Alley",
        # Fog and sky are made by Kiln. The hair of the rat consists of curves.
        "skip": ["Fog", "Sky"],
        "materials": {
            "street_rat_hair": "skip",
            # Glass that only Blender's camera can see through.
            "blocking_glass_fake": {"base_color": [0.9, 0.9, 0.9], "roughness": 0.02, "metallic": 0, "transparency": "glass", "opacity": 0.05},
            # Paints a room behind each window that moves with the camera. This is its average.
            "paralax_interiors": {"base_color": [0, 0, 0], "roughness": 1, "metallic": 0, "emissive": [0.006, 0.004, 0.003]},
            # White, but darker in corners, which Kiln does for everything.
            "blocking_ao_basic": {"base_color": [0.8, 0.8, 0.8], "roughness": 0.5, "metallic": 0},
        },
        # In Blender, their light goes through the glass around them.
        "glow": {"security_light_glass": {"emissive": [0.08, 0.1, 0.095]}, "security_light_bulb": {"emissive": [0.8, 1, 1]}},
        "no_shadows": ["security_light_glass", "security_light_bulb", "street_lamp_01_glass", "street_lamp_01_bulb", "street_lamp_02_glass", "street_lamp_02_bulb"],
        # Walls and ground have this many pixels per meter near the way of the camera.
        "pixels_per_meter": 512, "middle": [0, 6, 2], "reach": [8, 12, 8], "along": 1,
        # Only for shadows: seen from the alley, they face away, and nobody sees the back of a mesh.
        "blockers": "LightBlocker_100Percent",
        "environment": {"image": "flower_hillside_1k.hdr", "intensity": 1.4, "rotation": -90},
        # Fog and brightness are added to the finished picture in Blender.
        "fog": {"color": [0.8, 0.718, 0.534], "density": 0.005, "shafts": 1},
        "exposure": 1.3,
        "probes": [([0, 9, 4], [9, 9, 32], 1), ([0, 12, 12], [40, 30, 60], 3)],
        "still": "hidden_alley_camera",
        # Lamps that are off in Blender: place, color, and candela at night.
        "lamps": {"lamp_gate": ((-1.65, -5.79, 3.26), [1, 0.6, 0.28], 9), "lamp_yard": ((-4.03, 6.97, 4.51), [1, 0.6, 0.28], 26),
                  "lamp_left": ((-1.67, 13.59, 2.65), [1, 0.6, 0.28], 7), "lamp_right": ((2.13, 13.59, 2.65), [1, 0.6, 0.28], 7),
                  "door": ((0.0, 13.2, 1.3), [1, 0.42, 0.12], 7)},
        # Other versions of materials: the name of the version, which materials, and what is different.
        "versions": {"wet": ("floor_01_main_02", {"base_color": [0.5, 0.5, 0.52], "roughness": 0.45, "finish": "clear_coat", "finish_strength": 1, "finish_roughness": 0.03}),
                     "lit": (("street_lamp_01_bulb", "street_lamp_02_bulb"), {"emissive": [60, 36, 17]}),
                     "warm": (("street_lamp_01_glass", "street_lamp_02_glass"), {"emissive": [0.5, 0.3, 0.14]})},
        # What the buttons change, by entity, component, and field. The rest is as in the scene. A time of the day sets values.
        "times": {
            "Day": ({}, []),
            "Evening": ({
                "light_sun_001.light.color": [1, 0.5, 0.2], "light_sun_001.light.intensity": 8, "light_sun_005.light.color": [1, 0.42, 0.14], "light_sun_005.light.intensity": 17,
                "sky.environment.color": [1, 0.6, 0.45], "sky.environment.intensity": 0.6, "light_area_003.light.color": [1, 0.45, 0.2], "light_area_003.light.intensity": 90,
                "light_area_001.light.color": [1, 0.5, 0.22], "light_area_001.light.intensity": 7, "light_area_005.light.color": [1, 0.45, 0.2], "light_area_002.light.intensity": 2,
                "lamp_left.light.intensity": 5, "lamp_right.light.intensity": 5, "lamp_yard.light.intensity": 10, "lamp_gate.light.intensity": 5, "door.light.intensity": 3,
                "fog.fog.color": [1, 0.6, 0.34], "fog.fog.density": 0.007, "fog.fog.shafts": 1.5}, ["lit", "warm"]),
            "Night": ({
                "light_sun_001.light.intensity": 0, "light_sun_005.light.color": [0.45, 0.62, 1], "light_sun_005.light.intensity": 0.5,
                "sky.environment.color": [0.25, 0.4, 1], "sky.environment.intensity": 0.06, "light_area_001.light.intensity": 0, "light_area_003.light.color": [0.35, 0.5, 1],
                "light_area_003.light.intensity": 1.2, "light_area_004.light.intensity": 0, "light_area_005.light.intensity": 0, "light_area_002.light.intensity": 3,
                "lamp_gate.light.intensity": 9, "lamp_yard.light.intensity": 26, "lamp_left.light.intensity": 7, "lamp_right.light.intensity": 7, "door.light.intensity": 7,
                "fog.fog.color": [0.6, 0.7, 1], "camera.camera.exposure": 1.6, "camera.film.vignette": 0.3}, ["lit", "warm"]),
        },
        # The weather multiplies numbers, and mixes a share of gray into the colors of the sky's light.
        "weathers": {
            "Sunny": ({}, 0, {}, []),
            "Foggy": ({"light_sun_001.light.intensity": 0.2, "light_sun_005.light.intensity": 0.35, "sky.environment.intensity": 0.9, "light_area_003.light.intensity": 0.6,
                       "light_area_001.light.intensity": 0.8, "fog.fog.density": 6.5, "fog.fog.shafts": 1.2}, 0.6, {"camera.film.saturation": 0.88}, []),
            "Rain": ({"light_sun_001.light.intensity": 0, "light_sun_005.light.intensity": 0, "sky.environment.intensity": 0.8, "light_area_003.light.intensity": 0.32,
                      "light_area_001.light.intensity": 0.4, "light_area_005.light.intensity": 0.4, "fog.fog.density": 3, "fog.fog.shafts": 0.5}, 0.8,
                     {"rain.swarm.count": 60000, "camera.film.saturation": 0.85}, ["wet"]),
        },
        # Seconds, place, direction in degrees (0 is ahead, 90 to the left), and tilt.
        "walk": [(0, (-0.07, -4.42, 1.3), 0, 0), (4, (-0.07, -4.42, 1.3), 0, 0), (11, (0.1, -1.6, 1.5), 28, 4), (15, (0.3, 0.2, 1.6), -38, -8),
                 (21, (0.2, 3.0, 1.6), 5, 28), (27, (0.0, 6.0, 1.6), 0, 4), (34, (0.3, 8.2, 1.6), 50, 0), (40, (0.2, 10.4, 1.6), 0, 2),
                 (44, (0.2, 10.4, 1.6), 0, 2), (53, (0.7, 9.6, 1.7), 150, 14), (60, (0.3, 7.0, 1.6), 182, 5), (69, (0.0, 0.5, 1.5), 180, 2), (72, (0.0, 0.5, 1.5), 180, 2)],
    },
}


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value) + "\n")


def turned(places):
    """The matrices of meshes, from Z up to Y up."""
    m = np.asarray(places, np.float64).reshape(-1, 3, 4)
    axes = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], np.float64)
    return np.concatenate([axes @ m[..., :3] @ axes.T, axes @ m[..., 3:]], -1)


def transform(m):
    size = np.linalg.norm(m[:, :3], axis=0)
    r = m[:, :3] / size
    angles = [math.atan2(r[2, 1], r[2, 2]), math.asin(max(-1, min(1, -r[2, 0]))), math.atan2(r[1, 0], r[0, 0])]
    return {"position": [round(v, 4) for v in m[:, 3]], "rotation": [round(math.degrees(a), 3) for a in angles], "scale": [round(v, 5) for v in size]}


def meshes(out, layout, scene):
    entities = {}
    for mesh in layout["meshes"]:
        name = mesh["file"].removeprefix("meshes/").removesuffix(".glb").replace("/", "_")
        source = {"source": mesh["file"], "material": f"materials/{mesh['material']}.material.json"}
        if mesh["material"] in scene.get("no_shadows", ()):
            source["casts_shadows"] = False
        if not mesh["places"]:
            entities[name] = {"mesh": source}
            continue
        places = turned(mesh["places"])
        # Copies can only turn around Y, and have one size.
        size = np.linalg.norm(places[:, :, :3], axis=1)
        if np.all(places[:, 1, 1] > 0.99999 * size[:, 1]) and np.all(np.ptp(size, axis=1) < 1e-3 * size[:, 1]):
            turns = np.degrees(np.arctan2(places[:, 0, 2], places[:, 0, 0]))
            write(out / f"copies/{name}.copies.json", {"copies": np.column_stack([places[:, :, 3], turns, size[:, 1]]).round(4).tolist()})
            entities[name] = {"mesh": {**source, "copies": f"copies/{name}.copies.json"}}
        else:
            for i, place in enumerate(places):
                entities[f"{name}_{i}"] = {"transform": transform(place), "mesh": source}
    return entities


def light(source):
    """In Blender, a lamp has watts, and the sun has what arrives on a square meter."""
    m = np.array(source["matrix"]).reshape(3, 4)
    values = {"color": [round(min(c, 1), 4) for c in source["color"]]}
    if source["type"] == "SUN":
        values.update(type="directional", intensity=source["power"], angle=round(source["angle"], 3), shadow_distance=60)
    elif source["type"] == "AREA":
        size = np.linalg.norm(m[:, :3], axis=0)
        values.update(type="area", intensity=round(source["power"] / math.pi, 3), width=round(source["size"][0] * size[0], 3), height=round(source["size"][1] * size[1], 3))
    else:
        values.update(type="point", intensity=round(source["power"] / (4 * math.pi), 3), radius=round(source["radius"], 3))
        if source["type"] == "SPOT":
            outer = min(source["angle"] / 2, 89)
            values.update(type="spot", outer_angle=round(outer, 2), inner_angle=round(outer * (1 - source["blend"]), 2))
    if source["type"] != "SUN":
        # Until less than a hundredth of a lux arrives.
        values["range"] = round(min(math.sqrt(values["intensity"] / 0.01), 60), 1)
    return {"transform": transform(m), "light": values}


def walk(out, stops):
    keys, before = [], 0
    for second, (x, y, z), turn, tilt in stops:
        turn = before + (turn - before + 180) % 360 - 180  # the short way around
        before = turn
        keys.append([second, x, z, -y, turn, tilt])
    lines = ",\n".join("    {" + ", ".join(map(str, key)) + "}" for key in keys)
    (out / "scripts").mkdir(exist_ok=True)
    (out / "scripts" / "way.lua").write_text(f"-- Written by make.py: seconds, x, height, z, turn, and tilt.\nfunction start() shared.way = {{\n{lines}\n}} end\n")
    shutil.copy(HERE / "scripts" / "walk.lua", out / "scripts")


def lua(value):
    if isinstance(value, (list, tuple)):
        return "vec3(" + ", ".join(map(str, value)) + ")"
    return json.dumps(value)


def make_moods(out, scene, entities):
    """A scene that starts with the still, where keys change the light."""
    for name, (place, color, _) in scene["lamps"].items():
        x, y, z = place
        entities[name] = {"transform": {"position": [x, z, -y]}, "light": {"type": "point", "color": color, "intensity": 0, "radius": 0.06, "range": 14}}
    entities["rain"] = {"transform": {"position": [0, 6, -6]}, "swarm": {"look": "glow", "count": 0, "fill": True, "around_camera": True, "box": [16, 16, 10], "speed": 9, "spread": 2,
                                                                          "size": 0.006, "stretch": 0.03, "color": [0.05, 0.06, 0.07]}}
    entities["rain"]["transform"]["rotation"] = [-90, 0, 0]
    entities["camera"]["film"].update(saturation=1, vignette=0)
    materials = {}
    for version, (names, changes) in scene["versions"].items():
        for file in sorted((out / "materials").glob("*.material.json")):
            name = file.name.removesuffix(".material.json")
            if not name.startswith(names) or name.endswith(tuple(scene["versions"])):
                continue
            write(out / "materials" / f"{name}_{version}.material.json", {**json.loads(file.read_text()), **changes})
            for entity, parts in entities.items():
                if parts.get("mesh", {}).get("material") == f"materials/{name}.material.json":
                    materials.setdefault(version, []).append((entity, name))
    # Every combination lists all that any of them changes, so that they can follow each other in any order.
    times, weathers = scene["times"], scene["weathers"]
    fields = sorted({field for values, _ in times.values() for field in values} | {field for factors, _, values, _ in weathers.values() for field in [*factors, *values]})
    sky_light = [field for field in fields if field.endswith(".color") and field.startswith(("light_sun", "light_area_001", "light_area_003", "light_area_005", "sky", "fog"))]
    lines = []
    for time, (values_then, versions_then) in times.items():
        row = []
        for factors, gray, values_there, versions_there in weathers.values():
            values = []
            for field in fields:
                entity, component, name = field.split(".")
                value = entities[entity][component].get(name, {"exposure": 0, "color": [1, 1, 1], "shafts": 0}.get(name, 0))
                value = values_there.get(field, values_then.get(field, value))
                if field in factors:
                    value = round(value * factors[field], 5)
                if field in sky_light and gray:
                    # As bright as before, but like light that came through clouds.
                    level = 0.25 * value[0] + 0.6 * value[1] + 0.15 * value[2]
                    value = [round(min(v + (level * cool - v) * gray, 1), 4) for v, cool in zip(value, (0.92, 1, 1.12))]
                values.append(f'{{"{entity}", "{component}", "{name}", {lua(value)}}}')
            for version, found in materials.items():
                for entity, name in found:
                    suffix = f"_{version}" if version in versions_then + versions_there else ""
                    values.append(f'{{"{entity}", "mesh", "material", "materials/{name}{suffix}.material.json"}}')
            row.append("{\n        " + ",\n        ".join(values) + "}")
        lines.append("    {" + ", ".join(row) + "}")
    (out / "scripts" / "mood_values.lua").write_text("-- Written by make.py. See \"times\" and \"weathers\" there.\nfunction start() shared.moods = {\n" + ",\n".join(lines) + "\n} end\n")
    for script in ("moods.lua", "stroll.lua"):
        shutil.copy(HERE / "scripts" / script, out / "scripts")
    entities["mood_values"] = {"script": {"source": "scripts/mood_values.lua"}}
    entities["camera"]["script"] = {"source": "scripts/stroll.lua"}
    entities["moods"] = {"script": {"source": "scripts/moods.lua"}, "ui": {"anchor": "bottom", "y": -36, "stack": "row", "gap": 36}}
    for group, names in (("time", times), ("weather", weathers), ("camera", ["Walk"])):
        entities[f"{group}_row"] = {"parent": "moods", "ui": {"stack": "row", "gap": 8, "padding": 8, "color": [0, 0, 0], "opacity": 0.45, "corner_radius": 14}}
        for i, name in enumerate(names):
            entities[f"{group}_{i + 1}"] = {"parent": f"{group}_row", "ui": {"width": 150, "padding": 12, "color": [0.02, 0.022, 0.03], "opacity": 0.85, "corner_radius": 9},
                                            "button": {"hover_color": [0.12, 0.13, 0.16]}, "text": {"value": name, "size": 26, "bold": True, "align": "center"}}
    write(out / "scenes/moods.scene.json", {"entities": entities})


def make_scenes(out, scene, textures):
    layout = json.loads((out / "layout.json").read_text())
    walk(out, scene["walk"])
    entities = {"way": {"script": {"source": "scripts/way.lua"}}}
    shown = next(camera for camera in layout["cameras"] if camera["name"] == scene["still"])
    fov = math.degrees(2 * math.atan(shown["sensor"] / shown["lens"] / 2 * 9 / 16))
    camera = {"camera": {"fov": round(fov, 2), "near": 0.05, "far": 1500, "exposure": scene.get("exposure", 0)}, "film": {"look": "film"}}
    if "environment" in scene:
        image = scene["environment"]["image"]
        (out / "textures").mkdir(exist_ok=True)
        shutil.copy(textures / image, out / "textures")
        entities["sky"] = {"environment": {**scene["environment"], "image": f"textures/{image}", "sun": False}}
    if "fog" in scene:
        entities["fog"] = {"transform": {}, "fog": scene["fog"]}
    for i, (middle, size, spacing) in enumerate(scene["probes"]):
        entities[f"bounced_light_{i}"] = {"transform": {"position": [middle[0], middle[2], -middle[1]]}, "light_probes": {"size": size, "spacing": spacing}}
    for source in layout["lights"]:
        entities[f"light_{source['name']}"] = light(source)
    entities.update(meshes(out, layout, scene))
    stand = transform(np.array(shown["matrix"]).reshape(3, 4))
    write(out / "scenes/still.scene.json", {"entities": {"camera": {"transform": stand, **camera}, **entities}})
    write(out / "scenes/walk.scene.json", {"entities": {"camera": {"transform": stand, **camera, "script": {"source": "scripts/walk.lua"}}, **entities}})
    if "times" in scene:
        make_moods(out, scene, {"camera": {"transform": stand, **camera}, **entities})
    write(out / "project.json", {"name": scene["title"], "main_scene": "scenes/walk.scene.json", "width": 1920, "height": 1080, "show_statistics": True})
    print(f"{len(entities)} entities, {sum(m['triangles'] for m in layout['meshes']) / 1e6:.1f} million different triangles, {layout['triangles'] / 1e6:.1f} million with all copies")


def main():
    scene, blend, out = SCENES[sys.argv[1]], Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if "scenes" not in sys.argv[4:]:
        settings = {key: scene[key] for key in ("skip", "materials", "pixels_per_meter", "middle", "reach", "along")}
        only = sys.argv[5] if sys.argv[4:5] == ["only"] else None
        settings.update(blockers=scene.get("blockers"), glow=scene.get("glow", {}), only=only)
        for folder in () if only else ("meshes", "materials", "textures"):
            shutil.rmtree(out / folder, ignore_errors=True)
    shutil.rmtree(out / "copies", ignore_errors=True)
    if "scenes" not in sys.argv[4:]:
        command = [os.environ.get("BLENDER", "blender"), "-b", "--factory-startup", "--disable-autoexec", blend, "--python-exit-code", "3",
                   "--python", HERE / "convert.py", "--", out, json.dumps(settings)]
        with open(out / "convert.log", "w") as log:
            if subprocess.run(list(map(str, command)), stdout=log, stderr=subprocess.STDOUT).returncode:
                sys.exit(f"Blender could not convert it, see {out / 'convert.log'}")
    make_scenes(out, scene, blend.parent / "textures")


main()
