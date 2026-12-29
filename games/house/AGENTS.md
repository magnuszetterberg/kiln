# House

The location of a horror game. Read `README.md` first: meshes, images, materials, and scenes are written by the programs in `tools`, so change those.

Kiln games are text files, worked on with one command, `kiln`. There is no editor.

* `kiln schema` prints every component, file format, command, and script function. Read it first
* `kiln validate` checks all files. `kiln test` runs `tests/*.test.lua`. Do both after every change
* `kiln run` plays the game in a window. `kiln run --headless --listen &` keeps it running without one, and `kiln send "step 60" "show box"` gives it commands
* `kiln capture shot.png --size 640x360` makes a picture. Use tests and `kiln inspect` where they can answer the question
* `kiln export <folder>` makes a program for players

## Rules

* Write a test for every rule of the game
* Make meshes only with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1. Export `.glb`, and keep the Sculta script next to it
* Never edit `meshes`, `images`, `materials`, `scenes`, or `tests/gaps.test.lua` by hand
* After a change to the plan or to furniture, run `kiln test`: the bot has to get through every door
* Look at every room that changed twice, in `bright` and in `main`, with `tools/capture.py`
