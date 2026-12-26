"""Writes the Sculta scripts of all fighters, which share one skeleton. usage: make_fighters.py <project>

Everybody is 1.8 m tall, faces +Y, and stretches the arms out to the sides. Scale them in the scene.
"""
import json
import pathlib
import sys

project = pathlib.Path(sys.argv[1])

HEADER = '''# {doc}
# Made by tools/make_fighters.py. Change it there.
units("m")
def limb(ax, ay, az, bx, by, bz, ra, rb) = tube([(ax, ay, az), (ax * 0.5 + bx * 0.5, ay * 0.5 + by * 0.5, az * 0.5 + bz * 0.5), (bx, by, bz)], r=(ra + rb) * 0.5) | smooth_add(sphere(ra, at=(ax, ay, az)), 0.05, voxel_size=0.014) | smooth_add(sphere(rb, at=(bx, by, bz)), 0.05, voxel_size=0.014)
def both(p) = union([p, p | scale(-1, 1, 1)])
'''


def color(value):
    return "(" + ", ".join(f"{v:.3f}" for v in value) + ")"


def fighter(name, doc, skin, trousers, top, boots, gloves, hair, hair_color, build=1.0, waist=1.0, sleeves=None, bare=False,
            trim=(0.05, 0.04, 0.03), extras=(), lapels=None, flared=1.0):
    b, w = build, waist
    s, g, t = color(skin), color(gloves), color(trousers)
    parts = [HEADER.format(doc=doc)]
    parts.append(f'''
_leg = limb(0.115, 0.0, 0.90, 0.155, 0.015, 0.50, {0.098 * b:.3f}, {0.070 * b:.3f}) | smooth_add(limb(0.155, 0.015, 0.50, 0.19, -0.02, 0.14, {0.070 * b:.3f}, {0.062 * b * flared:.3f}), 0.03, voxel_size=0.014)
trousers = _leg | smooth_add(_leg | scale(-1, 1, 1), 0.03, voxel_size=0.014) | smooth_add(sphere({0.145 * b * w:.3f}, at=(0, 0, 0)) | scale(1.05, 0.80, 0.9) | move(0, 0, 0.965), 0.05, voxel_size=0.014) | mat("trousers", color={t}, roughness=0.85)
belt = pipe({0.156 * b * w:.3f}, {0.12 * b * w:.3f}, 0.05, segs=36) | scale(1, 0.80, 1) | move(0, 0, 1.03) | mat("belt", color={color(trim)}, roughness=0.5)
buckle = box(0.07, 0.025, 0.05, at=(0, {0.126 * b * w:.3f}, 1.03)) | mat("steel", color=(0.8, 0.75, 0.6), metallic=1, roughness=0.3)''')
    torso = f'''sphere({0.148 * b * w:.3f}, at=(0, 0, 0)) | scale(1, 0.76, 1) | move(0, 0, 1.12) | smooth_add(sphere({0.198 * b:.3f}, at=(0, 0, 0)) | scale(1, 0.64, 0.85) | move(0, 0, 1.36), 0.11, voxel_size=0.014) | smooth_add(sphere({0.088 * b:.3f}, at=[(0.145, 0, 1.455), (-0.145, 0, 1.455)]), 0.06, voxel_size=0.014)'''
    if "chest" in extras:
        torso += f' | smooth_add(sphere(0.082, at=[(0.075, 0.085, 1.33), (-0.075, 0.085, 1.33)]), 0.05, voxel_size=0.014)'
    parts.append(f'torso = {torso} | mat("{"skin" if bare else "top"}", color={s if bare else color(top)}, roughness={0.5 if bare else 0.7})')
    if bare:  # the muscles of a naked chest
        parts.append(f'''_pec = sphere(0.085, at=(0, 0, 0)) | scale(1.15, 0.5, 0.75) | move(0.085, {0.105 * b:.3f}, 1.37)
pecs = both(_pec) | mat("skin", color={s}, roughness=0.5)''')
    if lapels:
        parts.append(f'''_lapel = extrude2d([(0.02, 1.10), (0.10, 1.40), (0.075, 1.50), (0.045, 1.50), (0.0, 1.22)], {0.108 * b:.3f}, {0.150 * b:.3f}, plane="xz")
lapels = both(_lapel) | mat("lapel", color={color(lapels)}, roughness=0.6)''')
    arm_r, arm_f = 0.076 * b, 0.052 * b
    upper = f'limb(0.19, 0, 1.46, 0.45, -0.01, 1.46, {arm_r:.3f}, {arm_f:.3f}) | smooth_add(sphere({0.062 * b:.3f}, at=(0.32, 0.015, 1.475)), 0.05, voxel_size=0.012)'
    lower = f'limb(0.45, -0.01, 1.46, 0.68, 0, 1.46, {arm_f:.3f}, {0.038 * b:.3f})'
    if sleeves == "long":
        parts.append(f'sleeves = both({upper} | smooth_add({lower}, 0.03, voxel_size=0.012) | mat("top", color={color(top)}, roughness=0.7))')
    elif sleeves == "short":
        parts.append(f'sleeves = both(limb(0.17, 0, 1.46, 0.33, 0, 1.46, {arm_r * 1.12:.3f}, {arm_r * 1.05:.3f}) | mat("top", color={color(top)}, roughness=0.7))')
        parts.append(f'arms = both({upper} | smooth_add({lower}, 0.03, voxel_size=0.012) | mat("skin", color={s}, roughness=0.5))')
    else:
        parts.append(f'arms = both({upper} | smooth_add({lower}, 0.03, voxel_size=0.012) | mat("skin", color={s}, roughness=0.5))')
    parts.append(f'''_fist = box(0.115, 0.10, 0.10, at=(0.755, 0.0, 1.46)) | bevel("all", 0.03, segs=2) | smooth_add(sphere(0.026, at=(0.735, 0.058, 1.45)), 0.02, voxel_size=0.01)
fists = both(_fist) | mat("glove", color={g}, roughness=0.45)
cuffs = both(cyl(0.050, 0.05, segs=20, axis=x, at=(0.685, 0, 1.46))) | mat("cuff", color={color(trim)}, roughness=0.6)
neck = cyl({0.056 * (b + 1) / 2:.3f}, 0.16, at=(0, -0.005, 1.55)) | mat("skin", color={s}, roughness=0.5)
_nose = sphere(0.018, at=(0, 0, 0)) | scale(0.9, 1.2, 1.2) | move(0, 0.132, 1.700)
head = sphere(0.112, at=(0, 0, 0)) | scale(0.90, 1.04, 1.10) | move(0, 0.01, 1.725) | smooth_add(sphere(0.062, at=(0, 0.045, 1.640)), 0.05, voxel_size=0.010) | smooth_add(_nose, 0.02, voxel_size=0.010) | mat("skin", color={s}, roughness=0.5)
ears = both(sphere(0.024, at=(0.101, 0.0, 1.705)) | scale(1, 1, 1)) | mat("skin", color={s}, roughness=0.5)
whites = sphere(0.0175, at=[(0.038, 0.108, 1.722), (-0.038, 0.108, 1.722)]) | mat("white", color=(0.85, 0.85, 0.85), roughness=0.2)
pupils = sphere(0.0095, at=[(0.037, 0.1205, 1.721), (-0.037, 0.1205, 1.721)]) | mat("black", color=(0.01, 0.01, 0.01), roughness=0.15)
brows = [box(0.048, 0.018, 0.013, at=(0, 0, 0)) | rot(0, -14 * k, -12 * k) | move(0.040 * k, 0.117, 1.753) for k in [-1, 1]] | mat("hair", color={color(hair_color)}, roughness=0.8)
mouth = box(0.045, 0.012, 0.008, at=(0, 0.103, 1.648)) | mat("mouth", color=(0.25, 0.06, 0.05), roughness=0.6)''')
    h = f'mat("hair", color={color(hair_color)}, roughness=0.75)'
    cap = 'sphere(0.119, at=(0, 0, 0)) | scale(0.92, 1.05, 1.08) | move(0, -0.006, 1.738) | cut(box(0.4, 0.3, 0.3, at=(0, 0.205, 1.63))) | cut(box(0.4, 0.4, 0.2, at=(0, 0.05, 1.56)))'
    if hair == "short":
        parts.append(f'hair = {cap} | {h}')
        parts.append(f'fringe = [cone(0.030, 0.004, 0.09, segs=7) | rot(-68, 0, 20 * k) | move(0.028 * k, 0.095, 1.825) for k in [-2, -1, 0, 1, 2]] | {h}')
    elif hair == "pony":
        parts.append(f'hair = {cap} | {h}')
        parts.append(f'tail = tube([(0, -0.10, 1.78), (0, -0.20, 1.80), (0, -0.25, 1.68), (0, -0.235, 1.50)], r=0.034, segs=10) | {h}')
        parts.append(f'fringe = [cone(0.026, 0.004, 0.10, segs=7) | rot(-95, 0, 26 * k) | move(0.034 * k, 0.098, 1.812) for k in [-2, -1, 1, 2]] | {h}')
        parts.append(f'tie = sphere(0.042, at=(0, -0.115, 1.79)) | mat("belt", color={color(trim)}, roughness=0.5)')
    elif hair == "mohawk":
        parts.append(f'hair = [cone(0.032, 0.005, 0.17, segs=6) | rot(48 - 30 * i, 0, 0) | move(0, -0.10 + 0.042 * i, 1.875 - 0.016 * (i - 2.5) * (i - 2.5)) for i in range(6)] | {h}')
    elif hair == "long":
        parts.append(f'hair = {cap} | {h}')
        parts.append(f'locks = [tube([(0.09 * k, -0.045, 1.80), (0.115 * k, -0.06, 1.66), (0.10 * k, -0.08, 1.50)], r=0.040, segs=8) for k in [-1, 0, 1]] | {h}')
    if "beard" in extras:
        parts.append(f'beard = sphere(0.070, at=(0, 0, 0)) | scale(1.05, 0.8, 1.15) | move(0, 0.062, 1.612) | {h}')
    if "shades" in extras:
        parts.append('shades = [box(0.070, 0.022, 0.040, at=(0.041 * k, 0.128, 1.722)) for k in [-1, 1]] + [box(0.03, 0.012, 0.012, at=(0, 0.134, 1.730))] + [box(0.008, 0.13, 0.012, at=(0.099 * k, 0.065, 1.730)) for k in [-1, 1]] | mat("glass", color=(0.01, 0.01, 0.012), roughness=0.08)')
    if "band" in extras:
        parts.append(f'band = pipe(0.124, 0.10, 0.032, segs=36) | scale(0.92, 1.05, 1) | move(0, 0.004, 1.775) | mat("band", color={color(trim)}, roughness=0.7)')
    if "pads" in extras:
        parts.append(f'pads = both(sphere(0.115, at=(0, 0, 0)) | scale(1.1, 1.05, 0.75) | move(0.195, 0, 1.50)) | mat("pad", color={color(trim)}, roughness=0.4)')
        parts.append('spikes = both(cone(0.022, 0.002, 0.09, segs=8, at=[(0.17, 0.05, 1.605), (0.17, -0.05, 1.605), (0.235, 0.0, 1.60)])) | mat("steel", color=(0.7, 0.7, 0.72), metallic=1, roughness=0.3)')
    if "hat" in extras:
        parts.append('hat = [cyl(0.19, 0.016, segs=36, at=(0, 0.005, 1.805))] + [cone(0.122, 0.104, 0.12, segs=36, at=(0, 0, 1.87))] | mat("hat", color=(0.80, 0.80, 0.78), roughness=0.7)')
        parts.append('hatband = pipe(0.127, 0.11, 0.03, segs=36) | move(0, 0, 1.828) | mat("black", color=(0.02, 0.02, 0.02), roughness=0.6)')
    if "tie" in extras:
        parts.append(f'necktie = extrude2d([(-0.012, 1.50), (0.012, 1.50), (0.030, 1.18), (0, 1.13), (-0.030, 1.18)], {0.118 * b:.3f}, {0.146 * b:.3f}, plane="xz") | mat("tie", color=(0.55, 0.01, 0.02), roughness=0.5)')
    if "chain" in extras:
        parts.append(f'chain = [torus(0.024, 0.007, segs=10) | rot(90 * (i % 2), 0, 0) | move(-0.10 + i * 0.033, {0.12 * b:.3f} , 0.985 - 0.035 * (1 - ((i - 3) / 3.0) * ((i - 3) / 3.0))) for i in range(7)] | mat("steel", color=(0.7, 0.7, 0.72), metallic=1, roughness=0.3)')
    if "straps" in extras:
        parts.append(f'straps = both(tube([(0.10, {0.128 * b:.3f}, 1.08), (0.115, {0.140 * b:.3f}, 1.33), (0.10, 0.02, 1.555), (0.10, {-0.128 * b:.3f}, 1.30), (0.09, {-0.118 * b:.3f}, 1.06)], r=0.017, segs=6)) | mat("belt", color={color(trim)}, roughness=0.5)')
    parts.append(f'''_boot = box(0.112, 0.28, 0.085, at=(0.195, 0.045, 0.0425)) | bevel("all", 0.032, segs=2) | smooth_add(cyl(0.066, 0.18, at=(0.19, -0.025, 0.13)), 0.03, voxel_size=0.012)
boots = both(_boot) | mat("boot", color={color(boots)}, roughness=0.55)''')
    (project / f"meshes/{name}.sculta").write_text("\n".join(parts) + "\n")


