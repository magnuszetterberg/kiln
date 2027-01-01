# Kiln

Kiln is a 3D game engine built for AI coding agents. You describe the game you want, and an agent like Claude Code builds it. Scenes, materials and scripts are plain text files, and everything runs through a single command-line tool called `kiln`. There's no editor.

It's written in C++20 and renders with Vulkan. Physics is handled by Jolt, and games are scripted in Lua. It runs on Linux, Windows and macOS.

| | |
|---|---|
| ![A fighter on a rainy street at night](docs/images/brawler.jpg) | ![A drone flying toward the Golden Gate Bridge](docs/images/drone.jpg) |
| ![A rally car at the start of a forest stage](docs/images/rally.jpg) | ![Balls of different materials on shelves](docs/images/showcase.jpg) |

To see it in motion, watch [a flight from a hangar to the Moon in one unbroken take](https://www.youtube.com/watch?v=k_bL6VUNnC0) on the [Kiln Engine YouTube channel](https://www.youtube.com/@kilnengine).

**This is an early version.** File formats, commands and Lua functions can still change between releases. Linux with an NVIDIA or Intel GPU is the best tested. Windows has had much less testing, and we have no results from AMD cards yet, so [tell us how it goes](CONTRIBUTING.md) if you have one.

If you just want to make games, download the prebuilt package from the Releases page instead of building from source. It's available for Windows and Linux. For macOS, `scripts/package` makes one.

## Building on Linux

You'll need Ubuntu 24.04 or newer, or the equivalent packages on your distro.

```
sudo apt install git python3 cmake ninja-build g++ glslang-tools libvulkan1 mesa-vulkan-drivers vulkan-validationlayers libwayland-dev libxkbcommon-dev xorg-dev
scripts/build
```

Then try one of the sample games:

```
build/local/kiln run --project games/rally
```

### For Windows, on Linux

With Docker installed, `scripts/package` makes the archives for both Linux and Windows in `build/package`. The one for Windows is built with MinGW and tried with Wine, so no computer with Windows is needed. For the programs alone, install MinGW-w64 and run:

```
cmake -S . -B build/windows-mingw -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/windows-mingw.cmake
cmake --build build/windows-mingw
```

## Building on Windows

Install these first:

* Visual Studio 2022 or newer with the "Desktop development with C++" workload. The standalone [Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) work too
* [Python 3](https://www.python.org/downloads/). Tick "Add python.exe to PATH" in the installer
* The [Vulkan SDK](https://vulkan.lunarg.com/sdk/home)
* [Git](https://git-scm.com/downloads/win)
* An up-to-date graphics driver

Open **x64 Native Tools Command Prompt for VS** from the Start menu, go to the folder where you cloned the repo, and run:

```
scripts\build
build\local\kiln run --project games\rally
```

The regular Developer Command Prompt won't work, because it targets 32-bit.

Windows support is newer and has had a lot less testing than Linux. If something breaks, please open an issue.

## Building on macOS

You'll need a Mac with an Apple processor, macOS 14 or newer, Xcode or its command line tools (`xcode-select --install`), and [Homebrew](https://brew.sh). macOS has no Vulkan of its own, so Kiln uses [MoltenVK](https://github.com/KhronosGroup/MoltenVK), which translates it to Metal.

```
brew install cmake ninja glslang vulkan-loader vulkan-validationlayers molten-vk
scripts/build
build/local/kiln run --project games/rally
```

`scripts/package` makes a disk image (`.dmg`) in `build/package` with everything needed to make games. The programs in it are not signed with an Apple developer account, so macOS blocks them on other Macs until the user allows them.

So far, macOS has only been tested on one M1.

## Sample games

| Folder | Description |
|---|---|
| `rally` | Rally driving on gravel, with a co-driver reading pace notes |
| `drone` | FPV-style drone racing around the Golden Gate Bridge |
| `brawler` | Side-scrolling beat 'em up with two-player couch co-op |
| `blocks` | Falling blocks to fill rows with. The simplest sample, so a good one to read first |
| `showcase` | A walk-through museum of the engine's features |
| `depot` | A robot warehouse for ROS 2: an arm, a rover with lidars and a depth camera, and a drone. Its [README](games/depot/README.md) shows how to connect your own nodes |
| `house` | An abandoned house at night to walk through with a flashlight. The location of a horror game, without the game so far. Needs about 4 GB of free graphics memory, and its [README](games/house/README.md) says how to make its images first |
| `reef` | A slow dive along a coral reef full of life, to calm down with. Its [README](games/reef/README.md) says what lives there |
| `cascade` | Build with blocks, and let water run over them: springs, waterfalls, and pools. Its [README](games/cascade/README.md) has the keys |
| `forest` | A stream in a mossy forest at dusk, with a camp fire, fog, and fireflies. Watch it, or walk around. Its [README](games/forest/README.md) says how the water finds its way |
| `momentum` | A 70-second showreel, rendered in real time |
| `divide` | A split-screen comparison of the renderer before and after its biggest update |
| `odyssey` | In the making: one shot of eight minutes from a stream at night to a base on the moon. The first two and a half minutes are finished, and the rest is a rough version in simple shapes. Its [README](games/odyssey/README.md) lists the chapters |

If you have a scene in Blender, Kiln can import it:

```
build/local/kiln import street.blend scenes/street.scene.json --project my_game
```

To turn a game into something you can send to a friend, export it:

```
build/local/kiln export build/games/rally --project games/rally
```

You get a folder with an executable and everything the game needs. On macOS, that's an app. Exports only run on the platform you built them on.

## Show what you made

Made something with Kiln? We'd love to see it, whether it's a finished game or a small experiment. [Open an issue](https://github.com/magnuszetterberg/kiln/issues/new?title=Made%20with%20Kiln%3A%20) with a screenshot, a video or a link, and a few words about it.

## Performance

You'll need a GPU that supports Vulkan 1.3. When you start a game with `kiln run`, press F1 for a list of keys that turn shadows, textures, and other parts of the picture on and off, or F3 to see frame timings. F11 toggles fullscreen, and so does Control+Command+F on a Mac.

To benchmark a game:

```
build/local/kiln benchmark --project games/rally --size 1920x1080
```

If you have more than one GPU, add `--gpu` and part of its name, such as `--gpu 1080`.

## Documentation

* [Making games](docs/building-games.md)
* [Reference](docs/reference.md) for components, commands, file formats and Lua functions
* [Extensions](docs/extensions.md) in C, C++ or Rust, which are still experimental
* [How the engine works](docs/architecture.md)
* [What's been tested on which platform](docs/platform-status.md)

Want to help? Start with [CONTRIBUTING.md](CONTRIBUTING.md). [AGENTS.md](AGENTS.md) covers the code style and what to do before you commit. `scripts/test` runs the tests.

## License

Kiln is released under the [MIT license](LICENSE). Third-party libraries in `third_party` and some of the art, fonts and audio in `games` have their own licenses, which you'll find alongside them.
