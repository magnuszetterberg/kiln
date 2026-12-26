# Gravel Rally

Drive against the clock on gravel, through a forest in the north. A co-driver reads the pace notes, and the ghost of your best run drives along.

`kiln run --project games/rally`

| | Keyboard | Gamepad |
|---|---|---|
| Drive | W, S, A, D, or arrow keys | Triggers and left stick |
| Handbrake | Space | A |
| Back on the road | R | Y |
| View: chase, far, bonnet | C | X |
| Look back | B | Right shoulder |
| Restart | Backspace | Back |
| Pause | Escape | Start |

There are three stages, at day, evening, and night. Corners go from 1, which is slow, to 6, which is almost straight. A hairpin is slower than 1.

## How it is made

| File | Makes |
|---|---|
| `tools/stage.py` | Where the road goes, and its pace notes. Change the stage here |
| `tools/make_terrain.py` | `terrain/`: the landscape around the road, and the places of all trees, houses, signs, and people. Also `scripts/stage.lua` |
| `tools/make_scene.py` | The scene, the car, materials, and `project.json` |
| `tools/make_voice.py` | The voice of the co-driver |
| `tools/make_sounds.py`, `tools/make_images.py` | `sounds/` and `images/` |
| `meshes/*.sculta` | The mesh next to it |

Run `make_terrain.py` before `make_scene.py`.

## Sources

* `textures/`, `day.hdr` (Autumn Field), and `dusk.hdr` (Qwantani Dusk 2): Poly Haven, CC0
* The voice: [Piper](https://github.com/OHF-Voice/piper1-gpl) with `en_US-ljspeech-high`, trained on the LJ Speech recordings, public domain
* Fonts: Barlow Condensed and Share Tech Mono, SIL Open Font License, see `fonts/`
