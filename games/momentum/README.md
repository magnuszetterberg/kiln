# Momentum

A film of 70 seconds that plays in the engine. One steel ball starts a chain reaction: along a rail into dominoes, through clockwork, glass, a wall, and 400 other balls, and at last into 18 meter slabs in a desert. On the way, it floats in the sea and races through a city in the rain.

Nothing is prerendered. Physics, light, cameras, all cuts, the sounds, and the titles run live, in time with the music.

`kiln run --project games/momentum`

F11 fills the screen, Space starts again, and Escape ends it.

It starts dark for 3 seconds, while it draws every set once. Then no cut has to wait for a file.

## How it is made

| File | Makes |
|---|---|
| `scripts/director.lua` | The film: the look of each set, 103 shots, what happens on which beat, and the titles |
| `tools/make_scene.py` | The scene with all sets, the materials, and `project.json` |
| `tools/layout.py` | The path of the rail, where dominoes stand, and how the glass is broken |
| `shaders/cooling.glsl` | The metal of the last scene, which cools down |
| `tools/make_meshes.py` | All meshes, with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1. Writes the scripts of the rail and the glass first |
| `tools/make_images.py` | The dunes, and the ripples in the sand |
| `tools/make_sounds.py` | The music and all sounds, from nothing but numbers |
| `tools/fetch_assets.py` | Downloads skies and surfaces |

Everything counts in beats: 150 per minute, so one beat is 24 ticks. The camera and the clockwork follow the beat. The dominoes, the glass, the wall, the balls, and the slabs are real physics, and always fall the same way. `tests` checks that they are done when the film cuts to the next set.

To make a video of it, see "Cameras like in films" in `docs/building-games.md`.

## Which features are where

| Scene | Uses |
|---|---|
| Glass, and the balls on the stairs | Glass that bends light, clear coat, and brushed gold |
| Press and wall | `swarm`: sparks and grit from the GPU. `decal`: cracks and dirt |
| Sea | `water` with waves that lift the ball, under a calculated sky (`atmosphere`) |
| Desert | `atmosphere`: hours go by while the slabs fall |
| City | `swarm` as rain, `decal` for road markings and puddles, and 52 lamps with shadows |
| Name | A shader for a material |

## Sources

* Skies: Studio Small 09, Machine Shop 01 and 02, Workshop, Small Hangar 01, Burnt Warehouse, Monochrome Studio 02, and Shanghai Bund, from [Poly Haven](https://polyhaven.com), CC0
* Surfaces: Wood Table Worn, Dark Wood, Concrete Floor Worn 001, Concrete Wall 006, Asphalt 04, Metal Plate 02, and Hangar Concrete Floor, from [Poly Haven](https://polyhaven.com), CC0
* Road markings, puddles, cracks, and dirt are from `games/divide`
* Fonts: Anton and Michroma, SIL Open Font License, see `fonts/`
