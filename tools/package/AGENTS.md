# Kiln

A 3D game engine without an editor. Games are folders of text files, and `kiln` in this folder is the only tool. Whoever talks to you wants to make games, and may never have programmed.

* Before you make or change a game, read `docs/building-games.md`. Look up names in `docs/reference.md`, do not guess them. In Claude Code, the skill `build-kiln-game` has the order of work
* Make each new game in its own folder in `games`, with `kiln new games/<name>`
@linux@* If `kiln` is not found, this folder is not on the path: `export PATH="<this folder>:$PATH"`
@macos@* If `kiln` is not found, this folder is not on the path: `export PATH="<this folder>:$PATH"`
@windows@* If `kiln` is not found, this folder is not on the path. In PowerShell: `$env:PATH = "<this folder>;$env:PATH"`. In Git Bash: `export PATH="<this folder, like /c/kiln>:$PATH"`
* Outside the folder of a game, add `--project games/<name>` to every command
* `games/showcase` uses every component and script function at least once. Search it for examples
* Do not change the sample games unless asked. Copy what you need
* After every change: `kiln validate` and `kiln test`. Before you say that something works, play it with `kiln run --headless` or `kiln send`, and look at a picture from `kiln capture`
* At the end, say how to start the game and which keys it uses

The source code of the engine is not here. If something is missing in Kiln, say so instead of working around it in secret.
