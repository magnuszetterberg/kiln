#!/usr/bin/env python3
"""Writes the parts of these scenes that repeat one thing many times. Run it after changing it."""

import json
import random
from pathlib import Path

HERE = Path(__file__).resolve().parent


def blocks():
    """Boxes on both sides of a street that the camera looks along."""
    random.seed(7)
    copies = []
    while len(copies) < 320:
        x, z = random.uniform(-32, 32), random.uniform(-48, 6)
        if abs(x) < 4.5:
            continue
        size = round(random.uniform(0.6, 3.6), 2)
        copies.append([round(x, 2), size / 2, round(z, 2), round(random.uniform(0, 90), 1), size])
    return {"copies": copies}


def lamps():
    """Point lights without shadows above the street, in every color."""
    entities = {"lamps": {"transform": {}}}
    for row in range(8):
        for column in range(6):
            hue = (row * 6 + column) / 48 * 6
            color = [round(max(0.1, min(1, abs((hue + shift) % 6 - 3) - 1)), 2) for shift in (0, 4, 2)]
            entities[f"lamp_{row}_{column}"] = {
                "parent": "lamps",
                "transform": {"position": [column * 3.2 - 8, 2.2, 6 - row * 5]},
                "light": {"type": "point", "color": color, "intensity": 40, "range": 7, "shadows": False},
            }
    return {"entities": entities}


def write(file, text):
    (HERE / file).write_text(text + "\n", encoding="utf-8")


write("prefabs/blocks.copies.json", json.dumps(blocks()))
# One lamp on each line.
lines = ",\n".join(f"    {json.dumps(name)}: {json.dumps(lamp)}" for name, lamp in lamps()["entities"].items())
write("prefabs/lamps.prefab.json", '{\n  "entities": {\n' + lines + "\n  }\n}")
