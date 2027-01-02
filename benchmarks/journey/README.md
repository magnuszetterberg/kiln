# Journey

One flight without a cut, to find out where Kiln gets slow: through a hangar full of detailed models, over a forest and a lake, up through the clouds, along the hull of the space station, to the moon, and into a base there. Earth, the moon, and the way between them have their real sizes.

There is a [video of the whole flight](https://www.youtube.com/watch?v=H01tSsviJSs).

The land is real: satellite pictures and heights around a place in Dalarna, Sweden, in five squares inside each other. They are from 8 to 3000 kilometers wide, on top of a globe. 1.2 million trees and 3.4 million tufts of grass stand as far as one can see. Do not make any of this lighter to get better numbers. It is meant to show what the engine cannot do yet.

```
python3 benchmarks/journey/fetch.py ~/journey-downloads
python3 benchmarks/journey/make.py ~/journey-downloads path/to/sculta build/journey
cd build/journey
kiln benchmark scenes/burst.scene.json --size 1920x1080 --frames 7560 --timeline burst.csv
python3 ../../benchmarks/journey/analyze.py burst.csv
```

It needs NumPy, ffmpeg, Sculta 0.5.1, 7 GB on the disk, and a GPU with 8 GB. Run nothing else on the GPU meanwhile.

| Scene | How things get into memory |
|---|---|
| `resident` | Everything is there from the start |
| `burst` | A script spawns each place as one prefab shortly before it is seen, and destroys it afterwards |
| `spread` | The same, but one entity in every second tick |
| `from_0` to `from_120` | `burst`, but starting at that second of the flight, to look at one part |

`journey.lua` moves the origin twice, because positions have 32 bits: up to the space station on the way there, where they would be 3 centimeters apart, and to the base in empty space, because they are 32 meters apart at the distance of the moon.

Nothing has a collider, so this says nothing about physics.

The numbers in the corner are always on, because `make.py` sets `show_statistics`.

Satellite pictures: Sentinel-2 cloudless, https://s2maps.eu by EOX IT Services GmbH (contains modified Copernicus Sentinel data 2016 and 2017), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Heights: [terrain tiles by Mapzen](https://github.com/tilezen/joerd/blob/master/docs/attribution.md). The space station and the map of the moon are from NASA, and the models from [Poly Haven](https://polyhaven.com) (CC0).
