"""The trees from Sculta. They are made as those in games/forest, but as tall as real ones."""
import importlib.util
import math
import pathlib
import sys

FOREST = pathlib.Path(__file__).resolve().parents[2] / "games" / "forest" / "tools"
sys.path.insert(0, str(FOREST))
import kit  # noqa: E402
from kit import Piece, add, polar  # noqa: E402

spec = importlib.util.spec_from_file_location("forest_meshes", FOREST / "make_meshes.py")
forest = importlib.util.module_from_spec(spec)
spec.loader.exec_module(forest)


def birch(name, tall, lean, close):
    """Branches rise from the trunk and hang down at their ends. Close ones carry more and smaller twigs with leaves."""
    p = Piece(name, "A birch", tall, seed=name.removesuffix("_near"))
    way_up = lambda t: (lean * t ** 1.6 * tall, 0.09 * math.sin(t * 7), tall * t)
    p.tube([(0, 0, -0.5)] + [way_up(t) for t in (0.02, 0.2, 0.4, 0.6, 0.8, 1.0)], 0.07 + tall * 0.0075, 0.018, segs=12)
    turn, count = 0, 44
    for i in range(count):
        t = 0.24 + 0.74 * i / (count - 1)
        at = way_up(t)
        turn += 2.4 + p.rng.uniform(-0.3, 0.3)
        long = (0.21 * tall * (1 - t) ** 0.8 * min(1, 0.55 + (t - 0.24) * 3) + 0.5) * p.rng.uniform(0.8, 1.15)
        way = polar(turn, p.rng.uniform(0.45, 0.85))
        mid, far = add(at, way, long * 0.55), add(add(at, way, long), (0, 0, 1), -0.30 * long)
        p.tube([at, mid, far], 0.034 * (1.25 - t), 0.005, segs=5)
        near_ = close and at[2] < close
        sprays = 14 if near_ else 6
        for q in range(sprays):
            k = 0.28 + 0.74 * (q + 0.5) / sprays
            here = add(at, add(mid, at, -1), k / 0.55) if k < 0.55 else add(mid, add(far, mid, -1), (k - 0.55) / 0.45)
            size = p.rng.uniform(0.45, 0.70) if near_ else p.rng.uniform(0.75, 1.05)
            forest.spray(p, here, turn + p.rng.uniform(-1.5, 1.5), p.rng.uniform(-0.9, 0.35), size, size * 0.72, 0.55, 0.35, steps=3, roll=p.rng.uniform(-0.7, 0.7))
    return p


def pieces():
    for end, tall in (("_mid", 0), ("_near", 1)):
        for name, high, spread, layers, bare, close in (("spruce_a", 20, 3.1, 46, 2.4, 8.5), ("spruce_b", 14, 2.5, 36, 1.5, 7.5), ("spruce_c", 6, 1.55, 20, 0.3, 5.0)):
            p = forest.spruce(f"sculta_{name}{end}", high, spread, layers, bare, close * tall)
            yield p
        yield birch(f"sculta_birch_a{end}", 13, 0.04, 9 * tall)
        yield birch(f"sculta_birch_b{end}", 10.5, -0.07, 8 * tall)
    yield forest.fern("fern", 11, 0.7)


def build(job):
    name, sculta, folder = job
    kit.MESHES = pathlib.Path(folder)
    return next(p for p in pieces() if p.name == name).build(sculta)
