"""Makes the jungle benchmark from the Blender file "Stream Mouth" by Peak&Tower Flora, which has to be bought.

    python3 make.py <stream-mouth.blend> <output folder> [scenes]

Opens it in Blender, turns every plant and stone into a .glb file without leaving out a triangle, and
puts them where they were. With "scenes", only the scenes are made again.
"""

import json
import math
import re
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent
BLEND, OUT = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
JOBS = 6  # Blenders at the same time. Each needs about 3 GB of memory
LATITUDE, DAY = -13.8, 355  # Samoa


def write(path, value):
    (OUT / path).parent.mkdir(parents=True, exist_ok=True)
    (OUT / path).write_text(json.dumps(value) + "\n")


def file_name(name):
    return re.sub(r"[^a-z0-9]+", "_", name.removeprefix("object:").lower()).strip("_")


def blender(*arguments, log):
    command = ["blender", "-b", *arguments[:-1], "--python-exit-code", "3", "--python", HERE / "convert.py", "--", *arguments[-1]]
    return subprocess.Popen(list(map(str, command)), stdout=open(OUT / log, "w"), stderr=subprocess.STDOUT)


def convert():
    (OUT / "meshes").mkdir(parents=True, exist_ok=True)
    if blender("--factory-startup", "--disable-autoexec", BLEND, ["layout", OUT], log="layout.log").wait():
        sys.exit(f"Blender could not read the layout, see {OUT / 'layout.log'}")
    parts = [[0, []] for _ in range(JOBS)]
    for mesh in sorted(json.loads((OUT / "layout.json").read_text())["meshes"], key=lambda mesh: -mesh["triangles"]):
        least = min(parts, key=lambda part: part[0])
        least[0] += mesh["triangles"] + 60_000  # what a file costs without its triangles
        least[1].append({"name": mesh["name"], "file": file_name(mesh["name"]) + ".glb", "triangles": mesh["triangles"]})
    for i, part in enumerate(parts):
        write(f"work_{i}.json", part[1])
    running = [blender("--factory-startup", "--disable-autoexec", "-t", 4, ["meshes", OUT, BLEND, i], log=f"part_{i}.log") for i in range(JOBS)]
    if any([job.wait() for job in running]):
        sys.exit(f"Blender could not convert everything, see {OUT}/part_*.log")
    # Blender's modifiers add triangles to stones, and take some away from plants.
    made = [line.split() for i in range(JOBS) for line in (OUT / f"part_{i}.log").read_text().splitlines() if line.startswith("MADE ")]
    write("triangles.json", {name: int(count) for _, name, count, _ in made})


def turned(places):
    """From Z up to Y up: (count, 3, 4) matrices."""
    m = np.asarray(places, np.float64).reshape(-1, 3, 4)
    axes = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], np.float64)
    return np.concatenate([axes @ m[..., :3] @ axes.T, axes @ m[..., 3:]], -1)


def transform(m):
    size = np.linalg.norm(m[:, :3], axis=0)
    r = m[:, :3] / size
    angles = [math.atan2(r[2, 1], r[2, 2]), math.asin(max(-1, min(1, -r[2, 0]))), math.atan2(r[1, 0], r[0, 0])]
    return {"position": [round(v, 4) for v in m[:, 3]], "rotation": [round(math.degrees(a), 3) for a in angles], "scale": [round(v, 5) for v in size]}


def plants(meshes):
    entities = {}
    for mesh in meshes:
        name, places = file_name(mesh["name"]), turned(mesh["places"])
        source = {"source": f"meshes/{name}.glb"}
        # Copies can only turn around Y, and have one size.
        size = np.linalg.norm(places[:, :, :3], axis=1)
        upright = len(places) > 1 and np.all(places[:, 1, 1] > 0.99999 * size[:, 1]) and np.all(np.ptp(size, axis=1) < 1e-3 * size[:, 1])
        if upright:
            turns = np.degrees(np.arctan2(places[:, 0, 2], places[:, 0, 0]))
            rows = np.column_stack([places[:, :, 3], turns, size[:, 1]]).round(4).tolist()
            write(f"copies/{name}.copies.json", {"copies": rows})
            entities[name] = {"mesh": {**source, "copies": f"copies/{name}.copies.json"}}
        else:
            for i, place in enumerate(places):
                entities[name + (f"_{i}" if i else "")] = {"transform": transform(place), "mesh": source}
    return entities


def sun(elevation, rotation):
    """The hour and the direction of north that put the sun where Blender has it."""
    lean = math.radians(-23.44) * math.cos(2 * math.pi * (DAY + 10) / 365)
    latitude = math.radians(LATITUDE)

    def place(hour):
        angle = math.radians((hour - 12) * 15)
        return (-math.cos(lean) * math.sin(angle), math.sin(latitude) * math.sin(lean) + math.cos(latitude) * math.cos(lean) * math.cos(angle),
                math.cos(latitude) * math.sin(lean) - math.sin(latitude) * math.cos(lean) * math.cos(angle))

    hours = np.linspace(6, 12, 6001)
    hour = float(hours[np.argmin([abs(math.asin(place(h)[1]) - elevation) for h in hours])])
    east, _, north = place(hour)
    # Toward the sun is (sin, cos) of the rotation in Blender's X and Y. See daylight() in air.cpp.
    wanted = math.atan2(-math.cos(rotation), math.sin(rotation))
    return hour, (math.degrees(wanted - math.atan2(-north, east)) + 180) % 360 - 180


