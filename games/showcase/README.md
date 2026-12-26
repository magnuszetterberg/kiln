# Kiln showcase

A small museum with eight exhibits: materials, lights, glass, characters, physics with a crane, particles, sound, and a garden with a car. It uses every component and script function of Kiln at least once, so it is both a test of the engine and a place to look up how something is done. `tests/showcase_test.cpp` fails if something is missing here.

`kiln run --project games/showcase`

| | Keyboard and mouse | Gamepad |
|---|---|---|
| Next or previous exhibit | E and Q, or the list | Shoulder buttons |
| Buttons and sliders | Mouse, or arrow keys and Enter | Left stick and A |
| Closer or farther | Mouse wheel | Right stick |
| Tour by itself | T | |
| Throw crates | Drag with the left button. Shift pulls closer | |
| Slow motion, at the physics | F | Y |
| Leave | Escape | |

## How it is made

| Path | Contents |
|---|---|
| `scripts/museum.lua` | The camera, the text, and what buttons and sliders do |
| `scripts/yard.lua`, `crate.lua`, `counter.lua` | Physics: dragging, a sensor, and sounds of hits |
| `scripts/fighter.lua`, `music.lua`, `car.lua`, `lantern.lua`, `ghost.lua` | One for each thing that moves |
| `tools/make_museum.py` | Writes the prefab with the whole museum, the materials, and both scenes |
| `tools/make_land.py` | Writes the garden, and the images of a leaf and a sheet with holes |
| `shaders/*.glsl` | The ghost, the flag, and the picture as a drawing |
| `meshes/*.sculta` | The mesh next to it |

Both scenes use the same prefab, and only differ in their sky and fog. The sky of the day is calculated, and a slider in the garden changes the hour. The one of the evening is an image.

## Sources

* `dusk.hdr` (Qwantani Dusk 2), and the brick, pavement, grass, and gravel textures: [Poly Haven](https://polyhaven.com), CC0
* The fighter, its animations, and most sounds are from `games/brawler`. The car, the trees, and the engine sound are from `games/rally`
