"""The base on the moon: a hangar that is open to the south, a passage to the west, and a room with a window to the Earth.

Its meshes are in meshes/base_*.sculta, and its furniture comes from tools/space_pictures.py. The ship lands at 0, 0, 0."""
import math

import numpy as np

import surfaces

COLD, WARM = [0.82, 0.92, 1.0], [1.0, 0.80, 0.58]


def make_base(w):
    wall = lambda name, **more: w.material(f"base_{name}", (0.4, 0.4, 0.39), 0.6, base_color_texture="textures/base_metal_plate_02_diff.jpg", shader="shaders/base_wall.glsl", parameters=more)
    hangar, outside = wall("hangar_wall", wide=2.0, high=1.5, light=0.36, low=1.5), wall("outside", wide=2.4, high=1.8, light=0.40, outside=1)
    passage, room = wall("passage_wall", wide=1.69, high=1.1, light=0.40), wall("room_wall", wide=1.9, high=1.66, light=0.46)
    photo = {"base_color_texture": "textures/base_hangar_concrete_floor_diff.jpg", "normal_texture": "textures/base_hangar_concrete_floor_nor.jpg",
             "metallic_roughness_texture": "textures/base_hangar_concrete_floor_arm.jpg"}
    floor = w.material("base_floor", (1, 1, 1), 1, shader="shaders/base_floor.glsl", tiling=6, **photo)
    grate = w.material("base_grate", (0.15, 0.15, 0.15), 0.5, shader="shaders/base_grate.glsl")
    carpet = w.material("base_carpet", (0.15, 0.15, 0.15), 0.9, shader="shaders/base_grate.glsl", parameters={"soft": 1})
    glow = lambda name, color, bright: w.material(f"base_glow_{name}", (0, 0, 0), 1, emissive=[round(c * bright, 3) for c in color])
    cold, warm = glow("cold", COLD, 7), glow("warm", WARM, 3.5)

    def part(name, low, high, look):
        """A wall that is as thick as it is. What one sees from the other side is a thin plate in front of it."""
        w.box(f"base_{name}", "moon", low, high, look, True)

    def skin(name, low, high):
        w.box(f"base_{name}", "moon", low, high, outside)

    part("floor", (-12, -0.5, -16), (12, -0.02, 16), outside)
    w.add("base_floor_top", "moon", (0, 0, 0), None, (24, 1, 32), mesh={"source": "plane", "material": floor})
    part("roof", (-12, 9, -16), (12, 9.3, 16), hangar)
    part("back", (-12, 0, -16.4), (12, 9, -16), hangar)
    part("right", (12, 0, -16.4), (12.4, 9.3, 16), hangar)
    part("left_a", (-12.4, 0, -16.4), (-12, 9.3, -2.0), hangar)
    part("left_b", (-12.4, 0, 2.0), (-12, 9.3, 16), hangar)
    part("left_over", (-12.4, 3, -2.0), (-12, 9.3, 2.0), hangar)
    skin("skin_roof", (-12.5, 9.3, -16.5), (12.5, 9.38, 16.05))
    skin("skin_right", (12.4, -0.5, -16.4), (12.5, 9.3, 16.05))
    skin("skin_back", (-12.5, -0.5, -16.5), (12.5, 9.3, -16.4))
    skin("skin_left_a", (-12.5, -0.5, -16.4), (-12.4, 9.3, -2.4))
    skin("skin_left_b", (-12.5, -0.5, 2.4), (-12.4, 9.3, 16.05))
    skin("skin_left_over", (-12.5, 3.4, -2.4), (-12.4, 9.3, 2.4))

    part("way_floor", (-26, -0.3, -2), (-12, 0, 2), grate)
    part("way_roof", (-26, 3, -2.3), (-12.4, 3.3, 2.3), passage)
    part("way_a", (-26, 0, -2.3), (-12.4, 3, -2), passage)
    part("way_b", (-26, 0, 2), (-12.4, 3, 2.3), passage)
    skin("skin_way_roof", (-26, 3.3, -2.4), (-12.5, 3.4, 2.4))
    skin("skin_way_a", (-26, -0.5, -2.4), (-12.5, 3.3, -2.3))
    skin("skin_way_b", (-26, -0.5, 2.3), (-12.5, 3.3, 2.4))

    part("room_floor", (-37.2, -0.3, -7), (-26, 0, 7), carpet)
    part("room_roof", (-37.2, 5, -7.3), (-26, 5.3, 7.3), room)
    part("room_a", (-37.2, 0, -7.3), (-26, 5, -7), room)
    part("room_b", (-37.2, 0, 7), (-26, 5, 7.3), room)
    part("room_back_a", (-26.3, 0, -7), (-26, 5, -2), room)
    part("room_back_b", (-26.3, 0, 2), (-26, 5, 7), room)
    part("room_back_over", (-26.3, 3, -2), (-26, 5, 2), room)
    w.add("base_sill", "moon", (-37, 0.43, 0), None, None, collider={"size": [0.4, 0.86, 14]})
    skin("skin_room_roof", (-37.3, 5.3, -7.4), (-25.9, 5.4, 7.4))
    skin("skin_room_a", (-37.3, -0.5, -7.4), (-25.9, 5.3, -7.3))
    skin("skin_room_b", (-37.3, -0.5, 7.3), (-25.9, 5.3, 7.4))
    skin("skin_room_back_a", (-26, -0.5, -7.3), (-25.9, 5.3, -2.4))
    skin("skin_room_back_b", (-26, -0.5, 2.4), (-25.9, 5.3, 7.3))
    skin("skin_room_back_over", (-26, 3.4, -2.4), (-25.9, 5.3, 2.4))

    for name in ("hangar", "signs", "way", "room", "outside"):
        surfaces.dress(w, f"base_{name}", "moon", boards=("wood",))
    w.add("base_beacons", "moon", mesh={"source": "meshes/base_beacons.glb", "material": glow("beacon", [0.35, 0.75, 1.0], 9), "casts_shadows": False})
    w.write("materials/base_field.material.json", {"base_color": [0, 0, 0], "transparency": "fade", "double_sided": True, "shader": "shaders/base_field.glsl"})
    w.add("base_field", "moon", (0, 4.5, 15.9), [90, 0, 0], (24, 1, 9), mesh={"source": "plane", "material": "materials/base_field.material.json", "casts_shadows": False})

    # Lamps. Those of the hangar hang between its frames
    strip = lambda name, at, size, look: w.add(f"base_strip_{name}", "moon", at, None, size, mesh={"source": "cube", "material": look, "casts_shadows": False})

    def lamp(name, at, size, strong, color, look, reach):
        x, y, z = at
        w.add(f"base_lamp_{name}", "moon", at, [-90, 0, 0], light={"type": "area", "width": size[0], "height": size[1], "intensity": strong, "range": reach, "color": color})
        if look:
            strip(name, (x, y + 0.04, z), (size[0], 0.05, size[1]), look)

    # One large light for all tubes: every light with shadows in this hall costs over half a millisecond
    lamp("hangar", (0, 8.3, 0), (14.4, 18.5), 1800, COLD, None, 24)
    for i, z in enumerate((-9, 0, 9)):
        for side in (-1, 1):
            strip(f"hangar_{i}_{'left' if side < 0 else 'right'}", (side * 5.5, 8.34, z), (3.4, 0.05, 0.5), cold)
    # A light costs time in all places that it reaches, also behind walls
    for i, x in enumerate((-14.3, -19.3, -24.3)):
        lamp(f"way_{i}", (x, 2.84, 0), (1.3, 0.3), 46, COLD, cold, 5.5)
    for i, z in enumerate((-3.9, 3.9)):
        lamp(f"room_{i}", (-31.2, 4.6, z), (1.5, 1.5), 75, WARM, warm, 8.5)
    # On the number on the back wall, and on the crates below it
    for side in (-1, 1):
        w.add(f"base_wash_{side}", "moon", (side * 4.5, 8.2, -11.3), [-32, side * 12, 0], light={"type": "spot", "color": WARM, "intensity": 260, "range": 16, "inner_angle": 20, "outer_angle": 52, "radius": 0.2})
    for name, at, size in (("couch_a", (-31.4, 0.06, -5.56), (4.4, 0.02, 0.02)), ("couch_b", (-31.4, 0.06, 5.56), (4.4, 0.02, 0.02))):
        strip(name, at, size, warm)

    # What people left here. Each has a place, a turn, and a size
    thing = lambda name, number, at, turn=0, size=1.0: w.add(f"base_{name}_{number}", "moon", at, [0, turn, 0], [size] * 3, mesh={"source": f"meshes/base_{name}.glb"})
    dice = np.random.default_rng(4)
    for i, (x, z, turn) in enumerate(((-9.9, -12.9, 88), (-9.8, -10.6, 95), (9.9, -5.2, -90), (9.8, 6.0, -84), (-9.9, 11.7, 92))):
        thing("industrial_storage_cart", i, (x, 0, z), turn)
    for i, (x, z, turn) in enumerate(((-8.1, -12.2, 20), (8.3, -7.4, 200), (-9.9, 5.1, 84))):
        thing("tool_cart", i, (x, 0, z), turn)
    for i, (x, z, turn) in enumerate(((9.6, -9.3, -90), (-9.8, 8.0, 90))):
        thing("portable_generator", i, (x, 0, z), turn, 1.5)
    number = 0
    for x, z, rows, high in ((9.9, -12.6, 3, 3), (9.9, 1.0, 3, 2), (-9.9, -7.0, 2, 2)):
        for i in range(rows):
            for j in range(high - (i == rows - 1)):
                thing("plastic_crate_03", number, (x + dice.uniform(-0.04, 0.04), 0.66 * j, z + 1.25 * i), 90 + dice.uniform(-4, 4), 2.45)
                number += 1
    thing("coffeecart_01", 0, (-27.3, 0, 4.5), -90)
    thing("chess_set", 0, (-31.2, 0.545, 3.9), 24)
    # Trees that grow in the base: two in each box at the window, and the others in pots. One file has all four kinds of them in a row
    trees = {kind: surfaces.take("base_pachira_aquatica_01", f"base_tree_{kind}", [f"pachira_aquatica_01_{part}_{kind}" for part in ("bark", "leaves")]) for kind in "abcd"}
    pot = surfaces.take("base_potted_plant_02", "base_pot", ["potted_plant_02_pot", "potted_plant_02_dirt"])
    for i, (kind, x, z, turn, size, wide) in enumerate((("d", -35.45, -6.5, 140, 0.95, 0), ("b", -34.75, -6.6, 120, 1.0, 0), ("c", -35.4, 6.5, 200, 1.05, 0), ("a", -34.75, 6.6, 290, 0.9, 0),
                                                         ("c", -26.9, -6.1, 200, 1.0, 1.0), ("a", -28.3, -6.35, 80, 1.1, 1.0), ("a", -26.75, -3.05, 250, 1.0, 1.0), ("b", -26.75, 3.05, 20, 1.3, 0.9))):
        w.add(f"base_tree_{i}", "moon", (x, 0.325 * wide if wide else 0.37, z), [0, turn, 0], [size] * 3)
        for part, look in trees[kind].items():
            w.add(f"base_tree_{i}_{part}", f"base_tree_{i}", mesh={"source": f"meshes/base_tree_{kind}__{part}.glb", "material": look})
        if wide:
            w.add(f"base_pot_{i}", "moon", (x, 0, z), [0, turn * 2, 0], [wide] * 3, mesh={"source": "meshes/base_pot__pot.glb", "material": pot["pot"]})
    thing("potted_plant_02", 0, (-28.0, 0.10, 6.3), 0, 1.0)

    # Bounced light. Every room has its own, and none reaches through a wall. They come and go with the camera: Kiln only uses the first
    # 4 boxes of a scene (#66), and the house on the Earth needs 3 of them
    bounce = {"base_bounce": {"transform": {}}}
    for name, at, size, spacing in (("hangar", (0, 4.45, 0), (22.6, 8.2, 31), 2.0), ("way", (-19.2, 1.5, 0), (13, 2.5, 3.4), 0.9), ("room", (-31.6, 2.45, 0), (10.3, 4.5, 13.3), 1.1)):
        bounce[f"base_probes_{name}"] = {"parent": "base_bounce", "transform": {"position": list(at)}, "light_probes": {"size": list(size), "spacing": spacing}}
    w.write("zones/base_bounce.prefab.json", {"entities": bounce})

    # It looks at the Earth, and somebody will look through it
    x, y = TELESCOPE
    w.add("base_telescope", "moon", (x, 0, 0), [0, 90, 0])
    w.add("base_telescope_tube", "base_telescope", (0, 1.62, 0), [math.degrees(math.atan2(*TO_EARTH[::-1])), 0, 0])
    for name, parent in (("telescope_stand", "base_telescope"), ("telescope_tube", "base_telescope_tube")):
        for kind in surfaces.split(w.HERE / "meshes" / f"{name}.glb", ("wood",)):
            w.add(f"base_{name}_{kind}", parent, mesh={"source": f"meshes/{name}__{kind}.glb", "material": f"materials/scope_{kind}.material.json"})
    w.add("base_telescope_eye", "base_telescope_tube", EYEPIECE, [90, 0, 0], [0.068] * 3, mesh={"source": "plane", "material": w.material("eyepiece_earth", (1, 1, 1), 1, base_color_texture="textures/earth_globe.jpg", shader="shaders/eyepiece.glsl", transparency="cutout"), "casts_shadows": False})
    make_aliens(w)


