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

On a GeForce GTX 1080 with 8 GB, at 1920x1080. "Before" is Kiln 0.4.0:

| Scene | GPU, walking, before | After | First picture, before | After | Graphics memory, before | After |
|---|---|---|---|---|---|---|
| `share_0` | 28.1 ms | 16.0 ms | 2.5 s | 0.2 s | 0.6 GB | 0.6 GB |
| `share_25` | 49.1 ms | 27.0 ms | 44 s | 1.3 s | 3.2 GB | 3.5 GB |
| `share_50` | 60.9 ms | 31.8 ms | 85 s | 2.3 s | 5.5 GB | 4.2 GB |
| `jungle` | stopped | 35.9 ms | never | 4.4 s | too much | 4.4 GB |

The first pictures after the change are those from the second start on. The very first start of `jungle` takes 100 seconds, because Kiln makes the simpler versions of its meshes then.

What was wrong, and is better now:

* **Shadows** took half of the time while walking, because all maps were drawn again whenever the camera moved. Along the river it was still 7 to 20 ms later on, because maps were drawn again whenever a mesh in them got more or less detail
* **Memory:** every mesh was in graphics memory with all of its triangles, also when only a simple level of it was drawn
* **Loading:** levels of detail were made again at every start
* **Images:** only 4096 fit at the same time, and all others were white. `jungle` has 8121
* **Bounced light** was missing for 10 seconds after the start, so large parts of the picture were black
* **Ambient occlusion** missed most of the gaps between fallen leaves. Getting them right takes up to 1 ms more

What is still wrong:

* **Single longer frames:** one shadow map of the whole `jungle` takes up to 11 ms, and is drawn again every few steps
* **The first start** is slow
* **CPU:** choosing what to draw takes 20 ms in `jungle`
* **Main memory:** `jungle` takes 10 GB, because all meshes are kept there with all their detail
* **Leaves:** no light comes through them, so they are black against the sun

## What is different from Blender

* Materials are programs that only Blender can run. `convert.py` measures their colors at every vertex, and keeps the main line through the colors of each material. Roughness is one number per material
* Only the square itself is used, without the bay and the hills around it
* The haze is replaced by Kiln's `atmosphere`, and the water by `water`
* Plants do not move in the wind
