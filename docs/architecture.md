# Architecture

For agents that work on Kiln itself. To make a game, read [building-games.md](building-games.md) instead.

## Programs

* `kiln`: every command of an agent
* `kiln_player`: plays the game next to it, and nothing else. `kiln export` copies it. In an app for macOS, the game is in `Contents/Resources`
* `kiln_tests`: the unit and rendering tests

All three link the static library `kiln`. Code in a folder may use the folders above it in this list, but not those below:

`core` → `platform` → `scene` → `assets` → `ui`, `audio` → `sim` → `render` → `runtime` → `cli`

`ui`, `audio`, and the particles of `sim` only calculate what should be seen and heard. `render` and the mixer make it real. In the mixer, the filters and the distortion of an `audio_effect` work on every sound by itself, before its volume. Its reverb is a room that sounds are sent to, because it goes on after them. `Acoustics` finds the reverb and the muffling of `audio_rays`. It only knows an interface, `Walls`, which `Physics` implements.

## One tick

`Simulation::step` advances a game by one fixed tick, in this order:

1. Actions from the project settings find out whether they are down. Extensions get what their threads have sent
2. New scripts run `start`, then all scripts run `update`, in the order of their entities
3. The UI reacts to the mouse, keys, and gamepads, and calls `on_click`, `on_change`, `on_submit`, and `on_select`
4. Animations move bones, and call `on_animation_event` and `on_animation_end`
5. Physics moves bodies, and calls `on_collision`
6. Particles and sounds follow
7. Input changes are forgotten, and a requested scene is loaded

Extensions can run code at the start, and after steps 3, 4, and 5. What they send to scripts is delivered right after that.

Nothing here reads a clock or an unseeded random number, so the same input gives the same game. This is what tests and replays depend on.

## One frame

`extract_render_scene` turns the `World` into a `RenderScene`: plain lists of what can be drawn, without entities or files. `Renderer::render` draws it in these passes, whose names `kiln benchmark` prints. Before them, `prepare` chooses what every view shows, and in how much detail: `CopyStore` keeps the copies of meshes in tiles, and only has those on the GPU that the camera needs, `InstanceList` has everything else, and each `Terrain` chooses its patches. `TextureStore` sends images, large ones over several frames. `MeshStore` does the same with meshes, and if there are many, only has the levels of detail on the GPU that the camera needs. `find_regions` gives each part of a large mesh its own level, and the vertex shader moves vertices from one level to the next. The files come from `AssetCache`, which loads them in the background. In a window, what is still loading is left out until it is there. After them, `submit` hands the work to the driver.

1. `gbuffer`: color, normals, roughness, depth, and motion of solid surfaces. With many triangles, `HiddenCulling` leaves out what is behind other things
2. `shadows`: the shadow maps that changed, or only what moved in them. `ShadowAtlas` keeps all of them as tiles of a few large images, and `plan_shadows` decides how large each one is
3. `sky`: the air, clouds, and their shade, if the scene has an `atmosphere`. `SkyPainter` also draws them into `SkyMaps`, a part in every frame, for reflections and ambient light
4. `probes`: a part of the light probes, if there are any. Those that wait longest and are nearest to the camera come first. Until a probe is ready, the nearest one that is lends its light
5. `mirror`: the surroundings of one entity with a `mirror`, in all directions
6. `occlusion` and its blur
7. `reflections`: rays through what is on the screen, and through a small copy of its depth for long steps, which `occlusion` makes and uses too
8. `light shafts`: beams in the fog
9. `shadow tiles`: `ShadowTiles` finds out for small tiles which lamps light all of a tile and which nothing of it, and looks closely at the pixels of all others. `WaterPass` has another one for its surface
10. `lighting`: all light on solid surfaces, and fog. `skin` then spreads the light that enters skin
11. `picture copy`, in smaller and smaller sizes, if something bends or blurs what is behind it. `water` draws lakes and seas over it: `make_waves` gives the same waves to `WaterPass`, to scripts, and to what floats. For a camera below the surface, `water` also adds the light of the water to everything in it, and `under_water.glsl` does the same for what is drawn later. See-through surfaces, first drawn into lists for each pixel, then combined
12. `particles`
13. `antialiasing`, which also enlarges the picture if `render_scale` is below 1
14. `exposure`: counts how bright the picture is, for a camera with `auto_exposure`
15. `lens`: what is out of focus, and what moves while the shutter is open
16. `bloom`, `tonemap`, which also applies the `film` look, and `ui`

With a `fluid` in the scene, `fluid` comes before all of these: `Fluids` moves flowing water ahead by the time since the last picture, only on the GPU. `FluidSurface` then draws it at the end of `water`. `Ripples` makes the rings where it meets a lake. The other parts of the engine know nothing about where this water is.

While a material in the scene has a `finish`, `gbuffer` and `lighting` use other shaders and one more target (`make_rich`).

Before the see-through meshes, `transparent` draws the far side of glass that bends light, if any can be seen.

