# Forest

A small stream at dusk. It comes out of a spring, runs through a hollow trunk, over stones and fallen logs, under a bridge, and into a pond. Trees that a storm has thrown over lie across it, and moss has taken nearly everything. The sun is just about to set behind the camp. There is a fire, a bench, and light in the windows of a cottage up in the fog. There is nothing to do here.

```
kiln run
kiln test
```

It starts as a slow film along the water. Press a key to walk, and you take over from there.

| Key | |
|---|---|
| W, A, S, D, or the arrows | Walk |
| Mouse | Look around |
| Shift | Walk faster |
| C | Back to the film |

A gamepad works too: the sticks walk and look, and B goes back to the film.

## How it is made

Programs in `tools` write nearly all of it. Run them in this order. They need Python with numpy.

| Program | What it writes |
|---|---|
| `fetch_textures.py` | Photos of surfaces |
| `make_ground.py` | The heights of the land, and where moss, path, and wet gravel are |
| `make_meshes.py <sculta>` | The meshes, with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1 |
| `make_materials.py` | The materials |
| `make_scene.py` | The scene, and the places of trees, stones, ferns, and mushrooms |
| `make_sounds.py` | The sounds. Needs ffmpeg |

`plan.py` says where everything is. The others ask it, so the bed of the stream, the stones in it, and what the water feels always fit together.

* **Water:** a `fluid` does not see landscapes, so boxes that nobody sees follow the bed and both banks. The stones are balls, and the logs are cylinders. Real streams in forests are rows of small pools with an edge that the water runs over, and so is this one: water that runs down an even slope gets too thin to see. The walls reach far into the bank, because a stone that overlaps a thin wall pushes water through it
* **How much water:** the `count` of the `fluid` has room for full pools and more. When all of it is in use, the spring waits, and the falls tear into drops. The spring gives 30 liters a second, because the hollow trunk carries no more, and the rest would pile up behind it
* **The fall over the big log:** water that runs down the round side of a trunk spreads and tears into drops. So a flat stone lies on that log, with other stones along its sides. All water leaves from its edge at once, and falls as one sheet
* **Moss:** `shaders/overgrown.glsl` lets it grow on top of scanned stone, bark, and soil: more on what faces up, and none where water runs. So it fits to every stone, however that is turned
* **Shoots of moss:** `shaders/moss.glsl` gives it real height. Up to six copies of a mesh lie above it, like the pages of a book, and each one only shows where a shoot reaches up to it, thinner toward the tips. The lowest one is a solid cushion that bulges out. Upper layers end a few meters from the camera, where a shoot is smaller than a pixel. The land has them only up to 14 m from the stream, and gets its pillows from the image with its heights
* **Leaves:** the needles of the spruces, the ferns, and the leaves of the birches are cut out of flat sheets by `shaders/foliage.glsl`, without images. Spruces near the stream and the path have about ten small sprays on each lower branch, which all lean their own way, because one flat sheet for a branch looks like paper from close by
* **The fallen birch:** its bark comes off in curls, which are thin sheets that follow the trunk and then roll away from it. `shaders/birch_fallen.glsl` paints the cracks, and the brown wood where the bark is gone
* **Light:** twenty minutes before sunset, with a sun that is much weaker than the real one. A dip in the land and a gap between the trees let it through, see `to_sun` in `plan.py`. All lamps are weak too, or it would look like night around them

A frame takes about 12.5 ms at 1920x1080 on an RTX 4070 Laptop, and 16 ms with the pond in view, with a `render_scale` of 0.85. Moss is most of it, and the stream needs only 0.4 ms to flow. Of the lamps, only the fire and the two lanterns cast shadows, which cost the most, and neither shines far.

## Credits

* Forrest Ground 01, Gravel Floor, Mossy Rock, Bark Brown 02, Mud Forest, Leaves Forest Ground, and Wood Table Worn, from [Poly Haven](https://polyhaven.com), CC0
