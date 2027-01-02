# Platform status

A feature is done when `scripts/ci` passes on both platforms.

First results from Windows, at commit 1a1ff23: Windows 11, Visual C++ 14.44 (Build Tools 2022), and an Intel Arc 140V. All 24 tests pass, and so does the window test. This was without the Vulkan validation layers, and with warnings allowed because of one that has been corrected since. Still to do there: a run with the validation layers, `scripts/ci`, sound through speakers, gamepads, and the sample games other than Blocks in a window.

`scripts/ci --all` on Linux also builds the programs for Windows with MinGW (GCC 14.2, UCRT), and all tests but `session` pass with Wine 10 and llvmpipe, also those of the sample games and the window. Wine is not Windows, so the table below only counts real computers. What is known about these programs:

* In Wine 11 with a GTX 1080, a scene with water was played in a window. They have not been started on a real Windows computer yet
* Wine has no local sockets, so `kiln run --listen` and `kiln send` are untested in programs from MinGW
* Extensions in C that Clang built for the ABI of Visual C++ work in them
* The Vulkan validation layers are not used there

macOS is a secondary target. Results from macOS 26.6 on an Apple M1, with Apple Clang 21, MoltenVK 1.4.2, and the validation layers:

* All tests pass, also those of all sample games, and the window test
* `scripts/package` makes a disk image, and what is in it can make, test, capture, and export a game. The exported app runs, also when it is opened like in Finder
* At 1280 x 720, the GPU needs 10 ms for a frame of Blocks, 37 ms for Rally, and 33 ms for Brawler
* One message of the validation layers is ignored, see `MessageLog` in `gpu_device.cpp`: MoltenVK says that the list of all images is too long, but it works up to its last place
* Unverified: sound through speakers, gamepads, keys and mouse, macOS 14 and 15, Macs with Intel processors, and downloads on other Macs. The ROS 2 module is not planned there

