# Quick performance checks

Eleven small scenes, each built to load one part of the renderer. They show within a minute whether a change made something slower, and which render pass it was.

```
scripts/performance
```

This builds Kiln, plays each scene for 120 frames at 1920x1080 on this machine's GPU, and compares the GPU time of the frame and of every render pass with the numbers in `baselines`. A pass counts as slower if it takes over 10% and over 0.1 ms longer, also after two more tries. Then the command fails and names the pass.

| Scene | What it loads |
|---|---|
| `sun` | The lighting of a plain scene with a sun. Nothing moves, so its shadow maps are only drawn once |
| `moving_shadows` | Shadow maps of the sun and of a point light, which a turning blade makes Kiln draw again in every frame |
| `sun_shafts` | Beams in fog from the sun alone |
| `lamp_shafts` | Beams in fog from four spot lights and two point lights |
| `many_lamps` | 48 point lights without shadows |
| `area_lights` | Four area lights with shadows |
| `probes` | Light that bounces between surfaces |
| `clouds` | The sky of an `atmosphere`, with clouds |
| `water` | Water that fills most of the picture |
| `swarm` | Half a million particles that light falls on |
| `mirror` | A chrome ball with a `mirror` |

All of them show the same street of boxes and pillars, from a camera that stays where it is, so two runs give the same numbers. On a GTX 1080, all of them together take 20 seconds.

## Baselines

There is one file in `baselines` for each GPU, named after it. On a GPU without one, the first run writes it. Commit it, so that later changes are compared with it.

If a change has to cost time, or saves some, run `scripts/performance --update`, commit the new numbers with the change, and say in the commit what got slower and why. Only the scenes whose time changed get new numbers, so the diff of the file shows the cost. To measure everything again, after a new driver for example, delete the file.

Numbers also move with the driver, and with other programs that use the GPU. Close games and video players first. `KILN_TEST_DEVICE=<part of name>` picks the GPU, as for the tests.

## Changing the scenes

`make.py` writes the two files that repeat one thing many times: the boxes and the 48 lamps. Everything else is written by hand. After changing a scene, update the baselines of every GPU you have, because the old numbers no longer mean anything.

Not covered yet: grass and other `ground_cover`, terrain, animated characters, particles of the `particles` component, decals, and UI.
