# Jungle

A walk through 48 by 48 meters of rainforest, to find out where Kiln fails when almost nothing repeats. About 1,300 plants each have their own mesh, and all leaves are real triangles. There are 146 million different ones, and 381 million with all copies. Do not make any of this lighter to get better numbers. It is meant to show what the engine cannot do yet.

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
| `share_50`, `share_25`, `share_0` | The ground, the stones, and all plants with copies, but only this share of the plants that exist once |

## What it found

Kiln 0.4.0 on a GeForce GTX 1080 with 8 GB, at 1920x1080:

| Scene | Until the first picture | Most memory | Graphics memory | GPU, standing | GPU, walking |
|---|---|---|---|---|---|
| `share_0` | 2.5 s | 0.7 GB | 0.6 GB | 17.5 ms | 28.1 ms |
| `share_25` | 44 s | 9.2 GB | 3.2 GB | 28.3 ms | 49.1 ms |
| `share_50` | 85 s | 16.6 GB | 5.5 GB | 32.3 ms | 60.9 ms |
| `jungle` | | 28.3 GB | | | |

`jungle` stops after 160 seconds, because there is no graphics memory left for 2.8 GB of indices.

* **Shadows:** they take 31 of the 61 ms while walking through `share_50`. Shadow maps are only drawn again when something in them changes, and that happens whenever the camera moves
* **Memory:** every mesh is in graphics memory with all of its triangles, also when only a simple level of it is drawn
* **Loading:** levels of detail are made again at every start
* **Leaves:** no light comes through them, so they are black against the sun

## What is different from Blender

* Materials are programs that only Blender can run. `convert.py` measures their colors at every vertex, and keeps the main line through the colors of each material. Roughness is one number per material
* Only the square itself is used, without the bay and the hills around it
* The haze is replaced by Kiln's `atmosphere`, and the water by `water`
* Plants do not move in the wind
