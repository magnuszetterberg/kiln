"""Makes the mesh of the figure in the house: a thin woman in a long dress, with her hair over her face.

    python3 tools/make_ghost.py <sculta>

Nobody sees her for longer than a moment, and only in poor light, so the outline is what counts. Uses the helpers of
games/reef/tools, where the whole part of V is the kind of a shape: 0 cloth, 1 skin, 2 hair.
"""
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent / "reef" / "tools"))
import kit  # noqa: E402

kit.MESHES = HERE / "meshes"
CLOTH, SKIN, HAIR = 0, 1, 2


def ghost():
    p = kit.Piece("house_ghost", "A thin woman in a long dress, 1.78 m tall, with her hair over her face", smooth=60, seed="ghost")
    rng = p.rng
    # Height, half width, half depth, and how far forward: bent neck, sloping shoulders, and a hem that drags on the floor
    rows = [(0.00, 0.285, 0.265, -0.03), (0.06, 0.262, 0.240, -0.02), (0.30, 0.215, 0.190, 0.0), (0.62, 0.172, 0.150, 0.0), (0.92, 0.158, 0.125, 0.0), (1.06, 0.126, 0.098, 0.005),
            (1.20, 0.142, 0.098, 0.01), (1.34, 0.176, 0.092, 0.015), (1.41, 0.168, 0.080, 0.02), (1.46, 0.095, 0.066, 0.03), (1.49, 0.056, 0.055, 0.04)]
    rings = []
    for z, w, d, y in rows:
        fold = 0.11 * max(0, 1 - z / 0.95)
        rings.append((z, [(w * math.cos(a) * (1 + fold * math.sin(9 * a + 3 * z) + 0.5 * fold * math.sin(17 * a)), y + d * math.sin(a) * (1 + fold * math.sin(9 * a + 3 * z) + 0.5 * fold * math.sin(17 * a)))
                          for a in (2 * math.pi * k / 72 for k in range(72))]))
    p.shape("loft([" + ",".join("(" + kit.num(z) + ",[" + ",".join(kit.tup(q) for q in ring) + "])" for z, ring in rings) + "])", CLOTH)
    p.shape("sphere(r=0.1,segs=40) | scale(0.78,0.95,1.22) | translate((0,0.065,1.615))", SKIN)
    p.tube([(0, 0.03, 1.44), (0, 0.05, 1.55)], 0.048, 0.045, SKIN, 14)
    for side in (-1, 1):
        # Arms that hang a little in front of the body, and hands with long fingers
        elbow, wrist = (side * 0.235, 0.0, 1.08), (side * 0.215, 0.075, 0.83)
        p.tube([(side * 0.150, 0.015, 1.385), (side * 0.200, 0.005, 1.28), elbow, wrist], 0.046, 0.034, CLOTH, 14)
        p.tube([wrist, (side * 0.212, 0.088, 0.775)], 0.022, 0.026, SKIN, 10)
        for i in range(4):
            x = side * (0.190 + 0.014 * i)
            p.tube([(x, 0.090 + 0.004 * i, 0.775), (x + side * 0.004, 0.102, 0.715), (x, 0.098 + 0.004 * i, 0.655 + 0.012 * abs(i - 1.5))], 0.0085, 0.005, SKIN, 7)
        p.tube([(side * 0.190, 0.095, 0.805), (side * 0.172, 0.118, 0.745)], 0.0095, 0.006, SKIN, 7)
    # Strands of hair from the crown, most of them over the face
    for i in range(150):
        a = rng.uniform(0, 2 * math.pi)
        wide, deep = 0.086 * math.cos(a), 0.101 * math.sin(a)
        low = 1.20 + rng.uniform(-0.08, 0.14)
        out = rng.uniform(0.98, 1.12)
        top = (wide * 0.25, 0.062 + deep * 0.25, 1.738)
        p.tube([top, (wide * 0.82 * out, 0.063 + deep * 0.82 * out, 1.702), (wide * 1.06 * out, 0.065 + deep * 1.06 * out, 1.60), (wide * 1.08 * out + rng.gauss(0, 0.01), 0.07 + deep * 1.02 * out, 1.45),
                (wide * 1.25 + rng.gauss(0, 0.018), 0.075 + deep * 0.95 + rng.gauss(0, 0.01), low)], 0.0085, 0.002, HAIR, 5)
    return p


if __name__ == "__main__":
    print(ghost().build(Path(sys.argv[1]).resolve()))