LIGHT, TAN, BROWN, PALE = (0.78, 0.50, 0.36), (0.62, 0.37, 0.23), (0.30, 0.16, 0.09), (0.82, 0.60, 0.50)
fighter("rico", "Rico, the first player: denim vest and a red headband.", TAN, (0.045, 0.075, 0.16), (0.05, 0.17, 0.48), (0.35, 0.20, 0.09),
        (0.55, 0.04, 0.03), "short", (0.035, 0.02, 0.012), extras=("band",), trim=(0.65, 0.03, 0.02))
fighter("maya", "Maya, the second player: red jacket and a long ponytail.", BROWN, (0.03, 0.03, 0.035), (0.62, 0.05, 0.07), (0.75, 0.72, 0.68),
        (0.85, 0.62, 0.05), "pony", (0.02, 0.012, 0.01), build=0.90, waist=0.84, sleeves="short", extras=("chest",), trim=(0.85, 0.62, 0.05))
fighter("spike", "Spike, a punk who comes in numbers.", PALE, (0.16, 0.15, 0.15), (0.03, 0.03, 0.035), (0.04, 0.035, 0.035),
        (0.06, 0.055, 0.05), "mohawk", (0.10, 0.75, 0.10), build=0.95, extras=("pads", "chain"), trim=(0.09, 0.085, 0.09))
