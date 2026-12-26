"""Writes the Sculta script of the cloth, and builds all meshes. usage: make_meshes.py <sculta program> [name...]"""
import concurrent.futures
import math
import pathlib
import subprocess
import sys

meshes = pathlib.Path(__file__).parent.parent / "meshes"

# Height, radius, and how deep the folds are, from the ground up
RINGS = ((0.0, 0.68, 0.085), (0.12, 0.655, 0.080), (0.35, 0.585, 0.060), (0.60, 0.51, 0.036), (0.80, 0.445, 0.016),
         (0.93, 0.385, 0.005), (1.03, 0.31, 0.001), (1.10, 0.215, 0), (1.145, 0.11, 0), (1.16, 0.03, 0))
FOLDS, POINTS = 9, 180


def ring(radius, fold):
    points = []
    for i in range(POINTS):
        angle = 2 * math.pi * i / POINTS
        r = radius + fold * math.cos(FOLDS * angle)
        points.append(f"({r * math.cos(angle):.4f}, {r * math.sin(angle):.4f})")
    return f"[{', '.join(points)}]"


(meshes / "cloth.sculta").write_text(
    "# A cloth that hangs over something round, as on a sculpture before it is shown. 1.5 m wide. Written by tools/make_meshes.py.\n"
    'units("m")\n'
    f"cloth = loft([{', '.join(f'({z}, {ring(r, w)})' for z, r, w in RINGS)}])"
    ' | mat("cloth", color=(0.35, 0.02, 0.04), roughness=0.9) | smooth(80)\n')


def build(name):
    done = subprocess.run([sys.argv[1], "eval", "--strict", "--scene", "--allow-import-dir", ".", "--out", f"{name}.glb", f"{name}.sculta"], cwd=meshes, capture_output=True, text=True)
    return f"{name}: {'ok' if done.returncode == 0 else done.stdout + done.stderr}"


names = sys.argv[2:] or sorted(path.stem for path in meshes.glob("*.sculta"))
# The glass head is made from the finished head, so it comes last
first, last = [n for n in names if n != "head_glass"], [n for n in names if n == "head_glass"]
with concurrent.futures.ThreadPoolExecutor() as pool:
    for some in first, last:
        for line in pool.map(build, some):
            print(line)
