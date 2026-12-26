"""Writes the Sculta scripts of the houses and of the things in the street. usage: make_city.py <project>

A house is 8 m wide and starts at X 0. Its front is at Y 0 and looks toward -Y, which is toward the camera. The brick
behind it is a cube in the scene, with a texture.
"""
import pathlib
import random
import sys

meshes = pathlib.Path(sys.argv[1]) / "meshes"
PINK, CYAN, YELLOW, GREEN, RED, BLUE, ORANGE = ((1, 0.08, 0.45), (0.05, 0.75, 1), (1, 0.68, 0.08), (0.12, 1, 0.3), (1, 0.05, 0.04),
                                                 (0.12, 0.22, 1), (1, 0.32, 0.04))
WARM, COOL = (1, 0.62, 0.28), (0.5, 0.75, 1)


def color(value, scale=1.0):
    return "(" + ", ".join(f"{v * scale:.3f}" for v in value) + ")"


def glow(name, value, strength):
    return f'mat("{name}", color={color(value, 0.6)}, emissive={color(value)}, emissive_strength={strength}, roughness=0.4)'


def write(name, doc, parts):
    text = f"# {doc}\n# Made by tools/make_city.py. Change it there.\nunits(\"m\")\n"
    (meshes / f"{name}.sculta").write_text(text + "\n".join(parts) + "\n")


def sign(name, value, x, z, height, tint, strength=9, y=-0.32, board=None):
    """Glowing letters, with a dark board behind them."""
    width = len(value) * height * 0.80
    parts = [f'{name} = text3d("{value}", height={height}, depth=0.06) | rot(90, 0, 0) | align(x, center, {x}) | align(z, center, {z}) | align(y, center, {y}) | ' + glow(name, tint, strength)]
    if board is not False:
        parts.append(f'{name}_board = box({width + 0.5:.2f}, 0.16, {height + 0.4:.2f}, at=({x}, {y + 0.14:.2f}, {z})) | mat("board", color=(0.015, 0.015, 0.02), roughness=0.5)')
        w, h = width / 2 + 0.17, height / 2 + 0.13
        parts.append(f'{name}_tube = union([box({2 * w:.2f}, 0.04, 0.04, at=({x}, {y}, {z} + {h:.2f} * s)) for s in [-1, 1]] + [box(0.04, 0.04, {2 * h:.2f}, at=({x} + {w:.2f} * s, {y}, {z})) for s in [-1, 1]]) | ' + glow(name + "_tube", tint, strength * 0.7))
    return parts


def upstairs(chance, storeys, trim, first=4.6, columns=(1.4, 4.0, 6.6), escape=False):
    """Rows of windows, some of them with light."""
    lit, cool, dark, frames, sills, blinds = [], [], [], [], [], []
    for row in range(storeys):
        z = first + row * 3.0
        for x in columns:
            kind = chance.random()
            target = lit if kind < 0.30 else cool if kind < 0.40 else dark
            target.append(f"({x}, -0.03, {z})")
            frames += [f"box(1.42, 0.12, 0.10, at=({x}, -0.06, {z + 0.85}))", f"box(0.08, 0.10, 1.7, at=({x - 0.67:.2f}, -0.05, {z}))",
                       f"box(0.08, 0.10, 1.7, at=({x + 0.67:.2f}, -0.05, {z}))", f"box(1.3, 0.08, 0.05, at=({x}, -0.05, {z + 0.1}))"]
            sills.append(f"box(1.6, 0.26, 0.11, at=({x}, -0.11, {z - 0.88}))")
            if kind < 0.4 and chance.random() < 0.7:
                drop = chance.uniform(0.3, 1.1)
                blinds.append(f"box(1.24, 0.03, {drop:.2f}, at=({x}, -0.055, {z + 0.8 - drop / 2:.2f}))")
    parts = [f'frames = union([{", ".join(frames)}]) | mat("trim", color={color(trim)}, roughness=0.7)',
             f'sills = union([{", ".join(sills)}]) | mat("stone", color=(0.22, 0.21, 0.20), roughness=0.85)']
    for name, places, material in (("lit", lit, glow("lit", WARM, 1.7)), ("cool", cool, glow("cool", COOL, 1.3)),
                                   ("dark", dark, 'mat("pane", color=(0.012, 0.016, 0.028), roughness=0.08)')):
        if places:
            parts.append(f'{name} = box(1.28, 0.05, 1.66, at=[{", ".join(places)}]) | {material}')
    if blinds:
        parts.append(f'blinds = union([{", ".join(blinds)}]) | mat("blind", color=(0.35, 0.26, 0.15), roughness=0.9)')
    top = first + storeys * 3.0 - 1.1
    parts.append(f'cornice = union([box(8.0, 0.5, 0.22, at=(4, -0.2, {top:.2f})), box(8.0, 0.34, 0.24, at=(4, -0.12, {top - 0.22:.2f}))] + [box(0.18, 0.4, 0.28, at=(0.4 + i * 0.8, -0.15, {top - 0.45:.2f})) for i in range(10)]) | mat("trim", color={color(trim)}, roughness=0.7)')
    if escape:
        steel = 'mat("steel", color=(0.035, 0.035, 0.04), roughness=0.6, metallic=0.3)'
        for row in range(storeys):
            z = first - 1.0 + row * 3.0
            parts.append(f'landing_{row} = union([box(3.4, 1.0, 0.05, at=(2.7, -0.55, {z}))] + [box(3.4, 0.03, 0.03, at=(2.7, -1.04, {z} + h)) for h in [0.5, 1.0]] + [box(0.03, 0.03, 1.0, at=(1.02 + i * 0.42, -1.04, {z + 0.5})) for i in range(9)]) | {steel}')
            if row:
                parts.append(f'ladder_{row} = union([tube([(1.5, -0.5 - 0.35 * k, {z - 3.0}), (3.9, -0.5 - 0.35 * k, {z})], r=0.03, segs=6) for k in [0, 1]] + [box(0.24, 0.36, 0.03, at=(1.7 + i * 0.27, -0.68, {z - 2.75} + i * 0.337)) for i in range(9)]) | {steel}')
    return parts