def make_ground(w, ground, wide):
    """Stones and tracks on the dust around the base. ground: heights of the land, which is this wide"""
    dice = np.random.default_rng(12)
    step = wide / (len(ground) - 1)

    def height(x, z):
        u, v = (x + wide / 2) / step, (z + wide / 2) / step
        i, j = int(u), int(v)
        return float((ground[j, i] * (1 - u + i) + ground[j, i + 1] * (u - i)) * (1 - v + j) + (ground[j + 1, i] * (1 - u + i) + ground[j + 1, i + 1] * (u - i)) * (v - j))

    rows = {1: [], 2: [], 3: [], 4: [], 6: []}
    wide_of = {1: 2.1, 2: 2.4, 3: 1.1, 4: 1.7, 6: 0.95}  # meters that each has, see tools/scans.py
    # In front of the window in the west, in front of the hangar in the south, and far around. Most are small, and lie in groups
    for count, x0, x1, z0, z1, least in ((420, -75, -40, -24, 24, 0.05), (380, -140, -75, -70, 70, 0.14), (420, -45, 45, 20, 90, 0.07), (500, -260, 200, 60, 420, 0.28), (260, -420, -140, -260, 200, 0.5)):
        groups = np.stack([dice.uniform(x0, x1, count // 14), dice.uniform(z0, z1, count // 14)], 1)
        for _ in range(count):
            if dice.random() < 0.6:
                x, z = groups[dice.integers(len(groups))] + dice.normal(0, 0.05 * (x1 - x0), 2)
            else:
                x, z = dice.uniform(x0, x1), dice.uniform(z0, z1)
            size = min(least * (1 - dice.random()) ** -0.62, 30 * least, 3.2)
            # Not where the ship comes in, where they danced, nor in the walls of the base
            if (abs(x) < 9 + size and z > 0) or (-53 < x < -40 and -4 < z < 11 and size > 0.12) or (x > -40 and z < 18) or (-50 < x < -37 and abs(z) < 1.5 and size > 0.3):
                continue
            kind = 1 if size < 0.35 and dice.random() < 0.7 else int(dice.choice([2, 2, 3, 4, 6]))
            scale = size / wide_of[kind]
            rows[kind].append([x, height(x, z) - 0.10 * size, z, dice.uniform(0, 360), scale])
    # Small ones where they dance, which one sees in the telescope
    for x, z in dice.uniform((-53, -2), (-41, 12), (150, 2)):
        size = min(0.035 * (1 - dice.random()) ** -0.5, 0.20)
        if size < 0.07 or min(math.hypot(x + 48, z - at) for at in (3, 6, 9)) > 1.3:
            rows[int(dice.choice([1, 2, 3, 4]))].append([x, height(x, z) - 0.12 * size, z, dice.uniform(0, 360), size / 1.8])
    for kind, places in rows.items():
        (w.HERE / "terrain" / f"moon_rocks_{kind}.copies.json").write_text('{"copies": [' + ",\n".join("[" + ", ".join(f"{v:.3f}" for v in p) + "]" for p in places) + "]}\n")
        w.add(f"moon_rocks_{kind}", "moon", mesh={"source": f"meshes/scan_moon_rock_0{kind}.glb", "material": f"materials/scan_moon_rock_0{kind}.material.json", "copies": f"terrain/moon_rocks_{kind}.copies.json"})

    # Tracks of a rover from the hangar to somewhere, and past the window, and steps of people
    for kind in ("track", "steps"):
        w.material(f"moon_{kind}", (0.100, 0.098, 0.094), 1, base_color_texture=f"textures/moon_{kind}_color.png", normal_texture=f"textures/moon_{kind}_normal.jpg", transparency="fade")
    number = 0

    def trail(kind, points, size, every):
        nonlocal number
        line = np.array(points, float)
        for _ in range(4):  # round corners
            a, b = line[:-1], line[1:]
            line = np.concatenate([line[:1], np.stack([a * 0.75 + b * 0.25, a * 0.25 + b * 0.75], 1).reshape(-1, 2), line[-1:]])
        along = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(line, axis=0).T))])
        for s in np.arange(every / 2, along[-1], every):
            (x, z), (x1, z1) = ([np.interp(s + d, along, line[:, k]) for k in (0, 1)] for d in (-0.3, 0.3))
            at = (x + x1) / 2, (z + z1) / 2
            w.add(f"moon_{kind}_{number}", "moon", (at[0], height(*at), at[1]), [-90, math.degrees(math.atan2(x1 - x, z1 - z)), 0], decal={"material": f"materials/moon_{kind}.material.json", "size": [*size, 0.8]})
            number += 1

    trail("track", [(5, 17), (5.5, 32), (-4, 52), (-30, 74), (-40, 110)], (2.3, 4.6), 4.3)
    trail("track", [(-48, -34), (-56, -14), (-58.5, 4), (-54, 20), (-60, 44)], (2.3, 4.6), 4.3)
    trail("steps", [(-38.6, -9), (-41, -4), (-43, 2), (-45, 6)], (1.3, 2.6), 2.4)
    trail("steps", [(-43, 2), (-49, 1), (-56, -3)], (1.3, 2.6), 2.4)
    # And where they danced
    trail("steps", [(-45.5, 9.5), (-48.6, 8.6), (-48.3, 5.5), (-48.8, 2.5), (-46, 1.5)], (1.1, 2.2), 1.5)
    trail("steps", [(-50.5, 7.5), (-47.2, 6.6), (-46.8, 3.6), (-50, 3.2)], (1.1, 2.2), 1.7)


