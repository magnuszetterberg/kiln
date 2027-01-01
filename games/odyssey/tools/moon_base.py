"""The base on the moon: a hangar that is open to the south, a passage to the west, and a room with a window to the Earth.

Its meshes are in meshes/base_*.sculta, and its furniture comes from tools/space_pictures.py. The ship lands at 0, 0, 0."""
import math

import numpy as np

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
    skin("skin_right", (12.4, -0.5, -16.5), (12.5, 9.3, 16.05))
    skin("skin_back", (-12.5, -0.5, -16.5), (12.5, 9.3, -16.4))
    skin("skin_left_a", (-12.5, -0.5, -16.5), (-12.4, 9.3, -2.4))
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
    skin("skin_room_back_a", (-26, -0.5, -7.4), (-25.9, 5.3, -2.4))
    skin("skin_room_back_b", (-26, -0.5, 2.4), (-25.9, 5.3, 7.4))
    skin("skin_room_back_over", (-26, 3.4, -2.4), (-25.9, 5.3, 2.4))

    for name in ("hangar", "signs", "way", "room", "outside"):
        w.add(f"base_{name}", "moon", mesh={"source": f"meshes/base_{name}.glb"})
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

    # One long light for the two tubes of a row: every light with shadows in this hall costs over half a millisecond
    for i, z in enumerate((-9, 0, 9)):
        lamp(f"hangar_{i}", (0, 8.3, z), (14.4, 0.5), 600, COLD, None, 21)
        for side in (-1, 1):
            strip(f"hangar_{i}_{'left' if side < 0 else 'right'}", (side * 5.5, 8.34, z), (3.4, 0.05, 0.5), cold)
    for i, x in enumerate((-14.3, -19.3, -24.3)):
        lamp(f"way_{i}", (x, 2.84, 0), (1.3, 0.3), 46, COLD, cold, 8)
    for i, z in enumerate((-3.9, 3.9)):
        lamp(f"room_{i}", (-31.2, 4.6, z), (1.5, 1.5), 75, WARM, warm, 11)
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
    for i, (x, y, z, turn, size) in enumerate(((-35.2, 0.38, -6.62, 30, 1.0), (-35.2, 0.38, 6.62, 200, 1.1), (-27.1, 0.0, -6.2, 80, 1.25))):
        thing("pachira_aquatica_01", i, (x, y, z), turn, size)
    thing("potted_plant_02", 0, (-28.0, 0.10, 6.3), 0, 1.0)

    # Bounced light. Every room has its own, and none reaches through a wall
    for name, at, size, spacing in (("hangar", (0, 4.45, 0), (22.6, 8.2, 31), 2.0), ("way", (-19.2, 1.5, 0), (13, 2.5, 3.4), 0.9), ("room", (-31.6, 2.45, 0), (10.3, 4.5, 13.3), 1.1)):
        w.add(f"base_probes_{name}", "moon", at, light_probes={"size": list(size), "spacing": spacing})

    # It looks at the Earth, and somebody will look through it
    x, y = TELESCOPE
    w.add("base_telescope", "moon", (x, 0, 0), [0, 90, 0], mesh={"source": "meshes/telescope_stand.glb"})
    w.add("base_telescope_tube", "base_telescope", (0, 1.62, 0), [math.degrees(math.atan2(*TO_EARTH[::-1])), 0, 0], mesh={"source": "meshes/telescope_tube.glb"})
    w.add("base_telescope_eye", "base_telescope_tube", EYEPIECE, [90, 0, 0], [0.068] * 3, mesh={"source": "plane", "material": w.material("eyepiece_earth", (1, 1, 1), 1, base_color_texture="textures/earth_globe.jpg", shader="shaders/eyepiece.glsl"), "casts_shadows": False})
    make_aliens(w)


TELESCOPE, TO_EARTH = (-35.75, 1.62), (0.9, 0.40)  # X and height where it turns, and how far west and up the Earth is

EYEPIECE = (0, 0, 0.640)  # from there, along the tube. The glass has a radius of 34 mm


def make_aliens(w):
    """Three of them outside of the window. They are only there while somebody looks at them from the Earth. scripts/aliens.lua moves them."""
    ground = -0.15
    all_ = {"aliens": {"transform": {}, "script": {"source": "scripts/aliens.lua"}},
            "alien_probe": {"parent": "aliens", "transform": {"position": [-44.6, ground, 4.0], "rotation": [0, 70, 0]}, "mesh": {"source": "meshes/alien_probe.glb"}},
            "alien_glow": {"parent": "alien_probe", "transform": {"position": [0, 1.80, 0]}, "light": {"type": "point", "color": [0.15, 0.85, 1.0], "intensity": 9, "range": 7, "shadows": False}}}
    part = lambda name, parent, at, mesh: all_.update({name: {"parent": parent, "transform": {"position": at}, "mesh": {"source": f"meshes/alien_{mesh}.glb"}}})
    for i in range(1, 4):
        me = f"alien_{i}"
        all_[me] = {"parent": "aliens", "transform": {"position": [-48.0, ground, 3.0 * i]}}
        for name in ("pelvis", "chest", "head"):
            part(f"{me}_{name}", me, [0, 1, 0], name)
        for name in ("thigh", "shin", "foot", "arm", "forearm", "hand"):
            for side in ("left", "right"):
                part(f"{me}_{name}_{side}", me, [0, 1, 0], name)
    part("alien_recorder", "alien_1", [0, 1.3, -0.4], "recorder")
    w.write("zones/aliens.prefab.json", {"entities": all_})
