"""Measures how much one sees trees change from one level to the next, as benchmarks/tree_road/switches.py does.

    python3 tools/switches.py <kiln>

The camera stands still, without wind and clouds, and only the distances where trees change grow by half, from second 1 to 4.
So everything that changes in the picture is such a switch. Takes about half a minute.
"""
import concurrent.futures
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / "tools"))
import drive  # noqa: E402

KILN = Path(sys.argv[1]).resolve()
WIDE, HIGH, BLOCK, FRAMES = 960, 536, 8, 250
# Place of the road, height above it, hour, mist, reach of the shadows, and exposure
VIEWS = {"night": (40, 1.2, 2.6, 0.016, 45, 3.0), "sunrise": (200, 1.2, 4.6, 0.003, 110, 0.5), "day": (420, 1.2, 9.5, 0.00012, 110, -0.3), "above": (420, 45, 11, 0.00012, 110, -0.3)}
SCRIPT = """
function start()
    tick, all = 0, {}
    for _, name in ipairs(NAMES) do
        local one = world.find(name)
        table.insert(all, {one, one.mesh.min_distance, one.mesh.max_distance})
    end
    for _, name in ipairs(SHADOWS) do world.find(name).mesh.max_distance = REACH end
    entity.transform.position = PLACE
    entity:look_at(AIM)
end

function update(dt)
    tick = tick + 1
    local grow = 1 + 0.5 * math.max(0, math.min(1, (tick - 60) / 180))
    for _, one in ipairs(all) do
        one[1].mesh.min_distance = one[2] * grow
        one[1].mesh.max_distance = one[3] * grow
    end
end
"""


def film(view):
    """All frames in gray."""
    at, up, hour, mist, reach, exposure = VIEWS[view]
    road = [tuple(map(float, p)) for p in re.findall(r"\{([-\d.]+), ([-\d.]+), ([-\d.]+)\}", (HERE / "scripts" / "route.lua").read_text().split("shared.road")[1])]
    (x, y, z), (a, b, c) = road[at], road[at + 25]
    names = [f"{tree}_{level}{end}" for tree in drive.SHARES for level, _, _ in drive.levels_of(tree) for end in ("", "_leaf")] + [f"{tree}_far" for tree in drive.SHARES]
    lua = lambda list_: "{" + ", ".join(f'"{name}"' for name in list_) + "}"
    scene = json.loads((HERE / "scenes" / "main.scene.json").read_text())
    things = scene["entities"]
    camera = things["camera"]
    camera.pop("auto_exposure")
    camera["camera"]["exposure"] = exposure
    camera["film"].pop("grain")
    camera["script"]["source"] = "scripts/still.lua"
    things["sky"]["atmosphere"] |= {"time": hour, "clouds": 0, "shadow_distance": reach}
    things["fog"]["fog"]["density"] = mist
    things["land_grass"]["grass"]["wind"] = 0
    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary) / "game"
        folder.mkdir()
        for part in HERE.iterdir():
            if part.name not in ("scripts", "scenes", "project.json", "tests"):
                (folder / part.name).symlink_to(part)
        for part in ("scripts", "scenes"):
            shutil.copytree(HERE / part, folder / part)
        (folder / "project.json").write_text((HERE / "project.json").read_text())
        (folder / "scenes" / "main.scene.json").write_text(json.dumps(scene))
        (folder / "scripts" / "still.lua").write_text(f"local PLACE, AIM, REACH = vec3({x}, {y + up}, {z}), vec3({a}, {b + up * 0.6 + 1}, {c}), {reach}\nlocal NAMES = {lua(names)}\n"
                                                      f"local SHADOWS = {lua(f'{tree}_shadow{end}' for tree in drive.SHARES for end in ('', '_leaf'))}\n" + SCRIPT)
        file = Path(temporary) / "still.y4m"
        subprocess.run([KILN, "run", "--headless", "--frames", str(FRAMES), "--film", file, "--size", f"{WIDE}x{HIGH}", "--project", folder], check=True, capture_output=True)
        data = np.fromfile(file, "u1")
    head, mark = bytes(data[:200]).index(b"\n") + 1, len(b"FRAME\n")
    one = mark + WIDE * HIGH * 3 // 2
    return np.stack([data[head + i * one + mark:][:WIDE * HIGH].reshape(HIGH, WIDE) for i in range((data.size - head) // one)])


def measure(view):
    frames = film(view)
    blocks = frames.reshape(len(frames), HIGH // BLOCK, BLOCK, WIDE // BLOCK, BLOCK).astype("f4").mean((2, 4))
    change = np.abs(np.diff(blocks, axis=0))
    before, now = change[40:58], change[62:240]
    slow = np.abs(blocks[240:].mean(0) - blocks[40:58].mean(0))
    if len(sys.argv) > 2:
        np.save(Path(sys.argv[2]) / f"switch_{view}.npy", frames[[50, 150, 245]])
    return (f"{view:8} largest change {now.max():3.0f} of 255, worst frame {(now > 2).mean((1, 2)).max():.2%} of all blocks. Before distances grow: {before.max():.0f}, {(before > 2).mean((1, 2)).max():.2%}. "
            f"From the first to the last frame: {slow.mean():.2f} on average. The picture is {frames[50].mean():.0f} bright")


if __name__ == "__main__":
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for line in pool.map(measure, VIEWS):
            print(line, flush=True)
