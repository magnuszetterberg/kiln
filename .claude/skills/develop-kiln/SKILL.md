---
name: develop-kiln
description: Change the Kiln engine itself, in `src`, `tests`, `scripts`, or `cmake`. Use for engine bugs, new features, and performance.
---

`AGENTS.md` has the rules and the style. `docs/architecture.md` explains how a tick and a frame work, and where to add things.

## Order of work

1. For a rendering feature: search the web for current techniques first, and record the choice in `docs/rendering-research.md` with links
2. Write the change and its test together. Rendering tests draw 64 by 64 pixels and check numbers, not files with expected pictures
3. `scripts/build`, then `build/local/kiln_tests -tc="part of a name*"` for the tests in question
4. For performance: `scripts/performance` compares the small scenes in `benchmarks/quick` with the numbers kept for this GPU, and names the render pass that got slower. If a new feature has a cost that none of these scenes show, add a scene. For a closer look, `kiln benchmark` before and after, on a fast and on an integrated GPU, and record both
5. Look at a real game with `kiln capture --project games/brawler`, because tests do not see everything
6. Use new components and script functions in `games/showcase`. `tests/showcase_test.cpp` lists what is missing
7. Update `docs/building-games.md` for whoever makes games, run `scripts/reference.py`, and add a row to `docs/platform-status.md`
8. `scripts/ci`, review the diff, commit

## Things that go wrong

* `kiln_tests` without validation layers installed needs `KILN_TEST_VALIDATION=0`. `scripts/ci` has the layers
* The tests of the window and of the sound output need a display and speakers, so CI does not see everything that a player does
* Several captures of a large game at the same time can fill the memory of the GPU
* Nothing may be called finished on Windows until it has run there