fighter("rocko", "Rocko, a slow and strong biker.", LIGHT, (0.055, 0.06, 0.075), (0.10, 0.055, 0.03), (0.05, 0.035, 0.025),
        (0.06, 0.04, 0.03), "none", (0.30, 0.13, 0.04), build=1.22, extras=("beard", "shades", "chain"), trim=(0.05, 0.035, 0.025))
fighter("vex", "Vex, who is quick with a knife.", PALE, (0.20, 0.03, 0.26), (0.05, 0.015, 0.07), (0.03, 0.03, 0.035),
        (0.03, 0.03, 0.035), "long", (0.60, 0.05, 0.42), build=0.88, waist=0.82, extras=("chest",), trim=(0.65, 0.6, 0.65))
fighter("crusher", "Crusher, the first boss.", TAN, (0.20, 0.17, 0.08), (0.3, 0.2, 0.1), (0.05, 0.04, 0.035),
        (0.10, 0.09, 0.085), "none", (0.04, 0.03, 0.02), build=1.36, bare=True, extras=("straps", "beard"), trim=(0.07, 0.045, 0.03))
fighter("baron", "The Baron, who runs the town.", LIGHT, (0.72, 0.71, 0.68), (0.72, 0.71, 0.68), (0.03, 0.025, 0.025),
        (0.03, 0.03, 0.03), "short", (0.25, 0.25, 0.26), build=1.08, sleeves="long", extras=("shades", "hat", "tie"), lapels=(0.60, 0.59, 0.56),
        trim=(0.03, 0.03, 0.03))