def awning(x0, x1, z, a, b):
    count = int((x1 - x0) / 0.5)
    rows = {0: [], 1: []}
    for i in range(count):
        rows[i % 2].append(f"extrude2d([(-1.25, {z - 0.5}), (-1.25, {z - 0.72}), (-1.22, {z - 0.72}), (-1.22, {z - 0.52}), (0, {z}), (0, {z + 0.03})], {x0 + i * 0.5}, {x0 + i * 0.5 + 0.5}, plane=\"yz\")")
    return [f'awning_{k} = union([{", ".join(rows[k])}]) | mat("cloth_{k}", color={color(c)}, roughness=0.9)' for k, c in ((0, a), (1, b))]


def shopfront(tint, strength, door=6.6, frame=(0.05, 0.05, 0.055), shapes=()):
    parts = [f'glass = box(4.6, 0.05, 2.1, at=(2.9, -0.04, 1.75)) | {glow("shop", tint, strength)}',
             f'pillars = union([box(0.25, 0.2, 3.3, at=(x, -0.1, 1.65)) for x in [0.35, 5.45, 7.6]] + [box(8.0, 0.24, 0.45, at=(4, -0.12, 3.35)), box(5.2, 0.26, 0.62, at=(2.9, -0.13, 0.37))] + [box(0.06, 0.12, 2.1, at=(x, -0.08, 1.75)) for x in [2.05, 3.75]]) | mat("frame", color={color(frame)}, roughness=0.5)',
             f'door = box(1.15, 0.08, 2.35, at=({door}, -0.05, 1.2)) | mat("door", color=(0.06, 0.035, 0.025), roughness=0.5)',
             f'door_glass = box(0.8, 0.10, 1.3, at=({door}, -0.05, 1.55)) | {glow("door_glass", tint, strength * 0.6)}']
    if shapes:  # dark shapes of what stands behind the window
        parts.append(f'inside = union([{", ".join(shapes)}]) | mat("inside", color=(0.02, 0.015, 0.02), roughness=0.9)')
    return parts


chance = random.Random(8)
cabinets = [f"box(0.62, 0.02, 1.35, at=({x}, -0.075, 1.4))" for x in (1.0, 1.75, 2.9, 4.4)] + ["box(0.3, 0.02, 0.6, at=(3.6, -0.075, 1.0))"]
write("shop_arcade", "An arcade with a big neon sign.", shopfront(PINK, 1.6, shapes=cabinets) + upstairs(chance, 3, (0.10, 0.10, 0.12)) +
      sign("arcade", "ARCADE", 3.6, 3.95, 0.72, PINK, y=-0.42) + [
          f'joystick = union([tube([(7.4, -0.5, 4.6), (7.4, -0.5, 5.6)], r=0.05), sphere(0.24, at=(7.4, -0.5, 5.8)), box(0.9, 0.2, 0.3, at=(7.4, -0.5, 4.5))]) | {glow("stick", CYAN, 5)}'])
