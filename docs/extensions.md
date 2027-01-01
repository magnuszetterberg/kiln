# Extensions

An extension is a native library that adds something to Kiln: components, Lua functions, events, and code that runs in every tick. It can be written in C, C++, Rust, or anything else that can make a library with C functions. Typical ones connect a game to a network, move faces and bodies, or bring in a library that already exists.

**This is experimental.** The interface may change with every release of Kiln until the first real extensions have shown what is missing. What exists today is the *core*, which every extension needs, [*pose*](#move-bones-and-blend-shapes), for bones and blend shapes, [*animation*](#animations-and-meshes), for any moment of an animation, [*mesh*](#animations-and-meshes), for surfaces, [*audio*](#listen-and-play-sounds), for what is heard, and [*physics*](#bodies-and-joints), for bodies and joints. [Later groups](#later-groups) lists what comes next.

* [Use an extension](#use-an-extension) is for people who make games
* [Write an extension](#write-an-extension) is for people who add something to Kiln
* [Why it is like this](#why-it-is-like-this) is for people who change the interface

## Use an extension

Copy the folder of the extension into the project, and list its `.extension.json` file in `project.json`, with its settings:

```json
{
    "name": "My game",
    "main_scene": "main.scene.json",
    "extensions": {
        "extensions/meter/meter.extension.json": {"scale": 3.28}
    }
}
```

From then on, its components work in scenes and prefabs, its functions are in a Lua table with its name, and its events call functions in scripts:

```json
"balloon": {"transform": {}, "meter": {"goal": 20}, "script": {"source": "balloon.lua"}}
```

```lua
function on_meter_reached(height)
    log("up there", height, meter.count())
end
```

* `kiln schema` in the project folder also lists the settings, components, functions, and events of its extensions, under `extensions`
* `kiln validate` checks them like everything else. `kiln test`, `kiln run`, and `kiln send` work as usual
* `kiln export` packs the library for the system of the player. An extension that only has a library for Linux cannot go into a game for Windows
* **Only use extensions you trust.** They are programs, not scripts: they can do everything on your computer that you can. Their code already runs when a project is loaded, also by `kiln validate`. A mistake in one can crash the game, which Kiln cannot prevent
* Changed libraries are loaded when Kiln starts again, not while it runs

### Ask servers

[extensions/net](../extensions/net) is an extension for games. With it, scripts ask servers over HTTPS, for example for a list of high scores. Its README says how to use it.

## Write an extension

All you need is [include/kiln/extension.h](../include/kiln/extension.h). Nothing is linked: Kiln passes its functions to the extension.

Five small examples are also the tests of the interface:

* [meter.c](../tests/extensions/meter.c) tells a script when its entity gets above a height. It shows components, settings, steps, and events
* [echo.cpp](../tests/extensions/echo.cpp) repeats what it hears from a thread of its own. It shows how anything that waits, such as a network connection, talks to a game
* [sway.c](../tests/extensions/sway.c) sways a head and a blend shape on top of any animation. It shows how to read and change a pose
* [parrot.c](../tests/extensions/parrot.c) repeats what another entity plays, in a higher voice. It shows how to listen, and how to play a sound of its own
* [dangle.c](../tests/extensions/dangle.c) lets a chain of bones hang and swing, such as a tail. It shows how to add bodies and joints, and how bones follow them

### Build it

```
cc -shared -fPIC -Iinclude meter.c -o meter.so
cc -shared -Iinclude meter.c -o meter.dylib
cl /LD /Iinclude meter.c
```

Then write where the libraries are into `meter.extension.json`. The paths start in the folder of that file, so the folder can be copied into any project:

```json
{"linux_x64": "meter.so", "windows_x64": "meter.dll", "macos": "meter.dylib"}
```

Link other libraries into yours, because `kiln export` only copies this one file. Keep the source code and build folders out of the project of the game.

### Say what it consists of

Kiln calls the one function that every extension has:

```c
#include <kiln/extension.h>

static const kiln_core* kiln;

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    kiln = get(setup, KILN_CORE);
    if (kiln == NULL) return; /* Kiln says that the versions do not fit. */
    kiln->describe(setup, &description);
    kiln->add_component(setup, &component);
    kiln->add_function(setup, "count", "meter.count() -> number", "How many goals have been reached", count);
    kiln->add_event(setup, "meter_reached", "height", "The entity has just reached its goal");
    kiln->add_step(setup, KILN_AFTER_PHYSICS, measure);
}
```

It only describes, and starts nothing, because Kiln also calls it to check a project. Everything needs a `doc`, since that is what people and agents find in `kiln schema`.

Names keep extensions apart. An extension named `face` has the Lua table `face`, and its components and events are named `face`, or `face_` and more. A name that scripts already use, such as `world`, is refused.

### What the core has

| Part | What it does |
|---|---|
| Description | `describe`, `add_component`, `add_setting`, `add_function`, `add_event`, `add_step` |
| Life | `start`, `scene`, `receive`, and `stop`, which are part of the description |
| Time | `time`: tick, seconds, length of the tick, and the seed |
| Messages for people | `log`, and `fail` with what is wrong and how to fix it |
| Lua | `answer` returns the result of a function, `send` calls `on_...` in scripts |
| Entities | `find`, `name`, `entities_with`, `read` and `write` for any field of any component, also Kiln's own, and `world_transform`, which is where an entity is with everything that its parents do to it |
| Other threads | `inbox` and `post` |

`read` and `write` use the names from `kiln schema`, and check values as scenes do. They are made for a few values per tick, not for every bone of a crowd.

### Move bones and blend shapes

These functions are in a group of their own, so an extension asks for them too:

```c
static const kiln_pose* poses;

poses = get(setup, KILN_POSE);
if (kiln == NULL || poses == NULL) return;
```

| Function | What it does |
|---|---|
| `model` | What can move in the mesh of an entity: the bones with their places at rest, the blend shapes, and the parts, such as the eyes, with their boxes |
| `read` | The pose as it is now: where each bone is in its parent, and the weight of each blend shape |
| `write` | Changes the pose. Bones or shapes can be null to leave them as they are |

A step at `KILN_AFTER_ANIMATION` usually calls all three, for each entity with its component:

```c
kiln_model model;
if (!poses->model(context, entity, &model)) return;
/* Make room for model.bone_count and model.shape_count. */
poses->read(context, entity, bones, model.bone_count, shapes, model.shape_count);
bones[head].rotation[0] = ...;
shapes[smile] = 0.6f;
poses->write(context, entity, bones, model.bone_count, shapes, model.shape_count);
```

* **Each tick begins again** with what the animation does, or at rest without an animator. So changes do not add up, and nothing has to be undone: stop writing to let go. What is written before the animation of a tick is lost
* **On top of an animation**, multiply what `read` returns with your own turn. To replace the animation, ignore what `read` returns. `write` does not need `read`
* **Find bones and shapes by name once**, and keep their numbers for as long as `model.id` stays the same. It changes when the entity gets another mesh
* **Several extensions** can move the same entity. Each one reads what those before it have written, in the order of `project.json`
* **The last word:** what an extension writes goes before `blend_shapes` in the mesh component, and `read` already has those in it
* Bones are relative to their parent, and parents come first in the list. To get the place of a bone in the entity, multiply from the first bone to that one
* Things with a `bone_attachment` follow, at the end of the place in the tick
* Written at `KILN_AFTER_ANIMATION`, a pose is there before physics moves. Written at `KILN_AFTER_PHYSICS`, it can follow what physics did

### Animations and meshes

Two small groups tell more about a character. `KILN_ANIMATION` is about its animations:

| Function | What it does |
|---|---|
| `clip` | How long an animation is, and whether it is a loop |
| `sample` | The pose at any moment of any animation, whether the entity plays it or not |
| `playing` | How far the animator is, and whether it has come to its end |

This is for whoever needs to know an animation before it plays: how long the steps of a walk are, or what somebody looks like at ease. The names are the same as in the animator, such as `#Walk`.

There is no function to play something, because the animator is a component like any other:

```c
kiln_value walk = {.type = KILN_TEXT, .count = 5, .as.text = "#Walk"};
kiln->write(context, entity, "animator", "animation", &walk);
```

It moves on just before `KILN_AFTER_ANIMATION`, so what is written at `KILN_AFTER_SCRIPTS` is seen in the same tick. With `from` and `to`, it plays only a part, such as the jump without the landing.

`KILN_MESH` has one function, `surfaces`. It gives the points and triangles of a mesh at rest, and which bones move each point. Use it to fit a body to an arm, or to find the lips in a face. It reads the file, so do that once for each model, and not in every tick.

### Listen and play sounds

The group `KILN_AUDIO` is for sounds:

| Function | What it does |
|---|---|
| `playing` | What an entity plays through its `audio_source`: the number of the sound, its file, how far it is, and how long |
| `samples` | Reads any part of it as one channel, with 48000 samples per second |
| `stream` | Begins a sound that the extension makes. The entity plays it through its `audio_source` |
| `feed` | Adds samples to the end of that sound |
| `finish` | Nothing more comes, so the sound ends when all of it was heard |

To listen, read from where you stopped the last time. With an entity and what the extension remembers about it in `self`, a step does this:

```c
kiln_sound sound;
if (!audio->playing(context, entity, &sound)) return;
if (sound.id != self->id) {
    self->id = sound.id;
    self->next = sound.position;
}
const int64_t ahead = (int64_t)(0.05 * sound.pitch * KILN_SAMPLE_RATE);
int64_t count = sound.position + ahead - self->next;
if (count > ROOM) count = ROOM;
if (count <= 0) return;
audio->samples(context, sound.id, self->next, self->samples, (uint32_t)count);
self->next += count;
```

* **Read ahead** if you need time to react, as lips do. How far is up to you: the whole file is there from the start. What another extension makes is only there up to `length`
* **A new number** means that something else plays, or the same again from the start. `position` never goes back otherwise, also not in a loop
* **When a sound is over**, it cannot be read any more. That can happen between two ticks, so read a little ahead if you must not miss the end
* You get the sound as it is in the file. For how loud it is meant to be, read `volume` of the `audio_source`
* What scripts play with `audio.play_once` belongs to no entity, so no extension hears it

To play, `feed` whatever you have, in pieces of any size:

```c
if (self->sound == 0) self->sound = audio->stream(context, entity, 24000, 1);
audio->feed(context, self->sound, samples, count);
```

* **The entity needs an `audio_source`**. Without a `clip`, it is only there for extensions. Its volume, group, pitch, and place in the world work as usual, and so do `audio.pause`, `audio.stop`, and `audio.fade` in scripts
* **From a thread or a network**, hand over the samples with `post`, and `feed` them in `receive`
* **Gaps make no clicks.** The sound begins when a tenth of a second is there. If less than half of that is left, it fades out at the end of what is there, and goes on when there is enough again
* **If you make the sound just in time**, keep a little more than a tenth of a second in store. `playing` tells how much: `length - position`
* `feed` returns 0 when the sound is over, because a script stopped it, the entity plays something else, or it is gone

Sounds always play at full speed, also in slow motion. So use `position` to know where a sound is, and not the time of the game.

### Bodies and joints

The group `KILN_PHYSICS` is for everything that moves by physics:

| Function | What it does |
|---|---|
| `body` | The body of an entity with a collider |
| `add_body`, `remove_body` | Bodies that the extension adds to an entity |
| `handle` | Changes one of those: what it touches, gravity, friction, damping, and whether it is in the world at all |
| `facts` | Whose body it is, whether it can move, its mass, and its center of mass |
| `read`, `write` | Where bodies are, and how they move. For many at once |
| `push` | Pushes and spins many bodies at once |
| `add_joint`, `remove_joint` | Holds two bodies together at a point, or one to the world |
| `drive` | Changes how far joints turn, and how hard they try to. For many at once |
| `ignore` | Lets two bodies pass through each other |
| `contacts` | What a body touched, and how hard each of them pushed it |
| `ray`, `sweep`, `overlap` | What is on a line, in the way of a solid, or inside of it |
| `walk` | Moves an upright capsule for one tick, as a character walks |

To push what the game already has, ask for the body of an entity:

```c
const uint64_t boat = physics->body(context, entity);
const kiln_push wind = {{force * (float)time.dt, 0, 0}, {0, 0, 0}};
physics->push(context, &boat, &wind, 1);
```

**Bodies of your own** are for things that consist of many parts, such as the limbs of a character or the links of a rope. They belong to one entity, so a game does not notice how many there are: rays, `physics.overlap`, and `on_collision` in scripts find the entity. When it is gone, they are gone too.

```c
kiln_body body = {0};
body.entity = entity;
body.solid.shape = KILN_CAPSULE;
body.solid.radius = 0.06f;
body.solid.height = 0.4f;
body.mass = 3.0f;
body.motion.rotation[3] = 1.0f;
body.handling.touches = KILN_STILL | KILN_DRIVEN | KILN_LOOSE;
body.handling.gravity = 1.0f;
body.handling.friction = 0.6f;
arm = physics->add_body(context, &body);
```

A body has no picture. Read where it is at `KILN_AFTER_PHYSICS`, and move a bone there with `KILN_POSE`. [dangle.c](../tests/extensions/dangle.c) does all of this for a chain of bones.

**Joints** are one kind that can be made into most others. Each of the three axes has two limits. An axis whose limits are the same is locked, so with two locked axes, it is a hinge. Each axis also has a speed and a strength. That is a motor, or a muscle, if the speed is computed from how far it still has to go. With a speed of 0, the strength is friction. Both can change in every tick, without making the joint again.

* **When to do it:** what is changed before physics counts in the same tick. `KILN_AFTER_ANIMATION` is the last chance, and the pose of the animation is there already
* **Contacts are real**, and not estimated: the sum of what a standing foot gets in one second is the weight on it. Only something so fast that it was stopped on its way is computed from its speed and mass
* **Contacts are of the last step.** What sleeps has none, so set `never_sleeps` for what should always feel. That keeps what touches it awake too
* **What touches what:** two bodies must both want it. Those of one entity only touch each other with `KILN_OWN`, and never the collider of that entity. Two bodies with a joint do not touch, unless it says `touch`
* **To move a character**, call `walk` with where it is and the speed that it should have. It slides along walls, climbs steps, stays on slopes, and goes along with a floor that moves. It changes nothing by itself: write the position that you get to the `transform`. Add gravity to the speed yourself, and keep what comes back for the next tick
* **Walking around some things only:** `lightest` in the filter leaves out loose things with less mass, and `fastest` those that move faster. So a parked car is in the way, but a ball is not, and a car that drives can hit somebody instead of moving them aside
* **For long chains that must not stretch**, such as a whole body, raise `speed_rounds` and `place_rounds`. That costs time for everything that they touch, so leave them at 0 otherwise
* **For something that is moved from outside**, such as a tracked hand, use a mass of 0, and `write` it with the speed that brings it to its goal in the next tick. It then pushes others as it should
* A script or a scene decides what the body of an entity is like. When that changes, its joints hold on to the new one
* Bodies of extensions do not float in water yet

### The life of a game

1. `start` is called in the first tick, and returns the state of the extension. Every later call gets it
2. `scene` is called after every scene has been loaded, also the first one. All entities from before are gone, but connections and other state stay
3. `stop` is called when the game ends or starts again. After a restart, `start` begins with a new state at tick 0

Keep everything in the state, and nothing in static variables, except for the pointer that `get` returned. One program can run many games: `kiln test` starts a new one for each test.

### The order of a tick

| Place | What has happened |
|---|---|
| | `receive` gets everything that threads have posted since the last tick |
| `KILN_START_OF_TICK` | |
| `KILN_AFTER_SCRIPTS` | `update` of all scripts, and clicks on the UI |
| `KILN_AFTER_ANIMATION` | Bones have moved |
| `KILN_AFTER_PHYSICS` | Bodies have moved, and scripts know about collisions |

If several extensions have a step at the same place, they run in the order of `project.json`.

Events reach scripts after the last extension is done with a place, but not at the start of a tick, when new scripts have not started yet. Those wait until `KILN_AFTER_SCRIPTS`. So Kiln never calls an extension while that is still busy with another call. In Rust, a `&mut` to the state is safe for this reason.

### Threads

Everything that has a `kiln_context` belongs to the thread of the game, and works only until the function that got it returns. Kiln notices most mistakes with this, does nothing, and says so.

Other threads have one function, `post`. It copies any bytes into the inbox of the extension, and never waits for the game:

```
thread:  data arrives  →  post(inbox, kind, data, size)
game:    next tick     →  receive(state, context, kind, data, size)  →  send(...) to scripts
```

An inbox can hold 64 MB. `post` returns 0 if it is full, which only happens if the game stands still for a long time. All threads must have ended when `stop` returns.

### Mistakes

* `fail` in a Lua function gives the script an error, with its file and line
* `fail` anywhere else stops the game, like an error in a script. The extension is not called again, except for `stop`
* Misspelled names and values that do not fit do the same as `fail`. An entity that is gone, or that does not have the component, is no mistake: `read` and `write` return 0

Exceptions and panics must not leave the extension. In C++, catch them in every function that Kiln calls. In Rust, use `catch_unwind`, and keep the default `panic = "unwind"`:

```rust
extern "C" fn step(state: *mut c_void, context: *mut kiln_context) {
    if let Err(panic) = catch_unwind(AssertUnwindSafe(|| run(state, context))) {
        fail(context, &message_of(panic));
    }
}
```

### The same input must give the same game

Tests of games depend on this. Take the time and the seed from `time`, and never from a clock. Work on threads is fine if the step waits for its result.

What comes from outside, such as a network, cannot be the same every time. Because it only enters through the inbox, always at the start of a tick, a later version of Kiln can record it and play it again.

## Later groups

The core must stay small enough for every extension to need it. The rest comes in groups that an extension asks for by name, such as `get(setup, KILN_POSE)`. `pose`, `animation`, `mesh`, `audio`, and `physics` are the first. These may follow, in the order that extensions need them:

| Group | What for | What Kiln itself still lacks |
|---|---|---|
| `world` | Create and remove entities, and read and write many values at once | |
| `follow` | Move an entity smoothly along places with times from outside | |
| `draw` | Points, lines, meshes, and images that change all the time | |
| `view` | The picture of a camera | |

Several extensions can share a character. With one for the face and one that gives the body muscles, a tick would be: animation, then the first moves the head and the neck, then the second turns that pose into the goals of the muscles, then physics, then the first moves the eyes, the jaw, and the face.

Also open:

* **Games that cannot wait.** An extension with a live connection should be able to say that the game must not be paused or slowed down
* **Recording** everything that comes through inboxes
* **A Rust crate** around extension.h, so that extensions in Rust need no `unsafe`

A new function must be useful for at least two quite different extensions. Nothing in the interface is about faces, robots, or networks. Extensions add to Kiln, but do not replace its renderer or physics.

## Why it is like this

| Decision | Reason |
|---|---|
| A C interface | Every language can call it, and it does not depend on the compiler. A C++ interface would not even work between two compilers ([Our Machinery](https://ruby0x1.github.io/machinery_blog_archive/post/creating-cross-language-apis)) |
| Groups that are found by name | [CLAP](https://github.com/free-audio/clap) does this for audio plugins, in both directions. Godot changed from one struct of functions [to looking them up by name](https://github.com/godotengine/godot-docs/pull/7378/files) |
| The version is part of the name, and a version never changes | `core/2` can exist next to `core/1`, so old extensions keep working. [Our Machinery](https://ruby0x1.github.io/machinery_blog_archive/post/api-versioning) also gives each interface its own version, and only accepts an exact match while it is unstable. So it is `core.draft/2` for now, and every change makes that number higher |
| Extensions listen to the game, and not to the speakers | A game must do the same with and without speakers, and in every run. It also makes reading ahead possible |
| `feed` only works on the thread of the game | Sound from outside then comes through the inbox like everything else, so there is one place to record it |
| Bodies of an extension belong to an entity, and are none themselves | Scripts, collisions, and rays see one character, and not 15 loose parts. Entities stay what scenes and scripts have made |
| One joint with three axes, limits, speeds, and strengths | It covers hinges, balls, friction, motors, and muscles, and changing it costs nothing. That is how [Jolt](https://github.com/jrouwe/JoltPhysics) and other engines build them too |
| Walking is a function, and not a component | An extension decides where its character goes in each tick, and often changes its mind when it sees how far it got. It is also what every character needs, and hard to get right: steps, corners, and slopes. It uses what [Jolt](https://jrouwe.github.io/JoltPhysics/class_character_virtual.html) has for it |
| Extensions play animations through the animator | One place decides what is played, and scripts, `kiln inspect`, and scenes see it |
| Contacts tell the impulse that was really applied | An estimate only fits two bodies that hit each other. It is wrong for what stands, leans, or is stacked |
| Functions for many bodies at once | A crowd has hundreds of them, and all change in every tick |
| Handles and copies, no pointers into Kiln | Kiln can move its data at any time, and an extension cannot break it by accident |
| No state in static variables | Restarts, tests, and several games in one program just work |
| One inbox, emptied at the start of a tick | Data from outside enters [in one place](https://root-11.github.io/intro-book/trunk/35_boundary_is_the_queue.html), so a run can be repeated. CLAP also marks each function with the thread it is for |
| A pose is read and written as a whole, and is gone after the tick | One call for each character instead of one for each bone, and an extension that stops or fails leaves nothing behind. Godot also [puts back the animation](https://godotengine.org/article/design-of-the-skeleton-modifier-3d/) after its skeleton modifiers |
| Events wait until the extension is done | Otherwise a script could call the extension again while it is still busy |
| Panics are caught in the extension | [Unwinding through a C function](https://rust-lang.github.io/rfcs/2945-c-unwind-abi.html) ends the program |
| Libraries are never unloaded | A thread or a thread-local variable may still need the code. [Loading changed code into a running game](https://ruby0x1.github.io/machinery_blog_archive/post/dll-hot-reloading-in-theory-and-practice) only works if data keeps its layout, and starting again is quick |
| Not compatible with GDExtension | That is an interface to Godot's own classes. Kiln would have to imitate Godot |

### Where the code is

`scene/extensions.cpp` loads libraries and checks what they describe. `Extensions` belongs to `ProjectSettings`, and never to the program, so that one project does not see the extensions of another. `scene/running_extensions.cpp` has the state of one game, and `Simulation` owns it. Values are converted in `scene/extension_values.cpp`, and for Lua in `sim/scripts.cpp`. `Animations` in `sim` has the poses, the animations, and the surfaces. The bodies and joints are in `sim/physics_extensions.cpp`.

To change the interface: change `extension.h`, make the number of the group higher, such as the one in `KILN_CORE`, and add a test to `tests/extension_test.cpp`, or to `tests/extension_physics_test.cpp`. Once a version has no `draft` in its name, it must not change any more, only get a successor.
