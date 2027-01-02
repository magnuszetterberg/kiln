"""The lake: the jetty and a boat, sunken trees, plants, and fish. tools/make_world.py calls this.

Its meshes come from tools/make_lake_meshes.py, and the dead trees from TreeGen Studio, as the living ones do.
"""
import json
import math
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
PLANT = {"double_sided": True, "finish": "leaf", "finish_strength": 0.6}

# Dead trees: where the lower end is, where it points, how steep it lies, its size, and its mesh. One leans over the way of the
# camera, which dives below it
DEAD = (("spruce_b_near", 790.5, -53.0, -62, 7, 1.0), ("birch_a_mid", 786.0, -33.5, 62, 12, 0.95), ("spruce_a_near", 808.0, -56.5, 6, 30, 0.95), ("birch_b_near", 812.5, -30.5, 150, 16, 1.05),
        ("spruce_b_near", 829.0, -53.5, -50, 14, 0.9), ("spruce_c_near", 777.0, -46.5, 250, 9, 1.1))
# Those that still stand where they drowned, and reach out of the water
STANDING = (("spruce_b_near", 801.5, -54.0, 20, 85, 0.95), ("birch_b_near", 792.0, -25.5, 200, 80, 1.12), ("spruce_b_near", 824.5, -27.0, 75, 83, 0.88), ("spruce_b_near", 820.0, -58.0, 300, 87, 0.80), ("birch_b_near", 779.0, -60.5, 100, 78, 0.95))

# Shoals: kind, number in shaders/lake_fish.glsl, how many, middle, size of the way in X and Z, height and width of the shoal, meters per second, chaos, and lengths
PIKE_AT = 182.5  # the second of the film at which the pike crosses the way
PIKE_SEEN = (811.0, 819.5, -47.0, -39.5)  # X and Z between which nothing large may lie, because it would hide the pike
SHOALS = (("roach", 1, 190, (797.0, -5.0, -36.5), (4.2, 2.6), 1.0, 1.2, 0.55, 0.45, (0.17, 0.27)),
          ("perch", 0, 60, (806.0, -6.0, -46.2), (3.2, 2.0), 1.1, 1.4, 0.24, 0.8, (0.20, 0.36)),
          ("perch", 0, 46, (785.5, -5.2, -43.6), (2.8, 1.5), 0.7, 1.0, 0.30, 0.6, (0.18, 0.32)),
          ("roach", 1, 200, (818.5, -2.4, -36.5), (6.0, 3.6), 0.7, 1.5, 0.75, 0.25, (0.16, 0.25)),
          ("roach", 1, 520, (781.0, -3.6, -38.0), (2.2, 1.6), 0.9, 1.3, 0.30, 0.9, (0.045, 0.075)),
          ("perch", 0, 34, (823.0, -4.6, -43.6), (3.4, 2.0), 0.8, 1.0, 0.34, 0.5, (0.20, 0.33)),
          ("pike", 2, 1, (816.6, -6.75, -43.0), (1.0, 2.6), 0.0, 0.0, 0.34, 0.0, (1.02, 1.02)))


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def ground(x, z, r, noise):
    """What a lake has in place of an even bowl: soft humps, and a few ridges."""
    return (0.55 * noise(x, z, 8, 31) + 0.35 * np.abs(noise(x, z, 17, 32)) - 0.15) * (1 - smooth(0.72, 1.0, r))


