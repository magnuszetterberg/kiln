#!/usr/bin/env python3
"""Developer commands for Kiln: build, test, format, ci, package, performance, ros. Same behavior on every platform."""

import argparse
import json
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
IMAGE = "kiln-ci:local"
ROS_IMAGE = "kiln-ros2:local"
ROS_DESKTOP_IMAGE = "kiln-ros2-desktop:local"
WINDOWS_IMAGE = "kiln-windows:local"
PACKAGE_IMAGE = "kiln-package:local"
PACKAGE_WINDOWS_IMAGE = "kiln-package-windows:local"
PACKAGE_BUILDS = {"linux": "linux-gcc", "windows": "windows-msvc", "macos": "macos-clang"}
# On Linux, for Windows.
MINGW_BUILD = "windows-mingw"
MINGW = "-DCMAKE_TOOLCHAIN_FILE=cmake/windows-mingw.cmake"
# Momentum and house are left out, because each is about as large as all others together.
PACKAGED_GAMES = ("blocks", "brawler", "drone", "rally", "showcase")
MOLTEN_VK = "libMoltenVK.dylib"
QUICK = ROOT / "benchmarks" / "quick"
# A pass counts as slower or faster if it changed by more than this share, and by more than this many
# milliseconds. Less than that is what two runs of the same program differ by.
PERFORMANCE_SHARE = 0.1
PERFORMANCE_MS = 0.1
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


def test(name, log=None, options=(), before=()):
    return run([*before, "ctest", "--test-dir", str(BUILD / name), "--output-on-failure", "-j", "4", *options], log)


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


def measure(scene):
    """The GPU time of a frame of a scene and of its render passes, as medians in milliseconds."""
    program = BUILD / "local" / ("kiln.exe" if os.name == "nt" else "kiln")
    command = [program, "benchmark", f"scenes/{scene}.scene.json", "--project", QUICK,
               "--frames", "120", "--size", "1920x1080"]
    if device := os.environ.get("KILN_TEST_DEVICE"):
        command += ["--gpu", device]
    done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
    try:
        result = json.loads(done.stdout)
    except ValueError:
        sys.exit(f"performance: cannot measure {scene}\n{done.stderr.strip()}")
    times = {"frame": result["gpu"]["median"]}
    for name, time in result["passes"].items():
        # Passes that do nothing in a scene only add noise.
        if time["gpu"]["median"] >= 0.05:
            times[name] = time["gpu"]["median"]
    return result["device"], times


def changes(times, before, least=1.0):
    """The parts of a scene that got slower, and those that got faster."""
    slower, faster = [], []
    for name in before | times:
        # A pass that is missing on one side took next to nothing there.
        old, new = before.get(name, 0.0), times.get(name, 0.0)
        if abs(new - old) <= least * max(PERFORMANCE_MS, old * PERFORMANCE_SHARE):
            continue
        share = f" ({(new / old - 1) * 100:+.0f}%)" if old else ""
        (slower if new > old else faster).append(f"{name} {old:.2f} -> {new:.2f} ms{share}")
    return slower, faster


