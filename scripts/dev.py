#!/usr/bin/env python3
"""Developer commands for Kiln: build, test, format, ci, package. Same behavior on Windows and Linux,
except for package, which only knows Linux."""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
IMAGE = "kiln-ci:local"
ROS_IMAGE = "kiln-ros2:local"
PACKAGE_IMAGE = "kiln-package:local"
# Momentum is left out, because it is larger than all others together.
PACKAGED_GAMES = ("brawler", "drone", "rally", "showcase", "blocks")
IN_CONTAINER = os.environ.get("KILN_CONTAINER") == "1"


def run(command, log=None):
    """Runs a command in the repo root. With a log file, output goes there instead of the terminal."""
    if log is None:
        return subprocess.run(command, cwd=ROOT).returncode
    with open(log, "a", encoding="utf-8") as out:
        return subprocess.run(command, cwd=ROOT, stdout=out, stderr=subprocess.STDOUT).returncode


def build(name, compiler=None, jobs=None, log=None, options=()):
    folder = BUILD / name
    configure = ["cmake", "-S", ".", "-B", str(folder), "-G", "Ninja", *options]
    if compiler:
        configure += [f"-DCMAKE_C_COMPILER={compiler[0]}", f"-DCMAKE_CXX_COMPILER={compiler[1]}"]
    compile_ = ["cmake", "--build", str(folder)] + (["-j", str(jobs)] if jobs else [])
    return run(configure, log) or run(compile_, log)


def test(name, log=None, options=()):
    return run(["ctest", "--test-dir", str(BUILD / name), "--output-on-failure", "-j", "4", *options], log)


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


def in_container(arguments, image=IMAGE, dockerfile="tools/ci/Dockerfile"):
    """Runs this script inside an Ubuntu 24.04 image, which has the software Vulkan driver."""
    if run(["docker", "build", "-q", "-t", image, "-f", dockerfile, "tools/ci"], os.devnull):
        print(f"ci: cannot build an image; run `docker build -f {dockerfile} tools/ci` to see why",
              file=sys.stderr)
        return 1
    return run(["docker", "run", "--rm", "--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp",
                "-e", "KILN_CONTAINER=1", "-v", f"{ROOT}:/kiln", image,
                "python3", "scripts/dev.py", *arguments])


def report(name, code, log, seconds=None, lines=40):
    """Prints the result of a step, and the end of its log if it failed."""
    print(f"{'FAIL' if code else 'ok  '} {name}" + (f" {seconds:.1f}s" if seconds else ""), flush=True)
    if code:
        text = log.read_text(encoding="utf-8", errors="replace")
        print("\n".join(text.splitlines()[-lines:]), flush=True)
    return code


def new_log(name):
    logs = BUILD / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / f"{name}.log"
    log.write_text("", encoding="utf-8")
    return log


def ci():
    """On Linux, everything but the benchmark runs at the same time, in one container each."""
    if sys.platform != "linux" or IN_CONTAINER:
        return ci_checks() or ci_benchmark()
    with ThreadPoolExecutor(2) as pool:
        ros = pool.submit(in_container, ["ci-ros"], ROS_IMAGE, "tools/ci/ros2.Dockerfile")
        checks = pool.submit(in_container, ["ci-checks"])
        failed = [step.result() for step in (checks, ros)]
    return max(failed) or in_container(["ci-benchmark"])


