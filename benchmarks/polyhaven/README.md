# Poly Haven

Scenes that artists have built in Blender, to find out how close Kiln gets to a path tracer, and what it cannot do yet. Everything keeps its triangles and the size of its images. Do not make any of this lighter to get better numbers.

| Name | Scene | What is in it |
|---|---|---|
| `alley` | [The Hidden Alley](https://polyhaven.com/collections/hidden_alley) | 1,400 things with 8.9 million triangles, 120 materials, four large area lights, two suns, and light that has to bounce between walls |

```
curl -O https://dl.polyhaven.org/file/ph-assets/Scenes/hidden_alley.zip
unzip hidden_alley.zip -d hidden_alley
KILN=build/local/kiln python3 benchmarks/polyhaven/make.py alley hidden_alley/ph_hidden_alley.blend build/alley
cd build/alley
kiln benchmark scenes/walk.scene.json --size 1920x1080 --frames 4320 --timeline alley.csv
```

`make.py` starts `kiln import --detailed`, and then adds what only this scene needs, such as fog, lamps, and a few materials. It needs NumPy, Blender 4.2 or later, about 5 minutes, and 2.5 GB on the disk. If Blender is not found by itself, name it in the variable `BLENDER`. With `scenes` at the end of the third line, it only does its own part again, in less than a second. Run nothing else on the GPU during the benchmark.

| Scene | What it is for |
|---|---|
| `walk` | The benchmark: 72 seconds through the alley and back |
| `still` | The view of the camera in Blender, to compare the pictures. Blender makes its picture 1.3 stops brighter afterwards, and adds the fog then |
| `moods` | Buttons for day, evening, and night, and for sun, fog, and rain |

Everything on Poly Haven is CC0. The alley also uses an image with "TexturesCom" in its name, which seems to come from somewhere else, so do not commit the files.

## What is different from Blender

* Materials are programs that only Blender can run. The import writes their results into images: once for each material if they only depend on the UV, and on the surface itself if they depend on places or painted colors. Those are sharpest near the place where the camera starts
* Walls and ground that Blender moves in and out by an image are flat here, with bumps
* The rooms behind the windows are painted by a material that follows the camera. Here, they are dark
* Fog is the same everywhere, and does not drift
* The rat has no hair
* The glass of the lamp at the door glows by itself, because Kiln does not light it from inside
* No light comes through leaves
