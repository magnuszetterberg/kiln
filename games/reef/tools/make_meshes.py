"""Builds all meshes. usage: make_meshes.py <sculta program> [name or start of a name...]"""
import concurrent.futures
import os
import sys

import animals
import corals
import fish


def every():
    yield from corals.pieces()
    yield from fish.pieces()
    yield from animals.pieces()


def one(name):
    os.nice(10)
    return next(p for p in every() if p.name == name).build(sys.argv[1])


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    names = [p.name for p in every() if not sys.argv[2:] or any(p.name.startswith(w) for w in sys.argv[2:])]
    with concurrent.futures.ProcessPoolExecutor(max(1, os.cpu_count() // 2)) as pool:
        lines = list(pool.map(one, names))
    print("\n".join(lines))
    sys.exit(any("FAILED" in line for line in lines))
