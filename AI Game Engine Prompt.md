# Kiln: AI Game Engine

Build Kiln, a production-grade, simple and straightforward 3D game engine for Windows and Linux (Ubuntu 24+), with macOS as a secondary target. It must be stable, fully tested, and real-world deployable. No hacks, no shortcuts.

This engine has no graphical editor. Games are authored entirely by LLM agents through text files and a command-line tool. The only window the engine ever opens is the game itself.

## Core principle: an engine operated by LLMs

Every design decision should make an agent faster and more reliable at building a game. There is no GUI to fall back on, so anything an agent cannot do through files and commands does not exist.

### Authoring through text

* All authored data is human-readable, diffable text: scenes, prefabs, materials, input maps, project settings, and scripts
* Formats are compact and predictable: stable key order, defaults omitted, one obvious way to express each thing, so files are cheap to read and safe to edit
* Entities and assets are referenced by stable names or paths, never by opaque generated IDs an agent would have to look up
* Every format has a published schema

### One command-line tool

A single CLI, `kiln`, is the entire toolchain. It covers:

* Project: create a new project from a template, add scenes and scripts
* Assets: import meshes, textures, and HDRIs
* Validate: check a project, scene, or script for errors without running it, in well under a second
* Run: start a game windowed or headless
* Inspect: list entities, print a component, summarize a scene, query the running game
* Capture: save any render target to a file
* Test: run the project's tests
* Export: build the distributable game

### Creating meshes