TELESCOPE, TO_EARTH = (-35.75, 1.62), (0.9, 0.40)  # X and height where it turns, and how far west and up the Earth is

EYEPIECE = (0, 0, 0.640)  # from there, along the tube. The glass has a radius of 34 mm


def bodies(root, children):
    """Three of them, with the parts that scripts/aliens.lua moves. Each part is an entity of skin, and what it wears hangs on that."""
    def part(name, parent, mesh):
        look = {"material": "materials/alien_skin.material.json", "parameters": {"who": int(name.split("_")[1])}}
        children[name] = {"parent": parent, "transform": {"position": [0, 1, 0]}, "mesh": {"source": f"meshes/alien_{mesh}__skin.glb"} | look}
        for kind in surfaces.split(surfaces.HERE / "meshes" / f"alien_{mesh}.glb"):
            if kind != "skin":
                children[f"{name}_{kind}"] = {"parent": name, "mesh": {"source": f"meshes/alien_{mesh}__{kind}.glb", "material": f"materials/alien_{kind}.material.json"}}
    for i in range(1, 4):
        me = f"alien_{i}"
        children[me] = {"parent": root, "transform": {"position": [-48.0 if root == "aliens" else 0.0, -0.15, 3.0 * i]}}
        for name in ("pelvis", "chest", "head"):
            part(f"{me}_{name}", me, name)
        for name in ("thigh", "shin", "foot", "arm", "forearm", "hand"):
            for side in ("left", "right"):
                part(f"{me}_{name}_{side}", me, name)
    return children