bowls = [f"box(0.5, 0.02, 0.3, at=({x}, -0.075, 0.95))" for x in (1.2, 2.0, 2.8, 3.6, 4.4)] + [f"box(0.16, 0.02, 0.5, at=({x}, -0.075, 2.45))" for x in (1.4, 2.4, 3.4, 4.4)]
write("shop_noodles", "A noodle bar with an awning.", shopfront(WARM, 2.2, shapes=bowls) + awning(0.4, 5.4, 3.1, (0.5, 0.03, 0.02), (0.6, 0.55, 0.45)) +
      upstairs(chance, 3, (0.16, 0.10, 0.07), escape=True) + sign("noodles", "NOODLES", 6.2, 4.05, 0.42, YELLOW, y=-0.40) + [
          f'lanterns = union([sphere(0.2, segs=14, at=(x, -1.0, 2.05)) | scale(1, 1, 1) for x in [0.8, 2.2, 3.6, 5.0]]) | {glow("lantern", RED, 5)}'])
write("shop_pawn", "A closed pawn shop with a rolling shutter.", [
    'shutter = union([box(4.8, 0.07, 0.13, at=(2.9, -0.05, 0.25 + i * 0.16)) for i in range(17)]) | mat("shutter", color=(0.13, 0.14, 0.15), roughness=0.5, metallic=0.4)',
    'pillars = union([box(0.25, 0.2, 3.3, at=(x, -0.1, 1.65)) for x in [0.35, 5.45, 7.6]] + [box(8.0, 0.24, 0.45, at=(4, -0.12, 3.35))]) | mat("frame", color=(0.08, 0.07, 0.05), roughness=0.5)',
    'door = box(1.15, 0.08, 2.35, at=(6.6, -0.05, 1.2)) | mat("door", color=(0.10, 0.03, 0.02), roughness=0.5)',
    f'tag = text3d("VIPERS", height=0.75, depth=0.02) | rot(90, 0, 0) | rot(0, 7, 0) | align(x, center, 2.9) | align(z, center, 1.55) | align(y, center, -0.10) | mat("spray", color=(0.05, 0.42, 0.08), roughness=0.9)'] +
    upstairs(chance, 2, (0.12, 0.11, 0.09)) + sign("pawn", "PAWN", 3.0, 3.98, 0.55, GREEN, y=-0.42))
stripes = [f"box(0.12, 0.02, 2.1, at=({0.9 + i * 0.5}, -0.075, 1.75))" for i in range(9)]
write("shop_hotel", "A cheap hotel with a tall sign.", shopfront(COOL, 1.0, shapes=stripes) + upstairs(chance, 4, (0.13, 0.12, 0.14), escape=True) + [
    'mast = box(0.16, 0.9, 5.6, at=(7.3, -0.55, 7.0)) | mat("board", color=(0.02, 0.015, 0.03), roughness=0.5)'] + [
    f'hotel_{i} = text3d("{letter}", height=0.72, depth=0.30) | rot(90, 0, 0) | align(x, center, 7.3) | align(z, center, {9.1 - i * 1.02:.2f}) | align(y, center, -0.95) | {glow("hotel", CYAN, 8)}'
    for i, letter in enumerate("HOTEL")] + sign("rooms", "ROOMS", 3.0, 3.96, 0.42, BLUE, 12, y=-0.40))
write("shop_gym", "A boxing gym.", shopfront(WARM, 1.2, shapes=[f"box(0.34, 0.02, 0.95, at=({x}, -0.075, 1.85))" for x in (1.3, 2.9, 4.5)] + [f"box(0.03, 0.02, 0.5, at=({x}, -0.075, 2.55))" for x in (1.3, 2.9, 4.5)]) +
      upstairs(chance, 3, (0.15, 0.08, 0.06)) + sign("gym", "IRON GYM", 3.4, 3.96, 0.55, ORANGE, y=-0.42))
