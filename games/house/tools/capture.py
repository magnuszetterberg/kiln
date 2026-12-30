"""Takes the pictures in captures: every room from eye height, once in plain light and once at night with the flashlight.

usage: capture.py <kiln program> <bright|main> <folder> [--size WxH] [--gpu name] [name or start of a name...]
A name may also be x,y,z,x,y,z: where the eye is, and what it looks at, in the coordinates of tools/plan.py.
"""
import json
import math
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

from plan import ATTIC, DECK, GROUND, UPPER

ROOT = pathlib.Path(__file__).resolve().parent.parent
E = 1.6
U, A = UPPER + E, ATTIC + E
SHOTS = {
    "outside_front": ((1.2, -8.5, GROUND + E), (5.0, 0, 3.0)), "outside_back": ((11.5, 15.5, GROUND + E), (5.6, 8.6, 3.0)), "outside_east": ((15, 3.5, GROUND + E), (9, 5.2, 3.6)),
    "porch": ((4.6, -1.35, DECK + E), (7.6, 0.0, 0.9)), "patio": ((8.2, 11.4, -0.54 + E), (5.4, 8.6, 0.7)),
    "hall": ((5.2, 0.7, E), (7.7, 4.2, 1.2)), "hall_back": ((7.0, 4.2, E), (5.4, 0.2, 1.2)), "hall_stairs": ((5.3, 3.6, E), (8.4, 1.4, 1.3)),
    "living": ((4.3, 0.6, E), (1.4, 4.4, 1.0)), "living_back": ((0.7, 4.1, E), (3.8, 0.4, 1.1)), "living_wall": ((1.6, 3.4, E), (0.2, 3.5, 1.4)),
    "dining": ((3.5, 5.6, E), (0.9, 8.2, 0.9)), "dining_back": ((0.7, 8.0, E), (3.6, 5.0, 1.1)),
    "kitchen": ((5.6, 6.0, E), (8.5, 8.0, 1.1)), "kitchen_back": ((8.0, 7.5, E), (5.0, 5.0, 1.1)), "kitchen_stove": ((6.3, 6.9, E), (8.6, 5.2, 0.9)), "kitchen_ceiling": ((6.6, 6.4, E), (8.2, 7.8, 2.6)),
    "toilet": ((8.2, 4.35, E), (8.45, 2.5, 0.9)),
    "stairwell": ((8.35, 0.85, 3 * UPPER / 15 + E), (8.3, 3.7, 3.2)), "landing": ((7.4, 0.8, U), (6.2, 4.6, UPPER + 1.2)), "landing_stairs": ((7.2, 4.2, U), (8.3, 1.0, UPPER + 0.2)), "corridor": ((4.6, 4.15, U), (0.3, 4.15, UPPER + 1.2)),
    "main": ((4.3, 2.6, U), (0.9, 0.9, UPPER + 0.8)), "main_back": ((0.6, 2.9, U), (4.0, 1.6, UPPER + 1.0)),
    "small": ((2.1, 8.0, U), (0.5, 5.0, UPPER + 0.9)), "small_back": ((0.9, 5.0, U), (2.0, 8.2, UPPER + 1.0)),
    "bath": ((4.2, 5.1, U), (3.1, 8.2, UPPER + 0.7)), "bath_back": ((3.9, 8.0, U), (4.1, 4.8, UPPER + 1.0)),
    "child": ((5.3, 5.2, U), (8.4, 8.1, UPPER + 1.1)), "child_ceiling": ((5.9, 6.0, U), (7.9, 7.5, UPPER + 2.6)), "child_back": ((8.2, 5.4, U), (5.0, 7.9, UPPER + 0.9)),
    "attic_stair": ((5.2, 0.7, U), (5.2, 3.2, UPPER + 1.8)), "attic": ((3.6, 3.9, A), (8.6, 6.0, ATTIC + 1.2)), "attic_back": ((7.9, 3.6, A), (0.4, 4.8, ATTIC + 1.2)), "attic_hole": ((6.0, 5.2, A), (8.1, 7.3, ATTIC + 1.2)),
}


HOLD = 45   # ticks that the camera stands at each place, so that the picture settles
FIRST = 260  # and before the first picture, while light spreads through the house

TOUR = """-- Written by tools/capture.py, which removes it again
local VIEWS = {%s}
function update()
    local n = math.max(0, time.tick - %d) // %d + 1
    local v = VIEWS[math.min(n, #VIEWS)]
    entity.transform.position = vec3(v[1], v[2], v[3])
    entity.transform.rotation = vec3(0, v[4], 0)
    world.find("camera").transform.rotation = vec3(v[5], 0, 0)
end
"""


def main():
    kiln, scene, folder = sys.argv[1:4]
    rest, size, gpu = sys.argv[4:], "1280x720", []
    if "--size" in rest:
        i = rest.index("--size")
        size = rest[i + 1]
        del rest[i:i + 2]
    if "--gpu" in rest:
        i = rest.index("--gpu")
        gpu = rest[i:i + 2]
        del rest[i:i + 2]
    folder = pathlib.Path(folder).resolve()
    folder.mkdir(parents=True, exist_ok=True)
    shots = {}
    for want in rest or list(SHOTS):
        if "," in want:
            v = [float(q) for q in want.split(",")]
            shots["at_" + want.replace(",", "_")] = (v[:3], v[3:])
        else:
            shots.update({n: s for n, s in SHOTS.items() if n == want or (want.endswith("*") and n.startswith(want[:-1]))})
    views = []
    for eye, target in shots.values():
        d = [target[i] - eye[i] for i in range(3)]
        yaw = math.degrees(math.atan2(-d[0], d[1]))  # Kiln looks along -Z, which is +Y in the plan
        pitch = math.degrees(math.atan2(d[2], math.hypot(d[0], d[1])))
        views.append("{%.3f, %.3f, %.3f, %.2f, %.2f}" % (eye[0], eye[2] - 0.5, -eye[1], yaw, pitch))
    data = json.loads((ROOT / f"scenes/{scene}.scene.json").read_text())
    player = data["entities"]["player"]
    del player["collider"], player["rigid_body"]
    player["script"] = {"source": "scripts/tour_tmp.lua"}
    eyes = data["entities"]["camera"].get("auto_exposure")
    if eyes:
        eyes.update(to_dark=0.1, to_bright=0.1)
    made = ROOT / "scenes/tour_tmp.scene.json", ROOT / "scripts/tour_tmp.lua"
    made[0].write_text(json.dumps(data))
    made[1].write_text(TOUR % (", ".join(views), FIRST, HOLD))
    # Every tick becomes a picture of a film. ffmpeg only keeps the last one of each place
    keep = f"select='gte(n,{FIRST})*eq(mod(n-{FIRST},{HOLD}),{HOLD - 3})'"
    try:
        with tempfile.TemporaryDirectory() as temporary:
            pipe = f"{temporary}/film.y4m"
            os.mkfifo(pipe)
            cut = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-i", pipe, "-vf", keep, "-fps_mode", "passthrough", f"{temporary}/%03d.png"])
            game = subprocess.run([kiln, "run", "scenes/tour_tmp.scene.json", "--headless", "--frames", str(FIRST + HOLD * len(views)), "--film", pipe, "--size", size, *gpu], cwd=ROOT, capture_output=True, text=True)
            if game.returncode:
                cut.kill()
                sys.exit(game.stdout + game.stderr)
            cut.wait()
            for i, name in enumerate(shots):
                shutil.move(f"{temporary}/{i + 1:03d}.png", folder / f"{name}.png")
    finally:
        for path in made:
            path.unlink()


main()
