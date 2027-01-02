# Odyssey

One shot of eight minutes, without a cut: a look through a telescope at a base on the moon, a walk along a stream at night, a drive into the sunrise, a dive through a lake, an abandoned house, a flight past the space station into that base, and a look back through another telescope. It shows what Kiln can do in one single world.

Every place and every sound is there. [PROGRESS.md](PROGRESS.md) shows how it was made, step by step, and [PROMPT.md](PROMPT.md) has the words that it is built from.

```
kiln run
kiln test
```

| Key | |
|---|---|
| Left, right | Chapter before or after |
| Up, down | Faster or slower, from a quarter to eight times the speed |
| Space | Pause |
| R | Start again |
| F1 | Words on or off: the chapter, the time, and these keys |
| F2 | The keys that every game of Kiln has |
| Escape | Leave |

F4 lets you fly around while the film goes on. Ten seconds after the end, the program closes itself.

## Chapters

| | Chapter | Seconds | What happens | State |
|---|---|---|---|---|
| 1 | The telescope | 35 | Night. Up to a cabin, and through the lens to the base on the moon, where somebody dances and somebody else films it | Done. Cabin from `games/forest` |
| 2 | The woods | 47 | Down along a stream with a flashlight, past a campfire, and to the road | Done, from `games/forest` |
| 3 | Into the car | 11 | A car waits at the road | Done. Wheels and sounds from `games/rally` |
| 4 | The drive | 70 | The sun rises from 3:00 to 6:18, and the car gets faster | Done. Trees from `benchmarks/tree_road` |
| 5 | Out of the car | 5 | It stops at a lake | Done |
| 6 | Into the lake | 14 | A run along the jetty, and a jump | Done |
| 7 | Under water | 36 | Shoals of perch and roach, a pike, and trees that sank long ago | Done. Fish move as in `games/reef` |
| 8 | To the house | 25 | Out on the other side, through an old garden, and up to the front door | Done |
| 9 | The house | 52 | Hall, living room, dining room, kitchen, and the room upstairs where the roof failed. A door falls shut, a chair moves, and somebody stands in the corridor. A ship stands behind the house | Done, from `games/house` |
| 10 | The ship | 19 | Out of the back door, and in | Done |
| 11 | Back over the forest | 32 | Over the house and the lake, and back along the road to the woods of the start | Done |
| 12 | Up into space | 18 | Through the clouds, until the Earth bends | Done |
| 13 | The space station | 27 | Slowly past it | Done |
| 14 | To the moon | 10 | | Done |
| 15 | Down to the base | 27 | Over the craters, through a force field, and into the hangar | Done |
| 16 | The moon base | 24 | Out of the ship, along a passage, and to the telescope at the window | Done |
| 17 | Home | 27 | Through the lens to the Earth, down to the cabin and the stream of the start, where three visitors walk up to the door | Done |

## Change it