write("warehouse", "A warehouse with a rolling gate.", [
    'gate = union([box(4.8, 0.08, 0.17, at=(4, -0.05, 0.25 + i * 0.2)) for i in range(20)]) | mat("gate", color=(0.10, 0.13, 0.16), roughness=0.5, metallic=0.4)',
    'frame = union([box(0.35, 0.3, 4.5, at=(x, -0.15, 2.25)) for x in [1.4, 6.6]] + [box(5.6, 0.3, 0.4, at=(4, -0.15, 4.5))]) | mat("stripe", color=(0.55, 0.38, 0.02), roughness=0.6)',
    f'lamp = box(1.0, 0.3, 0.12, at=(4, -0.6, 5.1)) | {glow("lamp", WARM, 14)}',
    'arm = box(0.08, 0.7, 0.08, at=(4, -0.3, 5.22)) | mat("steel", color=(0.04, 0.04, 0.045), roughness=0.6)',
    'number = text3d("17", height=1.0, depth=0.03) | rot(90, 0, 0) | align(x, center, 4) | align(z, center, 6.4) | align(y, center, -0.03) | mat("white", color=(0.55, 0.55, 0.52), roughness=0.8)',
    'pipes = union([tube([(0.5, -0.15, 0), (0.5, -0.15, 8.6)], r=0.09), tube([(7.5, -0.15, 0), (7.5, -0.15, 8.6)], r=0.07)]) | mat("pipe", color=(0.10, 0.06, 0.04), roughness=0.6)'])
write("club", "The Viper Club, where the Baron waits.", [
    'steps = union([box(4.6 - i * 0.5, 1.5 - i * 0.4, 0.14, at=(4, -0.7 + i * 0.2, 0.07 + i * 0.14)) for i in range(3)]) | mat("stone", color=(0.10, 0.10, 0.11), roughness=0.4)',
    'doors = union([box(1.1, 0.12, 2.9, at=(4 + 0.58 * s, -0.08, 1.85)) for s in [-1, 1]]) | mat("door", color=(0.22, 0.01, 0.02), roughness=0.3)',
    'handles = union([box(0.05, 0.12, 0.9, at=(4 + 0.12 * s, -0.18, 1.8)) for s in [-1, 1]]) | mat("gold", color=(0.9, 0.6, 0.2), metallic=1, roughness=0.25)',
    'columns = union([cyl(0.24, 4.0, segs=24, at=(4 + 1.7 * s, -0.6, 2.0)) for s in [-1, 1]] + [box(4.6, 1.3, 0.35, at=(4, -0.55, 4.15))]) | mat("marble", color=(0.03, 0.03, 0.04), roughness=0.15)',
    f'rings = union([torus(0.27, 0.03, segs=24, at=(4 + 1.7 * s, -0.6, z)) for s in [-1, 1] for z in [0.8, 1.6, 2.4, 3.2]]) | {glow("ring", PINK, 7)}',
    f'snake = tube([(0.9 + i * 0.32, -0.35, 6.55 + 0.75 * sin(i * 0.95)) for i in range(21)], r=0.10, segs=10) | {glow("snake", GREEN, 8)}',
    f'eye = sphere(0.17, at=(7.42, -0.45, 6.75)) | {glow("eye", RED, 14)}'] +
    sign("club", "VIPER CLUB", 4.0, 4.95, 0.62, PINK, 10, y=-1.25) + [
    f'side = union([box(0.10, 0.10, 6.5, at=(x, -0.12, 4.0)) for x in [0.25, 7.75]]) | {glow("side", BLUE, 7)}'])
write("alley", "A dead end between two houses, with a fence.", [
    'posts = union([cyl(0.045, 3.2, segs=10, at=(x, 0.6, 1.6)) for x in [0.1, 2.7, 5.3, 7.9]] + [tube([(0.1, 0.6, z), (7.9, 0.6, z)], r=0.035, segs=8) for z in [0.15, 1.6, 3.15]]) | mat("steel", color=(0.18, 0.18, 0.19), roughness=0.5, metallic=0.6)',
    'wires_a = union([tube([(0.1 + i * 0.26, 0.6, 0.15), (0.1 + i * 0.26 + 1.5, 0.6, 3.15)], r=0.009, segs=6) for i in range(25)]) | mat("wire", color=(0.20, 0.20, 0.21), roughness=0.5, metallic=0.6)',
    'wires_b = union([tube([(1.6 + i * 0.26, 0.6, 0.15), (1.6 + i * 0.26 - 1.5, 0.6, 3.15)], r=0.009, segs=6) for i in range(25)]) | mat("wire", color=(0.20, 0.20, 0.21), roughness=0.5, metallic=0.6)'])

