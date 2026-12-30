"""Looks for surfaces that would flicker: two pieces with faces in the same plane, looking the same way, on top of each other.

usage: check.py. Only the fixed house is checked, since furniture stands on its own.
"""
import json
import pathlib
import sys

import numpy as np

from bake import Mesh

ROOT = pathlib.Path(__file__).resolve().parent.parent
NEAR = 0.0004  # meters between planes that count as the same


def main():
    entities = json.loads((ROOT / "scenes/main.scene.json").read_text())["entities"]
    names = [n for n, e in entities.items() if "mesh" in e and "transform" not in e and not n.startswith(("curl_", "rubble_"))]
    tris, normals, owner = [], [], []
    for i, name in enumerate(names):
        mesh = Mesh(ROOT / entities[name]["mesh"]["source"])
        keep = mesh.area > 2e-5
        tris.append(mesh.p[mesh.t][keep]), normals.append(mesh.face[keep]), owner.append(np.full(keep.sum(), i))
    tris, normals, owner = np.concatenate(tris), np.concatenate(normals), np.concatenate(owner)
    away = np.einsum("ij,ij->i", tris[:, 0], normals)
    found = {}
    for half in (0, 0.5):  # two grids, so that no pair is split by a border
        key = np.concatenate([np.round(normals * 200), np.floor(away / (NEAR * 2) + half)[:, None]], axis=1).astype(np.int64)
        _, group = np.unique(key, axis=0, return_inverse=True)
        group = group.reshape(-1)
        order = np.argsort(group, kind="stable")
        for some in np.split(order, np.nonzero(np.diff(group[order]))[0] + 1):
            if len(some) < 2 or len(np.unique(owner[some])) < 2:
                continue
            n = normals[some[0]]
            u = np.cross(n, [0.31, 0.52, 0.79])
            u /= np.linalg.norm(u)
            flat = np.stack([tris[some] @ u, tris[some] @ np.cross(n, u)], axis=2)
            low, high = flat.min(axis=1), flat.max(axis=1)
            weights = np.array([[1, 1, 1], [4, 1, 1], [1, 4, 1], [1, 1, 4], [4, 4, 1], [1, 4, 4], [4, 1, 4]]) / np.array([3, 6, 6, 6, 9, 9, 9])[:, None]
            samples = np.einsum("sk,nkd->nsd", weights, flat)
            for a in range(len(some)):
                others = np.nonzero((owner[some] != owner[some[a]]) & (low < high[a]).all(axis=1) & (high > low[a]).all(axis=1))[0]
                for b in others:
                    p, q, r = flat[b]
                    whole = (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])
                    s = samples[a]
                    w1 = ((s[:, 0] - p[0]) * (r[1] - p[1]) - (s[:, 1] - p[1]) * (r[0] - p[0])) / whole
                    w2 = ((q[0] - p[0]) * (s[:, 1] - p[1]) - (q[1] - p[1]) * (s[:, 0] - p[0])) / whole
                    hit = (w1 > 0.01) & (w2 > 0.01) & (w1 + w2 < 0.99)
                    if hit.any():
                        pair = tuple(sorted((names[owner[some[a]]], names[owner[some[b]]])))
                        spot = weights[hit.argmax()] @ tris[some[a]]
                        found.setdefault(pair, []).append((spot, n))
    for pair, spots in sorted(found.items()):
        (x, y, z), n = spots[0]
        print(f"{pair[0]} and {pair[1]}: {len(spots)} places, such as ({x:.2f}, {y:.2f}, {z:.2f}), facing ({n[0]:.1f}, {n[1]:.1f}, {n[2]:.1f})")
    print(f"{len(tris)} triangles of {len(names)} pieces, {len(found)} pairs that share a plane")
    sys.exit(len(found) > 0)


main()