def performance(update):
    """Measures small scenes on this machine's GPU, and compares them with the numbers kept for it."""
    scenes = sorted(file.name.removesuffix(".scene.json") for file in (QUICK / "scenes").glob("*.scene.json"))
    device, first = measure(scenes[0])
    name = re.sub(r"[^a-z0-9]+", "-", device.lower()).strip("-")
    file = QUICK / "baselines" / f"{name}.json"
    known = json.loads(file.read_text(encoding="utf-8"))["scenes"] if file.exists() else {}
    print(f"{device}, 1920x1080, GPU time of a frame in ms")
    results, failed, changed = {}, False, False
    for scene in scenes:
        times = first if scene == scenes[0] else measure(scene)[1]
        before = known.get(scene)
        if before is None:
            results[scene] = times
            changed = True
            print(f"  {scene:14}{times['frame']:8.2f}  new")
            continue
        # Another program may have used the GPU, so only what stays slow counts.
        for _ in range(2):
            if not changes(times, before)[0]:
                break
            again = measure(scene)[1]
            times = {part: min(time, again.get(part, time)) for part, time in times.items()}
        slower, faster = changes(times, before)
        # The numbers of the other scenes stay, so that the file only changes where the time did.
        # Half as much is enough for that, or a pass could get slower in several small steps.
        moved = update and any(changes(times, before, least=0.5))
        results[scene] = times if moved else before
        changed = changed or moved
        failed = failed or bool(slower) and not update
        print(f"  {scene:14}{times['frame']:8.2f}  was {before['frame']:.2f}" + ("  updated" if moved else ""))
        for line in slower:
            print(f"      SLOWER  {line}")
        for line in faster:
            print(f"      faster  {line}")
    if changed:
        lines = ",\n".join(f"    {json.dumps(scene)}: {json.dumps(times)}" for scene, times in results.items())
        file.parent.mkdir(exist_ok=True)
        file.write_text(f'{{\n  "device": {json.dumps(device)},\n  "scenes": {{\n{lines}\n  }}\n}}\n',
                        encoding="utf-8")
        print(f"wrote {file.relative_to(ROOT)}")
    if failed:
        print("performance: something got slower. Make it faster, or run `scripts/performance --update` "
              "if it has to cost this much, and say why in the commit", file=sys.stderr)
    return int(failed)


def sources():
    return [str(p.relative_to(ROOT)) for d in ("extensions", "include", "src", "tests")
            for p in sorted((ROOT / d).rglob("*")) if p.suffix in (".h", ".c", ".cpp")]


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


def ci(everything=False):
    """On Linux, everything but the benchmark runs at the same time, in one container each. ROS 2 and the
    programs for Windows are only for releases, and for changes that touch them."""
    if sys.platform != "linux" or IN_CONTAINER:
        return ci_checks() or ci_benchmark()
    steps = [(["ci-checks"],)]
    if everything:
        steps += [(["ci-ros"], ROS_IMAGE, "tools/ci/ros2.Dockerfile"),
                  (["ci-windows"], WINDOWS_IMAGE, "tools/ci/windows.Dockerfile")]
    with ThreadPoolExecutor(len(steps)) as pool:
        failed = list(pool.map(lambda step: in_container(*step), steps))
    return max(failed) or in_container(["ci-benchmark"])


def ci_ros():
    """Builds the optional ROS 2 module, and lets other nodes talk to a running game."""
    log = new_log("linux-ros2")
    start = time.monotonic()
    code = build("linux-ros2", None, container_jobs(), log, ["-DKILN_ENABLE_ROS2=ON"]) or test(
        "linux-ros2", log, ["-R", "^ros", "--no-tests=error"])
    return report("linux-ros2", code, log, time.monotonic() - start)


def ci_windows():
    """Builds the programs for Windows with MinGW, and tests them with Wine."""
    log = new_log(MINGW_BUILD)
    start = time.monotonic()
    # Wine only makes its folder inside one of the same user. It is set up once, before tests that run
    # at the same time all want to do that.
    Path(os.environ["WINEPREFIX"]).parent.mkdir(parents=True, exist_ok=True)
    code = (build(MINGW_BUILD, None, container_jobs(), log, [MINGW]) or run(["wineboot", "-i"], log)
            or run(["wineserver", "-w"], log)
            # Wine has no local sockets, which `kiln run --listen` needs. Windows 10 and later do.
            or test(MINGW_BUILD, log, ["-E", "^session$"],
                    ["xvfb-run", "-a", "-s", "-screen 0 1280x1024x24 -noreset"]))
    return report(MINGW_BUILD, code, log, time.monotonic() - start)