# --- Things in the street ------------------------------------------------------------------------------
write("lamp", "A street lamp. Its light is in the scene.", [
    'pole = union([cyl(0.09, 5.6, segs=14, at=(0, 0, 2.8)), cyl(0.17, 0.5, segs=14, at=(0, 0, 0.25)), tube([(0, 0, 5.5), (0, -0.5, 5.95), (0, -1.5, 6.0)], r=0.06, segs=10)]) | mat("steel", color=(0.05, 0.06, 0.06), roughness=0.5, metallic=0.4)',
    'head = box(0.34, 0.8, 0.14, at=(0, -1.8, 6.0)) | mat("steel", color=(0.05, 0.06, 0.06), roughness=0.5, metallic=0.4)',
    f'bulb = box(0.24, 0.62, 0.05, at=(0, -1.8, 5.92)) | {glow("bulb", (1, 0.72, 0.42), 26)}'])
write("dumpster", "A garbage container.", [
    'bin = extrude2d([(-0.65, 0.15), (0.6, 0.15), (0.75, 1.15), (-0.65, 1.35)], -1.0, 1.0, plane="yz") | rot(0, 0, 180) | bevel("sharp", 0.02) | mat("green", color=(0.03, 0.12, 0.07), roughness=0.5, metallic=0.2)',
    'lids = union([box(0.94, 1.45, 0.06, at=(0.5 * s, 0.02, 1.32)) | rot(0, 0, 0) for s in [-1, 1]]) | mat("lid", color=(0.03, 0.03, 0.035), roughness=0.7)',
    'ribs = union([box(0.08, 0.06, 0.95, at=(x, -0.70, 0.65)) for x in [-0.85, -0.3, 0.3, 0.85]]) | mat("green", color=(0.03, 0.12, 0.07), roughness=0.5, metallic=0.2)',
    'wheels = cyl(0.09, 0.08, segs=12, axis=x, at=[(0.8, 0.5, 0.09), (-0.8, 0.5, 0.09), (0.8, -0.45, 0.09), (-0.8, -0.45, 0.09)]) | mat("rubber", color=(0.02, 0.02, 0.02), roughness=0.9)'])
write("barrel", "An oil drum, which breaks.", [
    'drum = cyl(0.29, 0.86, segs=24, at=(0, 0, 0.43)) | mat("drum", color=(0.42, 0.10, 0.02), roughness=0.5, metallic=0.3)',
    'hoops = torus(0.292, 0.018, segs=24, at=[(0, 0, 0.02), (0, 0, 0.30), (0, 0, 0.58), (0, 0, 0.86)]) | mat("drum", color=(0.42, 0.10, 0.02), roughness=0.5, metallic=0.3)',
    'mark = pipe(0.294, 0.285, 0.12, segs=24) | move(0, 0, 0.44) | mat("mark", color=(0.7, 0.55, 0.05), roughness=0.5)'])
write("crate", "A wooden box, which breaks.", [
    'core = box(0.70, 0.70, 0.70, at=(0, 0, 0.37)) | mat("wood", color=(0.26, 0.15, 0.07), roughness=0.85)',
    'edges = union([box(0.78, 0.10, 0.10, at=(0, 0.34 * s, 0.37 + 0.32 * t)) for s in [-1, 1] for t in [-1, 1]] + [box(0.10, 0.10, 0.74, at=(0.34 * s, 0.34 * t, 0.37)) for s in [-1, 1] for t in [-1, 1]] + [box(0.10, 0.78, 0.10, at=(0.34 * s, 0, 0.37 + 0.32 * t)) for s in [-1, 1] for t in [-1, 1]]) | mat("plank", color=(0.38, 0.23, 0.11), roughness=0.85)'])
write("hydrant", "A fire hydrant.", [
    'body = union([cyl(0.12, 0.62, segs=18, at=(0, 0, 0.36)), cyl(0.17, 0.07, segs=18, at=(0, 0, 0.05)), sphere(0.125, segs=18, at=(0, 0, 0.68)), cyl(0.06, 0.40, segs=12, axis=x, at=(0, 0, 0.47)), cyl(0.07, 0.16, segs=12, axis=y, at=(0, -0.12, 0.42)), cyl(0.03, 0.08, segs=6, at=(0, 0, 0.83))]) | mat("red", color=(0.45, 0.02, 0.015), roughness=0.4)'])
