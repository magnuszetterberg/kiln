# Neon Fists

A side-scrolling street fight for one or two players on the same couch. Start it from the repository with:

```
build/local/kiln run --project games/brawler
```

F11 fills the screen.

| | Move | Punch | Kick | Jump | Spin | Pause |
|---|---|---|---|---|---|---|
| Player 1 | W A S D | F | G | H or Space | R | Esc |
| Player 2 | Arrows | J or numpad 1 | K or numpad 2 | L or numpad 3 | I or numpad 5 | Esc |
| Gamepad | Left stick | X | Y | A | B | Start |

* Alone, all keys and the first gamepad control the same hero. With two players and one gamepad, the gamepad belongs to player 2
* A second player can join at any time with F2, or Start on the second gamepad
* Punch, punch, punch ends in an uppercut, and punch, punch, kick sends them flying
* Tap a direction twice to run. Any attack while running is a flying kick
* Walk into someone to grab. Punch then uses the knee, and kick throws them behind you, into their friends
* Spin clears some space, but costs a little health
* Break barrels and boxes for food, money, and weapons. Punch picks a weapon up

M turns the music off. The game has 9 waves in 4 stages, two bosses, three levels of difficulty, and three continues.

## How it is made

| Path | Contents |
|---|---|
| `scripts/moves.lua` | All numbers: moves, health, and speed. Start here to change the balance |
| `scripts/fight.lua` | What fighters can do, and what hits whom |
| `scripts/enemies.lua` | How the gang decides |
| `scripts/players.lua` | From keys and gamepads to moves |
| `scripts/game.lua` | Waves, lives, score, and the camera's place |
| `scripts/items.lua`, `effects.lua`, `hud.lua`, `menu.lua`, `camera.lua`, `lights.lua` | The rest |
| `tools/make_fighters.py`, `make_animations.py`, `make_city.py` | Write the Sculta scripts, the bones, and the animations |
| `tools/make_scene.py`, `scene_game.py` | Write the scene, prefabs, materials, and `project.json` |
| `tools/make_sounds.py`, `make_voice.py`, `deepen.sh`, `make_images.py` | Make the music, sounds, announcer, and images |

Change the tools and run them again instead of editing what they write. The portraits in `images` are captures of the fighters made with `kiln run --headless --capture`.

The tests play the whole game, alone and with two players, by pressing keys.

## Sources

* Brick, concrete, pavement, metal, and asphalt textures, and the sky: [Poly Haven](https://polyhaven.com), CC0
* Fonts: Bangers and Press Start 2P, SIL Open Font License, see `fonts`
* Announcer: [Piper](https://github.com/rhasspy/piper) with the voice en_US-ljspeech-high, trained on recordings in the public domain
* Meshes, animations, music, and sounds: made by the programs in `tools`