* When asked to create a mesh, always use Sculta (https://github.com/wrong-nebula/sculta), a command-line mesh modeler made for LLM agents. Do not use Blender or any other modeling tool, and do not write mesh files by hand
* Keep the Sculta script in the project next to the exported `.glb`, so the mesh can be changed and rebuilt from text
* Import the `.glb` through the normal asset pipeline
* Pin the Sculta version, as it changes quickly between releases
* Sculta 0.5.1 is GPL-licensed: use it only as an external tool, and never vendor it, link it into the engine, or ship it with an exported game

### Efficient for agents

* Self-describing: `--help` on every command, plus a command that prints the full schema of all components, file formats, commands, and the scripting API as JSON, generated from the engine itself so it can never be out of date
* Output is concise by default, with a `--json` flag on every command for machine-readable results; no banners, progress spam, or repeated warnings
* Errors state what failed, the file and line, and how to fix it, and suggest the closest valid name on a typo
* Non-zero exit code on any failure
* Batch mode: run many commands in one invocation, and apply many edits in one call
* Persistent session: a running game or headless instance accepts commands over local IPC, so an agent can iterate without paying startup cost each time
* Hot reload of scripts, scenes, materials, and assets in a running instance
* Queries that avoid needing an image: e.g. list visible entities with their screen-space bounds, raycast from a screen point, report what is under the camera
* Captures can be requested at low resolution or cropped, to keep images small when an agent does need to look

### Fast iteration on the engine itself

* One command each to configure, build, and test the engine (e.g. `scripts/build`, `scripts/test`), identical on Windows and Linux
* Fast incremental builds: small focused files, minimal header dependencies, precompiled headers, vendored and pinned third-party libraries
* Docs live in the repo and stay current: architecture overview, file format reference, scripting API reference, CLI reference, and a short "how to build a game with this engine" guide written for an LLM reader

## Headless mode (key feature)

Any game or scene must be able to run with no window and no display server, while the full renderer still runs and its output stays accessible.

* Same engine and game code as windowed mode, selected by a flag (e.g. `--headless`); no separate code path for game logic, physics, scripting, or rendering
* Renders offscreen with Vulkan, with no swapchain or surface; must work on a machine with no display (Linux without X11/Wayland, Windows services, CI) and on both hardware GPUs and a software Vulkan driver
* Framebuffer access: read back the final image and any intermediate render target (depth, normals, albedo, SSAO, shadow maps, HDR pre-tonemap) by name
* Captures are written to file (PNG for LDR, EXR for HDR and depth) and are also available in-process to tests
* External control while running, through the CLI and IPC session:
  * step exactly N frames, or run until a condition or timeout
  * capture a named render target at the current frame
  * inject keyboard, mouse, and gamepad input
  * query and modify entities and components, and call script functions
* Deterministic: fixed timestep and seeded randomness, so the same inputs produce the same frames and state on every run
* Audio uses a null device in headless mode, with the option to capture the mix to a file
* Rendering tests are built on this: run a scene headless, capture targets, and compare against reference images with a tolerance

## Dev workflow

* Work autonomously; ask questions only when absolutely necessary
* IMPORTANT: do not look outside the working directory or use other code on my computer as reference
* The engine is named Kiln; use `kiln` for the CLI, the C++ namespace, and file and target names
* Testing is of the utmost importance: lots of unit tests (any simple framework), all run automatically
* Maintain a test scene that exercises every engine feature: all components and the entire scripting API
* Build a small complete sample game (e.g. falling blocks) using only the CLI and text files, as proof the workflow works end to end; keep it in the repo and run it headless in CI
* Create AGENTS.md and relevant skills containing concrete development guidelines, for both developing the engine and building games with it
* Code style: pick one consistent modern C++ style, document it in AGENTS.md, and enforce it with a checked-in `.clang-format` that is checked in CI
* Commit to the local git repository in the working directory; push to the private GitHub remote only when asked
* IMPORTANT: before every commit, do a code review and confirm the changes follow the code style, meet production quality, and have passing tests

## Platform parity (Windows and Linux)

* Both are first-class: every feature must build, pass tests, and behave the same on both (the optional ROS 2 module is the one exception, see below)
* No platform-specific code outside a thin platform layer; no compiler-specific extensions; handle paths, case sensitivity, and line endings correctly
* Builds with MSVC on Windows and GCC and Clang on Linux, warnings as errors
* CI is a local command, `scripts/ci`, that builds everything and runs the full test suite, including format checks and headless rendering tests on a software Vulkan driver. It runs before every commit and is identical on Windows and Linux, so a hosted CI service can call it later
* A feature is not done until `scripts/ci` passes on both platforms. Until it has been run on a Windows machine, record the feature as "unverified on Windows" in `docs/platform-status.md`; never claim it works there

## Tech stack

* C++ and CMake for the core engine
* GLFW (https://github.com/glfw/glfw) and nvrhi (https://github.com/NVIDIA-RTX/NVRHI), Vulkan on all platforms
* glm (https://github.com/g-truc/glm) for math
* miniaudio (https://github.com/mackron/miniaudio) for audio
* Jolt Physics (https://github.com/jrouwe/JoltPhysics) for 3D physics
* Lua for scripting (open to discussion)
* ROS 2 (rclcpp), as an optional module

## Architecture

* Static library for the core engine
* Two executables: the CLI tool (all authoring, inspection, and export commands) and the game runtime (windowed or headless)
* No editor application and no UI for the engine itself; UI inside games is fully supported (see Game UI). The runtime may show an optional debug overlay (frame stats, free-fly camera) for a human watching the game
* Simple ECS for authoring scenes with entities and components
* Game export: a distributable executable for Windows and Linux that runs the game with the authoring and control interfaces stripped
* An agent must be able to build a complete game with no human intervention: asked for a game like `blocks`, you should have every tool needed to author, run, verify, and export it

## 3D renderer

The list below is the minimum feature set. How each feature is implemented is decided by the research described in the next section.

* Mesh import: glTF, OBJ, and FBX, with materials and textures, through one common import pipeline
* PBR material workflow
* IBL with HDRIs from https://polyhaven.com/hdris
* Light types: directional, point, spot, and rectangular area lights, authored as components with physical units, color, range, and per-light shadow settings
* Soft shadow maps
* Good SSAO
* Global illumination and reflections that hold up indoors as well as outdoors, without light leaking from the HDRI
* Transparency: alpha-tested and alpha-blended materials that are lit, receive shadows, and sort correctly against each other and opaque geometry
* Skinned meshes (see Animation)
* HDR pipeline with tonemapping

## Rendering research: state-of-the-art fidelity and performance

The renderer must use the most current real-time graphics techniques and get the best possible performance out of the hardware. Do not default to the familiar textbook approach for any feature.

Do not use hardware ray tracing (acceleration structures, ray queries, or ray tracing pipelines). Compute and screen-space techniques are allowed.

### Research before implementing

* Before building each rendering feature, search the web for recent white papers, conference talks, and technical write-ups on it, covering both visual fidelity and performance
* Sources to check: SIGGRAPH (including the "Advances in Real-Time Rendering" course), High-Performance Graphics, Eurographics and EGSR, I3D, the Journal of Computer Graphics Techniques, GDC talks, and engineering write-ups from engine and GPU vendors
* This web research is allowed and expected; the rule against looking outside the working directory applies to files on my computer
* Keep a research log in the repo (e.g. `docs/rendering-research.md`): for each feature, the papers considered with links, the technique chosen, why it was chosen over the alternatives, and its known limitations
* Implement from the published descriptions; do not copy source code from other engines
* Prefer techniques that are proven in shipped engines over ones that exist only as a research demo

### Areas to evaluate

These are candidates to research and decide on, not a fixed list:

* GPU-driven rendering: meshlets, mesh shaders, indirect draws, GPU culling (frustum, occlusion, small-triangle)
* Visibility buffer versus deferred versus clustered forward shading
* Global illumination without hardware ray tracing (e.g. baked or runtime-updated probes)
* Reflections (e.g. screen-space reflections with reflection probes as fallback)
* Modern shadow techniques (e.g. virtual shadow maps) and modern ambient occlusion (e.g. horizon-based with visibility bitmasks)
* Temporal anti-aliasing and temporal upscaling
* Texture and geometry streaming, modern texture compression, and level-of-detail systems
* Bindless resources, async pipeline compilation, and multithreaded command recording

### Performance as a tested requirement

* Set explicit frame-time budgets for the test scene at defined resolutions and hardware tiers, and document them
* GPU and CPU timing for every render pass, available through the CLI and in `--json` output
* A benchmark command that runs fixed scenes headless and reports timings; run it in CI and fail on regressions beyond a set threshold
* Profile before optimizing, and record measured before-and-after numbers in the research log for every performance change

### Fallbacks

* Detect hardware features at startup and choose the best supported path; every advanced technique needs a fallback so the engine still runs correctly on GPUs without mesh shaders, and on the software Vulkan driver used in CI
* Quality settings are plain text project settings, so an agent can trade fidelity for speed
* Rendering tests cover both the advanced and the fallback paths

## Animation

* Import skeletons, skin weights, and animation clips from glTF and FBX through the common import pipeline
* Skeletal animation with GPU skinning
* Play, loop, blend, and crossfade clips, authored as components and controllable from scripts
* Animation events that call script functions
* Runs on the fixed timestep so animation is deterministic in headless tests

## Game UI

UI for the games built with the engine: HUDs, menus, score displays, and dialogs. This is separate from the engine itself, which has no UI.

* Authored as text files like all other data, with a published schema, validation, and hot reload
* Elements: text, images, panels, buttons, sliders, toggles, text input, and scrollable lists
* Layout with anchors and automatic stacking, scaling correctly across resolutions and aspect ratios
* Crisp text at any size, with TTF/OTF fonts and full UTF-8 support
* Styling through reusable text-defined styles
* Fully controllable from scripts: create, change, show, and hide elements, and react to events such as click, focus, and value change
* Keyboard, mouse, and gamepad navigation
* World-space UI, e.g. name tags and health bars above entities
* Works in headless mode: agents can list UI elements with their text, state, and screen bounds, and activate them by name, without needing an image

## Audio

* miniaudio, vendored and pinned like the other third-party libraries
* Import WAV, OGG, MP3, and FLAC; short sounds are loaded into memory, and long ones such as music are streamed
* Audio source component: clip, volume, pitch, looping, play on start, and 2D or 3D playback
* 3D sources have distance attenuation and panning relative to an audio listener component
* Mixer groups (e.g. music, effects, voice) with their own volume, defined in project settings
* Controllable from scripts: play, stop, pause, fade, and one-shot sounds at a position
* Testable in headless mode: agents can list the playing sounds with their state and volume, and capture the mix to a file

## 3D physics

* Jolt Physics, vendored and pinned like the other third-party libraries
* Authored as components in scene files (rigid bodies, colliders), controllable from scripts
* Runs on the fixed timestep so simulation is deterministic in headless tests

## Behavior

* Scripting in Lua (or the chosen language)
* Scripts control entities and components, run in the update loop, and create and destroy entities
* Spawn new entities and prefabs

## ROS 2 integration

The engine is itself a ROS 2 node (via rclcpp), not a separate bridge process, so it can serve as a robotics simulator.

* Optional module behind a CMake option (e.g. `KILN_ENABLE_ROS2`); the engine builds and passes all tests without ROS 2 installed
* Targets the ROS 2 LTS release for Ubuntu 24.04 (Jazzy); the engine is also buildable as a colcon/ament package so it drops into a ROS 2 workspace
* Works in headless mode, with sensor data coming from the same render targets and physics queries described above
* Simulation time: publishes `/clock` from the fixed timestep and honors `use_sim_time`
* Publishes `/tf` and `/tf_static` from the entity hierarchy
* Authored as components in scene files, each with configurable topic name, frame ID, rate, and QoS:
  * Camera: `sensor_msgs/Image` and `CameraInfo` for color and depth
  * Lidar: `sensor_msgs/LaserScan` and `PointCloud2`, from Jolt raycasts
  * IMU, odometry, and joint states from physics bodies
  * Subscribers that drive entities, e.g. `geometry_msgs/Twist` velocity commands
* Services for simulation control: pause, resume, step N frames, reset, spawn and destroy entities
* Scripting API to publish, subscribe, and call services with standard message types
* URDF import to create articulated robots as entities with physics joints
* Tested automatically: launch tests start the engine headless and verify topics, TF, clock, and services, in CI on Ubuntu 24