write("bags", "Garbage bags.", [
    'bags = union([icosphere(1, subdiv=2) | deform("noise", amount=0.16, scale=2.4, seed=4) | scale(0.38, 0.34, 0.30) | move(0, 0, 0.26), icosphere(1, subdiv=2) | deform("noise", amount=0.16, scale=2.4, seed=5) | scale(0.32, 0.30, 0.27) | move(0.52, 0.1, 0.23), icosphere(1, subdiv=2) | deform("noise", amount=0.16, scale=2.4, seed=6) | scale(0.30, 0.28, 0.25) | move(0.22, 0.1, 0.62)]) | mat("bag", color=(0.012, 0.012, 0.014), roughness=0.28)'])
write("vending", "A drinks machine.", [
    'case = box(0.95, 0.75, 1.85, at=(0, 0, 0.95)) | bevel("sharp", 0.03) | mat("case", color=(0.45, 0.02, 0.03), roughness=0.35)',
    f'front = box(0.55, 0.03, 1.15, at=(-0.13, -0.38, 1.20)) | {glow("front", (0.75, 0.9, 1), 3.2)}',
    'cans = union([cyl(0.032, 0.12, segs=10, at=(-0.33 + i * 0.1, -0.40, 0.75 + j * 0.24)) for i in range(5) for j in range(4)]) | mat("cans", color=(0.6, 0.12, 0.03), roughness=0.3, metallic=0.5)',
    'slot = box(0.5, 0.03, 0.18, at=(-0.1, -0.38, 0.36)) | mat("black", color=(0.01, 0.01, 0.01), roughness=0.5)'])
write("coupe", "A parked car along X, its side toward -Y.", [
    'def sec(w, zb, zt) = [(-w * 0.94, zb), (w * 0.94, zb), (w, zb + 0.12), (w * 1.0, (zb + zt) / 2), (w * 0.95, zt - 0.04), (w * 0.86, zt), (-w * 0.86, zt), (-w * 0.95, zt - 0.04), (-w * 1.0, (zb + zt) / 2), (-w, zb + 0.12)]',
    '_shell = loft([(-2.45, sec(0.80, 0.34, 0.68)), (-2.30, sec(0.90, 0.26, 0.76)), (-1.0, sec(0.93, 0.24, 0.86)), (-0.6, sec(0.93, 0.24, 0.90)), (1.2, sec(0.94, 0.24, 0.92)), (2.2, sec(0.92, 0.28, 0.92)), (2.42, sec(0.84, 0.38, 0.84))]) | rot(90, 0, 0)',
    'body = cut(_shell, cyl(0.40, 0.6, segs=24, axis=x, at=[(0.80 * s, k, 0.34) for s in [-1, 1] for k in [1.48, -1.45]])) | rot(0, 0, -90) | mat("paint", color=(0.02, 0.10, 0.20), roughness=0.12, metallic=0.2) | smooth(28)',
    'cabin = loft([(0.90, [(-1.95, -0.80), (0.75, -0.80), (0.75, 0.80), (-1.95, 0.80)]), (1.30, [(-1.25, -0.62), (-0.05, -0.62), (-0.05, 0.62), (-1.25, 0.62)])]) | mat("glass", color=(0.012, 0.015, 0.02), roughness=0.05)',
    'roof = box(1.25, 1.26, 0.05, at=(-0.65, 0, 1.31)) | bevel("sharp", 0.02) | mat("paint", color=(0.02, 0.10, 0.20), roughness=0.12, metallic=0.2)',
    '_tire = pipe(0.34, 0.20, 0.22, segs=28) | rot(90, 0, 0) | move(1.48, -0.82, 0.34)', 'tires = union([_tire, _tire | move(0, 1.64, 0), _tire | move(-2.93, 0, 0), _tire | move(-2.93, 1.64, 0)]) | mat("rubber", color=(0.02, 0.02, 0.02), roughness=0.9)',
    'rims = union([cyl(0.20, 0.16, segs=20, axis=y, at=(j, k, 0.34)) for j in [1.48, -1.45] for k in [-0.82, 0.82]]) | mat("chrome", color=(0.75, 0.75, 0.78), metallic=1, roughness=0.15)',
    'bumpers = union([box(0.14, 1.75, 0.14, at=(x, 0, 0.45)) for x in [2.44, -2.44]]) | mat("chrome", color=(0.75, 0.75, 0.78), metallic=1, roughness=0.15)',
    f'rear = union([box(0.05, 0.45, 0.12, at=(-2.44, 0.58 * s, 0.70)) for s in [-1, 1]]) | {glow("rear", RED, 1.5)}'])