| Feature | Linux | Windows |
|---|---|---|
| Headless Vulkan device and color readback | passes (GCC 13, Clang 18) | passes (MSVC 14.44; Arc 140V) |
| Entities, components, and text formats | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| `kiln` command: new, validate, inspect, format, schema, batch | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Renderer (G-buffer, PBR lighting, tonemapping) and `kiln capture` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Lua scripts, physics, input, saved values, `kiln run --headless`, and `kiln test` | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Named actions, prefabs, and changing scenes | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Cars, mesh and hull colliders | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Joints and motors between bodies, and bodies of several shapes | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Characters: text rigs and animations, glTF and FBX skeletons, blending, and events | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Blend shapes from glTF and FBX, set by scenes, scripts, and animations | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified |
| `kiln export` and the player | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| `kiln run --listen`, `kiln send`, and loading changed scripts and scenes | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Keys that turn parts of the picture off, and the wireframe | passes (GTX 1080, llvmpipe) | unverified |
| Even movement of a captured mouse at any frame rate, sensitivity, and smoothing | passes (GCC 13, Clang 18) | unverified |
| Statistics and free camera in the window (F3, F4) | passes on a virtual X11 display (GCC 13, Clang 18; GTX 1080) | tests pass (MSVC 14.44), but not tried in a window |
| ROS 2 module: sensors, frames, clock, services, scripts, and the colcon package | passes on ROS 2 Jazzy (GCC 13; llvmpipe) | unverified on Windows, and not planned there |
| `kiln import`: robots from URDF files | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| `kiln import`: scenes from Blender files, also with `--detailed` | passes (GCC 16; Blender 5.3). `scripts/ci` has no Blender, and only tests the errors | unverified |
| `kiln benchmark` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| `scripts/performance`: the scenes in `benchmarks/quick`, compared with the numbers kept for each GPU | passes (GCC 16; GTX 1080, RTX 4070 Laptop) | runs (MSVC 14.44; Arc 140V), but the same scene takes up to 74% longer from one run to the next on this laptop GPU, so there are no numbers for it |
| Gamepads in the window | builds, but not tried with a real gamepad | unverified on Windows |
| Depth of field, motion blur, film looks, light shafts, mirrors, cuts, and pictures with bars | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Extensions: components, functions, events, steps, threads, poses, animations, surfaces, sounds, bodies, joints, and walking of native libraries | passes (GCC 13, Clang 18), also with an extension in Rust | unverified |
| Slow motion | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| `kiln run --film` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| `scripts/package`: the archive for people who make games | passes on a bare Ubuntu 24.04 (GCC 13; llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Sample games: showcase, rally, drone, brawler, momentum, and divide | passes (GCC 13, Clang 18; GTX 1080, UHD 770) | tests pass (MSVC 14.44), but not tried in a window |
| Sample game: House | tests pass (GCC; UHD 770). Opens in a window on a GTX 1080, but its frame time there is not measured | unverified |
| Sample game for ROS 2: the depot, with its example nodes and RViz through `scripts/ros` | passes on ROS 2 Jazzy (GCC 13; GTX 1080, llvmpipe), also between two containers. Not tried between two computers | not planned on Windows |
| Sample game: Blocks | passes (GCC 13, Clang 18) | tests pass (MSVC 14.44; Arc 140V), but not tried in a window |
| Game window with keyboard and mouse buttons | passes on a virtual X11 display (GCC 13, Clang 18; llvmpipe) | opens and draws (MSVC 14.44; Arc 140V), but keys and mouse are not tried |
| Holding on to the mouse after a click (`capture_mouse`) | passes on a virtual X11 display (GCC 13, Clang 18). Not confirmed on Wayland | unverified |
| Game UI: layout, text, fonts, images, buttons, and selecting them with keys or a gamepad | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Sliders, toggles, text input, and scrolling lists | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Area lights, and tiles for many lights | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Shadows for all light types | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Shadow maps that keep what stands still, and lights from one direction that share theirs | passes (GCC 13, Clang 18; GTX 1080, llvmpipe) | builds and passes with MinGW in Wine, unverified on Windows |
| Shadow maps of the sun that wait for slow things, and slopes of `noise` for the shaders of games | passes (GCC 13, Clang 18; llvmpipe, and RTX 4070 Laptop without validation layers) | unverified |
| Shadows for a hundred lights, drawn only when something changes | passes (GCC 13, Clang 18; GTX 1080, RTX 4070 Laptop, UHD 770, llvmpipe) | unverified |
| Ambient occlusion | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Mesh files (.glb, .gltf, .fbx, .obj, .stl) and reloading of changed meshes and materials | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Material images and normal maps | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Sound: files, 3D placement, groups, fades, and recording | passes (GCC 13, Clang 18) | passes (MSVC 14.44) |
| Filters, distortion, and reverb for one sound, a group, or everything | passes (GCC 13, Clang 18) | unverified |
| Pitch of moving sounds (Doppler effect) | passes (GCC 13, Clang 18) | unverified |
| Reverb and muffling from rays that hit walls | passes (GCC 13, Clang 18) | unverified |
| Sound that stays in time with the game when pictures take too long | passes (GCC 13, Clang 18) | unverified |
| Sound through speakers | checked by hand with PipeWire and a USB speaker, not by tests | unverified on Windows |
| Sky images (.hdr) with reflections and a separate sun | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Transparency: cutout, fade, and glass | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Several boxes of light probes, moved out of walls | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified |
| The boxes of light probes around the camera, of more than 4 | passes (GCC 13, Clang 18; RTX 4070 Laptop, llvmpipe) | unverified |
| Bounced light from light probes | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Light probes that keep their light when their surroundings move along, and that rest | passes (GCC 13, Clang 18; RTX 4070 Laptop, llvmpipe) | unverified |
| Light from the nearest probes until all are ready | passes (GCC 13, Clang 18; GTX 1080, llvmpipe) | unverified |
| Antialiasing and upscaling over several frames | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Even slow movement with antialiasing at full size | passes (GTX 1080, UHD 770, llvmpipe) | unverified |
| Clouds that move evenly, also in reflections and far from the middle of the world | passes (GTX 1080, UHD 770, llvmpipe) | unverified |
| Screen-space reflections | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Fog and glow | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Quality settings, and pictures of a part of the screen | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Culling, copies of meshes, and distance limits | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Particles | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Landscapes, blended materials, and water | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | passes (MSVC 14.44; Arc 140V) |
| Shaders of games for surfaces, vertices, and the picture | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Leaving out what is hidden, and levels of detail | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Compressed images, and their cache on disk | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Finished meshes, and their cache on disk | passes (GCC 13, Clang 18; GTX 1080, llvmpipe) | unverified |
| Only the needed levels of detail in graphics memory | passes (GCC 13, Clang 18; GTX 1080, llvmpipe) | unverified |
| Levels of detail for grass, landscapes that are drawn from their heights, and copies that stay on the GPU | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Meshes that `dissolve` into each other, and `only_shadow` | passes (GCC 13, Clang 18; RTX 4070 Laptop, llvmpipe) | unverified |
| `grass`, and light that shines through leaves | passes (GTX 1080, UHD 770) | unverified |
| Clear coat, skin, cloth, and brushed metal | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Air in front of distant land, and clouds and sky from space | passes (GTX 1080) | unverified |
| Millions of copies in tiles, `ground_cover`, and choosing them on the GPU | passes (GTX 1080, RTX 4070 Laptop) | unverified |
| Loading in the background, large images in pieces, and less detail when graphics memory runs out | passes (GCC 13, Clang 18; GTX 1080, llvmpipe) | unverified |
| Statistics in the picture (`show_statistics`), and `kiln benchmark --timeline` | passes (GTX 1080) | unverified |
| Calculated sky, time of day, and clouds | passes (GCC 13, Clang 18; GTX 1080, RTX 4070 Laptop, UHD 770, llvmpipe) | unverified on Windows |
| Exposure that adapts | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Swarms of particles on the GPU | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Water with waves, and things that float | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Water that flows | passes (GCC 13, Clang 18; RTX 4070 Laptop, llvmpipe) | unverified |
| Rings where flowing water meets a lake | passes (RTX 4070 Laptop) | unverified |
| Clouds from the inside, and their light at sunrise | passes (RTX 4070 Laptop) | unverified |
| Light that loses its colors under water | passes (GCC 13, Clang 18; RTX 4070 Laptop, llvmpipe) | unverified on Windows |
| Sharper pictures at a lower render scale | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Glass that bends light | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Decals | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Pictures that are split to compare two sides | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