class Lake:
    def __init__(self, w):
        self.w, self.rng = w, np.random.default_rng(77)
        self.always, self.near = {}, {}

    def put(self, group, name, at=(0, 0, 0), turn=None, size=None, **parts):
        place = {"position": [round(float(v), 3) for v in at]}
        if turn is not None:
            place["rotation"] = [round(float(v), 2) for v in turn]
        if size is not None:
            place["scale"] = [size] * 3
        group[name] = {"parent": "earth" if group is self.always else "lake_near", "transform": place, **parts}

    def copies(self, name, rows):
        self.w.write(f"terrain/lake_{name}.copies.json", {"copies": [[round(float(v), 3) for v in row] for row in rows]})
        return f"terrain/lake_{name}.copies.json"

    def share(self, x, z):
        return np.hypot((x - self.w.LAKE[0]) / self.w.LAKE_SIZE[0], (z - self.w.LAKE[1]) / self.w.LAKE_SIZE[1])

    def spots(self, count, low, high, apart=0.0, free=None):
        """Places between two shares of the way from the middle of the lake to its shore."""
        found = []
        while len(found) < count:
            a, r = self.rng.uniform(0, 2 * math.pi), math.sqrt(self.rng.uniform(low * low, high * high))
            x, z = self.w.LAKE[0] + self.w.LAKE_SIZE[0] * r * math.cos(a), self.w.LAKE[1] + self.w.LAKE_SIZE[1] * r * math.sin(a)
            if (free is None or free(x, z)) and (not apart or all(math.hypot(x - p[0], z - p[1]) > apart for p in found)):
                found.append((x, z))
        return found

    def off_way(self, x, z):
        return float(np.min(np.hypot(self.way[:, 0] - x, self.way[:, 1] - z)))

    def wood(self):
        w, y = self.w, self.w.LEVEL
        look = lambda name, water, **more: w.write(f"materials/{name}.material.json", {"base_color": [1, 1, 1], "roughness": 0.85, "shader": "shaders/lake_wood.glsl", "parameters": {"water": water, **more}}) or f"materials/{name}.material.json"
        self.put(self.always, "jetty", (745, y + 1.0, -40), mesh={"source": "meshes/lake_jetty.glb", "material": look("lake_wood", y)})
        self.put(self.always, "jetty_floor", (755.5, y + 0.92, -40), collider={"size": [21, 0.16, 2.4]})
        x, z = 750.6, -46.2
        self.put(self.always, "boat", (x, float(w.height(x, z)) + 0.02, z), (-7, 24, 4), mesh={"source": "meshes/lake_boat.glb", "material": look("lake_boat", -99, paint_=0.62)})

    def dead_trees(self):
        w = self.w
        for kind in ("spruce", "birch"):
            # Algae took the color of the bark long ago
            w.write(f"materials/lake_dead_{kind}.material.json", w.the_drive.photo(f"treegen_{kind}_bark", 1, (0.50, 0.50, 0.42), ends=("color", "normal", "rough")) | {"shader": "shaders/overgrown.glsl", "parameters": {"moss": 0.66}})
        for i, (mesh, x, z, turn, tilt, size) in enumerate(DEAD + STANDING):
            self.put(self.near if tilt < 60 else self.always, f"dead_{i}", (x, float(w.height(x, z)) - (0.25 if tilt < 60 else 0.1), z), (90 - tilt, turn, 0), size, mesh={"source": f"meshes/treegen_{mesh}.glb", "material": f"materials/lake_dead_{mesh.split('_')[0]}.material.json"})

    def plants(self):
        w, rng, level = self.w, self.rng, self.w.LEVEL
        look = lambda name, kind, **more: w.write(f"materials/lake_{name}.material.json", {"base_color": [1, 1, 1], "roughness": 0.6, "shader": "shaders/lake_plant.glsl", "parameters": {"kind": kind, **more}} | PLANT) or f"materials/lake_{name}.material.json"
        turned = lambda x, z, low, high, lift=-0.03: (x, float(w.height(x, z)) + lift, z, rng.uniform(0, 360), rng.uniform(low, high))
        # Pondweed stands in groups, and no higher than the water
        pond = {1: [], 2: []}
        free = lambda x, z: self.off_way(x, z) > 1.6
        for gx, gz in self.spots(80, 0.15, 0.9, 4.0) + [(781, -38.2), (790, -43.6), (800.5, -37.2), (811, -40.0), (817, -45.2), (824, -37.2), (804, -46.5), (794.5, -44.0)]:
            for _ in range(rng.integers(5, 15)):
                x, z = gx + rng.normal(0, 1.1), gz + rng.normal(0, 1.1)
                deep = level - float(w.height(x, z))
                if not free(x, z) or deep < 1.0:
                    continue
                n = 1 if deep > 2.4 else 2
                size = min(rng.uniform(0.7, 1.5), (deep - 0.25) / (2.7 if n == 1 else 1.8))
                pond[n].append(turned(x, z, size, size + 1e-6))
        material = look("pondweed", 0, sway=0.055)
        for n, rows in pond.items():
            self.put(self.near, f"pondweed_{n}", mesh={"source": f"meshes/lake_pondweed_{n}.glb", "material": material, "copies": self.copies(f"pondweed_{n}", rows), "casts_shadows": False, "max_distance": 45})
        rows = []
        for gx, gz in self.spots(190, 0.05, 0.93, 2.2) + [(x + rng.normal(0, 2.2), z + rng.normal(0, 2.2)) for x, z in np.concatenate([self.way] * 3)]:
            rows += [turned(gx + rng.normal(0, 0.7), gz + rng.normal(0, 0.7), 0.35, 1.3) for _ in range(rng.integers(5, 15))]
        self.put(self.near, "eelgrass", mesh={"source": "meshes/lake_eelgrass.glb", "material": look("eelgrass", 1, sway=0.10), "copies": self.copies("eelgrass", [r for r in rows if level - r[1] > 0.9]), "casts_shadows": False, "max_distance": 35})
        # Lilies and reeds can be seen from the land and from the air, but not where the way goes in and out
        free = lambda x, z: self.off_way(x, z) > 2.6 and not (x < 772 and abs(z + 40) < 2.4) and not (x > 838 and abs(z + 40) < 3.4)
        pads = [(762.0, -45.5), (765.5, -47.0), (760.0, -35.0), (764.0, -34.2), (767.5, -36.5), (836.0, -45.5), (838.5, -44.0), (835.5, -35.0), (833.0, -33.6), (830.5, -35.8)]
        for gx, gz in self.spots(9, 0.80, 0.93, 14.0, free):
            pads += [(gx + rng.normal(0, 2.2), gz + rng.normal(0, 2.2)) for _ in range(5)]
        pads = [p for p in pads if free(*p) and self.share(*p) < 0.955]
        material = look("lilies", 3, sway=0.0)
        for n in (1, 2):
            rows = [(x, level + 0.004, z, rng.uniform(0, 360), rng.uniform(0.85, 1.25)) for x, z in pads[n - 1::2]]
            self.put(self.always, f"lilies_{n}", mesh={"source": f"meshes/lake_lilies_{n}.glb", "material": material, "copies": self.copies(f"lilies_{n}", rows), "max_distance": 160})
        free = lambda x, z: not (x < 775 and abs(z + 42.5) < 7.5) and not (x > 825 and abs(z + 40) < 4.5)
        rows = []
        for gx, gz in self.spots(30, 0.965, 1.01, 5.0, free) + [(757.5, -52.0), (759, -28.5), (845.0, -46.0), (845.5, -33.5), (843.5, -48.5)]:
            rows += [turned(gx + rng.normal(0, 1.3), gz + rng.normal(0, 1.3), 0.75, 1.15) for _ in range(rng.integers(6, 15))]
        rows = [r for r in rows if free(r[0], r[2]) and 0.93 < self.share(r[0], r[2]) < 1.05]
        self.put(self.always, "reeds", mesh={"source": "meshes/lake_reeds.glb", "material": look("reeds", 2, sway=0.018, pace=1.5), "copies": self.copies("reeds", rows), "casts_shadows": False, "max_distance": 200})
        print(f"lake: {sum(map(len, pond.values()))} pondweeds, {len(pads)} groups of lilies, {len(rows)} of reeds")

    def stones(self):
        w, rng = self.w, self.rng
        for n in (1, 2, 3):
            rows = []
            for x, z in self.spots(95, 0.05, 1.07):
                size = 0.10 + 0.55 * rng.random() ** 3
                if self.off_way(x, z) > 1.0 + size and not (x < 768 and abs(z + 42) < 6) and not (x > 836 and abs(z + 40) < 2.5):
                    rows.append((x, float(w.height(x, z)) + 0.05 * size, z, rng.uniform(0, 360), size))
            self.put(self.always, f"lake_stones_{n}", mesh={"source": f"meshes/rock_{n}.glb", "material": "materials/stone_wet.material.json" if n == 1 else "materials/stone.material.json", "copies": self.copies(f"stones_{n}", rows), "max_distance": 90})

    def fish(self):
        """Shoals have simple fish. A shader moves them, and `reach` says how far, so for Kiln each fish is as large as its whole way. It is then
        always near and always in view, and with the fine mesh, they were 10 of the 12 million triangles of the lake."""
        w, rng = self.w, self.rng
        for i, (kind, number, count, (x, y, z), (wide_x, wide_z), high, across, speed, chaos, (small, large)) in enumerate(SHOALS):
            middle = (x, w.LEVEL + y, z)
            rows = []
            long = 2 * math.pi * 0.5 * (wide_x + wide_z) * 0.42
            for _ in range(count):
                off = rng.normal(0, 0.33, 2).clip(-1, 1)
                rows.append((x + off[0] * across, middle[1] + off[1] * high, z + (rng.uniform(0, long) if count > 1 else 0.575), 0, large - (large - small) * rng.random() ** 0.6))
            w.write(f"materials/lake_shoal_{i}.material.json", {"base_color": [1, 1, 1], "roughness": 0.35, "shader": "shaders/lake_fish.glsl", "double_sided": True, "transparency": "cutout", "reach": round(2.4 * (wide_x + wide_z) + long + 2, 1), "parameters": {
                "species": number, "middle_x": x, "middle_y": middle[1], "middle_z": z, "wide_x": wide_x, "wide_z": wide_z, "hills": 0.35 if count > 1 else 0.12, "speed": speed * (-1) ** i, "chaos": chaos, "phase": 1.7 * i if count > 1 else round((math.pi - speed * PIKE_AT / (0.5 * (wide_x + wide_z))) % (2 * math.pi), 3),
                "dart": 0.05 if count == 1 else 0.14, "wag": 3.0 if count == 1 else 8.0 if large > 0.1 else 16.0}})
            self.put(self.near, f"shoal_{i}", mesh={"source": f"meshes/lake_{kind}{'_shoal' if count > 1 else ''}.glb", "material": f"materials/lake_shoal_{i}.material.json", "copies": self.copies(f"shoal_{i}", rows), "casts_shadows": False, "max_distance": 45})

    def air(self):
        """Bubbles and dust. scripts/film.lua moves them to where the camera dives in."""
        up = (90, 0, 0)
        bubble = {"look": "image", "image": "images/bubble.png", "emitting": False, "rate": 0, "spread": 75, "gravity": -0.08, "drag": 1.6, "opacity": 0.85}
        self.put(self.near, "burst", (772, self.w.LEVEL - 1.2, -40), up, particles=bubble | {"life": 2.4, "speed": 1.5, "radius": 0.9, "size": 0.012, "end_size": 0.05})
        self.put(self.near, "burst_fine", (772, self.w.LEVEL - 1.0, -40), up, particles=bubble | {"life": 3.4, "speed": 0.9, "radius": 1.3, "size": 0.005, "end_size": 0.016, "gravity": -0.03})
        self.put(self.near, "motes", swarm={"look": "glow", "count": 0, "fill": True, "around_camera": True, "box": [13, 8, 13], "speed": 0.012, "wind": [0.02, 0.0, 0.015], "turbulence": 0.2, "turbulence_size": 1.4, "size": 0.0042, "color": [0.80, 0.95, 0.62], "brightness": 0.35})

    def rays(self):
        """Balls around the camera, see shaders/lake_rays.glsl. scripts/film.lua shows them below the water."""
        last = 0.8
        for i, far in enumerate((5.5, 17.0)):
            look = self.w.material(f"lake_rays_{i}", (1, 1, 1), 1, shader="shaders/lake_rays.glsl", transparency="fade", double_sided=True, parameters={"level": self.w.LEVEL, "from_": last, "far_": far, "strong": 0.085}, reach=18)
            self.always[f"lake_rays_{i}"] = {"parent": "camera", "transform": {"scale": [2 * far] * 3}, "mesh": {"source": "sphere", "material": look, "casts_shadows": False, "visible": False}}
            last = far

    def litter(self):
        """What lies on the ground along the way of the camera: stones, pebbles in groups, branches, and trunks."""
        w, rng = self.w, self.rng
        beside = lambda low, high: self.way[rng.integers(len(self.way))] + (lambda a, r: np.array([math.cos(a), math.sin(a)]) * r)(rng.uniform(0, 2 * math.pi), rng.uniform(low, high))

        def lie(name, count, low, high, small, large, sink, far, grow=2.0, room=0.9):
            rows = []
            while len(rows) < count:
                x, z = beside(low, high)
                size = small + (large - small) * rng.random() ** grow
                hides = size > 0.5 and PIKE_SEEN[0] < x < PIKE_SEEN[1] and PIKE_SEEN[2] < z < PIKE_SEEN[3]
                if not hides and self.share(x, z) < 0.93 and self.off_way(x, z) > room + 0.5 * size:
                    rows.append((x, float(w.height(x, z)) - sink * size, z, rng.uniform(0, 360), size))
            material = name.rstrip("0123456789").rstrip("_") if name[-2] == "_" else name
            self.put(self.near, f"bed_{name}", mesh={"source": f"meshes/scan_{name}.glb", "material": f"materials/scan_{material}.material.json", "copies": self.copies(f"bed_{name}", rows), "max_distance": far})

        for name in ("rock_moss_set_01_1", "rock_moss_set_01_4", "rock_moss_set_02_1", "rock_moss_set_02_3"):
            lie(name, 26, 1.2, 11, 0.35, 1.7, 0.10, 50)
        for n in (1, 2, 3):
            lie(f"dry_branches_medium_01_{n}", 34, 0.6, 9, 0.7, 1.8, 0.01, 30, room=0.2)
        lie("dead_tree_trunk", 5, 2.5, 9, 0.7, 1.1, 0.12, 50)
        lie("dead_tree_trunk_02", 5, 2.5, 9, 0.7, 1.1, 0.12, 50)
        lie("tree_stump_01", 4, 2.5, 8, 0.6, 1.0, 0.05, 50)
        for n in (1, 2, 3):
            rows = []
            for gx, gz in [beside(0.0, 8.0) for _ in range(60)]:
                for _ in range(rng.integers(6, 22)):
                    x, z = gx + rng.normal(0, 0.55), gz + rng.normal(0, 0.55)
                    size = 0.018 + 0.11 * rng.random() ** 4
                    rows.append((x, float(w.height(x, z)) - 0.1 * size, z, rng.uniform(0, 360), size))
            self.put(self.near, f"pebbles_{n}", mesh={"source": f"meshes/rock_{n}.glb", "material": "materials/stone.material.json", "copies": self.copies(f"pebbles_{n}", rows), "casts_shadows": False, "max_distance": 16})

    def sounds(self):
        """All are as loud as scripts/film.lua makes them."""
        for name in ("shore", "below"):
            self.put(self.near, f"sound_{name}", audio_source={"clip": f"sounds/lake_{name}.ogg", "loop": True, "volume": 0})

    def make(self, way):
        """way: X and Z of the camera below the water."""
        self.way = np.array(way)
        self.wood()
        self.dead_trees()
        self.plants()
        self.stones()
        self.fish()
        self.air()
        self.rays()
        self.litter()
        self.sounds()
        self.w.things.update(self.always)
        self.w.write("zones/lake.prefab.json", {"entities": {"lake_near": {"transform": {}}, **self.near}})
