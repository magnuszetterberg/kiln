# House

An abandoned two-storey timber house from the early 1900s, for a first-person horror game. It has the building, what its family left behind, the land around it, and a player who can walk and has a flashlight. There is no gameplay, monster, or sound yet. An AI agent built it from [this prompt](Horror%20House%20Prompt.md).

![The house in the moonlight, seen from the garden](../../docs/images/house_outside.jpg)

| | |
|---|---|
| ![A flashlight on green kitchen cupboards, broken tiles, and holes in the wall](../../docs/images/house_kitchen.jpg) | ![A table that is still laid, in front of a window with boards](../../docs/images/house_dining.jpg) |

**The images are not in git**, because they are too large. Make them once before anything else. That needs Python with numpy, and ImageMagick, and takes several minutes:

```
python3 tools/make_images.py
```

Then:

```
kiln run                                 # walk through it at night
kiln run scenes/bright.scene.json        # the same house in plain light, to look at images
kiln test                                # a bot walks through every door, and rays look for gaps
```

| Key | |
|---|---|
| W, A, S, D | Walk. Shift runs |
| Mouse, or left and right arrow, page up and down | Look around |
| F | Flashlight |

Click in the window to capture the mouse, and press Escape to let it go. This needs a Kiln with the project setting `capture_mouse`. A gamepad works too: sticks, and X for the light. F11 fills the screen.

## The plan

9.0 by 8.6 meters outside. The front is at the bottom, facing south. Rooms are 2.6 m high.

```
 Ground floor                              Upper floor
        patio
 +------=====-----+--[ ]--==N==---+        +---==---+--=---+-----==-------+
 |     dining     |back     sink  |        |        | tub  |          XXXX|
 |                |    kitchen    E        E small  |      | child's  XXXXE
 E                D pass          |        | bedroom| bath | bedroom  XXXX|
 |                |pantry   stove |        |        |      |              |
 |    +chimney+   |               |        |   +chimney+   |              |
 +----+-------+-D-+--D-----+------+        +--D-----+---D--+---D----------+
 |    fireplace   | hall   Dtoilet|        E  corridor         landing    |
 |                |        |______|        +-----------D---+-----+  +-----+
 E     living     D        |stair |        |               |attic|  |stair|
 |                |        | up   |        E  main bedroom |stair|  | down|
 |                |     __ |      |        |               +--D--+  |     |
 |                |    steps      |        |               |        |     |
 +---==-----==----+---D-------=---+        +---==-----==---+-----==-+-----+
                    porch

 D door   = E window   X the ruined corner. The attic is one space over all of it, with a window in the west gable
```

What happened here: the roof failed over the northeast corner. Water ran through the attic floor, the ceiling of the child's bedroom, and into the kitchen, so that corner is ruined on every floor. The chimney leaks a little beside the bathroom and the small bedroom. Broken panes let rain in below them, and the walls of the ground floor draw damp from the soil. The bathroom has mould, the kitchen has grease around the stove, and the other rooms are only faded and dusty.

The captures are not in git either. `tools/capture.py` makes them, see below.

## Change it

Everything is made by programs, so change those and not the files they write:

| Program | Writes |
|---|---|
| `tools/plan.py` | Nothing. It is the table of rooms, doors, windows, stairs, and holes that all others read |
| `tools/make_meshes.py`, `shapes.py`, `furniture.py`, `dressing.py`, `garden.py` | `meshes/*.sculta`, and the `.glb` next to each |
| `tools/make_images.py`, `bake.py`, `paint.py`, `paint_things.py`, `patterns.py`, `noise.py`, `noise.c` | `images/*` |
| `tools/make_scene.py` | `materials/*`, `scenes/*`, `project.json`, `meshes/*.copies.json`, `meshes/land.terrain.json`, and `tests/gaps.test.lua` |
| `tools/capture.py` | `captures/*` |
| `tools/check.py` | Nothing. It lists faces of two pieces in one plane, which would flicker |

To rebuild all of it, with Sculta 0.5.1 (https://github.com/wrong-nebula/sculta, not part of this repository), Python with numpy, ImageMagick, and ffmpeg for the captures:

```
python3 tools/make_meshes.py <sculta>
python3 tools/make_images.py
python3 tools/make_scene.py
kiln validate && kiln test && python3 tools/check.py
python3 tools/capture.py <kiln> bright captures/bright
python3 tools/capture.py <kiln> main captures/night
```

`make_meshes.py` and `make_images.py` take names to do only a part, such as `make_images.py lining_kitchen door_`. After a change to `plan.py`, build all meshes, and the images of every piece that changed. The images take several minutes on eight cores. `taskset -c 0-7` in front of a command keeps it off the other cores, and `--gpu <name>` lets `capture.py` use another graphics card. `make_scene.py --flat` shows the plain colors without any image, which is the fastest way to try a floor plan. With a C compiler, noise is calculated about ten times as fast. Without one, numpy does it, and the result looks the same.

## How it is made

* The house is built like a real one: a frame, a lining for each room, and cladding. Each piece is one part, one `.glb`, and one material with three images
* Sculta's `unwrap()` gives a piece one atlas without overlaps, at one scale. `bake.py` finds the point in the house behind every pixel, and `paint.py` says what is there in meters: a height, a color, a roughness, and whether it is metal. All three images come from that one description
* The name of a material in Sculta, such as `mat("brass")`, stays in the `.glb` and picks the painter. So a door and its knob share one set of images
* Holes in the plaster are real, with lath and joists behind them. Strips of wallpaper that hang loose are thin meshes with ragged edges, and `meshes/curls.json` keeps where on the wall each came from
* No light is painted into the colors. Dark places in them are dirt, soot, or water
* At night, the sky is an `atmosphere` with the moon in the northwest. A second light from the same direction is brighter than that moon, and makes the beams through windows and the hole in the roof. `MOON` in `make_scene.py` turns both
* The flashlight is three lights: a hot spot, the cone around it, and a faint spill. `film` and `auto_exposure` on the camera finish the picture
* `dress()` in `make_scene.py` places what the family left, and `grounds()` the trees, the fence, and the grass. None of it stops the player, except for trees and the fence. Trees farther away than 25 m are the lighter `wood_*`
* The GPU makes every blade of `grass`, so it has no mesh and no images. Its colors in `grounds()` fit the images of the ground below it
* Grass and weeds do not cast shadows. It did not look better, and took more time than all the rest together
* What moves is separate: `door_*` have their origin on the hinge line and a kinematic body, `glass_*`, `boards_*`, `lamp_*`, all furniture, and everything in `dressing.py`. Furniture has a fixed `mesh` collider. To push something, give it a `hull` or parts instead, and a `rigid_body`
* The body of the player floats above the ground and follows its height. That is why stairs, thresholds, and loose boards do not stop it

## License

Everything here is made by the programs in `tools`. Nothing comes from other sources, so the MIT license of Kiln covers all of it.
