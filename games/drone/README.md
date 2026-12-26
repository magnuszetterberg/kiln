# Golden Gate Drone

A drone simulator over the real Golden Gate: elevation and aerial images of the U.S. Geological Survey, and a bridge in true size. Fly a race through 22 gates, or explore freely.

`kiln run --project games/drone`

| | Keyboard | Gamepad |
|---|---|---|
| Up, down, turn | W, S, A, D | Left stick |
| Fly | Arrow keys | Right stick |
| Chase or first person view | C | Y |
| Easy or acro mode | M | X |
| Restart | R | B |
| Pause | Escape | Start |

In easy mode, the sticks choose a speed, and the drone levels itself. In acro mode, they choose how fast it turns, as on a racing drone.

## How it is made

| File | Makes |
|---|---|
| `tools/fetch.sh` | Downloads elevation and images |
| `tools/make_terrain.py` | `terrain/`: the landscape, its picture, and where trees stand |
| `tools/bridge.py` | Where the bridge and its roads are |
| `tools/make_scene.py` | The scene, prefabs, materials, and `project.json`. Change the course here |
| `tools/make_sounds.py`, `tools/make_images.py` | `sounds/` and `images/` |
| `meshes/*.sculta` | The mesh next to it |

## Sources

* Elevation (3DEP) and aerial images (NAIP Plus): U.S. Geological Survey, The National Map, public domain
* `sky.hdr`: "Kloofendal 48d Partly Cloudy (Pure Sky)" from Poly Haven, CC0
* Fonts: Chakra Petch and Share Tech Mono, SIL Open Font License, see `fonts/`
