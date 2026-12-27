# Jungle

A walk through a rainforest by the sea, to find out where Kiln fails when almost nothing repeats. About 1,300 plants each have their own mesh, and all leaves are real triangles. There are 166 million different ones, and 1.9 billion with all copies. Do not make any of this lighter to get better numbers. It is meant to show what the engine cannot do yet.

The scene is "Stream Mouth" by Peak&Tower Flora, which has to be [bought](https://blendswap.com/blend/37524). Its license does not allow sharing the files, also not changed ones, so never commit anything from the output folder.

```
python3 benchmarks/jungle/make.py path/to/stream-mouth.blend build/jungle
cd build/jungle
kiln benchmark scenes/share_25.scene.json --size 1920x1080 --frames 8400 --timeline jungle.csv
```

It needs NumPy, Blender 5.3, about 20 GB of memory for the conversion, 7 GB on the disk, and 5 minutes. Run nothing else on the GPU meanwhile.

| Scene | What is in it |
|---|---|
| `jungle` | Everything |
| `share_50`, `share_25`, `share_0` | All land, forest, and stones, but only this share of the plants that exist once |

## What it found

Kiln 0.4.0 on a GeForce GTX 1080 with 8 GB, at 1920x1080:

| Scene | Until the first picture | Most memory | Graphics memory | |
|---|---|---|---|---|
| `share_0` | 17 s | 4.6 GB | 2.0 GB | works |
| `share_25` | 64 s | 13.4 GB | 4.8 GB | works |
| `share_50` | 109 s | 22.8 GB | 7.2 GB | most of the land and the trees are missing, without an error |
| `jungle` | | 30.3 GB | | stops after 3 minutes: no memory for 7.7 GB of vertices |

* **Shadows:** in `share_25`, a picture takes 37 ms on the GPU while the camera stands still, and 91 ms when it moves. Shadow maps are only drawn again when something in them changes, and then take 57 ms
* **Memory:** every mesh is in graphics memory with all of its triangles, also when only a simple level of it is drawn
* **Loading:** levels of detail are made again at every start
* **Leaves:** no light comes through them, so they are black against the sun

## What is different from Blender

* Materials are programs that only Blender can run. `convert.py` measures their colors at every vertex, and keeps the main line through the colors of each material. Roughness is one number per material
* The box of haze around the bay is replaced by Kiln's `atmosphere`, the water by `water`, and the foam on the reef has the same opacity everywhere
* Plants do not move in the wind