def container_jobs():
    """Of the processors for each of the builds that run at the same time: two compilers, ROS 2, and Windows."""
    return max(1, (os.cpu_count() or 2) // 4)


def build_ros():
    """Inside the container: Kiln with the ROS 2 module, as `scripts/ros` starts it."""
    log = new_log("ros-build")
    code = build("linux-ros2", None, None, log, ["-DKILN_ENABLE_ROS2=ON"])
    return report("ros-build", code, log) if code else 0


def ros(command):
    """Runs a command in the ROS 2 container, with the screen, the GPU, and the network of this computer."""
    if sys.platform != "linux":
        print("ros: this needs Linux with Docker. Elsewhere, build Kiln with -DKILN_ENABLE_ROS2=ON in a shell with ROS 2 Jazzy",
              file=sys.stderr)
        return 1
    if not command:
        print("ros: name a command, such as `scripts/ros kiln run --ros --project games/depot`", file=sys.stderr)
        return 1
    if in_container(["build-ros"], ROS_IMAGE, "tools/ci/ros2.Dockerfile"):
        return 1
    if run(["docker", "build", "-q", "-t", ROS_DESKTOP_IMAGE, "-f", "tools/ci/ros2-desktop.Dockerfile",
            "tools/ci"], os.devnull):
        print("ros: cannot build the image; run `docker build -f tools/ci/ros2-desktop.Dockerfile tools/ci` to see why",
              file=sys.stderr)
        return 1
    options = ["--rm", "-i", "--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp", "-e", "KILN_CONTAINER=1",
               "-v", f"{ROOT}:/kiln",
               # Nodes on other computers only find this one on its own network.
               "--network", "host", "--ipc", "host"]
    if sys.stdin.isatty():
        options.append("-t")
    for name in ("ROS_DOMAIN_ID", "ROS_AUTOMATIC_DISCOVERY_RANGE", "ROS_STATIC_PEERS", "RMW_IMPLEMENTATION",
                 "KILN_TEST_DEVICE"):
        if name in os.environ:
            options += ["-e", name]
    if os.environ.get("DISPLAY"):
        options += ["-e", "DISPLAY", "-e", "XDG_SESSION_TYPE=x11", "-v", "/tmp/.X11-unix:/tmp/.X11-unix"]
        authority = os.environ.get("XAUTHORITY")
        if authority and os.path.isfile(authority):
            options += ["-e", "XAUTHORITY=/tmp/.Xauthority", "-v", f"{authority}:/tmp/.Xauthority:ro"]
    # The image only has a software Vulkan driver, which the other containers want. Use the GPU if Docker can.
    runtimes = subprocess.run(["docker", "info", "--format", "{{json .Runtimes}}"], capture_output=True,
                              text=True).stdout
    software = "export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json; "
    if "nvidia" in runtimes:
        options += ["--gpus", "all", "-e", "NVIDIA_DRIVER_CAPABILITIES=all"]
        software = "unset VK_DRIVER_FILES; "
    elif os.path.isdir("/dev/dri"):
        options += ["--device", "/dev/dri"]
        software = "unset VK_DRIVER_FILES; "
    inside = software + "source /opt/ros/jazzy/setup.bash; PATH=/kiln/build/linux-ros2:$PATH; exec \"$@\""
    return subprocess.run(["docker", "run", *options, ROS_DESKTOP_IMAGE, "bash", "-c", inside, "ros", *command],
                          cwd=ROOT).returncode


def compilers():
    if sys.platform == "win32":
        return {"windows-msvc": ("cl", "cl")}
    if sys.platform == "darwin":
        return {"macos-clang": ("clang", "clang++")}
    return {"linux-gcc": ("gcc", "g++"), "linux-clang": ("clang", "clang++")}


def ci_checks():
    jobs = container_jobs() if IN_CONTAINER else max(1, (os.cpu_count() or 2) // len(compilers()))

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


def package_text(file, system, version):
    """Reads a text for the package. Lines that start with @linux@, @windows@, or @macos@ are only for that system."""
    lines = (ROOT / "tools" / "package" / file).read_text(encoding="utf-8").splitlines(keepends=True)
    mine = f"@{system}@"
    kept = [line.removeprefix(mine) for line in lines
            if line.startswith(mine) or not line.startswith(("@linux@", "@windows@", "@macos@"))]
    return "".join(kept).replace("@VERSION@", version)


def package():
    """Makes the archive for this system, and on Linux also the one for Windows."""
    systems = {"linux": ("linux", "windows"), "win32": ("windows",), "darwin": ("macos",)}
    if sys.platform not in systems:
        print("package: only works on Linux, Windows, and macOS", file=sys.stderr)
        return 1
    if sys.platform != "linux":
        return build_package() or package_for(*systems[sys.platform])
    # The one for Linux is built on the oldest system that it has to run on.
    with ThreadPoolExecutor(2) as pool:
        windows = pool.submit(in_container, ["build-package-windows"], WINDOWS_IMAGE, "tools/ci/windows.Dockerfile")
        linux = pool.submit(in_container, ["build-package"])
        if any([step.result() for step in (linux, windows)]):
            return 1
        return max(pool.map(package_for, systems["linux"]))


def package_for(system):
    """Makes an archive with everything that somebody needs to make games, and tries it out."""
    windows, suffix = system == "windows", ".exe" if system == "windows" else ""
    cross = windows and sys.platform == "linux"
    programs = [f"kiln{suffix}", f"kiln_player{suffix}"]
    project = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\(kiln VERSION ([\d.]+)", project)[1]
    name = f"kiln-{version}-{system}-{'arm64' if platform.machine() == 'arm64' else 'x64'}"
    folder = BUILD / "package"
    target = folder / name
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    for file in (*programs, "licenses.txt"):
        shutil.copy2(BUILD / (MINGW_BUILD if cross else PACKAGE_BUILDS[system]) / file, target / file)
    # Without debug information, it has a tenth of the size. Visual C++ keeps that in another file, and
    # programs from MinGW are built without.
    if not windows and run(["strip", *(target / program for program in programs)]):
        return 1
    if system == "macos" and add_molten_vk(target, programs):
        return 1
    for file in ("README.md", "AGENTS.md", "CLAUDE.md"):
        (target / file).write_bytes(package_text(file, system, version).encode())
    paths = ["docs/building-games.md", "docs/reference.md", "docs/extensions.md", "include",
             "extensions", "tests/extensions", ".claude/skills/build-kiln-game",
             *(f"games/{game}" for game in PACKAGED_GAMES)]
    # Only what is in Git, so that nothing private slips in.
    listed = subprocess.run(["git", "ls-files", "-z", *paths], cwd=ROOT, capture_output=True, check=True)
    for path in filter(None, listed.stdout.decode().split("\0")):
        (target / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / path, target / path)
    shutil.copy2(ROOT / "LICENSE", target / "LICENSE")
    homes = {str(Path.home()).lower().encode(), Path.home().as_posix().lower().encode()}
    for path in filter(Path.is_file, target.rglob("*")):
        content = path.read_bytes().lower()
        if any(home in content for home in homes):
            print(f"package: this names your home folder: {path}", file=sys.stderr)
            return 1
        if cross and path.name in programs and (b"libstdc++-6.dll" in content or b"libgcc_s" in content
                                                or b"libwinpthread" in content):
            print(f"package: this needs a library of MinGW, which others do not have: {path}", file=sys.stderr)
            return 1
        if path.name in programs and (b"vcruntime140" in content or b"msvcp140" in content):
            print(f"package: this needs the Visual C++ runtime, which others may not have: {path}",
                  file=sys.stderr)
            return 1
    if cross and "= MinGW-w64 =" not in (target / "licenses.txt").read_text(encoding="utf-8"):
        print("package: the license of MinGW-w64 is missing", file=sys.stderr)
        return 1
    name = f"package-{system}"
    log = new_log(name)
    archive = pack(target, system)
    tries = {"linux": try_on_linux, "windows": try_with_wine if cross else try_on_windows, "macos": try_on_macos}
    code = tries[system](archive, log)
    if report(name, code, log):
        return code
    print(f"{archive.relative_to(ROOT)}, {archive.stat().st_size / 1e6:.0f} MB")
    return 0


def add_molten_vk(target, programs):
    """macOS has no Vulkan, so the package brings MoltenVK along. Changed programs need a new signature."""
    prefix = subprocess.run(["brew", "--prefix", "molten-vk"], capture_output=True, text=True).stdout.strip()
    library = Path(prefix) / "lib" / MOLTEN_VK
    if not prefix or not library.is_file():
        print("package: MoltenVK is missing; run `brew install molten-vk`", file=sys.stderr)
        return 1
    shutil.copy(library, target / MOLTEN_VK)
    (target / MOLTEN_VK).chmod(0o755)
    if "= MoltenVK =" not in (target / "licenses.txt").read_text(encoding="utf-8"):
        print("package: the license of MoltenVK is missing; delete build/macos-clang and try again", file=sys.stderr)
        return 1
    return run(["codesign", "--force", "--sign", "-", *(target / file for file in (*programs, MOLTEN_VK))])


def pack(target, system):
    """Makes the kind of archive that each system can open without other programs."""
    if system == "macos":
        archive = target.with_name(f"{target.name}.dmg")
        with tempfile.TemporaryDirectory(prefix="kiln-") as folder:
            # The image shows one folder, which can be dragged to where it can stay.
            shutil.copytree(target, Path(folder) / target.name)
            if run(["hdiutil", "create", "-quiet", "-ov", "-format", "UDZO", "-volname", "Kiln",
                    "-srcfolder", folder, archive]):
                sys.exit("package: cannot make the disk image")
        return archive
    if system == "windows":
        archive = target.with_name(f"{target.name}.zip")
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as out:
            for path in sorted(filter(Path.is_file, target.rglob("*"))):
                out.write(path, path.relative_to(target.parent))
        return archive

    def anonymous(entry):
        entry.uid = entry.gid = 0
        entry.uname = entry.gname = ""
        return entry

    archive = target.with_name(f"{target.name}.tar.gz")
    with tarfile.open(archive, "w:gz") as out:
        out.add(target, target.name, filter=anonymous)
    return archive


# What a new user does, following the README. Runs in the unpacked folder.
PACKAGE_TRIAL = [
    ["new", "games/orbit"],
    ["validate", "--project", "games/orbit"],
    ["test", "--project", "games/orbit"],
    ["capture", "../orbit.png", "--size", "320x180", "--project", "games/orbit"],
    ["export", "../orbit", "--project", "games/orbit"],
    *(["validate", "--project", f"games/{game}"] for game in PACKAGED_GAMES),
    ["test", "--project", "games/blocks"],
]


def try_on_linux(archive, log):
    """Uses the package on a system that has nothing but a Vulkan driver."""
    if run(["docker", "build", "-q", "-t", PACKAGE_IMAGE, "tools/package"], os.devnull):
        print("package: cannot build an image; run `docker build tools/package` to see why", file=sys.stderr)
        return 1
    script = ["mkdir /tmp/new", "cd /tmp/new", f"tar -xzf /package/{archive.name}", "cd kiln-*",
              'export PATH="$PWD:$PATH" HOME=/tmp/home',
              *(shlex.join(["kiln", *step]) for step in PACKAGE_TRIAL),
              "test -x ../orbit/orbit", "test -s ../orbit/licenses.txt"]
    return run(["docker", "run", "--rm", "--network", "none", "-v", f"{archive.parent}:/package:ro",
                PACKAGE_IMAGE, "sh", "-ec", "\n".join(script)], log)


def try_with_wine(archive, log):
    """Uses the package for Windows in a container that has Wine, but nothing of the compiler."""
    if run(["docker", "build", "-q", "-t", PACKAGE_WINDOWS_IMAGE, "-f", "tools/package/windows.Dockerfile",
            "tools/package"], os.devnull):
        print("package: cannot build an image; run `docker build -f tools/package/windows.Dockerfile tools/package` "
              "to see why", file=sys.stderr)
        return 1
    script = ["mkdir /tmp/new", "cd /tmp/new", f"python3 -m zipfile -e /package/{archive.name} .", "cd kiln-*",
              *(shlex.join(["wine", "kiln.exe", *step]) for step in PACKAGE_TRIAL),
              "wine ../orbit/orbit.exe --headless --frames 10", "test -s ../orbit/licenses.txt"]
    return run(["docker", "run", "--rm", "--network", "none", "-v", f"{archive.parent}:/package:ro",
                PACKAGE_WINDOWS_IMAGE, "sh", "-ec", "\n".join(script)], log)


def try_on_macos(archive, log):
    """Uses the package in a new folder, without the programs and libraries of a developer."""
    with tempfile.TemporaryDirectory(prefix="kiln-") as folder, open(log, "a", encoding="utf-8") as out:
        mount = Path(folder) / "mount"
        unpacked = Path(folder) / archive.stem

        def step(command, cwd=folder, env=None):
            print(*command, file=out, flush=True)
            return subprocess.run(command, cwd=cwd, env=env, stdout=out, stderr=subprocess.STDOUT).returncode

        if step(["hdiutil", "attach", "-quiet", "-nobrowse", "-readonly", "-mountpoint", mount, archive]):
            return 1
        try:
            shutil.copytree(mount / archive.stem, unpacked)
        finally:
            step(["hdiutil", "detach", "-quiet", mount])
        environment = {"PATH": f"{unpacked}:/usr/bin:/bin", "HOME": folder, "TMPDIR": folder}
        for arguments in PACKAGE_TRIAL:
            if code := step([unpacked / "kiln", *arguments], unpacked, environment):
                return code
        app = Path(folder) / "orbit" / "orbit.app"
        return (step(["codesign", "--verify", "--deep", "--strict", app])
                or step([app / "Contents/MacOS/orbit", "--headless", "--frames", "10"], folder, environment))


def try_on_windows(archive, log):
    """Uses the package in a new folder, without the programs of a developer on the path."""
    with tempfile.TemporaryDirectory(prefix="kiln-") as folder, open(log, "a", encoding="utf-8") as out:
        with zipfile.ZipFile(archive) as packed:
            packed.extractall(folder)
        unpacked = Path(folder) / archive.stem
        environment = {**os.environ, "PATH": f"{unpacked};{os.environ['SystemRoot']}\\System32"}
        for step in PACKAGE_TRIAL:
            print("kiln", *step, file=out, flush=True)
            code = subprocess.run([unpacked / "kiln.exe", *step], cwd=unpacked, env=environment,
                                  stdout=out, stderr=subprocess.STDOUT).returncode
            if code:
                return code
        for file in ("orbit.exe", "licenses.txt"):
            if not (Path(folder) / "orbit" / file).is_file():
                print(f"the exported game has no {file}", file=out)
                return 1
    return 0


def build_package():
    name = next(iter(compilers()))
    log = new_log("package-build")
    # The one for Windows is built at the same time on Linux.
    jobs = 2 * container_jobs() if IN_CONTAINER else None
    return report("build", build(name, compilers()[name], jobs, log), log)


def build_package_windows():
    log = new_log("package-build-windows")
    return report("build for Windows", build(MINGW_BUILD, None, 2 * container_jobs(), log, [MINGW]), log)


PARTS = {
    "build-package": build_package,
    "build-package-windows": build_package_windows,
    "ci-checks": ci_checks,
    "ci-ros": ci_ros,
    "ci-windows": ci_windows,
    "ci-benchmark": ci_benchmark,
    "build-ros": build_ros,
}


def main():
    # What follows `ros` belongs to the command in the container, also if it looks like an option of this script.
    if sys.argv[1:2] == ["ros"]:
        return ros(sys.argv[2:])
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", metavar="{build,test,format,ci,package,performance,ros}",
                        choices=["build", "test", "format", "ci", "package", "performance", "ros", *PARTS],
                        help="ros is followed by a command for the ROS 2 container")
    parser.add_argument("--update", action="store_true",
                        help="performance: keep the new numbers for this GPU instead of comparing")
    parser.add_argument("--all", action="store_true",
                        help="ci: on Linux, also test the ROS 2 module, and the programs for Windows with Wine")
    arguments = parser.parse_args()
    command = arguments.command
    if sys.platform == "darwin":
        # Homebrew does not tell the Vulkan loader where the library of the validation layers is.
        os.environ.setdefault("DYLD_FALLBACK_LIBRARY_PATH", "/opt/homebrew/lib:/usr/local/lib:/usr/lib")
    if sys.platform == "linux" and not IN_CONTAINER and command == "format":
        return in_container([command])
    if command == "ci":
        return ci(arguments.all)
    if command == "package":
        return package()
    if command in PARTS:
        return PARTS[command]()
    if command == "format":
        return format_(check=False)
    if command == "performance":
        return build("local") or performance(arguments.update)
    return build("local") or (test("local") if command == "test" else 0)


if __name__ == "__main__":
    sys.exit(main())
