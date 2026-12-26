#!/usr/bin/env python3
"""Developer commands for Kiln: build, test, format, ci. Same behavior on Windows and Linux."""

import argparse
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
IMAGE = "kiln-ci:local"
IN_CONTAINER = os.environ.get("KILN_CONTAINER") == "1"


def run(command, log=None):
    """Runs a command in the repo root. With a log file, output goes there instead of the terminal."""
    if log is None:
        return subprocess.run(command, cwd=ROOT).returncode
    with open(log, "a", encoding="utf-8") as out:
        return subprocess.run(command, cwd=ROOT, stdout=out, stderr=subprocess.STDOUT).returncode


def build(name, compiler=None, jobs=None, log=None):
    folder = BUILD / name
    configure = ["cmake", "-S", ".", "-B", str(folder), "-G", "Ninja"]
    if compiler:
        configure += [f"-DCMAKE_C_COMPILER={compiler[0]}", f"-DCMAKE_CXX_COMPILER={compiler[1]}"]
    compile_ = ["cmake", "--build", str(folder)] + (["-j", str(jobs)] if jobs else [])
    return run(configure, log) or run(compile_, log)


def test(name, log=None):
    return run(["ctest", "--test-dir", str(BUILD / name), "--output-on-failure", "-j", "4"], log)


def benchmark(name, log):
    """Compares the frame times of a small scene with the first run on this machine."""
    program = BUILD / name / ("kiln.exe" if os.name == "nt" else "kiln")
    baselines = BUILD / "benchmarks"
    baselines.mkdir(exist_ok=True)
    command = [program, "benchmark", "--project", ROOT / "games" / "blocks", "--size", "320x180",
               "--frames", "60", "--threshold", "50", "--baseline", baselines / f"{name}.json"]
    # Another program may have been busy, so only a slow result that stays slow counts.
    for _ in range(3):
        code = run(command, log)
        if code == 0:
            break
    return code


def sources():
    return [str(p.relative_to(ROOT)) for d in ("src", "tests") for p in sorted((ROOT / d).rglob("*"))
            if p.suffix in (".h", ".cpp")]


def format_(check, log=None):
    flags = ["--dry-run", "--Werror"] if check else ["-i"]
    return run(["clang-format", *flags, *sources()], log)


def in_container(arguments):
    """Runs this script inside the Ubuntu 24.04 image, which has the software Vulkan driver."""
    if run(["docker", "build", "-q", "-t", IMAGE, "tools/ci"], os.devnull):
        print("ci: cannot build the CI image; run `docker build tools/ci` to see why", file=sys.stderr)
        return 1
    return run(["docker", "run", "--rm", "--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp",
                "-e", "KILN_CONTAINER=1", "-v", f"{ROOT}:/kiln", IMAGE,
                "python3", "scripts/dev.py", *arguments])


def ci():
    if sys.platform == "win32":
        compilers = {"windows-msvc": ("cl", "cl")}
    else:
        compilers = {"linux-gcc": ("gcc", "g++"), "linux-clang": ("clang", "clang++")}
    jobs = max(1, (os.cpu_count() or 2) // len(compilers) - 1)
    logs = BUILD / "logs"
    logs.mkdir(parents=True, exist_ok=True)

    def build_and_test(name, log):
        return build(name, compilers[name], jobs, log) or test(name, log)

    steps = {name: build_and_test for name in compilers}
    steps["format"] = lambda name, log: format_(check=True, log=log)

    def step(name):
        log = logs / f"{name}.log"
        log.write_text("", encoding="utf-8")
        start = time.monotonic()
        return name, steps[name](name, log), time.monotonic() - start, log

    failed = False
    with ThreadPoolExecutor(len(steps)) as pool:
        for name, code, seconds, log in pool.map(step, steps):
            print(f"{'ok  ' if code == 0 else 'FAIL'} {name} {seconds:.1f}s")
            if code:
                failed = True
                print("\n".join(log.read_text(encoding="utf-8", errors="replace").splitlines()[-40:]))
    if failed:
        return 1
    first = next(iter(compilers))
    program = BUILD / first / ("kiln.exe" if os.name == "nt" else "kiln")
    if run([sys.executable, ROOT / "scripts" / "reference.py", program, "--check"]):
        return 1
    # On its own, so that nothing else takes time away from it.
    log = logs / "benchmark.log"
    log.write_text("", encoding="utf-8")
    code = benchmark(first, log)
    print(f"{'ok  ' if code == 0 else 'FAIL'} benchmark")
    if code:
        print("\n".join(log.read_text(encoding="utf-8", errors="replace").splitlines()[-10:]))
    return code


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["build", "test", "format", "ci"])
    command = parser.parse_args().command
    if sys.platform.startswith("linux") and not IN_CONTAINER and command in ("format", "ci"):
        return in_container([command])
    if command == "ci":
        return ci()
    if command == "format":
        return format_(check=False)
    return build("local") or (test("local") if command == "test" else 0)


if __name__ == "__main__":
    sys.exit(main())