def make_aliens(w):
    """What they use stands outside of the window all the time. They are only there while somebody looks at them from the Earth."""
    ground = -0.15
    w.material("alien_skin", (1, 1, 1), 1, finish="skin", finish_strength=0.8, spread=0.012, shader="shaders/alien_skin.glsl")
    w.material("alien_eye", (0.003, 0.003, 0.005), 0.10, finish="clear_coat", finish_roughness=0.02)
    w.material("alien_nail", (0.07, 0.075, 0.06), 0.30)
    w.material("alien_glow", (0.1, 0.9, 1.0), 0.5, emissive=[0.4, 4.0, 5.0])
    w.write("materials/alien_belt.material.json", surfaces.skin("leather", (0.060, 0.045, 0.034), 0.30))
    w.write("materials/alien_dark.material.json", surfaces.skin("grain", (0.10, 0.10, 0.11), 0.10))
    w.add("alien_probe", "moon", (-44.6, ground, 4.0), [0, 70, 0])
    surfaces.dress(w, "alien_probe", "alien_probe")
    w.add("alien_glow", "alien_probe", (0, 1.80, 0), light={"type": "point", "color": [0.15, 0.85, 1.0], "intensity": 9, "range": 7, "shadows": False})
    w.add("alien_tripod", "moon", (-45.3, ground, 6.0), [0, 20, 0])
    surfaces.dress(w, "alien_tripod", "alien_tripod")
    # It still films the place where they danced. During the dance, one of them has it
    w.add("alien_left_recorder", "moon", (-45.3, ground + 1.293, 6.0), [-4, 77, 0])
    surfaces.dress(w, "alien_recorder", "alien_left_recorder", "alien_left_recorder")
    all_ = bodies("aliens", {"aliens": {"transform": {}, "script": {"source": "scripts/aliens.lua"}}})
    all_["alien_recorder"] = {"parent": "alien_1", "transform": {"position": [0, 1.3, -0.4]}}
    for kind in surfaces.split(surfaces.HERE / "meshes" / "alien_recorder.glb"):
        all_[f"alien_recorder_{kind}"] = {"parent": "alien_recorder", "mesh": {"source": f"meshes/alien_recorder__{kind}.glb", "material": f"materials/alien_recorder_{kind}.material.json"}}
    w.write("zones/aliens.prefab.json", {"entities": all_})


def make_visitors(w, place):
    """The same three in the woods, at the end. They walk along shared.walkers, and the first and the last one have a lamp."""
    all_ = bodies("visitors", {"visitors": {"transform": {"position": place}, "script": {"source": "scripts/aliens.lua"}}})
    glow = w.material("alien_lamp", (0.1, 0.9, 1.0), 0.5, emissive=[0.4, 4.0, 5.0])
    for i in (1, 3):
        all_[f"lamp_{i}"] = {"parent": f"alien_{i}", "transform": {"position": [0.25, 2.0, -0.45], "scale": [0.11, 0.11, 0.11]}, "mesh": {"source": "sphere", "material": glow, "casts_shadows": False},
                             "light": {"type": "point", "color": [0.50, 0.92, 1.0], "intensity": 2.0, "range": 6, "shadows": False}}
    w.write("zones/visitors.prefab.json", {"entities": all_})
