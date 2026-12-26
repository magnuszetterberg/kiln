# The Divide

A calm film of just under three minutes that shows what Kiln learned in the milestone "Close the gaps". A line divides the picture. On the left is each scene as Kiln could draw it before, and on the right as it does now.

Nothing is edited. Both sides are drawn live, from one game with one camera. At the line, a plate names what each side has, with the milliseconds that this side takes on your GPU, as they are measured.

`kiln run --project games/divide`

F11 fills the screen, Space starts again, and Escape ends it.

It starts dark for 5 seconds, while it draws every place once. Then no cut has to wait for a file.

## What is on which side

| | Before | Now |
|---|---|---|
| 1 Sky | An image | A calculated sky with clouds, in which 12 hours go by |
| 2 Water | A flat mirror with a `waves` material | `water`: waves that boats float on, foam, and light that gets lost in the depth |
| 3 Exposure | Fixed | `auto_exposure` |
| 4 Shadows | From 5 of 100 lamps, because there was room for 32 shadow maps | From all 100 |
| 5 Decals | None | `decal` |
| 6 Finishes | The closest plain material | Clear coat, brushed metal, cloth, and skin |
| 7 Glass | See-through | Bends and blurs what is behind it |
| 8 Bounced light | In one box | In four |
| 9, 10 Culling | Everything is drawn, with all triangles | Only what can be seen, and simpler where it is far away |
| 11 Shaders | None | `shaders/glow_edge.glsl` and `shaders/liquid.glsl` |
| 12 Particles | 4,000 from the CPU | A million on the GPU |
| 13 Sharpness | Plain antialiasing, at 0.58 of the width and height | The same, sharpened |

The left side runs on the current engine with these features left out. It does not run an old version, so improvements that cannot be turned off are on both sides.

## How it is made

| File | Makes |
|---|---|
| `scripts/director.lua` | The film: 29 shots, where the line is, what happens when, and the texts |
| `tools/make_scene.py` | The scene with all places, the materials, `project.json`, and `scripts/places.lua` |
| `tools/make_meshes.py` | All meshes, with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1. Writes the script of the cloth first |
| `tools/make_images.py` | The island, posters, paint, cracks, and the other decals (needs numpy, scipy, and Pillow) |

Everything counts in half bars of the music, about 2.2 seconds each. A pianist does not play like a clock, so `tools/make_scene.py` has the second in which each half bar begins, found by matching the recording with the score. Every cut is on a note that is struck there. The split picture is a feature of the engine, see "Comparing" in `docs/building-games.md`.

## Sources

* Music: Prelude No. 1 in C major, BWV 846, by Johann Sebastian Bach, played by Kimiko Ishizaka for the [Open Well-Tempered Clavier](https://welltemperedclavier.org), CC0. The file is from the [Internet Archive](https://archive.org/details/bach-well-tempered-clavier-book-1), and was only made louder
* Sky: Qwantani Dusk 2, from [Poly Haven](https://polyhaven.com), CC0
* Surfaces: Aerial Rocks 02, Leafy Grass, Dark Brick Wall, Asphalt 04, Concrete Wall 006, and Hangar Concrete Floor, from [Poly Haven](https://polyhaven.com), CC0
* The car, the wheel, and the shapes of some meshes are from the other sample games
* Fonts: Anton and Michroma, SIL Open Font License, see `fonts/`
