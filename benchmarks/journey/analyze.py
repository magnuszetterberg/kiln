#!/usr/bin/env python3
"""Sums up timelines of the journey: python3 analyze.py <file.csv>..."""

import csv
import sys

STAGES = [("load", 0, 0), ("hangar", 0, 14.5), ("land", 14.5, 34.5), ("climb", 34.5, 50), ("space", 50, 105.9), ("moon", 105.9, 118.9), ("base", 118.9, 126.5)]


def share(values, part):
    values = sorted(values)
    return values[int(part * (len(values) - 1))] if values else 0


def read(path):
    with open(path) as file:
        rows = list(csv.reader(file))
    names = rows[0]
    return names, [dict(zip(names, map(float, row))) for row in rows[1:] if len(row) == len(names)]


for path in sys.argv[1:]:
    names, rows = read(path)
    passes = [name[4:] for name in names if name.startswith("gpu ")]
    print(f"\n{path}: {len(rows)} frames. First frame {rows[0]['cpu'] / 1000:.1f} s, "
          f"most memory {max(r['memory'] for r in rows):.0f} MB, on the GPU {max(r['gpu_memory'] for r in rows):.0f} MB")
    print(f"{'stage':8} {'cpu med':>8} {'cpu p95':>8} {'gpu med':>8} {'gpu p95':>8} {'worst':>9} {'>16.6':>6} {'>50':>4} {'Mtri':>6} {'RAM':>6} {'VRAM':>6}  most expensive passes (GPU, median)")
    for stage, begin, end in STAGES[1:]:
        part = [r for r in rows[1:] if begin <= r["frame"] / 60 < end]
        if not part:
            continue
        slow = [max(r["cpu"], r["gpu"]) for r in part]
        costs = sorted(((share([r["gpu " + p] for r in part], 0.5), p) for p in passes), reverse=True)[:5]
        print(f"{stage:8} {share([r['cpu'] for r in part], .5):8.2f} {share([r['cpu'] for r in part], .95):8.2f} {share([r['gpu'] for r in part], .5):8.2f} "
              f"{share([r['gpu'] for r in part], .95):8.2f} {max(slow):9.1f} {sum(s > 16.6 for s in slow):6} {sum(s > 50 for s in slow):4} "
              f"{share([r['triangles'] for r in part], .5) / 1e6:6.2f} {part[-1]['memory']:6.0f} {part[-1]['gpu_memory']:6.0f}  "
              + ", ".join(f"{p} {c:.1f}" for c, p in costs))
    print("longest stalls (second: total ms = simulate + collect + render, of that upload; VRAM before -> after)")
    for r in sorted(rows[1:], key=lambda r: -r["cpu"])[:8]:
        before = rows[int(r["frame"]) - 1]
        print(f"  {r['frame'] / 60:6.2f}: {r['cpu']:8.0f} = {r['simulate']:7.0f} + {r['collect']:7.0f} + {r['render']:6.0f}, {r['cpu prepare']:6.0f}; {before['gpu_memory']:.0f} -> {r['gpu_memory']:.0f}")
    stalled = sum(r["cpu"] for r in rows[1:] if r["cpu"] > 50)
    print(f"  all stalls over 50 ms together: {stalled / 1000:.1f} s")
