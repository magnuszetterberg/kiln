"""The abandoned house: games/house, put into this world behind the lake. tools/make_world.py calls this.

Its outside is always there, because one sees it from the lake and from the air. The rooms are in a zone. Files are copied with
"house_" in front of their names, and images get smaller. So games/house/tools/make_images.py has to run once before, but
only for this program: the results are kept here.
"""
import json
import math
import re
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
HOUSE = HERE.parent / "house"

OUTSIDE = re.compile(r"frame$|roof_|siding_|corners|foundation|porch_|patio|chimney|window_|glass_|boards_|door_front|door_back|doorframe_front|doorframe_back|floor_attic|puddle_patio|gate$|fence_")
# Of its own world, and what stands in rooms that the film never enters
GONE = re.compile(r"sky|mist|moon|player|camera|flashlight|ground$|grass|weeds|tree_|wood_|bush_|swing|bounce_|dust|trunk|crate_|chair_attic|books_attic|papers_attic|leaves_attic|candle_attic|puddle_attic|lavatory_|bed_main|mattress_main|"
                  r"wardrobe|bed_small|chair_small|bathtub|basin|bath_cabinet|lamp_(main|small|bath)|rug_main|pillow|blanket|papers_(main|small)|shards_small|leaves_bath|cobweb_(main|small|bath)|curl_(main|small|bath)|stair_attic|lining_shaft")
# These doors stand closed, so the rooms behind them need no furniture, and only small images
CLOSED = ("main", "small", "bath", "toilet", "attic")
UNSEEN = re.compile(r"(lining|ceiling|floor|trim|lath)_(main|small|bath|toilet|attic)|frame$|roof_frame|roof_boards|curtain_|door_attic|foundation")
LARGEST, SMALL = 2048, 640
# What the film walks on and between. Collision shapes for the furniture too would take 50 ms in one frame when the rooms are loaded
SOLID = re.compile(r"lining_|floor_|stair_|spandrel|doorframe_|door_|trim_|counter|fireplace")
UPSTAIRS = 2.7  # meters
# What shaders/old_house.glsl adds to which materials. The first that fits counts
AGED = ((r"siding_", {"wood": 1, "wet": 0.9}), (r"porch_roof", {"wood": 0.6, "bare": 1}), (r"porch_deck", {"wood": 0.7, "bare": 1, "wet": 0.2}), (r"porch_rail|corners|doorframe_front", {"wood": 1, "upright": 1, "wet": 0.7}),
        (r"roof_trim", {"wood": 1}), (r"fence_|gate", {"wood": 1, "upright": 1, "wet": 0.35}), (r"window_|boards_", {"wood": 0.8}), (r"foundation|chimney", {"bricks": 1, "wet": 0.1}),
        (r"fireplace", {"bricks": 1, "soot_x": 2.45, "soot_y": 0.55}), (r"grate", {"burnt": 0.8}), (r"door_|doorframe_|trim_|stair_|spandrel|pantry", {"wood": 0.55, "upright": 1}))


