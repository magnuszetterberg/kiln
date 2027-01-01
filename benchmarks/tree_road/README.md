# Tree road

A road of 2 km that winds through hills with 135,000 trees, to find out what limits large forests. Trees from Sculta stand on its left, and trees from [TreeGen Studio](https://github.com/SamG-Coder/ProcThreeTree) on its right. Both have a spruce of 20, 14, and 6 meters, and a birch of 13 and 10.5 meters, with materials that have color, bumps, and roughness.

All trees share one list of places. So the same forest can also be shown with trees of one kind only, which makes their costs comparable.

```
mkdir -p build/treegen && cd build/treegen && npm init -y
npm install --ignore-scripts three@0.187.0 https://github.com/SamG-Coder/ProcThreeTree/releases/download/v2.33.0/threejs-tree-gen-2.33.0.tgz
cd ../..
python3 benchmarks/tree_road/make.py path/to/sculta build/treegen build/tree_road
build/local/kiln run --project build/tree_road
```

It needs NumPy, Node.js 22.12 or later, Sculta 0.5.1, and a Kiln in `build/local`. It takes about three minutes, and downloads photos of asphalt and ground from Poly Haven the first time. To make only some of it again, add `land`, `trees`, `billboards`, `colors`, or `scene` at the end.

| Key | What it does |
|---|---|
| 1, 2, 3 | Both kinds of trees, only Sculta, only TreeGen |
| B | Billboards on and off |
| M | Paints the billboards orange, to see where they are |
| H | Lifts the drive 45 m, above the trees |
| W A S D, E, Q, shift | Fly freely. C goes back to the drive |

`measure.py` measures each of these at 1920x1080, in a bit more than a minute. Run nothing else on the GPU meanwhile.

`film.py` films a flight that starts where everything is a billboard, and ends up among the needles and leaves of single trees. It needs ffmpeg:

```
python3 benchmarks/tree_road/film.py build/local/kiln build/tree_road flight.mp4
```

## How trees get simpler

| Distance | Sculta | TreeGen |
|---|---|---|
| Up to 12 m | 25,000 to 144,000 triangles | 200,000 to 370,000, with textures of 2048 pixels |
| 12 to 32 m | The same | 42,000 to 65,000, which is 30% of what TreeGen makes |
| 32 to 110 m | 11,000 to 24,000, and simpler versions from Kiln | 4,600 to 7,700, and simpler versions from Kiln |
| Farther away | A billboard | A billboard |

A billboard is one of 16 pictures from all around the tree, on a surface that turns to the camera. `billboards.py` takes them with `kiln capture`: the color, the normals, and how deep inside the crown something is. So the sun and the sky light billboards like meshes, and it works for leaves that only exist in a shader. They stand a bit in front of the trunk, so that the shadow of the tree falls on them as it does on the branches.

Nobody should see how trees change. Three things are needed for that:

* **Each pixel changes by itself:** with `dissolve`, both levels are drawn for a while, and share the pixels
* **One shadow for all levels:** the mesh for 32 to 110 m casts it, with `only_shadow`. Before, whole groups of trees got another shadow at once
* **The same brightness:** the step `colors` looks at each level and the one before from where they change, with the sun from three sides, and corrects the color. Without this, a level was between 50% and 136% as bright as the one before

`switches.py` measures what is left. The camera stands still, and the distances grow by half in 3 seconds, so nothing else changes:

| Average of 8 by 8 pixels | Largest change in a frame, of 255 | Worst frame: blocks that change by more than 2 |
|---|---|---|
| On the road, before | 25 | 1.89% |
| On the road | 8 | 0.30% |
| Above the trees, before | 63 | 4.00% |
| Above the trees | 5 | 0.10% |

What is left is as much as before the distances begin to grow: 8 and 0.27%, and 5 and 0.06%.

## What it found

On a GeForce RTX 4070 Laptop, in milliseconds of the GPU:

| View | Trees | Meshes only: median | Slowest | With billboards: median | Slowest |
|---|---|---|---|---|---|
| Road | Sculta | 18.3 | 26.3 | 11.6 | 17.4 |
| Road | TreeGen | 18.4 | 35.9 | 12.2 | 25.8 |
| Above the trees | Sculta | 39.1 | 48.9 | 15.1 | 23.7 |
| Above the trees | TreeGen | 98.5 | 117.7 | 15.7 | 38.9 |

* **Triangles of far trees** were the bottleneck: up to 196 million in a frame. Kiln's simpler versions have fewer, but they cost too much when thousands of trees are in view
* **Shadow maps** cause the slowest frames. Most frames draw none, and then a few draw several. They got cheaper when only the simple meshes cast shadows
* **Smooth changes** cost up to 1 ms, because trees are drawn twice where they change
* **The CPU** is not a limit: it takes less than 2 ms in all cases

What is still wrong:

* Trees farther away than 160 m cast no shadows
* They only have pictures from the side, so they are wrong from straight above
* Trees do not move in the wind

What Kiln could do itself:

* Make billboards for any mesh with `copies`. Here, a shader of the game does it, and has to work around three things: `Place` does not say where the camera is or how a copy is turned, and Kiln judges the size of a billboard by the mesh before the shader moves it
* Read the colors of vertices. TreeGen darkens inner leaves with them, so `treegen.mjs` puts that shade into the whole part of u

## Licenses

TreeGen and the plants that it makes are under the MIT license. Nothing of it is in this repository, and neither are the files that `make.py` writes. Whoever shares them has to add TreeGen's license. The photos from Poly Haven are CC0.
