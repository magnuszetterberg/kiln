# Cascade

Water runs out of a spout, over blocks, and into a pool. Move the blocks, and it finds another way. There is nothing to win.

```
kiln run
kiln test
```

| Mouse or key | |
|---|---|
| Left mouse button | Use the tool that is chosen |
| 1 | Move: drag a block or a spout. While dragging, the wheel lifts it |
| 2 | Add a block, on the side of what you click |
| 3 | Add a spout that water comes out of. There can be 6 |
| 4 | Remove a block or a spout |
| C | Dry up all water |
| R | Start again |
| Right mouse button, wheel | Turn the camera, and go closer |
| W, A, S, D | Move the view |

The slider sets how much water comes out of each spout.

## How it is made

* `scripts/game.lua` has all rules. Blocks stay in a grid of half a meter, and glide from cell to cell, so that they push the water
* The water is a `fluid`, with a `fluid_source` in each spout. `docs/building-games.md` says how these work
* `meshes/*.sculta` are the scripts of the meshes next to them, and `tools/make_sounds.py` makes the sounds
