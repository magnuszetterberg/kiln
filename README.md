# Kiln

A 3D game engine that you use together with an AI agent, such as Claude Code. Games are text files, and one command, `kiln`, does everything. There is no editor window.

This repository has the engine and seven sample games. To only make games, the archive that `scripts/package` makes for Linux or Windows is easier: it needs no compiler.

## Build on Windows

Kiln has been tried on one computer with Windows 11, see `docs/platform-status.md`. Results from others are welcome there.

1. Install:
   * Visual Studio 2022 or newer, or only its [Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022), with "Desktop development with C++". This includes CMake and Ninja
   * [Python 3](https://www.python.org/downloads/), with "Add python.exe to PATH"
   * The [Vulkan SDK](https://vulkan.lunarg.com/sdk/home). To build and play, its shader compiler alone is enough: [glslang](https://github.com/KhronosGroup/glslang/releases), with its `bin` folder on the PATH. Without the rest of the SDK, turn off the Vulkan checks before you run the tests: `set KILN_TEST_VALIDATION=0`
   * [Git](https://git-scm.com/downloads/win), and the newest driver of the graphics card
2. Open "x64 Native Tools Command Prompt for VS" from the Start menu. The usual developer prompt builds for 32 bits, which does not work
3. Clone this repository, go into its folder, and then:

```
scripts\build
build\local\kiln run --project games\blocks
build\local\kiln run --project games\momentum
```

`scripts\package` makes `build\package\kiln-<version>-windows-x64.zip`, which people can use without all of this.

## Build on Linux

On Ubuntu 24.04 or newer:

```
sudo apt install git python3 cmake ninja-build g++ glslang-tools libvulkan1 mesa-vulkan-drivers vulkan-validationlayers libwayland-dev libxkbcommon-dev xorg-dev
scripts/build
build/local/kiln run --project games/momentum
```

## Sample games

| Name | What it is |
|---|---|
| `blocks` | The smallest one |
| `rally` | A rally car on gravel, with a co-driver |
| `drone` | A drone flying at the Golden Gate Bridge |
| `brawler` | Two players side by side against street gangs |
| `showcase` | A museum that uses everything Kiln can do |
| `momentum` | A film with music that plays in the engine |
| `divide` | A film that compares what Kiln could draw before and what it can draw now |

To make a program of one, for example: `build/local/kiln export build/games/rally --project games/rally`

## Try other graphics cards

The card needs a driver with Vulkan 1.3. On Windows, write `build\local\kiln`.

* `kiln benchmark --project games/rally --size 1920x1080` prints the milliseconds of each part of a frame
* `--gpu <part of the name>` picks a card, if there are several
* `scripts/test` runs all tests. `KILN_TEST_DEVICE=<part of the name>` picks the card for them
* While a game runs, F3 shows how long the parts of a frame take, and F11 fills the screen

## More

* `docs/building-games.md`: how to make a game
* `docs/architecture.md`: how the engine works
* `docs/platform-status.md`: what has been tested where
* `AGENTS.md`: instructions for agents, and the rules for changes

## License

[MIT](LICENSE). The software in `third_party` and the pictures, fonts, and recordings of others in `games` have their own licenses, which are next to them or in the README of the game.