* **The tempo:** the table `SECONDS` at the top of `scripts/film.lua`. Save it while the film runs, and it changes at once. All chapters together may take 8 minutes, which a test checks
* **The way of the camera, and where things are:** `tools/make_world.py` writes the scene, the land, the materials, and `scripts/route.lua`. `tools/woods.py` puts the forest of `games/forest` into it, `tools/drive.py` makes the road, the ground, the trees, and the car, `tools/lake.py` everything in and around the lake, and `tools/old_house.py` the house of `games/house`. It needs Python with numpy, and [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1: `python3 tools/make_world.py <sculta>`
* **The trees:** `tools/take_trees.py` took them from `benchmarks/tree_road`, and `tools/match_trees.py` made their billboards, and the colors with which all levels look the same. Nobody has to run these again, because the results are here. But after a change to the leaves, the light on them, or the distances in `tools/drive.py`, run `match_trees.py` and then `make_world.py`, or the switches can be seen. `tools/make_sprays.py` painted the branches that spruces have from 32 meters on
* **Photos on meshes of Sculta:** `tools/surfaces.py` splits a mesh by material and gives it places for textures. `cabin()` in `tools/drive.py` has the materials of the car. With a folder of downloads, it also makes the images in `textures/skin_*`, the face of the instruments, and the map
* **Plants from scans:** `tools/scans.py <folder>` makes them from downloaded files. Where they grow, and how many, is in `PLANTS` in `tools/drive.py`. The program makes more plants than the film uses, and the rest are not kept. The celandine has no image for its roughness and a darker color, or its leaves shine white in the sun
* **The lake:** the color of the water and how far one sees through it are in `make_lake` in `tools/make_world.py`. Shoals, sunken trees, and the second at which the pike crosses the way are at the top of `tools/lake.py`. `tools/make_lake_meshes.py <sculta>` makes the fish, the plants, the jetty, and the boat, and `tools/make_lake_sounds.py` the sounds
* **The house:** `scripts/haunt.lua` is what happens in it. `shaders/old_house.glsl` adds grain, dirt, algae, and soot, and `AGED` in `tools/old_house.py` says where. The moments are marked along the way of the camera, in `make_way` in `tools/make_world.py`. `GLOOM` in `scripts/film.lua` is how well one sees in the dark rooms. `tools/make_house_sounds.py` makes the sounds, and `tools/make_ghost.py <sculta>` the figure. A change to the images needs those of `games/house`, which are not in git: run its `tools/make_images.py` first
* **The ship, space, and the base:** `tools/ship.py` puts the ship together, and `tools/moon_base.py` the base with its lamps and furniture. `tools/space_pictures.py <folder>` made the images of the Earth and the moon, the station, and the furniture from downloaded files. Nobody has to run it again
* **The telescopes:** `LENS` in `scripts/film.lua` says when the eye finds something, when it arrives, and how far it goes. `shaders/eyepiece.glsl` shows the same picture in the glass while the eye still comes closer, so that nothing goes black in between. `shaders/lens.glsl` is the round picture and the air in it. Whoever changes the light in one has to change the other. `scripts/aliens.lua` has the two dances and the moment when they notice. The same script lets them walk up to the cabin at the end, along `VISIT` in `tools/woods.py`. `TELESCOPE` and `MOON` there are where the first telescope stands and looks
* **The sounds from the garden to the end:** the tables `HEARD` and `ONCE` in `scripts/film.lua` say when and how loud. `tools/make_ship_sounds.py` makes them
* **The shadows of trees:** `shaders/tree_shade.glsl` by day, and the meshes before sunrise. `SUNRISE` in `scripts/film.lua` changes from one to the other
* **To check that nobody sees trees change:** `python3 tools/switches.py <kiln>`. The camera stands still, and only the distances of the switches move
* **What is only there for a while:** the table `ZONES` in `scripts/film.lua`

## How it can be one shot

* Positions have 32 bits, which is a step of 32 meters at the distance of the moon. So everything on Earth moves down by 400 km on the way up, and halfway to the moon, its base becomes the middle of the world. In empty space between them, the camera stands still, and the moon comes closer
* Heights from 1 meter to 130,000 km are followed as powers, so the flight gets faster by the same share in every second
* The land is flat for 3 km. Around it are two larger ones that bend as the Earth does

## Sources

* Photos of bark, stone, soil, moss, gravel, asphalt, and wood: [Poly Haven](https://polyhaven.com), CC0. `games/forest/README.md` names them
* Grass tufts, herbs, ferns, branches, and rocks in `meshes/scan_*.glb`: [Poly Haven](https://polyhaven.com), CC0, with the names that the files have there. `tools/scans.py` cut them into single plants
* Leather, wool, linen, and carpet in `textures/skin_*`: [Poly Haven](https://polyhaven.com), CC0: Leather White, Brown Leather, Poly Wool Herringbone, Rough Linen, Dirty Carpet. Wood, rust, and stone: Rough Wood, Rusty Metal 02, Rock Pitted Mossy
* All living trees: made with [TreeGen Studio](https://github.com/SamG-Coder/ProcThreeTree), MIT license, in `meshes/treegen_LICENSE.txt`
* The space station in `meshes/station.glb`: [the model of NASA](https://assets.science.nasa.gov/content/dam/science/psd/solar/2023/09/i/ISS_stationary.glb), with smaller images. The map of the moon in `textures/moon_map.jpg` is from [NASA's Scientific Visualization Studio](https://svs.gsfc.nasa.gov/4720). NASA has nothing to do with this demo
* The Earth from above in `textures/earth_*.jpg`: [Sentinel-2 cloudless](https://s2maps.eu) by EOX IT Services GmbH (contains modified Copernicus Sentinel data 2016 and 2017), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Cut out, and made brighter. `tools/space_pictures.py` makes them
* The furniture, tools, and plants in the base, its concrete floor, and the plates of its walls: [Poly Haven](https://polyhaven.com), CC0: Industrial Storage Cart, Tool Cart, Plastic Crate 03, Portable Generator, Potted Plant 02, Pachira Aquatica 01, Chess Set, CoffeeCart 01, Hangar Concrete Floor, Metal Plate 02. The images are smaller than the originals
* The rocks, dust, tracks, and footprints on the moon: [Poly Haven](https://polyhaven.com), CC0: Moon Rock 01, 02, 03, 04, and 06, Moon 02, Moon Track 01, Moon Footprints 02
* Everything else is made by the programs here, in `games/forest`, and in `games/house`
