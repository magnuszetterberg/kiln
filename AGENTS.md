# Kiln

A 3D game engine operated by LLM agents through text files and one CLI. The full specification is `AI Game Engine Prompt.md`.

## Commands

| Command | What it does |
|---|---|
| `scripts/build` | Configure and build into `build/local` |
| `scripts/test` | Build, then run all tests on this machine's GPU |
| `scripts/format` | Format all sources |
| `scripts/package` | Make archives in `build/package` for people who want to make games, and try them. On Linux, it makes those for Linux and Windows, and needs Docker: it tries them on a bare Ubuntu 24.04 and with Wine. On Windows, it makes the archive for Windows, and on macOS a disk image |
| `scripts/ci` | Format check, plus build and test with every compiler for this platform. Must pass before every commit. On Linux, `--all` also tests the ROS 2 module and the programs for Windows |
| `scripts/ros <command>` | On Linux, run a command in a container with ROS 2 Jazzy, RViz, and a Kiln that is built for ROS 2: `scripts/ros kiln run --ros --project games/depot`. Needs Docker. A window shows on this machine's screen |
| `scripts/performance` | Build, then measure the small scenes in `benchmarks/quick` on this machine's GPU, and fail if a render pass got slower than the numbers kept for that GPU. Takes a minute. Run it after changing `src/kiln/render` |

On Linux, `format` and `ci` run in the Ubuntu 24.04 container from `tools/ci` (needs Docker), with a software Vulkan driver. `ci --all` also builds the ROS 2 module and runs `tests/ros` in a second container with ROS 2 Jazzy, and a third one builds the programs for Windows with MinGW (`cmake/windows-mingw.cmake`), and runs the tests with Wine, except `session`: Wine has no local sockets. On Windows, run from an "x64 Native Tools Command Prompt for VS" with the Vulkan SDK, Ninja and clang-format 18 on the path. On macOS, install what `README.md` lists, and clang-format 18 with `pipx install clang-format==18.1.8`. CI logs are in `build/logs`.

Test settings: `KILN_TEST_DEVICE=<part of name>` picks the GPU, and `KILN_TEST_VALIDATION=0` allows running without the Vulkan validation layers. The window tests only run with `KILN_TEST_WINDOW=1`, because they open a window. `ctest` sets it where a virtual display (`xvfb-run`) is available. On macOS, `kiln_tests` only finds the validation layers of Homebrew with `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib`, which the scripts set. `KILN_TEST_BLENDER=blender` also tests the import of Blender files; do that after changing `src/kiln/blender`.

`build/local/kiln schema` prints every component, file format, and command. `kiln --help` lists the commands.

`docs/architecture.md` explains how the parts work together. `docs/reference.md` is written by `scripts/reference.py`; run it after changing a component, command, file format, or Lua function.

## Layout

* `include/kiln/extension.h`: the C interface for extensions. `docs/extensions.md` says how to change it
* `src/kiln/core`: types used everywhere
* `src/kiln/assets`: mesh, animation, image, and sound files, and the cache that reloads changed files
* `src/kiln/audio`: the sounds of a game, which follow its ticks, and the mixer that makes them heard
* `src/kiln/platform`: the only place for platform-specific code, one file per platform
* `src/kiln/render`: Vulkan and NVRHI
* `src/kiln/scene`: entities, components, the project, scene, and material formats, and extensions. Each format and component is described once in a `StructType`, which drives parsing, saving, validation, and `kiln schema`
* `src/kiln/sim`: the fixed-tick simulation: Lua scripts, physics, animation, and input
* `src/kiln/ui`: layout, text, and buttons for game UI
* `src/kiln/ros`: robots from URDF files, and the optional ROS 2 node, which is only built with `KILN_ENABLE_ROS2`
* `src/kiln/blender`: turns Blender files into scenes, with a script that runs inside Blender
* `src/kiln/runtime`: the real-time loop that plays a game in a window, the session behind `kiln send`, the recorder behind `--film`, and the player that exported games use
* `src/kiln/cli`: the `kiln` command
* `extensions`: native extensions that games can copy, each with a README. They only know `extension.h`
* `games`: complete sample games. Their tests are part of `scripts/ci`. `depot` is the demo for ROS 2, with a test in `tests/ros`. `showcase` must use every component and script function: `tests/showcase_test.cpp` fails if a new one is missing there
* `.claude/skills`: the steps for building a game, and for changing the engine
* `docs/building-games.md`: how to make a game. Read it before working in `games`, and keep its list of missing features current
* `tests`: unit tests, one file per source module. `tests/ros` starts a game and talks to it as other ROS 2 nodes do. `tests/extensions` has extensions that are examples too
* `tools/package`: the README and the agent instructions that people get with `scripts/package`, where lines can be for one system only, and the bare systems that try the result
* `third_party`: pinned snapshots; never edit them

## Code style

* C++20, no compiler extensions, warnings are errors
* Types are `PascalCase`; functions and variables are `snake_case`; constants are `kPascalCase`; private members end in `_`
* Formatting is defined by `.clang-format`
* Shaders are GLSL in `src/kiln/render/shaders`, compiled into the library at build time. Record rendering choices in `docs/rendering-research.md`
* Functions that can fail return `Result<T>`. An `Error` says what failed and how to fix it. Kiln code does not throw
* Comments explain why, not what
* Rendering tests must end with no validation messages

## Creating meshes

Always use [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1, never Blender or another modeling tool, and never write mesh files by hand. Export `.glb`, and keep the Sculta script next to it. Sculta 0.5.1 is GPL-licensed (later versions are MIT), so it stays an external tool: do not vendor, link, or ship it.

Trees and other plants are the exception: [TreeGen Studio](https://github.com/SamG-Coder/ProcThreeTree) may make them, and its trees look better. `benchmarks/tree_road` shows how, with scripts to adapt. They need its simpler levels and billboards, or a forest is far too slow. TreeGen is MIT-licensed: keep its license next to the trees, and do not vendor it.

## Before every commit

1. Review the diff for correctness, style, and leftovers
2. Run `scripts/ci`, with `--all` before a release, or if the change touches ROS 2, files, windows, or the build. Run `scripts/performance` if the change touches rendering
3. Update the docs the change affects, including `docs/platform-status.md`
