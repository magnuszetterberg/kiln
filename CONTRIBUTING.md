# Contributing

Bug reports, ideas and pull requests are all welcome.

## Reporting a bug

Open an issue and include:

* Your operating system, graphics card and driver version
* The Kiln version, or the commit if you built it yourself
* What you did, what you expected, and what happened instead
* The smallest project that shows the problem, if you can make one

Reports from Windows and from AMD graphics cards are especially useful, because those have been tested the least. "It works on my Radeon" is worth an issue too.

## Changing the engine

[AGENTS.md](AGENTS.md) has the code style, the layout of the source and the commands. It's written for AI agents, but it applies to everyone. [How the engine works](docs/architecture.md) explains where things belong.

Before you open a pull request:

1. For anything big, open an issue first, so we can agree on the approach
2. Add a test for what you changed
3. If you changed rendering, run `scripts/performance`. It takes a minute and tells you if a render pass got slower on your GPU. See `benchmarks/quick/README.md`
4. Run `scripts/ci`. Nothing runs automatically on GitHub, so say in the pull request that it passed, and on which system. On Linux it needs Docker, and on macOS clang-format 18 (`pipx install clang-format==18.1.8`)
5. Update the docs that your change affects

Using an AI agent is fine. Read what it wrote before you send it.

## Art, fonts and audio

Only add files that anyone may use, change and pass on, such as CC0 or the SIL Open Font License. List the source and the license in the README of the game.

By contributing, you agree that your work is released under the [MIT license](LICENSE).
