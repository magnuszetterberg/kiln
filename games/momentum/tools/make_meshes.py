"""Writes the Sculta scripts of the rail and the glass, and builds all meshes. usage: make_meshes.py <sculta program> [name...]"""
import concurrent.futures
import math
import pathlib
import subprocess
import sys

from layout import PIECES, RAIL_GAP, RAIL_ROD, RIDE, even, rail_path

meshes = pathlib.Path(__file__).parent.parent / "meshes"


def sculta(point):
    """Y is up in Kiln, and Z in Sculta."""
    x, y, z = point
    return f"({x:.3f}, {-z:.3f}, {y:.3f})"


def rail():
    path = even(rail_path(), 0.16)
    sides = ([], [])
    for i, (x, y, z) in enumerate(path):
        a, b = path[max(i - 1, 0)], path[min(i + 1, len(path) - 1)]
        dx, dz = b[0] - a[0], b[2] - a[2]
        length = math.hypot(dx, dz)
        rx, rz = -dz / length, dx / length
        for side, sign in zip(sides, (-1, 1)):
            side.append((x + rx * RAIL_GAP * sign, y - RIDE, z + rz * RAIL_GAP * sign))
    lines = ["# Written by tools/make_meshes.py. Two steel rods that the ball runs down, and what holds them.", 'units("m")']
    rods = [side[:-3] for side in sides]  # They end just before the first domino
    names = []
    for name, side in zip(("left", "right"), rods):
        lines.append(f"{name} = tube([{', '.join(map(sculta, side))}], r={RAIL_ROD}, segs=14) | mat(\"rod\", color=(0.86, 0.86, 0.87), metallic=1.0, roughness=0.10) | smooth(50)")
        names.append(name)
    posts, collars, feet, ties = [], [], [], []
    for i in range(6, len(rods[0]) - 4, 9):
        (ax, ay, az), (bx, by, bz) = rods[0][i], rods[1][i]
        ties.append(f"tube([{sculta((ax, ay - 0.05, az))}, {sculta((bx, by - 0.05, bz))}], r=0.026, segs=12)")
        # Outside the turn, so that no post stands in the way of the ball below
        far = max(((ax, ay, az), (bx, by, bz)), key=lambda p: math.hypot(p[0], p[2]))
        near = (ax, ay, az) if far == (bx, by, bz) else (bx, by, bz)
        ox, oz = far[0] - near[0], far[2] - near[2]
        px, pz = far[0] + ox * 0.9, far[2] + oz * 0.9
        ties.append(f"tube([{sculta((far[0], far[1] - 0.05, far[2]))}, {sculta((px, far[1] - 0.05, pz))}], r=0.026, segs=12)")
        posts.append(f"cyl(0.045, {far[1] + 0.10:.3f}, segs=24, at=({px:.3f}, {-pz:.3f}, {(far[1] + 0.10) / 2:.3f}))")
        collars.append(f"cyl(0.085, 0.13, segs=28, at=({px:.3f}, {-pz:.3f}, {far[1] - 0.05:.3f})) | bevel(\"sharp\", 0.012, segs=2)")
        feet.append(f"cyl(0.17, 0.06, segs=40, at=({px:.3f}, {-pz:.3f}, 0.03)) | bevel(\"sharp\", 0.012, segs=2)")
    lines.append(f"posts = [{', '.join(posts)}] | mat(\"post\", color=(0.80, 0.80, 0.82), metallic=1.0, roughness=0.22) | smooth(50)")
    lines.append(f"ties = [{', '.join(ties)}] | mat(\"rod\", color=(0.86, 0.86, 0.87), metallic=1.0, roughness=0.10) | smooth(50)")
    lines.append(f"collars = [{', '.join(collars)}] | mat(\"brass\", color=(0.93, 0.76, 0.46), metallic=1.0, roughness=0.18) | smooth(50)")
    lines.append(f"feet = [{', '.join(feet)}] | mat(\"brass\", color=(0.93, 0.76, 0.46), metallic=1.0, roughness=0.18) | smooth(50)")
    (meshes / "rail.sculta").write_text("\n".join(lines) + "\n")


def glass():
    (meshes / "glass").mkdir(exist_ok=True)
    for old in (meshes / "glass").iterdir():
        old.unlink()
    for i, (_, cell) in enumerate(PIECES):
        points = ", ".join(f"({x:.4f}, {y:.4f})" for x, y in cell)
        (meshes / "glass" / f"piece_{i:02d}.sculta").write_text(
            "# Written by tools/make_meshes.py. One piece of the pane.\nunits(\"m\")\n"
            f"piece = extrude2d([{points}], -0.014, 0.014, plane=\"xz\") | mat(\"glass\", color=(0.6, 0.8, 0.75), roughness=0.02) | flat()\n")


def build(script):
    done = subprocess.run([sys.argv[1], "eval", "--strict", "--scene", "--out", script.with_suffix(".glb"), script], capture_output=True, text=True)
    return "" if done.returncode == 0 else f"{script.name}: {(done.stdout + done.stderr)[:600]}"


rail()
if not sys.argv[2:] or "glass" in sys.argv[2:]:
    glass()
scripts = [s for s in sorted(meshes.rglob("*.sculta")) if not sys.argv[2:] or s.stem in sys.argv[2:] or s.parent.name in sys.argv[2:]]
with concurrent.futures.ThreadPoolExecutor() as pool:
    problems = [p for p in pool.map(build, scripts) if p]
print("\n".join(problems) or f"{len(scripts)} meshes")
sys.exit(bool(problems))
