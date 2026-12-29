"""Writes Sculta: a Piece collects shapes by what they are made of, and becomes one script and one .glb.

A piece is a single part, so all of it shares one atlas. The name of each Sculta material survives in the .glb, and
tells tools/bake.py how to paint that shape. Its color only shows while a piece has no images yet.
"""
import math

COLORS = {
    "wall": (0.62, 0.60, 0.50), "ceiling": (0.80, 0.79, 0.75), "floor": (0.36, 0.23, 0.13), "attic_floor": (0.40, 0.31, 0.22),
    "timber": (0.45, 0.34, 0.23), "roof_board": (0.38, 0.29, 0.20), "lath": (0.55, 0.43, 0.29), "paint": (0.78, 0.76, 0.70),
    "beadboard": (0.55, 0.60, 0.54), "dark_wood": (0.22, 0.12, 0.07), "pine": (0.55, 0.40, 0.25), "stair": (0.25, 0.14, 0.08),
    "brick": (0.45, 0.20, 0.14), "stone": (0.42, 0.41, 0.39), "siding": (0.72, 0.72, 0.68), "outside_paint": (0.70, 0.70, 0.66),
    "shingle": (0.24, 0.23, 0.22), "deck": (0.42, 0.42, 0.40), "slab": (0.50, 0.49, 0.46), "iron": (0.08, 0.08, 0.08),
    "rust": (0.30, 0.14, 0.07), "enamel": (0.85, 0.84, 0.80), "porcelain": (0.88, 0.87, 0.84), "brass": (0.55, 0.42, 0.18),
    "chrome": (0.60, 0.60, 0.60), "cloth": (0.52, 0.47, 0.38), "glass": (0.60, 0.70, 0.68), "plaster": (0.76, 0.73, 0.67),
    "tile": (0.80, 0.80, 0.74), "paper": (0.60, 0.55, 0.42), "wire": (0.05, 0.05, 0.05), "bulb": (0.80, 0.78, 0.70),
    "cupboard": (0.56, 0.62, 0.54), "worktop": (0.40, 0.26, 0.15), "stove": (0.10, 0.10, 0.10), "door": (0.70, 0.67, 0.58),
    "bark": (0.20, 0.17, 0.14), "grass": (0.42, 0.38, 0.24), "rope": (0.42, 0.35, 0.24), "curtain": (0.66, 0.62, 0.52), "web": (0.70, 0.70, 0.68), "rug": (0.35, 0.14, 0.11),
    "print": (0.70, 0.64, 0.50), "leaf": (0.33, 0.21, 0.11), "china": (0.84, 0.82, 0.76), "wax": (0.78, 0.72, 0.56), "kettle": (0.20, 0.26, 0.34), "face": (0.80, 0.76, 0.64),
    "cover": (0.28, 0.14, 0.11), "pages": (0.70, 0.62, 0.46), "clay": (0.50, 0.28, 0.18), "art": (0.52, 0.46, 0.34), "wool": (0.12, 0.11, 0.10), "linen": (0.66, 0.60, 0.49),
    "knit": (0.36, 0.20, 0.18), "plush": (0.45, 0.32, 0.18),
}


def num(value):
    text = f"{value:.4f}".rstrip("0").rstrip(".")
    return "0" if text in ("-0", "") else text


def tup(values):
    return "(" + ",".join(num(v) for v in values) + ")"


def points(loop):
    return "[" + ",".join(tup(p) for p in loop) + "]"


def box(x0, y0, z0, x1, y1, z1, rot=None):
    """A box between two corners. rot turns it around its own middle, in degrees."""
    size = (abs(x1 - x0), abs(y1 - y0), abs(z1 - z0))
    turn = f",rot={tup(rot)}" if rot else ""
    return f"box({num(size[0])},{num(size[1])},{num(size[2])},at={tup(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))}{turn})"


def prism(loop, low, high, plane="xy"):
    """An outline with thickness. With plane "xz" it is thick along Y, and with "yz" along X."""
    return f'extrude2d({points(loop)},{num(low)},{num(high)},plane="{plane}")'


def bar(a, b, width, depth, up=(0, 0, 1)):
    """A square bar from one point to another, as a sweep."""
    w, d = width / 2, depth / 2
    return f"sweep([({num(-w)},{num(-d)}),({num(w)},{num(-d)}),({num(w)},{num(d)}),({num(-w)},{num(d)})],[{tup(a)},{tup(b)}],up={tup(up)})"


class Piece:
    def __init__(self, name, note, smooth=35):
        self.name, self.note, self.smooth = name, note, smooth
        self.shapes = {}
        self.lines = []    # statements that come before the shapes
        self.finished = []  # names of parts that these statements made, with their kind

    def add(self, kind, *shapes):
        self.shapes.setdefault(kind, []).extend(shapes)

    def line(self, text):
        self.lines.append(text)

    def use(self, kind, part):
        self.finished.append((kind, part))

    def script(self):
        out = [f"# {self.note}", "# Written by tools/make_meshes.py. Change that program, not this file.", 'units("m")', *self.lines]
        parts = []
        paint = lambda kind: f'mat("{kind}",color={tup(COLORS[kind])},roughness=0.8)'
        for kind, part in self.finished:
            out.append(f"{part}_m = {part} | {paint(kind)}".replace(f"{part}_m", f"_m{len(parts)}"))
            parts.append(f"_m{len(parts)}")
        for kind, shapes in self.shapes.items():
            for start in range(0, len(shapes), 200):
                name = f"_m{len(parts)}"
                out.append(f"{name} = [\n    " + ",\n    ".join(shapes[start:start + 200]) + f"\n] | {paint(kind)}")
                parts.append(name)
        whole = parts[0] if len(parts) == 1 else f"union([{', '.join(parts)}])"
        margin = "0.002"
        out.append(f"{self.name} = {whole} | smooth({self.smooth}) | unwrap(margin={margin})")
        return "\n".join(out) + "\n"
