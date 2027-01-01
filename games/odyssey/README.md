# Odyssey

One shot of eight minutes, without a cut: a walk along a stream at night, a drive into the sunrise, a dive through a lake, an abandoned house, and a flight past the space station into a base on the moon. It shows what Kiln can do in one single world.

**This is in the making.** Every place is there. The sounds from the ship to the end are still missing. [PROGRESS.md](PROGRESS.md) shows how far it is, and [PROMPT.md](PROMPT.md) has the words that it is built from.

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
| H | Words on or off |
| Escape | Leave |

F4 lets you fly around while the film goes on. Ten seconds after the end, the program closes itself.

## Chapters

| | Chapter | Seconds | What happens | The real parts could come from |
|---|---|---|---|---|
| 1 | The woods | 52 | Night. Down along a stream with a flashlight, past a campfire, and to the road | Done, from `games/forest` |
| 2 | Into the car | 12 | A car waits at the road | Done. Wheels and sounds from `games/rally` |
| 3 | The drive | 74 | The sun rises from 3:00 to 11:00, and the car gets faster | Done. Trees from `benchmarks/tree_road` |
| 4 | Out of the car | 5 | It stops at a lake | Done |
| 5 | Into the lake | 15 | A run along the jetty, and a jump | Done |
| 6 | Under water | 40 | Shoals of perch and roach, a pike, and trees that sank long ago | Done. Fish move as in `games/reef` |
| 7 | To the house | 28 | Out on the other side, through an old garden, and up to the front door | Done |
| 8 | The house | 56 | Hall, living room, dining room, kitchen, and the room upstairs where the roof failed. A door falls shut, a chair moves, and somebody stands in the corridor. A ship stands behind the house | Done, from `games/house` |
| 9 | The ship | 20 | Out of the back door, and in | Done, without sounds |
| 10 | Back over the forest | 38 | Over the house and the lake, and back along the road to the woods of the start | Done, without sounds |
| 11 | Up into space | 20 | Through the clouds, until the Earth bends | Done, without sounds |
| 12 | The space station | 32 | Slowly past it | Done, without sounds |
| 13 | To the moon | 10 | | Done, without sounds |
| 14 | Down to the base | 30 | Over the craters, through a force field, and into the hangar | Done, without sounds |
| 15 | The moon base | 36 | Out of the ship, along a passage, and to a window with a view of the Earth | Done, without sounds |

## Change it

* **The tempo:** the table `SECONDS` at the top of `scripts/film.lua`. Save it while the film runs, and it changes at once. All chapters together may take 8 minutes, which a test checks
* **The way of the camera, and where things are:** `tools/make_world.py` writes the scene, the land, the materials, and `scripts/route.lua`. `tools/woods.py` puts the forest of `games/forest` into it, `tools/drive.py` makes the road, the ground, the trees, and the car, `tools/lake.py` everything in and around the lake, and `tools/old_house.py` the house of `games/house`. It needs Python with numpy, and [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1: `python3 tools/make_world.py <sculta>`
* **The trees:** `tools/take_trees.py` took them from `benchmarks/tree_road`, and `tools/match_trees.py` made their billboards, and the colors with which all levels look the same. Nobody has to run these again, because the results are here. But after a change to the leaves, the light on them, or the distances in `tools/drive.py`, run `match_trees.py` and then `make_world.py`, or the switches can be seen
* **The lake:** the color of the water and how far one sees through it are in `make_lake` in `tools/make_world.py`. Shoals, sunken trees, and the second at which the pike crosses the way are at the top of `tools/lake.py`. `tools/make_lake_meshes.py <sculta>` makes the fish, the plants, the jetty, and the boat, and `tools/make_lake_sounds.py` the sounds
* **The house:** `scripts/haunt.lua` is what happens in it. The moments are marked along the way of the camera, in `make_way` in `tools/make_world.py`. `GLOOM` in `scripts/film.lua` is how well one sees in the dark rooms. `tools/make_house_sounds.py` makes the sounds, and `tools/make_ghost.py <sculta>` the figure. A change to the images needs those of `games/house`, which are not in git: run its `tools/make_images.py` first
* **The ship, space, and the base:** `tools/ship.py` puts the ship together, and `tools/moon_base.py` the base with its lamps and furniture. `tools/space_pictures.py <folder>` made the images of the Earth and the moon, the station, and the furniture from downloaded files. Nobody has to run it again
* **The shadows of trees:** `shaders/tree_shade.glsl` by day, and the meshes before sunrise. `SUNRISE` in `scripts/film.lua` changes from one to the other
* **To check that nobody sees trees change:** `python3 tools/switches.py <kiln>`. The camera stands still, and only the distances of the switches move
* **What is only there for a while:** the table `ZONES` in `scripts/film.lua`

## How it can be one shot

* Positions have 32 bits, which is a step of 32 meters at the distance of the moon. So everything on Earth moves down by 400 km on the way up, and halfway to the moon, its base becomes the middle of the world. In empty space between them, the camera stands still, and the moon comes closer
* Heights from 1 meter to 130,000 km are followed as powers, so the flight gets faster by the same share in every second
* The land is flat for 3 km. Around it are two larger ones that bend as the Earth does

## Sources

* Photos of bark, stone, soil, moss, gravel, asphalt, and wood: [Poly Haven](https://polyhaven.com), CC0. `games/forest/README.md` names them
* All living trees: made with [TreeGen Studio](https://github.com/SamG-Coder/ProcThreeTree), MIT license, in `meshes/treegen_LICENSE.txt`
* The space station in `meshes/station.glb`: [the model of NASA](https://assets.science.nasa.gov/content/dam/science/psd/solar/2023/09/i/ISS_stationary.glb), with smaller images. The map of the moon in `textures/moon_map.jpg` is from [NASA's Scientific Visualization Studio](https://svs.gsfc.nasa.gov/4720). NASA has nothing to do with this demo
* The Earth from above in `textures/earth_*.jpg`: [Sentinel-2 cloudless](https://s2maps.eu) by EOX IT Services GmbH (contains modified Copernicus Sentinel data 2016 and 2017), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Cut out, and made brighter. `tools/space_pictures.py` makes them
* The furniture, tools, and plants in the base, its concrete floor, and the plates of its walls: [Poly Haven](https://polyhaven.com), CC0: Industrial Storage Cart, Tool Cart, Plastic Crate 03, Portable Generator, Potted Plant 02, Pachira Aquatica 01, Chess Set, CoffeeCart 01, Hangar Concrete Floor, Metal Plate 02. The images are smaller than the originals
* Everything else is made by the programs here, in `games/forest`, and in `games/house`
