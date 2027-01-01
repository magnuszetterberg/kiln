"""Measures what the trees cost, with Kiln's own benchmark. usage: measure.py <kiln program> <folder made by make.py> [name...]

Each run drives the same part of the road. They run one after the other, because two at once would slow each other down.
"""
import json
import pathlib
import subprocess
import sys
import tempfile

KILN, PROJECT = (str(pathlib.Path(a).resolve()) for a in sys.argv[1:3])
# The keys that are pressed at the start, see visit.lua. Billboards are on unless B is pressed
RUNS = {f"{view}, {maker}, {'billboards' if far else 'meshes'}": [key] + ([] if far else ["b"]) + (["h"] if view == "high" else [])
        for view in ("road", "high") for maker, key in (("sculta", "2"), ("treegen", "3")) for far in (False, True)}
FRAMES = 200


def measure(keys):
    with tempfile.NamedTemporaryFile("w", suffix=".txt") as file:
        file.write("".join(f"{2 + i * 2} press {key}\n{3 + i * 2} release {key}\n" for i, key in enumerate(keys)))
        file.flush()
        run = subprocess.run([KILN, "benchmark", "--project", PROJECT, "--size", "1920x1080", "--frames", str(FRAMES), "--input", file.name, "--json"], capture_output=True, text=True)
    if run.returncode:
        sys.exit(run.stdout + run.stderr)
    return json.loads(run.stdout)


if __name__ == "__main__":
    shown = ("gbuffer", "shadows", "shadow tiles", "sky", "occlusion")
    print(f"{'milliseconds of the GPU':34} median   p95  slowest | " + "  ".join(f"{name:>12}" for name in shown) + "  | million triangles, CPU")
    for name in sys.argv[3:] or RUNS:
        found = measure(RUNS[name])
        gpu = found["gpu"]
        print(f"{name:34} {gpu['median']:6.1f} {gpu['p95']:5.1f} {gpu['slowest']:8.1f} | " + "  ".join(f"{found['passes'][p]['gpu']['median']:5.1f} /{found['passes'][p]['gpu']['p95']:5.1f}" for p in shown)
              + f"  | {found['triangles'] / 1e6:5.1f}, {found['cpu']['median']:.1f}", flush=True)