Shaders of games are functions that `CustomShader` puts into `gbuffer`, `shadows`, `transparent`, and `tonemap`. `Renderer` makes these pipelines when they are first needed.

For a camera with `compare`, `extract_render_scene` makes a second scene with what is on the left. A second `Renderer` inside the first one draws it, with its own history, probes, and shadow maps. Each side only draws its part of the screen (`seen_part`), and `tonemap` puts both together.

All of them have the size of the picture. If `picture_aspect` leaves bars, only the last two draw into the larger target that the window shows.

The window loop runs ticks at the fixed rate and draws as often as the display wants. Between two ticks, things are drawn between their places.

[rendering-research.md](rendering-research.md) says why each technique was chosen, and what it costs.

## Extensions

Projects can bring native libraries, see [extensions.md](extensions.md). `load_project` loads them, and `ProjectSettings::component_types` has their components after Kiln's own. A `World` knows the component types it was made with, so use `World::component_types` and `World::find_component_type` wherever there is a world. The free functions of the same name only know Kiln's own.

`RunningExtensions` in `scene` runs them, and does not know `sim`. For poses, animations, and surfaces it has the interface `Poses`, which `Animations` implements, for sounds `Sounds`, which `Audio` implements, and for bodies `Bodies`, which `Physics` implements in `sim/physics_extensions.cpp`. Bodies that extensions add are no entities. They have a key of their own, and `ContactRecorder::entity_of` finds the entity for scripts. The impulses of contacts come from what Jolt saves to repeat a simulation, so check `contact_impulses` when Jolt is updated. A `SoundStream` is a sound that an extension makes while it plays. `Mixer` shares its blocks, and gets no new ones while the game waits for more.

## ROS 2

`src/kiln/ros` is optional. `node.cpp` and `messages.cpp` are only built with `KILN_ENABLE_ROS2`; otherwise `node_missing.cpp` takes their place, so the rest of the code needs no `#if`.

* `RosNode` wraps the simulation: the loops call `RosNode::step` instead of `Simulation::step`. Everything runs on one thread, so ROS callbacks never see a tick that is half done
* Sensors read the same physics and renderer as the game. Each camera has its own renderer, because antialiasing and bounced light depend on the frames before
* Scripts only know the `Messenger` interface in `sim`. Messages are JSON there, and `MessageTypes` turns them into any ROS type with the descriptions that ROS packages bring along
* Messages for scripts wait until ROS is done with its callbacks, because a script may subscribe or change the scene
* `frames.h` has the only conversion between the axes of Kiln and ROS
* `urdf.cpp` reads robots for `kiln import`. It needs no ROS, and is always built

`src/kiln/blender` turns `.blend` files into scenes for `kiln import`. Only Blender can read them, so `blend.cpp` starts it with `import.py`, which is part of the `kiln` program.

* Nearly all of the time goes into images. Those that Kiln can read are copied, others are converted once, and only what nodes calculate is baked
* Blender loads the whole scene again for every image that it bakes. That takes seconds, so the script bakes on a square in an empty scene, which takes a tenth of a second. A material that depends on its object, such as one with painted vertices, is baked on that object, but also alone
* With `--detailed`, painted materials are baked on the surfaces that have them. The script joins those with the same rotation into one mesh, because box projection follows the axes of the object, gives it a new UV map, and keeps what the material asks of each object, such as its own coordinates, as attributes. Large surfaces are cut, so that an image is at most 4096 pixels wide
* Up to four Blenders share the materials. Each takes the next one that is left, so names of files must not depend on the order

## Where to add things

| To add | Change |
|---|---|
| A component field | The struct in `scene/components.h` and its line in `components.cpp`. Loading, saving, validation, Lua, and the schema follow |
| A component | The same, plus the system that uses it, and checks for its files in `scene/project.cpp` |
| A Lua function | `sim/scripts.cpp`, in the list next to the others. Its text is the documentation |
| A command | `cli/cli.cpp`, and `runtime/session.cpp` if a running game should have it too |
| A shader | `render/shaders`, the list in `CMakeLists.txt`, and `render/shaders.h` |
| Something for extensions | `include/kiln/extension.h`, `scene/running_extensions.cpp`, and [extensions.md](extensions.md) |
| A file format | A `StructType`, `kiln validate`, `kiln format`, and `kiln schema` in `cli/cli.cpp`, and `kiln export` |

Then run `scripts/reference.py`, which updates [reference.md](reference.md).

## Rules that are easy to miss

* Entities are handles with a generation. Check `world.alive` before using one from an earlier tick
* World state lives in components, or in a system that `Simulation::restart` recreates. Statics would leak from one test into the next
* `RenderScene` must not depend on the GPU, so that `visible` and `pick` work without one
* Anything that changes the picture over several frames must respect `Renderer::settled` and `start_over`, or captures would differ from run to run
* Integrated GPUs suffer from large shaders. Measure on one before adding code to `lighting.glsl`
