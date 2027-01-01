---
name: build-kiln-game
description: Make or change a game with the Kiln engine, from an idea to an exported program. Use for anything in `games`, and whenever someone asks for a game.
---

Read `docs/building-games.md` first. Look up names in `docs/reference.md` instead of guessing them, and search `games/showcase` for an example of each.

## Order of work

1. `kiln new <folder>`. Write the rules of the game as a script with plain numbers before any looks
2. Write a test for each rule in `tests/*.test.lua`. Let a simple bot play a whole round, because bugs hide in the parts that nobody plays
3. Start `kiln run --headless --listen &`, and use `kiln send` to try things. Files are loaded again by themselves
4. Then looks: a camera, a sky image, materials, meshes. Capture small pictures, and look at each one before going on
5. Then feel: sounds, particles, camera shake, short pauses on hits. Then menus, and gamepads
6. `kiln benchmark --size 1920x1080 --budget 16.6`, in the busiest moment
7. `kiln validate`, `kiln test`, `kiln export`

## Meshes

Always use Sculta 0.5.1 (https://github.com/wrong-nebula/sculta), never Blender or hand-written files. Export `.glb`, and keep the script next to it. Look at every mesh from two sides before using it.

For trees and other plants, TreeGen Studio is an alternative that looks better. https://github.com/magnuszetterberg/kiln/tree/master/benchmarks/tree_road shows how to install it, and has scripts to adapt. Do not use its trees without the simpler levels and billboards from there.

## Things that go wrong

* A game that only shows its menu in pictures. Click through it with `click`, and capture the game itself
* Everything is gray: there is no light with a clear direction, or no `environment` image
* Tests that use `math.random` for their bot, which changes the game's own random numbers. Give the bot its own generator
* Scripts start in the order of their entities. Do not use another script's functions in `start`
* Text that is too small on a TV. 24 pixels at 1280x720 is the least for a game played from the sofa
* A game nobody can win or lose. Let a bad bot lose and a good bot win, in tests
