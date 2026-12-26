# Platform status

A feature is done when `scripts/ci` passes on both platforms.

Nobody has run Kiln on a real Windows computer yet. A build for Windows with MinGW on Linux compiles without warnings. Under Wine 11, it passes the renderer, window, and game tests on a GTX 1080, and `kiln export` works. `kiln run --listen` cannot work there, because Wine has no local sockets. Visual C++ has not been tried.

| Feature | Linux | Windows |
|---|---|---|
| Headless Vulkan device and color readback | passes (GCC 13, Clang 18) | unverified on Windows |
| Entities, components, and text formats | passes (GCC 13, Clang 18) | unverified on Windows |
| `kiln` command: new, validate, inspect, format, schema, batch | passes (GCC 13, Clang 18) | unverified on Windows |
| Renderer (G-buffer, PBR lighting, tonemapping) and `kiln capture` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Lua scripts, physics, input, saved values, `kiln run --headless`, and `kiln test` | passes (GCC 13, Clang 18) | unverified on Windows |
| Named actions, prefabs, and changing scenes | passes (GCC 13, Clang 18) | unverified on Windows |
| Cars, mesh and hull colliders | passes (GCC 13, Clang 18) | unverified on Windows |
| Joints and motors between bodies, and bodies of several shapes | passes (GCC 13, Clang 18) | unverified on Windows |
| Characters: text rigs and animations, glTF and FBX skeletons, blending, and events | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| `kiln export` and the player | passes (GCC 13, Clang 18) | unverified on Windows |
| `kiln run --listen`, `kiln send`, and loading changed scripts and scenes | passes (GCC 13, Clang 18) | unverified on Windows |
| Statistics and free camera in the window (F3, F4) | passes on a virtual X11 display (GCC 13, Clang 18; GTX 1080) | unverified on Windows |
| ROS 2 module: sensors, frames, clock, services, scripts, and the colcon package | passes on ROS 2 Jazzy (GCC 13; llvmpipe) | unverified on Windows, and not planned there |
| `kiln import`: robots from URDF files | passes (GCC 13, Clang 18) | unverified on Windows |
| `kiln benchmark` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Gamepads in the window | builds, but not tried with a real gamepad | unverified on Windows |
| Depth of field, motion blur, film looks, light shafts, mirrors, cuts, and pictures with bars | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Slow motion | passes (GCC 13, Clang 18) | unverified on Windows |
| `kiln run --film` | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| `scripts/package`: the archive for people who make games | passes on a bare Ubuntu 24.04 (GCC 13; llvmpipe) | not available |
| Sample games: showcase, rally, drone, brawler, and momentum | passes (GCC 13, Clang 18; GTX 1080, UHD 770) | unverified on Windows |
| Sample game: Blocks | passes (GCC 13, Clang 18) | unverified on Windows |
| Game window with keyboard and mouse buttons | passes on a virtual X11 display (GCC 13, Clang 18; llvmpipe) | unverified on Windows |
| Game UI: layout, text, fonts, images, buttons, and selecting them with keys or a gamepad | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Sliders, toggles, text input, and scrolling lists | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Area lights, and tiles for many lights | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Shadows for all light types | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Ambient occlusion | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Mesh files (.glb, .gltf, .fbx, .obj, .stl) and reloading of changed meshes and materials | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Material images and normal maps | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Sound: files, 3D placement, groups, fades, and recording | passes (GCC 13, Clang 18) | unverified on Windows |
| Sound through speakers | checked by hand with PipeWire and a USB speaker, not by tests | unverified on Windows |
| Sky images (.hdr) with reflections and a separate sun | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Transparency: cutout, fade, and glass | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Bounced light from light probes | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Antialiasing and upscaling over several frames | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Screen-space reflections | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Fog and glow | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Quality settings, and pictures of a part of the screen | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Culling, copies of meshes, and distance limits | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Particles | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
| Landscapes, blended materials, and water | passes (GCC 13, Clang 18; GTX 1080, UHD 770, llvmpipe) | unverified on Windows |