# Seconds, one of the scene's own cameras or x, y, and height, and the direction in degrees. Between them
# the camera walks at about the speed of a person, and never lower than 1.1 meters above the ground.
WALK = [(0, "stream-mouth"), (4, "stream-mouth"), (13, "stream-bank"), (16, "stream-bank"), (24, (1.6, -3.0, 1.2, 20)), (30, "brackish-pool"),
        (34, "brackish-pool"), (42, "looking-upstream"), (46, "looking-upstream"), (54, (12, 15.5, 1.7, -40)), (59, "the-beach"), (62, "the-beach"),
        (73, (0, 16.5, 1.6, -15)), (82, "across-the-bay"), (86, "across-the-bay"), (95, (-15, 2, 3.2, 170)), (106, "valley-forest"), (110, "valley-forest"),
        (119, (-4, -20.5, 2.4, 95)), (128, "breadfruit-clearing"), (132, "breadfruit-clearing"), (140, "birds-eye")]


def walk(cameras):
    ground = np.load(OUT / "ground.npy")
    keys, before = [], 0
    for second, stop in WALK:
        if isinstance(stop, str):
            x, y, height = cameras[stop]["place"]
            ahead = cameras[stop]["ahead"]
            turn, tilt = math.degrees(math.atan2(-ahead[0], ahead[1])), math.degrees(math.asin(ahead[2]))
        else:
            x, y, height, compass = stop
            turn, tilt = -compass, -2
            height = max(height, 1.6 + float(ground[np.argmin((ground[:, 0] - x) ** 2 + (ground[:, 1] - y) ** 2), 2]))
        turn = before + (turn - before + 180) % 360 - 180  # the short way around
        before = turn
        keys.append([second, round(x, 3), round(height, 3), round(-y, 3), round(turn, 2), round(tilt, 2)])
    lines = ",\n".join("    {" + ", ".join(map(str, key)) + "}" for key in keys)
    (OUT / "scripts").mkdir(exist_ok=True)
    (OUT / "scripts" / "way.lua").write_text(f"-- Written by make.py: seconds, x, height, z, turn, and tilt.\nfunction start() shared.way = {{\n{lines}\n}} end\n")
    shutil.copy(HERE / "scripts" / "jungle.lua", OUT / "scripts")


def scenes():
    layout = json.loads((OUT / "layout.json").read_text())
    counts = json.loads((OUT / "triangles.json").read_text())
    for mesh in layout["meshes"]:
        mesh["triangles"] = counts[file_name(mesh["name"]) + ".glb"]
    walk(layout["cameras"])
    hour, north = sun(*layout["sun"])
    write("materials/surf.material.json", {"base_color": [0.9, 0.93, 0.95], "roughness": 0.9, "transparency": "fade", "opacity": 0.6, "double_sided": True})
    common = {
        "way": {"script": {"source": "scripts/way.lua"}},
        "camera": {"transform": {"position": [0, 2, 20]}, "camera": {"fov": 50, "near": 0.05, "far": 5000, "bloom": 0.05},
                   "auto_exposure": {"strength": 0.6, "min": -2, "max": 2.5}, "script": {"source": "scripts/jungle.lua"}},
        "sky": {"atmosphere": {"time": round(hour, 3), "north": round(north, 2), "latitude": LATITUDE, "day": DAY, "clouds": 0.25, "haze": 1.5,
                               "shadow_distance": 120, "air_before_land": 1}},
        "sea": {"transform": {"position": [0, layout["sea"], 0]}, "water": {"width": 4000, "length": 4000, "clarity": 9, "color": [0.02, 0.12, 0.13], "wind": 2.5}},
        "bounced_light": {"transform": {"position": [0, 7, 0]}, "light_probes": {"size": [50, 16, 50], "spacing": 3}},
    }
    around = [mesh for mesh in layout["meshes"] if len(mesh["places"]) > 1 or mesh["name"].startswith("object:")]
    single = [mesh for mesh in layout["meshes"] if mesh not in around]
    for share in (100, 50, 25, 0):
        kept = [mesh for i, mesh in enumerate(single) if (i * 37 % 100) < share]
        entities = {**common, **plants(around + kept)}
        entities["surf_on_the_reef"]["mesh"].update(material="materials/surf.material.json", casts_shadows=False)
        write("scenes/jungle.scene.json" if share == 100 else f"scenes/share_{share}.scene.json", {"entities": entities})
        count = sum(mesh["triangles"] for mesh in around + kept)
        shown = sum(mesh["triangles"] * len(mesh["places"]) for mesh in around + kept)
        print(f"{share:3}% of the plants that exist once: {len(entities)} entities, {len(around + kept)} meshes, {count / 1e6:.1f} million triangles, {shown / 1e6:.0f} million with all copies")
    write("project.json", {"name": "Jungle", "main_scene": "scenes/jungle.scene.json", "width": 1920, "height": 1080, "show_statistics": True})


if "scenes" not in sys.argv[3:]:
    convert()
scenes()