write("tower", "A water tank on a roof.", [
    'tank = union([cyl(1.4, 2.4, segs=20, at=(0, 0, 3.6)), cone(1.55, 0.1, 0.9, segs=20, at=(0, 0, 5.25))]) | mat("wood", color=(0.12, 0.075, 0.05), roughness=0.9)',
    'legs = union([box(0.14, 0.14, 2.6, at=(0.95 * s, 0.95 * t, 1.2)) for s in [-1, 1] for t in [-1, 1]]) | mat("steel", color=(0.04, 0.04, 0.045), roughness=0.7)'])

# --- Weapons and food. A weapon starts at the hand and points up. ----------------------------------------
write("bat", "A baseball bat.", ['bat = revolve([(0.0, -0.10), (0.024, -0.10), (0.018, -0.07), (0.017, 0.18), (0.034, 0.55), (0.036, 0.72), (0.0, 0.75)], segs=16) | mat("wood", color=(0.50, 0.28, 0.12), roughness=0.4)',
                                 'grip = cyl(0.021, 0.20, segs=14, at=(0, 0, 0.03)) | mat("grip", color=(0.02, 0.02, 0.02), roughness=0.8)'])
write("pipe", "A steel pipe.", ['pipe_ = cyl(0.022, 0.95, segs=14, at=(0, 0, 0.32)) | mat("steel", color=(0.45, 0.46, 0.48), metallic=0.9, roughness=0.3)',
                                'joint = cyl(0.036, 0.09, segs=8, at=(0, 0, 0.76)) | mat("steel", color=(0.45, 0.46, 0.48), metallic=0.9, roughness=0.3)'])
write("knife", "A knife.", ['blade = extrude2d([(-0.018, 0.04), (0.018, 0.04), (0.02, 0.18), (-0.005, 0.27), (-0.018, 0.22)], -0.003, 0.003, plane="xz") | mat("steel", color=(0.8, 0.82, 0.85), metallic=1, roughness=0.15)',
                            'handle = [box(0.03, 0.022, 0.12, at=(0, 0, -0.02))] + [box(0.07, 0.025, 0.014, at=(0, 0, 0.042))] | mat("grip", color=(0.02, 0.02, 0.02), roughness=0.6)'])
write("burger", "Food that heals.", ['bun = union([sphere(0.15, segs=20, at=(0, 0, 0)) | scale(1, 1, 0.75) | cut(box(1, 1, 0.5, at=(0, 0, -0.25))) | move(0, 0, 0.13), cyl(0.15, 0.05, segs=20, at=(0, 0, 0.03))]) | mat("bun", color=(0.62, 0.32, 0.09), roughness=0.5)',
                                     'meat = cyl(0.16, 0.035, segs=20, at=(0, 0, 0.075)) | mat("meat", color=(0.12, 0.045, 0.02), roughness=0.6)', 'salad = cyl(0.175, 0.018, segs=11, at=(0, 0, 0.102)) | mat("salad", color=(0.12, 0.42, 0.04), roughness=0.6)',
                                     'cheese = box(0.26, 0.26, 0.012, at=(0, 0, 0.118)) | mat("cheese", color=(0.9, 0.52, 0.03), roughness=0.5)'])
write("kit", "A first-aid kit.", ['case = box(0.42, 0.20, 0.30, at=(0, 0, 0.17)) | bevel("sharp", 0.03) | mat("case", color=(0.75, 0.75, 0.75), roughness=0.4)',
                                  f'cross = union([box(0.18, 0.02, 0.06, at=(0, -0.105, 0.17)), box(0.06, 0.02, 0.18, at=(0, -0.105, 0.17))]) | {glow("cross", RED, 1.5)}'])
write("cash", "A bundle of money.", ['notes = box(0.26, 0.13, 0.07, at=(0, 0, 0.05)) | mat("notes", color=(0.12, 0.38, 0.14), roughness=0.7)', 'strap = box(0.06, 0.135, 0.075, at=(0, 0, 0.05)) | mat("strap", color=(0.75, 0.70, 0.45), roughness=0.7)'])
