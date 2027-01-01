"""Films a flight from far away, where all trees are billboards, to the needles of single trees, and up again.

    python3 film.py <kiln program> <folder made by make.py> <film.mp4> [seconds to look at instead...]

With seconds, it saves a picture of each of these next to the film. Needs NumPy and ffmpeg.
"""
import json
import os
import pathlib
import subprocess
import sys

import numpy as np

from layout import ground, road

KILN, PROJECT, FILM = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
LOOKS = [float(a) for a in sys.argv[4:]]
RATE = 60

# Trees that stand at the road with room around them: what the words call it, its place, and its size
A = ("TreeGen spruce", (56.5, 12.1, 54.4), 0.807)
B = ("Sculta spruce", (25.0, 12.3, 32.0), 0.886)
C = ("Sculta birch", (4.7, 10.0, -0.8), 1.125)
D = ("TreeGen birch", (-26.3, -1.7, -80.4), 0.981)


def over(z, side, up):
    """A place above the road, side meters to the right of its middle."""
    return (float(road(z)) + side, float(ground(road(z) + 8, z)) + up, z)


def by(tree, turn, away, up):
    """A place away meters from a trunk. A turn of 0 is toward +Z, and 90 toward +X."""
    (x, y, z), a = tree[1], np.radians(turn)
    return (x + away * np.sin(a), y + up, z + away * np.cos(a))


# When, where the camera is, what it looks at, and which tree the words are about
WAY = [
    (0.0, over(780, 5, 92), by(A, 0, 0, 20), A), (5.0, over(640, 5, 84), by(A, 0, 0, 16), A), (9.0, over(430, 4, 62), by(A, 0, 0, 12), A),
    (12.0, over(250, 0, 36), by(A, 0, 0, 9), A), (14.5, over(135, 0, 14), by(A, 0, 0, 7), A), (16.5, over(83, 2, 4.5), by(A, 0, 0, 5), A),
    (18.5, by(A, -8, 8.5, 3.2), by(A, 0, 0, 3.8), A), (21.0, by(A, -14, 5.9, 3.3), by(A, 0, 0, 3.5), A), (24.0, by(A, -18, 3.6, 3.4), by(A, 0, 0, 3.4), A),
    (26.0, by(A, -32, 4.9, 3.5), by(A, 0, 0, 3.5), A), (28.5, by(A, -75, 9.0, 3.4), by(A, 170, 9, 3.5), A), (30.5, by(B, 48, 7.5, 3.4), by(B, 0, 0, 3.6), B),
    (33.0, by(B, 22, 3.6, 3.2), by(B, 0, 0, 3.3), B), (36.0, by(B, 8, 2.5, 3.1), by(B, 0, 0, 3.2), B), (38.0, by(B, 50, 5.0, 3.2), by(B, 170, 9, 3.3), B),
    (41.0, by(C, 40, 6.0, 4.8), by(C, 0, 0, 5.4), C), (43.5, by(C, 25, 3.3, 5.3), by(C, 0, 0, 5.6), C), (45.5, by(C, 40, 3.5, 5.4), by(C, 0, 0, 5.5), C),
    (48.0, over(-40, 1, 5.0), by(D, 0, 0, 5), D), (50.5, by(D, -20, 5.5, 4.9), by(D, 0, 0, 5.4), D), (53.0, by(D, -24, 2.7, 5.1), by(D, 0, 0, 5.4), D), (55.0, by(D, -28, 2.9, 5.2), by(D, 0, 0, 5.4), D),
    (57.5, by(D, -50, 11, 9.0), by(D, 0, 0, 8), D), (61.0, over(-45, 0, 45), by(D, 0, 0, 8), D), (66.0, over(70, 5, 110), by(D, 0, 0, 0), D),
]
MARKED = (2.0, 5.5)  # when the billboards are orange


def smooth_way(times, points, at):
    """Through all points, without ever going past one and back (Fritsch and Carlson 1980)."""
    step = np.diff(times)[:, None]
    slope = np.diff(points, axis=0) / step
    speed = np.zeros_like(points)
    a, b = slope[:-1], slope[1:]
    w1, w2 = 2 * step[1:] + step[:-1], step[1:] + 2 * step[:-1]
    with np.errstate(divide="ignore", invalid="ignore"):
        speed[1:-1] = np.where(a * b > 0, (w1 + w2) / (w1 / a + w2 / b), 0)
    speed[0] = slope[0]
    i = np.clip(np.searchsorted(times, at, "right") - 1, 0, len(times) - 2)
    h = step[i]
    t = ((at - times[i]) / h[:, 0])[:, None]
    return ((1 + 2 * t) * (1 - t) ** 2 * points[i] + t * (1 - t) ** 2 * h * speed[i] + t * t * (3 - 2 * t) * points[i + 1] + t * t * (t - 1) * h * speed[i + 1])


def main():
    times = np.array([w[0] for w in WAY])
    at = np.arange(0, times[-1], 1 / RATE)
    places, aims = (smooth_way(times, np.array([w[k] for w in WAY], float), at) for k in (1, 2))
    # A little softer, so that nothing starts or stops at once
    soft = np.hanning(41) / np.hanning(41).sum()
    places, aims = (np.stack([np.convolve(np.pad(v[:, k], 20, mode="edge"), soft, "valid") for k in range(3)], 1) for v in (places, aims))
    above = places[:, 1] - ground(places[:, 0], places[:, 2])
    assert above.min() > 1.0, f"{above.min():.1f} m above the ground at second {at[above.argmin()]:.1f}"
    told = [WAY[int(np.searchsorted(times, t, "right")) - 1][3] for t in at]
    rows = ",\n".join("{" + ",".join(f"{v:.3f}" for v in (*p, *a)) + f",{[A, B, C, D].index(tree) + 1}}}" for p, a, tree in zip(places, aims, told))
    trees = ", ".join(f'{{name = "{name}", x = {x}, y = {y}, z = {z}}}' for name, (x, y, z), _ in (A, B, C, D))
    lua = (pathlib.Path(__file__).parent / "scripts" / "film.lua").read_text()
    (PROJECT / "scripts" / "film.lua").write_text(f"local TREES = {{{trees}}}\nlocal MARKED = {{{MARKED[0]}, {MARKED[1]}}}\nlocal WAY = {{\n{rows}\n}}\n" + lua)
    scene = json.loads((PROJECT / "scenes" / "main.scene.json").read_text())
    scene["entities"]["camera"]["script"]["source"] = "scripts/film.lua"
    scene["entities"]["camera"]["camera"] |= {"near": 0.03, "fov": 55}
    scene["entities"]["words"]["text"]["size"] = 30
    (PROJECT / "scenes" / "film.scene.json").write_text(json.dumps(scene))
    run = [KILN, "run", "scenes/film.scene.json", "--headless", "--size", "1920x1080", "--project", PROJECT]
    if LOOKS:
        for second in LOOKS:
            subprocess.run([*run, "--frames", str(max(round(second * RATE), 1)), "--capture", FILM.with_name(f"look_{second:04.1f}.png")], check=True, capture_output=True)
        return
    pipe = PROJECT / "film.y4m"
    pipe.unlink(missing_ok=True)
    os.mkfifo(pipe)
    encoder = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-i", pipe, "-c:v", "libx264", "-preset", "medium", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart", FILM])
    subprocess.run([*run, "--frames", str(len(at)), "--film", pipe], check=True, capture_output=True)
    encoder.wait()
    pipe.unlink()


main()