bones = {
    "hips": {"position": [0, 0.96, 0], "tail": [0, 1.05, 0], "radius": 0.16},
    "spine": {"parent": "hips", "position": [0, 1.08, 0], "tail": [0, 1.22, 0], "radius": 0.16},
    "chest": {"parent": "spine", "position": [0, 1.25, 0], "tail": [0, 1.46, 0], "radius": 0.19},
    "head": {"parent": "chest", "position": [0, 1.57, 0], "tail": [0, 1.80, 0], "radius": 0.12}}
for side, x in (("r", 1), ("l", -1)):
    bones[f"arm_{side}"] = {"parent": "chest", "position": [0.19 * x, 1.46, 0], "tail": [0.44 * x, 1.46, 0.01], "radius": 0.075}
    bones[f"forearm_{side}"] = {"parent": f"arm_{side}", "position": [0.45 * x, 1.46, 0.01], "tail": [0.68 * x, 1.46, 0], "radius": 0.055}
    bones[f"hand_{side}"] = {"parent": f"forearm_{side}", "position": [0.70 * x, 1.46, 0], "tail": [0.80 * x, 1.46, 0], "radius": 0.06}
    bones[f"leg_{side}"] = {"parent": "hips", "position": [0.115 * x, 0.90, 0], "tail": [0.153 * x, 0.52, -0.013], "radius": 0.095}
    bones[f"shin_{side}"] = {"parent": f"leg_{side}", "position": [0.155 * x, 0.50, -0.015], "tail": [0.188 * x, 0.17, 0.018], "radius": 0.066}
    bones[f"foot_{side}"] = {"parent": f"shin_{side}", "position": [0.19 * x, 0.12, 0.022], "tail": [0.195 * x, 0.04, -0.14], "radius": 0.065}
(project / "fighter.rig.json").write_text(json.dumps({"bones": bones}, indent=1) + "\n")
