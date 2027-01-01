# Kiln @VERSION@

Kiln is a 3D game engine that you use together with an AI agent, such as Claude Code. There is no editor window. You say what you want, the agent writes the game as text files and tests it, and you play it.

@linux@This is an early version. It runs on 64-bit Linux: Ubuntu 24.04, or anything about as new.
@windows@This is an early version. It runs on 64-bit Windows 11, and probably on Windows 10.
@macos@This is an early version. It runs on Macs with Apple's processors (M1 or newer) and macOS 14 or newer.

## What you need

@linux@* A graphics card with a driver for Vulkan 1.3. A GeForce GTX 1080 or faster suits large games. Graphics that are built into the processor are enough for small ones
@windows@* A graphics card with a driver for Vulkan 1.3. A GeForce GTX 1080 or faster suits large games. Graphics that are built into the processor are enough for small ones
@macos@* A Mac with an M1 is enough for small games. The large sample games reach about 30 frames per second on it
* An AI agent that can edit files and run commands. [Claude Code](https://claude.com/claude-code) finds its instructions here by itself. For others, name the file `AGENTS.md`

@linux@Nothing has to be installed. Unpack this folder where it can stay.
@windows@Nothing has to be installed. Unpack this folder where it can stay.
@macos@Nothing has to be installed. Drag this folder out of the disk image to where it can stay, such as your home folder.
@macos@
@macos@macOS blocks programs from the internet that Apple has not checked, and Kiln is one. If you trust where you got it, allow this folder once, in the Terminal:
@macos@
@macos@```
@macos@xattr -dr com.apple.quarantine ~/kiln-@VERSION@-macos-arm64
@macos@```
@windows@
@windows@Windows may warn about programs from the internet, because Kiln is not signed. To avoid this, right-click the `.zip` file before you unpack it, choose "Properties", and tick "Unblock".

## Try it

@windows@Right-click this folder and choose "Open in Terminal". Then:
@windows@
@macos@In the Terminal, where the first line says where you put this folder:
@macos@
```
@macos@cd ~/kiln-@VERSION@-macos-arm64
@macos@export PATH="$PWD:$PATH"
@linux@cd kiln-@VERSION@-linux-x64
@linux@export PATH="$PWD:$PATH"
@windows@$env:PATH = "$PWD;$env:PATH"
kiln run --project games/blocks
kiln run --project games/rally
```

If a window with a game opens, everything works. The line with `PATH` lets you write `kiln` instead of the whole path. It holds until you close the terminal.

## Make your first game

1. Start your agent in this folder, for example with `claude`, in the terminal where `kiln` works
2. Say what you want. For example:

   > Make a game in games/orbit. I fly a small spaceship seen from above, collect crystals, and avoid asteroids that get faster. It needs a menu, sound, and a high score.

3. Let it work. It makes the project, writes tests for the rules, and looks at pictures of the game
4. Play it: `kiln run --project games/orbit`
5. Say what to change, and play again. You can leave the game open: start it with `kiln run --listen --project games/orbit`, and changes appear while you play

What works well:

* Begin with something small that is fun, and add to it. Not everything at once
* Say how it should feel: "the ship is heavy and slides", "jumps should be higher and faster"
* Say what it should look like, or give the agent a picture
* Name a sample game to start from: "a race like games/rally, but with boats"
* When something is wrong, say what you did and what you saw

## Sample games

Start them with `kiln run --project games/<name>`. Change them as you like.

| Name | What it is |
|---|---|
| `blocks` | The smallest one. Read this first if you want to understand the files |
| `rally` | A rally car on gravel, with a co-driver |
| `drone` | A drone flying at the Golden Gate Bridge |
| `brawler` | Two players side by side against street gangs |
| `showcase` | A museum that uses everything Kiln can do |

@linux@F11 fills the screen, F3 shows how fast the game runs, F4 flies around freely, and F1 lists more keys, such as those for shadows and textures.
@windows@F11 fills the screen, F3 shows how fast the game runs, F4 flies around freely, and F1 lists more keys, such as those for shadows and textures.
@macos@Control+Command+F fills the screen, F3 shows how fast the game runs, F4 flies around freely, and F1 lists more keys, such as those for shadows and textures. Hold Fn for the F keys.

## Give your game to others

```
kiln export ../orbit --project games/orbit
```

@linux@This makes a folder next to this one, with a program and all its files. Pack it and send it. Players do not need Kiln.
@windows@This makes a folder next to this one, with a program and all its files. Pack it and send it. Players do not need Kiln.
@macos@This makes a folder next to this one, with an app that contains all its files. In Finder, right-click the app, choose "Compress", and send the result. Players do not need Kiln. macOS blocks the app at first, because Apple has not checked it: after trying to open it, they can allow it in System Settings, under "Privacy & Security".

If you use pictures, sounds, or fonts from others, check that you may pass them on, and put their licenses into the project as `.txt` files.

## 3D models

Kiln loads `.glb`, `.gltf`, `.fbx`, `.obj`, and `.stl` files. To make new models, the agent uses [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1, a separate program that you install yourself. Without it, games can use models that you already have, and simple shapes such as boxes and balls.

## What is in here

| | |
|---|---|
@linux@| `kiln` | The engine. `kiln --help` lists its commands |
@linux@| `kiln_player` | Becomes the program of an exported game. Keep it next to `kiln` |
@macos@| `kiln` | The engine. `kiln --help` lists its commands |
@macos@| `kiln_player`, `libMoltenVK.dylib` | Become parts of an exported game. Keep them next to `kiln` |
@windows@| `kiln.exe` | The engine. `kiln --help` lists its commands |
@windows@| `kiln_player.exe` | Becomes the program of an exported game. Keep it next to `kiln.exe` |
| `docs/building-games.md` | How everything works |
| `docs/reference.md` | Every component, command, file format, and script function |
| `extensions` | Native libraries that games can use, such as `net` for asking servers. Each has a README |
| `docs/extensions.md`, `include`, `tests/extensions` | How to add native libraries to Kiln, with five examples. Still experimental |
| `AGENTS.md`, `CLAUDE.md`, `.claude` | Instructions for the agent |
| `LICENSE` | The license of Kiln |
| `licenses.txt` | The same, and the licenses of the software inside Kiln |

@linux@This one cannot connect to ROS 2, and games that you export run on Linux. For Windows, get the package for Windows.
@windows@This one cannot connect to ROS 2, and games that you export run on Windows. For Linux, get the package for Linux.
@macos@This one cannot connect to ROS 2, and games that you export run on Macs. For Windows or Linux, get the package for that system.

Without an agent, you can also write games by hand. They are scenes in JSON and scripts in Lua. Begin with `kiln new games/mygame`, and then read `docs/building-games.md`.

## License

Kiln has the MIT license: use it, change it, and pass it on, also for money, as long as its license comes along. The games that you make are yours. `kiln export` adds `licenses.txt` for you, so leave that file in.

The pictures, fonts, and recordings in the sample games come from others. The README of each game names them.

## If something goes wrong

@linux@* **"cannot load libvulkan.so.1":** `sudo apt install libvulkan1`
@linux@* **Another error about Vulkan or the graphics card:** the driver is missing or too old for Vulkan 1.3. On Ubuntu with AMD or Intel graphics, `sudo apt install mesa-vulkan-drivers`. For NVIDIA cards, choose a driver in "Additional Drivers"
@windows@* **"cannot load vulkan-1.dll", or another error about Vulkan or the graphics card:** install the newest driver from NVIDIA, AMD, or Intel
@windows@* **"kiln" is not recognized:** do the first line of "Try it" again. Each new terminal needs it
@macos@* **"kiln" is not found:** do the first two lines of "Try it" again. Each new terminal needs them
@macos@* **macOS says that a file is damaged or cannot be opened:** do the line with `xattr` above
* **It is slow:** make the window smaller, or set `"render_scale": 0.67` in the `project.json` of the game
* **There is no sound:** the terminal says so if Kiln found no output. Otherwise, check which speaker the system uses
* **The computer has two graphics cards:** `--gpu <part of the name>` picks one
* **Anything else:** `kiln validate --project games/<name>` finds most mistakes in a game. Show its answer to the agent
