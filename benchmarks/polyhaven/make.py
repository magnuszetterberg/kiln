"""Makes a benchmark from a scene of Poly Haven (https://polyhaven.com/collections, CC0).

    python3 make.py <name> <file.blend> <output folder> [scenes]

Names are those in SCENES. Starts "kiln import --detailed", and adds what only this scene needs. Kiln
and Blender must be on the path, or in the variables KILN and BLENDER. With "scenes", it uses what
was imported before.
"""

import json
import math
import os
import shutil
import subprocess
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent

# Places are as in Blender: X to the right, Y ahead, and Z up, in meters.
SCENES = {
    "alley": {
        "title": "The Hidden Alley",
        # Materials of things that are left out. Kiln makes the sky, and the hair of the rat consists of curves.
        "skip": ["sky", "street_rat_hair"],
        "materials": {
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
        # Only for shadows: seen from the alley, they face away, and nobody sees the back of a mesh.
        "blockers": "lightblocker_100percent", "middle": [0, 6, 2],
        # Fog and brightness are added to the finished picture in Blender.
        "fog": {"color": [0.8, 0.718, 0.534], "density": 0.005, "shafts": 1},
        "exposure": 1.3,
        "probes": [([0, 9, 4], [9, 9, 32], 1), ([0, 12, 12], [40, 30, 60], 3)],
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
                "sun_001.light.color": [1, 0.5, 0.2], "sun_001.light.intensity": 8, "sun_005.light.color": [1, 0.42, 0.14], "sun_005.light.intensity": 17,
                "sky.environment.color": [1, 0.6, 0.45], "sky.environment.intensity": 0.6, "area_003.light.color": [1, 0.45, 0.2], "area_003.light.intensity": 90,
                "area_001.light.color": [1, 0.5, 0.22], "area_001.light.intensity": 7, "area_005.light.color": [1, 0.45, 0.2], "area_002.light.intensity": 2,
                "lamp_left.light.intensity": 5, "lamp_right.light.intensity": 5, "lamp_yard.light.intensity": 10, "lamp_gate.light.intensity": 5, "door.light.intensity": 3,
                "fog.fog.color": [1, 0.6, 0.34], "fog.fog.density": 0.007, "fog.fog.shafts": 1.5}, ["lit", "warm"]),
            "Night": ({
                "sun_001.light.intensity": 0, "sun_005.light.color": [0.45, 0.62, 1], "sun_005.light.intensity": 0.5,
                "sky.environment.color": [0.25, 0.4, 1], "sky.environment.intensity": 0.06, "area_001.light.intensity": 0, "area_003.light.color": [0.35, 0.5, 1],
                "area_003.light.intensity": 1.2, "area_004.light.intensity": 0, "area_005.light.intensity": 0, "area_002.light.intensity": 3,
                "lamp_gate.light.intensity": 9, "lamp_yard.light.intensity": 26, "lamp_left.light.intensity": 7, "lamp_right.light.intensity": 7, "door.light.intensity": 7,
                "fog.fog.color": [0.6, 0.7, 1], "camera.camera.exposure": 1.6, "camera.film.vignette": 0.3}, ["lit", "warm"]),
        },
        # The weather multiplies numbers, and mixes a share of gray into the colors of the sky's light.
        "weathers": {
            "Sunny": ({}, 0, {}, []),
            "Foggy": ({"sun_001.light.intensity": 0.2, "sun_005.light.intensity": 0.35, "sky.environment.intensity": 0.9, "area_003.light.intensity": 0.6,
                       "area_001.light.intensity": 0.8, "fog.fog.density": 6.5, "fog.fog.shafts": 1.2}, 0.6, {"camera.film.saturation": 0.88}, []),
            "Rain": ({"sun_001.light.intensity": 0, "sun_005.light.intensity": 0, "sky.environment.intensity": 0.8, "area_003.light.intensity": 0.32,
                      "area_001.light.intensity": 0.4, "area_005.light.intensity": 0.4, "fog.fog.density": 3, "fog.fog.shafts": 0.5}, 0.8,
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


def seen_from(place, transform):
    """A place in the world, in the coordinates of something with this transform."""
    x, y, z = np.radians(transform.get("rotation", [0, 0, 0]))
    turn = (np.array([[math.cos(z), -math.sin(z), 0], [math.sin(z), math.cos(z), 0], [0, 0, 1]]) @
            np.array([[math.cos(y), 0, math.sin(y)], [0, 1, 0], [-math.sin(y), 0, math.cos(y)]]) @
            np.array([[1, 0, 0], [0, math.cos(x), -math.sin(x)], [0, math.sin(x), math.cos(x)]]))
    return (np.array(place) - transform.get("position", [0, 0, 0])) @ turn / transform.get("scale", [1, 1, 1])


def face_away(path, middle):
    """Lets the triangles of a mesh face away from a place. They are not seen from there, but their shadows are."""
    data = bytearray(path.read_bytes())
    start = 20 + struct.unpack_from("<I", data, 12)[0]
    layout = json.loads(data[20:start])
    part = layout["meshes"][0]["primitives"][0]

    def read(number, kind):
        accessor = layout["accessors"][number]
        view = layout["bufferViews"][accessor["bufferView"]]
        count = accessor["count"] * (3 if accessor["type"] == "VEC3" else 1)
        return np.frombuffer(data, kind, count, start + 8 + view.get("byteOffset", 0) + accessor.get("byteOffset", 0)).reshape(-1, 3)

    assert layout["accessors"][part["indices"]]["componentType"] == 5125
    places, corners = read(part["attributes"]["POSITION"], "<f4"), read(part["indices"], "<u4")
    a, b, c = np.moveaxis(places[corners], 1, 0)
    wrong = np.einsum("ij,ij->i", np.cross(b - a, c - a), (a + b + c) / 3 - middle) < 0
    corners[wrong] = corners[wrong][:, ::-1]
    path.write_bytes(data)


def imported(out, name, scene):
    """What the import has made, with the materials, lights, and things of this scene as they should be."""
    entities = json.loads((out / f"scenes/{name}.scene.json").read_text())["entities"]
    for material, values in {**scene["materials"], **scene["glow"]}.items():
        path = out / f"materials/{name}/{material}.material.json"
        write(path, values if material in scene["materials"] else {**json.loads(path.read_text()), **values})
    result = {}
    for entity, parts in entities.items():
        if "mesh" in parts:
            material = Path(parts["mesh"]["material"]).name.removesuffix(".material.json")
            if material in scene["skip"]:
                continue
            if material in scene["no_shadows"]:
                parts["mesh"]["casts_shadows"] = False
            if material == scene["blockers"]:
                x, y, z = scene["middle"]
                face_away(out / parts["mesh"]["source"], seen_from([x, z, -y], parts.get("transform", {})))
        elif parts.get("light", {}).get("type", "directional") == "directional" and "light" in parts:
            parts["light"]["shadow_distance"] = 60
        elif "light" in parts:
            # Until less than a hundredth of a lux arrives.
            parts["light"]["range"] = round(min(math.sqrt(parts["light"]["intensity"] / 0.01), 60), 1)
        result[entity] = parts
    # The probes of this scene fit better.
    del result["bounced_light"]
    result["sky"] = result.pop("world")
    result["sky"]["environment"]["sun"] = False
    return result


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


def make_moods(out, folder, scene, entities):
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
        for file in sorted((out / "materials" / folder).glob("*.material.json")):
            name = file.name.removesuffix(".material.json")
            if not name.startswith(names) or name.endswith(tuple(scene["versions"])):
                continue
            write(out / "materials" / folder / f"{name}_{version}.material.json", {**json.loads(file.read_text()), **changes})
            for entity, parts in entities.items():
                if parts.get("mesh", {}).get("material") == f"materials/{folder}/{name}.material.json":
                    materials.setdefault(version, []).append((entity, name))
    # Every combination lists all that any of them changes, so that they can follow each other in any order.
    times, weathers = scene["times"], scene["weathers"]
    fields = sorted({field for values, _ in times.values() for field in values} | {field for factors, _, values, _ in weathers.values() for field in [*factors, *values]})
    sky_light = [field for field in fields if field.endswith(".color") and field.startswith(("sun_", "area_001", "area_003", "area_005", "sky", "fog"))]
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
                    values.append(f'{{"{entity}", "mesh", "material", "materials/{folder}/{name}{suffix}.material.json"}}')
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


def make_scenes(out, name, scene):
    walk(out, scene["walk"])
    entities = {"way": {"script": {"source": "scripts/way.lua"}}, **imported(out, name, scene)}
    camera = entities.pop("camera")
    del camera["auto_exposure"]
    camera["camera"].update(near=0.05, far=1500, exposure=scene["exposure"])
    camera["film"] = {"look": "film"}
    entities["fog"] = {"transform": {}, "fog": scene["fog"]}
    for i, (middle, size, spacing) in enumerate(scene["probes"]):
        entities[f"bounced_light_{i}"] = {"transform": {"position": [middle[0], middle[2], -middle[1]]}, "light_probes": {"size": size, "spacing": spacing}}
    write(out / "scenes/still.scene.json", {"entities": {"camera": camera, **entities}})
    write(out / "scenes/walk.scene.json", {"entities": {"camera": {**camera, "script": {"source": "scripts/walk.lua"}}, **entities}})
    if "times" in scene:
        make_moods(out, name, scene, {"camera": camera, **entities})
    print(f"{len(entities)} entities")


def main():
    name, blend, out = sys.argv[1], Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    scene = SCENES[name]
    if "scenes" not in sys.argv[4:]:
        for folder in ("meshes", "materials", "images", "copies"):
            shutil.rmtree(out / folder / name, ignore_errors=True)
        (out / f"scenes/{name}.scene.json").unlink(missing_ok=True)
        write(out / "scenes/walk.scene.json", {"entities": {}})
        write(out / "project.json", {"name": scene["title"], "main_scene": "scenes/walk.scene.json", "width": 1920, "height": 1080, "show_statistics": True})
        command = [os.environ.get("KILN", "kiln"), "import", blend, f"scenes/{name}.scene.json", "--detailed", "--project", out]
        if "BLENDER" in os.environ:
            command += ["--blender", os.environ["BLENDER"]]
        if subprocess.run(list(map(str, command))).returncode:
            sys.exit("Kiln could not import it")
    make_scenes(out, name, scene)


main()
