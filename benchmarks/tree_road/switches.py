"""Measures how much one sees trees change from one level to the next. usage: switches.py <kiln program> <folder made by make.py>

The camera stands still, without wind and clouds, and only the distances grow. So everything that changes in the picture is such a switch.
"""
import json
import pathlib
import subprocess
import sys
import tempfile

import numpy as np

from layout import ground, road

KILN, PROJECT = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
WIDE, HIGH, BLOCK, FRAMES = 960, 536, 8, 250
# From where to where along the road, and how high
VIEWS = {"road": ((90, 2.5), (20, 6)), "above": ((160, 45), (20, 4))}


def film(view):
    """All frames in gray."""
    places = ["vec3({:.3f}, {:.3f}, {:.3f})".format(float(road(z)), float(ground(road(z), z)) + up, z) for z, up in VIEWS[view]]
    script = (pathlib.Path(__file__).parent / "scripts" / "still.lua").read_text()
    (PROJECT / "scripts" / "still.lua").write_text(f"local PLACE, AIM = {places[0]}, {places[1]}\n" + script)
    scene = json.loads((PROJECT / "scenes" / "main.scene.json").read_text())
    entities = scene["entities"]
    entities["camera"]["script"]["source"] = "scripts/still.lua"
    entities["camera"].pop("auto_exposure")
    entities.pop("words")
    entities["sky"]["atmosphere"]["clouds"] = 0
    entities["grass"]["grass"]["wind"] = 0
    (PROJECT / "scenes" / "still.scene.json").write_text(json.dumps(scene))
    settings = PROJECT / "project.json"
    before = settings.read_text()
    with tempfile.TemporaryDirectory() as folder:
        file = pathlib.Path(folder) / "still.y4m"
        # Numbers in the picture would count as changes
        settings.write_text(json.dumps(json.loads(before) | {"show_statistics": False}))
        try:
            subprocess.run([KILN, "run", "scenes/still.scene.json", "--headless", "--frames", str(FRAMES), "--film", file, "--size", f"{WIDE}x{HIGH}", "--project", PROJECT], check=True, capture_output=True)
        finally:
            settings.write_text(before)
        data = np.fromfile(file, "u1")
    head, mark = bytes(data[:200]).index(b"\n") + 1, len(b"FRAME\n")
    one = mark + WIDE * HIGH * 3 // 2
    return np.stack([data[head + i * one + mark:][:WIDE * HIGH].reshape(HIGH, WIDE) for i in range((data.size - head) // one)])


if __name__ == "__main__":
    for view in VIEWS:
        frames = film(view)
        blocks = frames.reshape(len(frames), HIGH // BLOCK, BLOCK, WIDE // BLOCK, BLOCK).astype("f4").mean((2, 4))
        change = np.abs(np.diff(blocks, axis=0))
        before, now = change[40:58], change[62:240]
        print(f"{view:6} largest change {now.max():3.0f} of 255, worst frame {(now > 2).mean((1, 2)).max():.2%} of all blocks. Before distances grow: {before.max():.0f}, {(before > 2).mean((1, 2)).max():.2%}", flush=True)