class OldHouse:
    def __init__(self, world, plan, place):
        self.w, self.plan, self.place = world, plan, place
        self.files = {}
        self.sizes = {}

    def own(self, path):
        """The name here of a file of games/house, which is copied later."""
        folder, name = path.split("/")
        new = f"{folder}/house_{name}"
        self.files[path] = new
        return new

    def material(self, path):
        new = self.own(path)
        data = json.loads((HOUSE / path).read_text())
        for key, value in data.items():
            if isinstance(value, str) and "/" in value:
                data[key] = self.own(value)
        for pattern, numbers in AGED:
            if "shader" not in data and re.match(pattern, Path(path).name):
                data |= {"shader": "shaders/old_house.glsl", "parameters": numbers}
                break
        (HERE / new).write_text(json.dumps(data) + "\n")
        del self.files[path]
        return new

    def take(self, entity):
        entity = json.loads(json.dumps(entity))
        for part in ("mesh", "decal"):
            if part in entity:
                for key in ("source", "material"):
                    if key in entity[part]:
                        entity[part][key] = self.material(entity[part][key]) if key == "material" else self.own(entity[part][key])
        entity.pop("script", None)
        return entity

    def make(self, height):
        """height: of the land at a place of the world"""
        w, plan = self.w, self.plan
        scene = json.loads((HOUSE / "scenes" / "main.scene.json").read_text())["entities"]
        inside = {}
        for name, entity in scene.items():
            if GONE.match(name):
                continue
            new = self.take(entity)
            door = name[5:] if name.startswith("door_") else None
            if door in CLOSED:
                d = plan.DOORS[door]
                new["transform"]["rotation"] = [0, {("x", "a"): 0, ("x", "b"): 180, ("y", "a"): 90, ("y", "b"): -90}[d["axis"], d["hinge"]], 0]
            if name.startswith(("fence_", "gate")):  # the land here has another shape
                x, _, z = new["transform"]["position"]
                at = self.place(x, -z)
                if name != "gate" and 17.2 < -z + 0.5 and abs(x - 5) < 9:
                    continue  # at the back it is open toward the ship
                new["transform"]["position"][1] = round(float(height(at[0], at[2])) - self.place(0, 0)[1] - 0.04, 3)
            if OUTSIDE.match(name):
                new["parent"] = "house"
                w.things[f"house_{name}"] = new
            else:
                new["parent"] = "house_near"
                if not SOLID.match(name):
                    new.pop("collider", None)
                inside[name] = new
        # All probes stand inside the rooms. One behind a wall sees the day, which is a thousand times brighter, and
        # the corners of the rooms would shine. The walls outside have probes of their own, farther apart.
        for name, at, size, spacing in (("ground", [4.5, 1.3, -4.3], [8.4, 2.4, 7.8], 0.6), ("upper", [4.5, 4.16, -4.3], [8.4, 2.4, 7.8], 0.6),
                                        ("outside", [4.5, 4.25, -4.3], [13, 9.1, 11.7], 1.3)):
            inside[f"bounce_{name}"] = {"parent": "house_near", "transform": {"position": at}, "light_probes": {"size": size, "spacing": spacing}}
        inside["dust"] = {"parent": "house_near", "transform": {}, "swarm": {"look": "solid", "count": 6000, "fill": True, "around_camera": True, "box": [7, 4, 7], "speed": 0.012, "turbulence": 0.25, "turbulence_size": 0.8,
                                                                            "turbulence_speed": 0.12, "size": 0.0022, "color": [0.9, 0.85, 0.75]}}
        (HERE / "materials" / "house_ghost.material.json").write_text(json.dumps({"base_color": [1, 1, 1], "roughness": 0.9, "shader": "shaders/house_ghost.glsl"}) + "\n")
        inside["ghost"] = {"parent": "house_near", "transform": {"position": [0.95, plan.UPPER, -4.15], "rotation": [0, -90, 0]}, "mesh": {"source": "meshes/house_ghost.glb", "material": "materials/house_ghost.material.json", "visible": False}}
        sound = lambda clip, at, **more: {"parent": "house_near", "transform": {"position": [at[0], at[2], -at[1]]}, "audio_source": {"clip": f"sounds/house_{clip}.ogg", "play_on_start": False, **more}}
        inside["sound_air"] = {"parent": "house_near", "transform": {}, "audio_source": {"clip": "sounds/house_air.ogg", "loop": True, "volume": 0}}
        inside["sound_music"] = sound("music", (6.8, 6.35, plan.UPPER + 0.2), spatial=True, volume=0.9, min_distance=2.0)
        inside["sound_above"] = sound("above", (6.5, 6.0, 2.8), spatial=True, volume=1.0, min_distance=4.0)
        inside["sound_chair"] = sound("chair", (1.75, 6.02, 0.3), spatial=True, volume=0.9, min_distance=2.5)
        inside["sound_slam"] = sound("slam", (6.05, 0.1, 1.0), spatial=True, volume=1.0, min_distance=4.0)
        root = {"transform": w.things["house"]["transform"], "script": {"source": "scripts/haunt.lua"}}
        # In parts, which scripts/film.lua loads one after the other, so that no frame takes long: the walls and floors, what
        # is in the rooms on each floor, and last what scripts/haunt.lua moves
        parts = {"walls_1": {}, "walls_2": {}, "walls_3": {}, "down": {}, "up": {}, "near": {}, "bounce": {}}
        for name, entity in inside.items():
            placed = "position" in entity.get("transform", {}) and "mesh" in entity and not name.startswith("door_") and name != "ghost"
            high = entity["transform"]["position"][1] > UPSTAIRS if placed else False
            part = ("up" if high else "down") if placed else "near"
            if re.match(r"(lining|floor|ceiling|trim|lath|stair|spandrel|curl|fireplace|grate|rubble|counter|sink|pantry|jars)", name) and not placed:
                part = "walls_3" if not SOLID.match(name) or name.startswith(("trim", "stair", "spandrel", "counter", "fireplace")) else "walls_2" if name.endswith(("main", "small", "bath", "child", "landing")) else "walls_1"
            if name.startswith("bounce_"):
                part = "bounce"
            parts[part][name] = entity | {"parent": f"house_{part}"}
        for part, entities in parts.items():
            w.write(f"zones/house_{part}.prefab.json", {"entities": {f"house_{part}": root if part == "near" else {"transform": root["transform"]}, **entities}})
        self.garden(height)
        self.copy()
        print(f"house: {len([n for n in w.things if n.startswith('house_')])} things outside, {len(inside)} inside, {len(self.files)} files")

    def garden(self, height):
        """Two trees of TreeGen Studio that died long ago, beside the way to the porch."""
        for name, mesh, look, x, y, turn, size in (("a", "birch_b_near", "birch", -3.6, -6.2, 40, 1.0), ("b", "spruce_b_near", "spruce", 15.2, -4.0, 130, 0.8)):
            at = self.place(x, y)
            self.w.add(f"house_tree_{name}", "earth", (at[0], float(height(at[0], at[2])) - 0.15, at[2]), [2, turn, -3], [size] * 3, mesh={"source": f"meshes/treegen_{mesh}.glb", "material": f"materials/lake_dead_{look}.material.json"})

    def copy(self):
        def one(item):
            old, new = HOUSE / item[0], HERE / item[1]
            new.parent.mkdir(exist_ok=True)
            if old.parent.name != "images":
                shutil.copyfile(old, new)
                script = old.with_suffix(".sculta")
                if old.suffix == ".glb" and script.exists():
                    shutil.copyfile(script, new.with_suffix(".sculta"))
                return
            if new.exists() and (not old.exists() or new.stat().st_mtime > old.stat().st_mtime):
                return
            if not old.exists():
                raise SystemExit(f"{old} is missing. Run games/house/tools/make_images.py first")
            name = re.sub(r"_(color|normal|rough)$", "", old.stem)
            most = SMALL if UNSEEN.match(name) else LARGEST
            if old.stem.endswith("_rough"):
                most = most // 2
            more = ["-quality", "84", "-sampling-factor", "4:4:4" if old.stem.endswith("_normal") else "4:2:0"] if old.suffix == ".jpg" else []
            subprocess.run(["magick", old, "-resize", f"{most}x{most}>", *more, new], check=True)

        with ThreadPoolExecutor(8) as pool:
            list(pool.map(one, self.files.items()))
