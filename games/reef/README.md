# Reef

A slow dive along an old coral reef, and down its slope into the deep, made to calm down with. There is nothing to win. Put on headphones, fill the screen with F11, and breathe along with the diver.

The tour goes around by itself in about ten minutes, and dives down to anemones, giant clams, garden eels, and a moray on its way. Move the mouse or swim to take over at any time. A quarter of a minute after the last touch, the tour goes on from where you are.

On the side of the open sea, the reef goes down to 45 meters, with cliffs, terraces, a canyon, and a mountain. The tour does not go there, and leaves you alone while you look around. It gets blue and dark on the way, so your torch comes on.

```
kiln run
kiln test     # swims the whole tour in four parts, then down the slope and to the edge
```

| Key | |
|---|---|
| Mouse | Look around. Click in the window to capture it, and press Escape to let it go |
| W, A, S, D | Swim |
| Space or E, Ctrl or Q | Up and down |
| Shift | Swim faster |
| F | Torch |

A gamepad works too: sticks, triggers for up and down, the left stick pressed to swim faster, and Y for the torch.

## What lives here

* **Corals:** about 78,000 around the tour and 157,000 on the slope, with sponges, sea fans, and whips. Each kind grows in groups and at a depth that it likes, and late ones are only as large as the gap that was left. Tables and branches grow near the light, then come plates, and sea fans and sponges below
* **Anemones** with arms that drift, curl to the mouth when they have caught something, and pull in when you come close. Clownfish live between the arms and hide there
* **Fish:** about 15,000 of 20 kinds in shoals that only the GPU moves (`shaders/shoal.glsl`), and 120 by themselves that get out of your way (`scripts/swimmer.lua`)
* **Large ones:** turtles, a manta ray, reef sharks, stingrays, and jellyfish. They pass by, but do not wait for you
* **On the ground:** crabs that flee sideways, shrimps, starfish, sea urchins, octopuses, sea cucumbers, sea slugs, and worms that vanish into their tubes
* **Sound:** the breath of the diver sets the pace for the bubbles and for how the body rises and sinks. Behind it are the snaps of shrimps, soft grunts of fish, and the hum of the sea

## How it is made

Everything comes from the programs in `tools`. Nothing is downloaded. All colors, roughness, and bumps come from the shaders, so there are hardly any images.

```
python3 tools/make_ground.py               # heights of the sea floor
python3 tools/make_meshes.py <sculta>      # all meshes, or those whose names start with what follows
python3 tools/make_scene.py                # places everything
python3 tools/make_sounds.py               # needs ffmpeg
```

These need Python with numpy, and `make_meshes.py` needs [Sculta](https://github.com/wrong-nebula/sculta). `make_scene.py` writes the scene, most materials, `scripts/fish.lua`, `shaders/swimmer.glsl`, and `shaders/shoal.glsl`, so change the program instead of those.

What a reef sounds like is described by the [University of Bristol](https://www.bristol.ac.uk/news/2015/april/coral-reef-soundscapes.html) and the [Natural History Museum](https://www.nhm.ac.uk/discover/sounds-of-coral-reef.html).