def ci_ros():
    """Builds the optional ROS 2 module, and lets other nodes talk to a running game."""
    log = new_log("linux-ros2")
    start = time.monotonic()
    jobs = max(1, (os.cpu_count() or 2) // 3)
    code = build("linux-ros2", None, jobs, log, ["-DKILN_ENABLE_ROS2=ON"]) or test(
        "linux-ros2", log, ["-R", "^ros", "--no-tests=error"])
    return report("linux-ros2", code, log, time.monotonic() - start)


def compilers():
    if sys.platform == "win32":
        return {"windows-msvc": ("cl", "cl")}
    return {"linux-gcc": ("gcc", "g++"), "linux-clang": ("clang", "clang++")}


def ci_checks():
    # The ROS 2 module is built at the same time on Linux, with the jobs of a third compiler.
    count = len(compilers()) + (1 if IN_CONTAINER else 0)
    jobs = max(1, (os.cpu_count() or 2) // count)

    def build_and_test(name, log):
        return build(name, compilers()[name], jobs, log) or test(name, log)

    steps = {name: build_and_test for name in compilers()}
    steps["format"] = lambda name, log: format_(check=True, log=log)

    def step(name):
        log = new_log(name)
        start = time.monotonic()
        return name, steps[name](name, log), log, time.monotonic() - start

    with ThreadPoolExecutor(len(steps)) as pool:
        failed = [report(*result) for result in pool.map(step, steps)]
    if any(failed):
        return 1
    return run([sys.executable, ROOT / "scripts" / "reference.py", first_program(), "--check"])


def first_program():
    return BUILD / next(iter(compilers())) / ("kiln.exe" if os.name == "nt" else "kiln")


def ci_benchmark():
    """On its own, so that nothing else takes time away from it."""
    log = new_log("benchmark")
    return report("benchmark", benchmark(next(iter(compilers())), log), log, lines=10)


def package():
    """Makes an archive with everything that somebody needs to make games, and tries it out."""
    if sys.platform != "linux":
        print("package: only works on Linux so far", file=sys.stderr)
        return 1
    # Built on the oldest system that it has to run on.
    if in_container(["build-package"]):
        return 1
    version = re.search(r"project\(kiln VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text())[1]
    name = f"kiln-{version}-linux-x64"
    folder = BUILD / "package"
    target = folder / name
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    for file in ("kiln", "kiln_player", "licenses.txt"):
        shutil.copy2(BUILD / "linux-gcc" / file, target / file)
    # Without debug information, it has a tenth of the size.
    if run(["strip", target / "kiln"]):
        return 1
    for file in ("README.md", "AGENTS.md", "CLAUDE.md"):
        text = (ROOT / "tools" / "package" / file).read_text(encoding="utf-8")
        (target / file).write_text(text.replace("@VERSION@", version), encoding="utf-8")
    paths = ["docs/building-games.md", "docs/reference.md", ".claude/skills/build-kiln-game",
             *(f"games/{game}" for game in PACKAGED_GAMES)]
    # Only what is in Git, so that nothing private slips in.
    listed = subprocess.run(["git", "ls-files", "-z", *paths], cwd=ROOT, capture_output=True, check=True)
    for path in filter(None, listed.stdout.decode().split("\0")):
        (target / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / path, target / path)
    if (ROOT / "LICENSE").exists():
        shutil.copy2(ROOT / "LICENSE", target / "LICENSE")
    else:
        print("package: there is no LICENSE, so nobody is told what they may do with Kiln")
    home = str(Path.home()).encode()
    leaks = [path for path in target.rglob("*") if path.is_file() and home in path.read_bytes()]
    if leaks:
        print(f"package: these name your home folder: {', '.join(map(str, leaks))}", file=sys.stderr)
        return 1

    def anonymous(entry):
        entry.uid = entry.gid = 0
        entry.uname = entry.gname = ""
        return entry

    archive = folder / f"{name}.tar.gz"
    with tarfile.open(archive, "w:gz") as out:
        out.add(target, name, filter=anonymous)
    if run(["docker", "build", "-q", "-t", PACKAGE_IMAGE, "tools/package"], os.devnull):
        print("package: cannot build an image; run `docker build tools/package` to see why", file=sys.stderr)
        return 1
    log = new_log("package")
    code = run(["docker", "run", "--rm", "--network", "none", "-v", f"{folder}:/package:ro",
                "-v", f"{ROOT / 'tools' / 'package'}:/check:ro", PACKAGE_IMAGE,
                "sh", "/check/check.sh", f"/package/{archive.name}"], log)
    if report("package", code, log):
        return code
    print(f"{archive.relative_to(ROOT)}, {archive.stat().st_size / 1e6:.0f} MB")
    return 0


def build_package():
    log = new_log("package-build")
    return report("build", build("linux-gcc", compilers()["linux-gcc"], None, log), log)


PARTS = {
    "build-package": build_package,
    "ci-checks": ci_checks,
    "ci-ros": ci_ros,
    "ci-benchmark": ci_benchmark,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", metavar="{build,test,format,ci,package}",
                        choices=["build", "test", "format", "ci", "package", *PARTS])
    command = parser.parse_args().command
    if sys.platform == "linux" and not IN_CONTAINER and command == "format":
        return in_container([command])
    if command == "ci":
        return ci()
    if command == "package":
        return package()
    if command in PARTS:
        return PARTS[command]()
    if command == "format":
        return format_(check=False)
    return build("local") or (test("local") if command == "test" else 0)


if __name__ == "__main__":
    sys.exit(main())
