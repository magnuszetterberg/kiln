# How to build a game with Kiln

This guide is for an LLM agent. A Kiln game is a folder of text files, and `kiln` is the only tool you need. `games` has complete examples: `showcase` uses every component and script function once, so search it to see how one is used. `blocks` is small. `drone` flies through a real place, `rally` has a car, a landscape, and a co-driver, `brawler` has animated characters and two players on one screen, `momentum` is a film that plays in the engine, with cuts, lenses, and slow motion, and `divide` is one that compares two versions of each scene. `house` is a furnished house at night, whose meshes, images, and scenes are all written by programs. `depot` is a robot simulation for ROS 2, with an arm, a rover, and a drone. The Kiln package has all but the two films and the house, which are too large, and the depot, which needs ROS 2.

## Start

```
kiln new mygame
cd mygame
kiln validate
kiln capture shot.png --size 640x360
```

`kiln new` writes a box that turns, a test for it, and an `AGENTS.md` for whoever works on the game later. Add the rules of your game there.

Run `kiln schema` once at the start. It prints every component, file format, command, and script function, so you never have to guess a name.

## Files

| File | Contents |
|---|---|
| `project.json` | Name, main scene, window size, tick rate |
| `*.scene.json` | Entities by unique name, each with its components |
| `*.prefab.json` | Entities to make copies of |
| `*.terrain.json` | A landscape from a gray image |
| `*.copies.json` | Many places for one mesh, such as the trees of a forest |
| `*.material.json` | Surface appearance |
| `*.rig.json`, `*.animation.json` | Bones of a mesh, and how they move |
| `*.glsl` | A shader of your own |
| `*.lua` | Behavior |
| `*.test.lua` | Tests |
| `*.extension.json` | Where the libraries of an extension are |

Paths inside files are relative to the project folder. Leave out fields that have their default value. `kiln format <file>` rewrites a file in the standard layout.

## Work loop

1. Edit files
2. `kiln validate` finds wrong names, bad values, missing files, and Lua syntax errors, with file and line
3. `kiln test` runs the tests, and prints what they `log`
4. `kiln run --headless --frames 120 --input keys.txt --inspect player` plays the game with scripted keys and prints an entity afterwards
5. `kiln capture shot.png`, or `--capture shot.png` on `run`, when you need to look. Use a small `--size`, or `--crop 100,40,300,200` for a part of the picture, as x, y, width, and height

`kiln run` without `--headless` opens the game in a window for a person to play. F11 fills the screen, or Control+Command+F on macOS. The window shows things between their places in the last two ticks, so motion is smooth on every display. Something that moves more than 6 meters in a tick jumps there.

Every game has the same keys for the person who watches. F1 lists them, with what is on and off:

| Key | Name in `view_keys` | What it does |
|---|---|---|
| F1 | `help` | The list of these keys |
| F3 | `statistics` | How long the parts of a frame take |
| F4 | `free_camera` | Fly around while the game goes on: W, A, S, D, Q, and E to move, shift for faster, the wheel to change the speed, and drag with the mouse to look. The game gets no keys meanwhile |
| F5 | `shadows` | Shadows of all lights |
| F6 | `ambient_occlusion` | Dark corners and gaps |
| F7 | `textures` | Without them, meshes are plain gray, and leaves show the cards that they are on |
| F8 | `wireframe` | Only the edges of triangles, as they are drawn right now, so also with less detail far away. No water or particles |
| F9 | `reflections` | Reflections of what is on the screen. Those from `light_probes` and the sky stay, and so do those in water |
| F10 | `bounced_light` | Light from `light_probes` |
| F11 | `fullscreen` | Fills the screen |

They only change the picture, never the game. With F3 on, they show what each part costs. `"view_keys": {"shadows": ["b"], "wireframe": []}` in `project.json` chooses another key, or none. If an action of the game uses one of these keys, the game gets it, but it is better to leave them free. Exported games only have `fullscreen`, unless `view_keys_in_export` is true.

Prefer tests and `--inspect` over images: they are exact and cost less to read. Every command accepts `--json`, and fails with a non-zero exit code. `kiln batch` runs one command per line from standard input.

An input file has one event per line, by tick (60 per second by default):

```
10 press right
40 release right
45 tap space
50 axis pad1_left_x -0.5
```

### A game that stays running

This is the fastest way to try things, because nothing has to be loaded again:

```
kiln run --headless --listen &
kiln send "step 60" "press right" "until shared.score > 0" "show player transform"
kiln send "capture shot.png 640x360" "visible"
kiln send quit
```

* Without `--headless`, the game runs in a window while it takes commands. `pause` makes it stand still, so that `step` is exact
* Each argument is one command, so put quotes around it. Only a single command works without them, as in `kiln send step 60`. The first that fails ends the call with a non-zero exit code
* Changed scripts, scenes, and prefabs are loaded before the next command. Meshes, images, materials, and sounds are too. A changed script keeps its variables: its top-level code runs again, but `start` does not
* In a changed scene, only what is different in the file changes in the game, so a player who has moved stays there. `reset` starts from the beginning
* After a mistake in a script, the game in the window waits until the file is corrected
* `visible` lists what the camera sees with bounds in pixels, and `pick 640 360` names the entity at a pixel, both without an image. `visible` does not notice when something else is in front
* `lua` runs code with the same functions as scripts, for example `kiln send "lua world.find('door').transform.position"`

[reference.md](reference.md) lists all commands.

## Scripts

Attach a script with `"script": {"source": "scripts/player.lua"}`.

```lua
function start()
    speed = 5
end

function update(dt)
    local x = 0
    if input.down("left") then x = x - 1 end
    if input.down("right") then x = x + 1 end
    entity.transform.position = entity.transform.position + vec3(x * speed * dt, 0, 0)
end

function on_collision(other, point, speed)
    if other.name == "coin" then other:destroy() end
end
```

* Global variables belong to one entity. Use `shared` for data that several scripts need, or `other:call("function_name", ...)`
* `vec3` values cannot be changed. Assign a whole new one: `position = vec3(1, p.y, p.z)`
* `entity.light` is nil if the entity has no light
* A destroyed entity raises an error when used. Check `other.alive` if you kept a reference
* `pairs` has no meaningful order. Use `ipairs` when order matters
* `math.random` is seeded, so a run can be repeated exactly. Change it with `--seed`
* `entity:look_at(point)`, `entity:forward()`, `entity:to_world(position)`, and `entity:to_local(position)` save you from calculating with angles. Forward is -Z
* `world.load_scene("scenes/level2.scene.json")` replaces all entities at the end of the tick. `shared` keeps its values
* `saved.set("best", 83.2)` keeps a value for the next time the game runs, and `saved.get("best")` reads it. It is stored in `save.json`
* `world.quit()` ends the game

## Keyboard and gamepads

Give the things a player can do a name in `project.json`, and use only these names in scripts:

```json
"actions": {
    "jump": ["space", "pad1_a"],
    "steer": ["pad1_left_x", "d", "right", "-a", "-left"]
}
```

* `input.pressed("jump")`, `input.down("jump")`, and `input.released("jump")` work for keys, buttons, and actions
* `input.value("steer")` is from -1 to 1. A `-` in front of a key or axis turns its value around, so `-a` steers left
* Up to 4 gamepads are `pad1_` to `pad4_`. For local multiplayer, make actions such as `p1_jump` and `p2_jump`, and look them up with `"p" .. player .. "_jump"`
* Sticks point up and right with positive values, and triggers go from 0 to 1
* `kiln schema` lists all keys, buttons, and axes. Tests use `press("pad1_a")` and `set_axis("pad1_left_x", 0.5)`

## Prefabs

A `.prefab.json` file looks like a scene, but has exactly one entity without a `parent`. A copy can change fields of that entity:

```json
"lamp_3": {"prefab": "prefabs/lamp.prefab.json", "transform": {"position": [12, 0, 4]}}
```

* In a script: `world.spawn("lamp_4", {prefab = "prefabs/lamp.prefab.json", transform = {position = {16, 0, 4}}})`
* The other entities get names such as `lamp_3/bulb`. Find them with `entity:child("bulb")`
* Destroying the copy destroys all of it
* A prefab can use other prefabs

## Physics

* A `collider` alone is a fixed obstacle. Add a `rigid_body` to make it move
* `dynamic` bodies are moved by forces: use `entity:push` and `entity:set_velocity`
* `kinematic` bodies are moved by your script through `transform`, and push others
* A collider with `"sensor": true` reports collisions without blocking, which suits pickups and goals
* For landscapes and buildings, `"collider": {"shape": "mesh"}` follows every triangle of the entity's mesh, but cannot move. `"hull"` can move, and has no dents or holes
* `physics.raycast` finds the nearest thing along a line, and `physics.overlap(center, radius)` everything near a point
* `on_collision` tells how hard things hit in meters per second. Use it for damage and for the volume of a sound

### Cars

A car is a dynamic body with a `vehicle`, and an entity with a `wheel` below it for each wheel:

```json
"car": {"transform": {"position": [0, 1, 0]}, "vehicle": {},
        "rigid_body": {"mass": 1200, "center_of_mass": [0, -0.3, 0]},
        "collider": {"size": [1.8, 0.6, 4]}},
"front_left": {"parent": "car", "transform": {"position": [-0.8, -0.3, -1.3]},
               "wheel": {"max_steer": 35, "driven": true}},
"rear_left": {"parent": "car", "transform": {"position": [-0.8, -0.3, 1.3]},
              "wheel": {"handbrake_torque": 4000}}
```

* Forward is -Z. Put each wheel where it is when the car stands still. Physics then moves and turns the entity, so its mesh should have the axle along X
* Drive it from a script with `entity.vehicle.throttle`, `steer`, `brake`, and `handbrake`
* `entity:vehicle_state()` has the speed, engine speed, and gear, and for each wheel what it stands on and how much it slides. Use these for the sound of the engine, for dust, and for skid marks
* If the car tips over, lower `center_of_mass`. If it slides too much, raise the `grip` of the wheels or the `friction` of the ground

### Bodies of several shapes

A table is not a box. Give the table a `rigid_body`, and each piece below it a `collider` with `"part": true`. All pieces then move as one body, and rays and collisions report the table.

### Doors, chains, and machines

A `joint` holds a dynamic body to its nearest parent with a body, to the entity named in `to`, or to the world:

```json
"frame": {"transform": {"position": [2, 0, 0]}, "collider": {"size": [0.1, 2, 0.1]}},
"door": {"parent": "frame", "transform": {"position": [0.5, 0, 0]},
         "collider": {"size": [0.9, 2, 0.05]}, "rigid_body": {"mass": 20},
         "joint": {"type": "hinge", "anchor": [-0.5, 0, 0], "axis": [0, 1, 0], "min": -90, "max": 90, "friction": 2}}
```

* `hinge` turns around `axis`, `slide` moves along it, `ball` swings in all directions, `rope` only limits the distance, and `fixed` glues. For a chain, join each link to the one above with `ball`
* `min` and `max` are degrees or meters, and where things are at the start is 0. If it should be another number, such as for a knee that is never straight, set `start`
* `"motor": "position"` moves to `target` and holds it, like a servo: `entity.joint.target = 45`. `"motor": "speed"` keeps turning. Raise `strength` if the load is too heavy, and set `speed` to limit how fast it moves
* `entity:joint_state()` tells where a hinge or slide is, and how fast it moves
* Joined bodies pass through each other, unless `collide` is true. Bodies that are not joined directly do bump into each other, so leave some room
* Joints hold best if neighbors are not much heavier than each other, up to about ten times
* Motors in a row, as in a robot arm with six joints, hold still. Kiln takes more time for them, so do not chain motors that need none
* A rope is not drawn. Stretch a thin cube between its ends in a script, as `games/showcase/scripts/crane.lua` does

## Meshes

Make meshes with [Sculta](https://github.com/wrong-nebula/sculta), and keep the script next to the result. Use version 0.5.1, because the language changes between versions:

```
sculta eval --strict --scene --out meshes/lamp.glb --render lamp.png meshes/lamp.sculta
kiln inspect meshes/lamp.glb
```

* Use the file as `"mesh": {"source": "meshes/lamp.glb"}`. It keeps the materials set in Sculta with `mat`, unless the entity sets `material`
* Z is up in Sculta. In the `.glb` and in Kiln, Y is up, so Sculta's `(x, y, z)` becomes `(x, z, -y)`
* `kiln inspect` prints the size, triangle count, and materials of a mesh file
* `.gltf`, `.fbx`, `.obj`, and `.stl` files also load. Prefer `.glb`, because `.obj` and `.stl` files do not say which way is up
* Meshes and materials reload while the game runs in a window. If a changed file is broken, the last working version stays
* For trees and other plants, [TreeGen Studio](https://github.com/SamG-Coder/ProcThreeTree) is an alternative to Sculta that looks better. Its trees have up to several hundred thousand triangles, so a forest also needs simpler ones and billboards for the distance. The [tree road](https://github.com/magnuszetterberg/kiln/tree/master/benchmarks/tree_road) shows how to make all of it. Keep TreeGen's MIT license next to the trees

## Landscapes and forests

A `.terrain.json` file turns a square gray image into a landscape. Use it as the `source` of a mesh, and `"shape": "mesh"` as its collider:

```json
{"heights": "terrain/heights.png", "size": [2000, 150, 2000]}
```

* Save the image with 16 bits per pixel, or the ground gets steps. 1025 pixels for 2000 meters is a good start. The most is 4097
* Black is at Y 0 of the entity, and white at the height in `size`. The top of the image is toward -Z
* Distant and flat parts use fewer triangles by themselves
* A landscape takes about 7 MB of memory for each million points, one of 4097 by 4097 about 100 MB, and little time per frame, so several can be on top of each other: a detailed one for the valley, and a coarse one for the mountains around it
* To know the height at a point, use `physics.raycast(vec3(x, 1000, z), vec3(0, -1, 0), 2000)`
* Real places work too: elevation from public sources as `heights`, and an aerial photo as `base_color_texture`. `games/drone/tools` shows how

One image cannot be sharp up close on a large landscape. Blend up to 4 materials instead, each with its own `tiling`:

```json
{"base_color": [1, 1, 1], "layer_weights": "terrain/weights.png",
 "layers": ["materials/grass.material.json", "materials/gravel.material.json", "materials/rock.material.json"]}
```

* Red in `layer_weights` shows the first layer, green the second, blue the third, and alpha the fourth. This image covers the mesh once
* `base_color` and `base_color_texture` of this material tint the result, for example to make some areas darker

## Water

`"water": {"width": 200, "length": 200, "wind": 5}` is a lake with real waves. The entity is in its middle, at the height of calm water. Put it into a hollow of a landscape, or make it as large as the view and give the `camera` a `far` that reaches as far.

* `wind` and `fetch` make the waves: how fast the wind blows, and over how many meters of open water. A pond needs only `wind`. For the ocean, set `fetch` to 100000. Wind of 12 meters per second makes the first white crests, and 20 a storm. `waves` of 1.5 makes a sea that is wilder than a real one, as in films
* A change of any setting of the water makes thousands of waves again. Change the weather in steps, not in every tick
* `color` and `clarity` decide what one sees below. The ground shows through where it is shallow, and foam gathers at the shore and on breaking waves
* Everything with a dynamic `rigid_body` floats if it is lighter than the water that its colliders push away: a box of 1 cubic meter floats below 1000 kg. `buoyancy` changes that for one body
* `water.height(position)` and `water.normal(position)` tell scripts where the surface is, for boats, swimmers, and splashes. It is the surface that players see, without ripples of a few centimeters
* The camera can go below the surface. There, the sun and the sky lose their colors with depth, red first, and everything far away takes the color of the water. Give a diver a spot light: lamps show the real colors, also far down
* Nothing is drawn that is farther below the surface than about three times the `clarity`, because the water hides it. So less clear water can also be faster
* Mirrors, light probes, and shadows do not see water. Up to 4 are drawn
* Water that fills the screen takes about 4 ms at 1920x1080 on a GTX 1080. For small or distant water, a `plane` with a dark `base_color`, a `roughness` of about 0.08, and `waves` in its material is much faster, but stays flat

To show a mesh many times, list the places as `[x, y, z, turn, size]` in a `.copies.json` file. Turn and size can be left out:

```json
{"copies": [[12, 0, -40, 85, 1.2], [15.5, 0.3, -38, 190, 0.9]]}
```

```json
"forest": {"mesh": {"source": "meshes/pine.glb", "copies": "forest.copies.json"},
           "collider": {"shape": "capsule", "radius": 0.3, "height": 4}}
```

* Write a small program that makes this file, and keep it in the project. 6000 trees with 1000 triangles each take about 2 ms on a GTX 1080. Copies that are out of view or too far away cost next to nothing. Millions are possible: far away, Kiln shows fewer and larger ones by itself, and all of them together take at most 128 MB of graphics memory
* Grass can be a mesh of a tuft with many blades. Far away, Kiln draws fewer and wider blades by itself. `kiln inspect meshes/grass.glb` lists these `levels` with their triangles, and with how many meters they are off. A level is used where that is less than a pixel. If a mesh with many copies has none, make a simpler one for the distance, and use `min_distance` and `max_distance`
* A `collider` on the entity applies to every copy. Copies cannot move

Grass and other small things all over a landscape need no file. Put a `ground_cover` on a child of the landscape, and the GPU places them around the camera:

```json
"grass": {"parent": "land", "ground_cover": {"source": "meshes/tuft.glb", "layer": 1, "density": 9, "distance": 45}}
```

* `layer` is one of the layers of the landscape's material, counted from 1, so grass only grows where the ground is green. `max_slope` keeps it off cliffs
* Cost grows with `density` and with the square of `distance`. Use a mesh with few triangles, and leave `casts_shadows` off
* Scripts, physics, and light probes do not know it. For trees that somebody can run into, use `copies`

A meadow or a lawn needs no mesh either. Put `grass` on a child of the landscape, and the GPU makes every blade:

```json
"meadow": {"parent": "land", "grass": {"layer": 1, "density": 500, "height": 0.35, "width": 0.007, "wind": 4}}
```

* Each blade has its own height, bend, direction, and color. `clumping` makes those that are close to each other alike: 0 for a lawn, 1 for a wild meadow
* `color` is at the ground, and `tip_color` at the tips. `dry` is the share of blades with `dry_color`. Colors of grass are dark: 0.2 is a lot, and green is only a bit more than red
* If you can see too much ground, try a larger `width` before more `density`, which costs more. Give the ground below a similar color
* `translucency` lets light through, so grass glows when it is in front of a low sun
* It bends in the `wind` by itself, with gusts that run over the field. No shader or `reach` is needed
* Several of them can be on the same landscape, for example long dry stalks between short green blades. For flowers and weeds, add a `ground_cover`
* It costs less than a `ground_cover` with a mesh of a tuft. Leave `casts_shadows` off unless the blades are large

More about meshes:

* Only what the camera or a light can see is drawn, so a large landscape is faster as several meshes than as one
* `visible` hides a mesh from a script, for example a weapon that nobody holds. `max_distance` hides one that is far away, and `min_distance` one that is close. With both, a simple mesh can replace a detailed one
* So that nobody sees trees change in the distance, do three things. Give both meshes the same `dissolve`, such as 0.3: around the distance, each pixel shows one or the other, and antialiasing blends them. Turn `casts_shadows` off for both, and add the simple mesh once more with `only_shadow`, so that one shadow stays the same for both. And make both equally bright: a mesh with fewer leaves is often lighter or darker. Compare them from the distance where they change, with `kiln capture --target hdr`. `benchmarks/tree_road` does all of this, also with pictures of trees instead of meshes

## Water that flows

`"fluid": {"size": [4, 3, 4]}` is a box in which water can flow, and `"fluid_source": {"flow": 20}` pours water into it, along the source's -Z. The water falls, fills what is hollow, runs over the lowest edge, and is pushed away by what moves through it. `games/cascade` is a complete example, where the player builds with blocks.

* It runs around entities with a `collider` that is a box, a sphere, a capsule, or a cylinder, as long as they are not sensors. It does not see shapes of type `mesh` and `hull`, so give those a few boxes for the water. At most 255 colliders in the box count
* `detail` is the size of the smallest things that water does, in meters. Half of it takes about eight times the memory and the time. Walls should be at least twice as thick, and gaps that water runs through at least three times as wide
* `count` is the most drops that there can be. A liter needs 0.004 / `detail`³ of them: 32 at 0.05. When all are used, sources stop. Water that leaves the box is gone, and makes room for more
* Move colliders over several ticks instead of in one, so that they push water instead of appearing in it
* To dry everything up, spawn a new entity with the same `fluid`, and destroy the old one. A change of `size`, `detail`, or `count` also starts empty, but `color`, `clarity`, and `foam` can change at any time
* Only the GPU knows where the water is. So nothing floats in it, scripts cannot ask for it, and `water.height` does not see it. It only moves while pictures are drawn, so tests with `kiln test` cannot check it
* Where it runs into a `water`, it makes rings that spread over the surface. This needs no setting: let the box of the `fluid` reach below the surface. `games/odyssey` does this where the stream meets the pond
* Shadows, mirrors, and light probes do not see it. It has no surface tension, so it does not make round drops or stick to things
* The box of `games/cascade`, 5.6 by 3.7 by 5.2 meters with a detail of 5 cm, takes 0.25 ms for its flow and 0.35 ms to draw at 1920x1080 on an RTX 4070 Laptop, with about a cubic meter of water in it. With six spouts at 150 liters per second, it is 1.3 ms. The time grows with the amount of water, not with the size of the box. Start with a coarse `detail`, and make it finer only if the water looks too rough

## Characters

A character needs a mesh, bones, and animations. Mesh files with a skeleton (`.glb`, `.gltf`, `.fbx`) bring their own. For a mesh from Sculta, write the bones as text:

```json
{"bones": {
    "hips": {"position": [0, 0.96, 0], "tail": [0, 1.05, 0], "radius": 0.16},
    "arm_r": {"parent": "hips", "position": [0.19, 1.46, 0], "tail": [0.45, 1.46, 0], "radius": 0.08}
}}
```

```json
"hero": {"mesh": {"source": "meshes/hero.glb", "rig": "hero.rig.json"},
         "animator": {"animation": "animations/idle.animation.json"}}
```

* Model the character with its arms straight out to the sides and its legs apart. Each vertex follows the bones nearest to it, so parts that touch in the mesh stick together
* `position` is the joint, in the coordinates of the mesh file. `radius` is about half the thickness there

An animation lists poses by time, in degrees compared to how the mesh was made. Bones that a pose leaves out keep moving to their next one:

```json
{"length": 0.4, "loop": false,
 "poses": {
    "0": {"arm_r": [0, 40, -60]},
    "0.15": {"arm_r": [0, 88, -4], "hips": {"position": [0, -0.05, -0.1]}},
    "0.4": {"arm_r": [0, 40, -60]}},
 "events": {"0.15": "hit"}}
```

* Rotations turn around the joint, along the axes of the mesh. Positive is counter-clockwise when the axis points at you
* `from` and `to` play only a part of an animation, in seconds. For example, `"from": 0.7, "to": 1.2` skips the long crouch before a jump. A loop repeats that part
* Assigning `entity.animator.animation` fades to another one, and does nothing if it is already playing. `entity:animate(path)` always starts from the beginning, which suits attacks
* `on_animation_event(name)` and `on_animation_end(animation)` are called in the entity's script. Use an event for the moment a punch lands
* `entity:bone_position("hand_r")` tells where a bone is. To put a weapon in a hand, use a child with `"bone_attachment": {"bone": "hand_r"}`, and place the weapon below that child
* `blend_animation` and `blend` mix two animations, such as walking and running, by speed
* Animations inside a mesh file are called `"#Walk"`. `kiln inspect hero.glb` lists them and the bones
* Look at every pose once: `kiln run --headless --frames 9 --capture pose.png`

### Blend shapes

A mesh file can have other forms of the same mesh, such as a smile or a closed eye. Blender calls them shape keys, and glTF calls them morph targets. `kiln inspect face.glb` lists their names. Sculta cannot make them, so they come from `.glb`, `.gltf`, and `.fbx` files of other tools.

```json
"face": {"mesh": {"source": "meshes/face.glb", "blend_shapes": {"smile": 0.6}}}
```

* 0 is nothing of a shape and 1 is all of it. Several add up, and values below 0 or above 1 work too
* From a script, set all that you want to control at once: `entity.mesh.blend_shapes = {smile = 0.6, jawOpen = 0.2}`
* Shapes that are not in `blend_shapes` follow the animator, or stay as they are in the file. So a script can move the mouth while an animation blinks
* An animation can have them next to its poses, or alone: `{"length": 0.3, "loop": false, "blend_shapes": {"0": {"blink": 0}, "0.1": {"blink": 1}, "0.3": {"blink": 0}}}`. Those inside mesh files play too
* All parts of a mesh that have a shape with this name move together, such as the face, the teeth, and the eyelids
* Export the normals of the shapes as well, or the light on the mesh does not change with its form

## Particles

`particles` makes smoke, dust, sparks, rain, and leaves. They start at the entity and fly along its -Z, so turn the entity to aim. `"rotation": [90, 0, 0]` points up.

```json
"smoke": {"transform": {"position": [0, 1, 0], "rotation": [90, 0, 0]},
          "particles": {"rate": 25, "life": 4, "speed": 1.6, "spread": 12, "size": 0.5, "end_size": 2.8,
                        "opacity": 0.7, "gravity": -0.03, "color": [0.35, 0.34, 0.33]}},
"sparks": {"particles": {"look": "spark", "emitting": false, "life": 0.6, "speed": 6, "spread": 180,
                         "gravity": 1, "size": 0.03, "end_size": 0.02, "stretch": 0.03,
                         "color": [1, 0.6, 0.2], "glow": 20}}
```

* For a single burst, set `emitting` to false and call `entity:emit(30)` from a script
* For dust behind a wheel, change `emitting`, `rate`, or `opacity` from a script. Particles that already exist follow these changes too, except for speed and life
* Particles stay behind when their entity moves or is destroyed. `inherit` gives them part of its speed
* `smoke` receives light and shadows. `glow` makes particles give off light of their own, but does not light things around them. Add a `light` for that
* Particles do not collide with anything
* Large ones that cover much of the picture cost the most. A few big ones look better than many small ones

For more than a few thousand, `swarm` has up to two million, which only the GPU knows:

```json
"snow": {"swarm": {"look": "solid", "count": 300000, "fill": true, "around_camera": true,
         "box": [60, 30, 60], "speed": 1.2, "wind": [1.5, 0, 0], "turbulence": 0.4, "size": 0.03}},
"explosion": {"swarm": {"count": 200000, "loop": false, "start": -100, "life": 3, "speed": 20,
              "spread": 180, "drag": 1.8, "gravity": 0.4, "stretch": 0.02, "brightness": 6}}
```

* `entity.swarm.start = time.seconds` in a script sets off the explosion, as often as you like
* With `lands`, they stay or `bounce` on a flat `ground`. They go through everything else, also through roofs
* All of them move and turn along with their entity. For a trail behind something, use `particles`
* A small `size` is what makes many of them look good: 0.01 to 0.03. Cost grows with `count`, and with how much of the screen they cover. A million takes 0.5 to 4 ms on a GTX 1080. Integrated GPUs need five times as long for a quarter of the pixels, so 200,000 is a good limit there

## Scenes from Blender

`kiln import street.blend scenes/street.scene.json` turns a Blender file into a scene, with its meshes, materials, images, lights, sky, and camera. This needs Blender 4.2 or later. Large scenes take about a minute, and the first start in Kiln takes some time too.

* Meshes, materials, and images go into folders with the name of the scene, such as `meshes/street`. The import never replaces a scene, so choose a new name to do it again
* The command prints what looks different. Materials in Blender can depend on anything, such as painted vertices or the angle of view, and here they become images
* `--images 1024` is quicker, for a first look. `--images 4096` is sharper where a material mixes several images
* `--detailed` is for the final version. Painted walls, and materials that mix images in several ways, look the same everywhere without it. With it, they get images of their own for all surfaces that have them: sharp near the camera of the scene, and less so farther away. Shapes are as fine as in Blender's pictures, and not as in its window. That takes several times as long, and more disk space and graphics memory
* Things that Blender repeats, such as leaves, become `copies` if they only differ in place, turn, and size
* An image at one place of a wall, such as a sign, becomes a `decal`
* Animations and bones are left out. Export characters from Blender as `.glb` instead
* Lights in Blender are made for pictures that take minutes. If a scene is slow, look at large `area` lights first: give them a shorter `range`, or turn off their `shadows`
* Check the license before you use a scene in a game

## Images

A material can use `.png`, `.jpg`, `.tga`, and `.bmp` files:

```json
{"base_color": [1, 1, 1], "roughness": 1, "tiling": 4,
 "base_color_texture": "images/brick.png",
 "normal_texture": "images/brick_normal.png",
 "metallic_roughness_texture": "images/brick_rough.png"}
```

* Images are multiplied by the matching values, so set `base_color` and `roughness` to 1 to see them unchanged. `emissive_texture` shows nothing while `emissive` is 0
* `metallic_roughness_texture` has roughness in green and metallic in blue, as in glTF
* Green in a normal map points up. If bumps look like dents, flip its green channel
* The built-in meshes have UVs. In Sculta, add `| unwrap()` to a part that uses images
* Images inside `.glb` files load by themselves
* Kiln compresses images from 128 by 128 pixels up when it first loads them, so keep them as `.png` or `.jpg` files. That can make the first start slower than later ones. The results are in `~/.cache/kiln` on Linux, in `~/Library/Caches/kiln` on macOS, and in `%LOCALAPPDATA%\kiln` on Windows. You can delete them at any time. Above 4 GB, Kiln removes those that no game has used for the longest time, but never what the running game uses
* The same goes for meshes with more than 5000 triangles, and the simpler versions that Kiln makes of them. They take up to 16 GB
* Use as many triangles as a mesh needs up close. Kiln draws it with fewer the farther away it is, and moves its vertices so that nobody sees the change. Large meshes have more detail where the camera is than at their other end. Glass that bends light always has all triangles
* Meshes may need more memory than the graphics card has. If all of them take more than 512 MB, Kiln only loads as much detail of each as the camera can see. That works best with many separate meshes: one that covers the whole scene is always near. Meshes with `copies` are always loaded whole

## Shaders of your own

A `.glsl` file changes what materials look like, moves vertices, or changes the finished picture. It needs one or more of these functions:

```glsl
uniform float speed = 1.0;  // a parameter. Up to 16, all of type float

// For materials: called for every pixel
void surface(inout Surface surface, Place at) {
    surface.emissive += vec3(3, 1, 0) * clouds(at.local * 4.0 - vec3(0, at.time * speed, 0), 4);
}
// For materials: called for every vertex, in meters in the world
void vertex(inout vec3 position, inout vec3 normal, Place at) {
    position.y += 0.1 * sin(at.time * speed + at.position.x);
}
// For the film component of the camera: returns the color from 0 to 1
vec3 picture(vec2 uv) {
    return seen(uv) * vec3(1, 0.9, 0.8);
}
```

Use it with `"shader": "shaders/lava.glsl"` and `"parameters": {"speed": 2}`, in a material or in `film`. A `mesh` can have other `parameters` than its material, and scripts can change them: `entity.mesh.parameters = {speed = 3}`.

| | |
|---|---|
| `surface` | `base_color` with the opacity in `a`, `metallic`, `roughness`, `emissive`, and `normal`. They start with what the rest of the material says. `shine` is 1, and only for the finish `leaf`: how much a leaf mirrors. Make it lower deep inside of a crown, where other leaves are in the way, or dark leaves look grey |
| `at` | `position`, `normal`, and `view`, the direction to the camera, in the world. `local`: the place in the mesh. `middle`: the position of the entity. `uv`, and `time` in seconds |
| `random(p)`, `noise(p)`, `clouds(p, layers)` | From 0 to 1, for a `vec2` or `vec3`. `clouds` only takes a `vec3`. Noise is about 1 wide, so multiply the place to make it smaller |
| `noise(p, slope)`, `random3(p)` | For a `vec3`. The first also sets the `vec3 slope`: how much the noise rises in each direction. The second returns three random numbers at once |
| `image(uv)` | The `base_color_texture` |
| `seen(uv)`, `distance_at(uv)` | Only in `picture`: the finished picture, and the meters to what is there. Uv goes from the top left to the bottom right |

* If vertices move, set `reach` in the material to the largest distance in meters. Otherwise, things vanish at the edge of the picture. Correct `normal` too, or the light stays as if nothing had moved
* A `vertex` function that uses `at.time` makes new shadows several times in a second for everything that has the shader, or in every frame if `reach` is missing, even if a parameter keeps it still. With `at.view`, it does so while the camera moves. In a `cutout` material, the same goes for `surface`. If some things move and others do not, use two files
* For bumps, use the slope: `surface.normal = normalize(surface.normal - amount * (slope - dot(slope, surface.normal) * surface.normal))`. Comparing the noise of four places takes four times as long. Skip details that are smaller than a pixel, which `length(fwidth(at.position))` meters tells you, and what is hidden by another layer
* The mesh needs enough vertices to bend. The built-in `plane` and `cube` have too few
* To make holes, set `transparency` to `cutout` and change `base_color.a`
* Physics and `light_probes` do not know about shaders. Collisions stay where the mesh was, and bounced light keeps the color of the material
* `kiln validate` compiles all shaders and names the line of a mistake. A running game loads a changed shader, and keeps the last one that worked

`games/showcase/shaders` has a hologram, a flag in the wind, and a picture that looks drawn.

## Decals

`decal` puts a material on whatever is in a box: posters, dirt, road markings, and bullet holes, without changing a mesh.

```json
"poster": {"transform": {"position": [0, 1.5, -2]},
           "decal": {"material": "materials/poster.material.json", "size": [0.6, 0.9, 0.2]}}
```

* It looks along its -Z, like a light. For the floor, use `"rotation": [-90, 0, 0]`
* The alpha of `base_color_texture` gives its shape. Color, roughness, metal, and glow replace those of the surface, and the bumps of a `normal_texture` are added
* Keep the box thin, or the decal also shows on what is behind. Set `"decals": false` in the `mesh` of a character that walks over one
* With a moving thing as its `parent`, it stays on that thing. `physics.raycast` returns the place and `normal` for a bullet hole
* `order` decides which one is on top. Hundreds are fine, because each pixel only looks at those near it
* See-through surfaces show no decals. In a decal, `layers`, `waves`, `shader`, and `transparency` have no effect

## Car paint, skin, cloth, leaves, and brushed metal

Set `finish` in a material:

| Value | Use it for | Settings |
|---|---|---|
| `clear_coat` | Car paint, varnished wood, and wet things: a second, glossy layer on top | `finish_roughness` of the layer, 0.05 unless set. For car paint, set `metallic` to about 0.7 and `roughness` to 0.5 |
| `skin` | Skin, wax, marble, and milk: light spreads below the surface, red the farthest | `spread` in meters: 0.01 for a face, 0.05 for a candle |
| `cloth` | Velvet, wool, and dust: soft light on the edges | `finish_roughness`: try 0.3. `finish_tint`: 1 gives the edges the color of the cloth |
| `leaf` | Leaves, thin paper, and lampshades: light shines through, so the side away from the sun is not dark. Use it with `double_sided` | |
| `brushed` | Pans, tools, and machines: highlights are stretched across fine scratches | The scratches run along U of the images, so around a `sphere` or `cylinder` |

* `finish_strength` says how much of it there is, 1 unless set
* `.glb` files bring clear coat, sheen (`cloth`), and anisotropy (`brushed`) with them, but not the images for these
* The first material with a finish adds a fixed cost to every frame, about a quarter of the lighting. More of them cost little
* See-through surfaces, `mirror`, and `light_probes` show such materials as plain ones

## See-through materials

Set `transparency` in a material:

| Value | Use it for |
|---|---|
| `cutout` | Leaves, fences, and grass. Parts of the image with less alpha than `cutoff` are gone |
| `fade` | Smoke, ghosts, and things that appear or disappear. Everything gets fainter with `opacity` |
| `glass` | Windows, bottles, and water. `opacity` colors what is behind, and reflections stay clear |

* See-through surfaces may overlap and cut through each other in any way. Up to 32 at one pixel are drawn
* Cast shadows are as dark as the surface is solid. `casts_shadows` turns them off
* Thin things, such as leaves on a `plane`, need `"double_sided": true` to be visible from behind
* Glass bends what is behind it with `"refraction": 1.5` (1.33 for water). For solid glass, use a closed mesh, and set `thickness` to at least its depth. For a window, a bulb, or anything else that is hollow, set it to a few millimeters. Curved glass acts as a lens, and it enlarges every dent, so its mesh must be smoother than that of other things
* With `refraction`, glass takes colors away like a filter instead of being painted: `base_color` at full `opacity`, and clear at 0. `roughness` blurs what is behind, as in a bathroom window
* It bends only what is solid and on the screen. Other see-through things and `particles` show behind it without bending

## Sky

`"environment": {"image": "sky.hdr"}` lights the scene with a panorama, which also shows as the background and in reflections. [Poly Haven](https://polyhaven.com/hdris) has free ones: download the `.hdr` version at 2K or 4K, not `.exr`.

* If the image shows a sun, it becomes a directional light with shadows, so do not add another light for it. Set `sun` to false to turn this off
* `rotation` turns the image, `intensity` changes its brightness, and `color` tints it
* A scene uses only one `environment`

`"sky": {"atmosphere": {"time": 18.5}}` calculates the sky instead: blue at noon, red at sunset, stars and a moon at night. Sunlight, moonlight, reflections, bounced light, and `fog` all follow.

* `time` is the hour of the day, from 0 to 24. Change `entity.atmosphere.time` in a script for a day that goes by. It may jump, but then what the sky lights takes a quarter of a second to follow
* The sun is highest in the south. With `north` at 0, that is along +Z, morning is along +X, and evening along -X. `day` and `latitude` say how high it gets: at 50 degrees, 63 degrees up on day 172, and 17 degrees on day 355
* `clouds` from 0 to 1 is how much of the sky they cover. They have a volume, move with the `wind`, and their shade moves over the ground. The camera can fly through them and look down on them
* `haze` makes the air milky, and sunsets redder
* `air_before_land` at 1 lets the air turn distant land blue, as in reality. Use it for views over many kilometers, instead of `fog`
* The sea is at the height of the entity with the sky. Positions have 32 bits, which is a step of 3 centimeters at a height of 400 kilometers: enough to break the shadows of things that are close. For a visit to something up there, move the sky, the land, the thing, and the camera down together in one tick, and call `world.cut()`. The place you visit is then near the middle of the world, and the view stays the same
* The camera can go up into space: the sky turns black, stars come out, and the air is a thin rim around the Earth. For that, the land has to bend, with a radius of 6360 km. `benchmarks/journey` shows how
* The sun and moon are lights with shadows, up to `shadow_distance` meters from the camera. Do not add another light for them. If they are too weak, a `directional` light from the same direction shares their shadows, and costs next to nothing. The `shadow_distance` of the brighter one counts for both
* Nights are dark, as in reality. Give the camera an [`auto_exposure`](#fog-glow-and-brightness), raise `moonlight`, or place lamps
* An `environment` in the same scene still sets `intensity`, `color`, and `occlusion_radius`. Its `image` is not used
* It costs about 1 ms on a GTX 1080 at 1920x1080 with the sky all over the screen, and 0.35 ms at the edge of a landscape

## Bounced light

Without help, the `environment` lights every surface, also inside closed rooms. Any scene with an indoor part needs `light_probes`: a box in which light bounces between surfaces, and the sky only reaches what it can see.

`"probes": {"transform": {"position": [0, 1.5, 0]}, "light_probes": {"size": [8, 4, 8], "spacing": 1}}`

* Make the box slightly larger than the room, and `spacing` small enough that a few probes fit between opposite walls. 0.5 to 1 suits rooms, 2 to 4 suits outdoor areas
* In a building that stands in daylight, all probes of the rooms must be inside of its walls. The day is a thousand times brighter than a room, so one probe in the open air behind a wall makes the corners shine. Give the walls outside a second box, with a larger `spacing`, around the whole building. `games/odyssey/tools/old_house.py` does this
* Light needs seconds to settle. Look for leaks in a film of the real way through the rooms, not in the first frames
* Walls keep light out best if they are at least 0.1 meters thick and made of closed meshes, not single planes
* There are at most 4096 probes. A larger box gets a larger spacing
* A scene can have any number of boxes, and the 4 that the camera is in or closest to are used at a time. The others light nothing, so rooms that one can see at the same time should not need more than 4. Boxes that are far too small to see, such as those on another planet, take no time. Where boxes overlap, the one with the smallest `spacing` counts, and they blend at their edges. Put a small, fine box where light changes over short distances, such as between shelves, and a large one around everything. A fine box alone in a larger room shows hard edges where none of its probes has a clear view
* The rotation and scale of a box have no effect
* Probes that would be inside something move out of it, by up to half the `spacing`
* Bounced light follows moving objects and lights with a delay of up to a second near the camera, and a few seconds far away. It fades out over the last cell outside the box
* See-through surfaces receive bounced light, but do not affect it

## Fog, glow, and brightness

* `"fog": {"density": 0.01}` hides distant things behind the color of the sky, which gives outdoor scenes depth. Things vanish at about 4 / `density` meters
* `falloff` makes fog thinner with height: 0.03 suits a valley, 0.5 a layer that lies on the ground
* Fog is flat, and gets thicker below its `height`. On a round planet that is seen from space, the ground at the sides is far below it and vanishes, so set `density` to 0 up there
* Fog takes its light from the `environment` and the sun, also indoors. Leave it out of indoor scenes, or give it a dark `color`
* Bright things glow by the `bloom` of the `camera`, 0.04 unless set. To make something glow, give its material an `emissive` above 1
* `"auto_exposure": {}` next to the `camera` lets it get used to dark and bright places, as eyes do. Use it wherever a player walks from a cave into the sun, or a day goes by. `min` and `max` limit it in stops, and `strength` below 1 keeps dark places darker than bright ones
* `exposure` of the `camera` is added to that, so it still sets the mood, and a fade to black still works
* It takes a moment, except after `world.cut()` and in images from `kiln capture`, which are right at once

* `shafts` on the `fog` shows beams where light shines through windows or past trees. 1 is what the fog would really do. Only lights with shadows have beams

## Cameras like in films

* `"camera": {"f_stop": 2, "focus": 3}` blurs what is not 3 meters away. A lower `f_stop` blurs more, and so does a smaller `fov`. In small scenes, use the values of a real macro lens and small distances: 8 to 22
* `shutter` blurs what moves, for as many seconds as the shutter is open. 0.008 looks natural at 60 pictures per second, half of the time between two
* `film` on the camera changes the finished picture: `contrast`, `saturation`, colors for `shadows` and `highlights`, `vignette`, `grain`, `fringe`, and `streaks`. With `look` "film", bright colors fade to white as on film. With "neutral", colors stay as authored
* `"picture_aspect": 2.39` in `project.json` gives cinema bars. Nothing is drawn below them, so this also saves time. `fov` and the UI count from the picture between the bars
* Call `world.cut()` in the tick in which the camera jumps or the scene changes. Without it, antialiasing mixes the new view with the old one for a moment, and things seem to fly from one place to the other
* `time.scale = 0.2` is slow motion, also for physics, particles, and animations. Sounds go on as usual. Scripts get the smaller `dt`
* `mirror` on a shiny thing, such as a chrome ball, draws what is around it in every frame. Without it, smooth surfaces reflect what is on the screen, and otherwise only `light_probes` and the sky. Only one is drawn at a time, for up to 3 ms on a GTX 1080. Lower its `resolution` for small things
* The first picture of a new `environment` image or of a mesh file takes a moment to load. `momentum` shows each set once in the dark at the start, so that no cut has to wait
* Music stays in time with the ticks. When a picture takes so long that the game leaves out ticks, the sounds go back to where the game is

`kiln run --headless --film film.y4m --size 1920x1080 --record film.wav` saves every tick as a picture, and the sound. A second needs 190 MB, so let a video program read it at the same time:

```
mkfifo film.y4m
ffmpeg -i film.y4m -c:v libx264 -crf 16 -pix_fmt yuv420p film.mp4 &
kiln run --headless --film film.y4m --record film.wav
```

## Comparing

A line can divide the picture, with something different on each side: a scene before and after a change, two materials, or two settings. Both sides are drawn in every frame, from one game and one place.

```
"camera": {"camera": {}, "compare": {"split": 0.5, "angle": 8}},
"old": {"mesh": {"source": "sphere", "material": "materials/old.material.json"}, "compare_side": {"side": "left"}},
"new": {"mesh": {"source": "sphere", "material": "materials/new.material.json"}, "compare_side": {"side": "right"}}
```

* `compare_side` also counts for the children of an entity. Everything without it is on both sides, and while `split` is 0, only the right side is drawn
* Scripts can move the line: `camera.compare.split = 0.7`
* `left_camera` names an entity whose `camera`, `film`, and `auto_exposure` the left side uses. It looks from the same place, so this compares lenses, exposure, or looks
* Sounds, physics, and scripts do not know about sides. A thing on both sides with a body needs one body, and two children with a `mesh`
* A `text` with `{left_ms}` and `{right_ms}` shows what each side takes on the GPU, and `{left_triangles}` and `{right_triangles}` what it draws. `{fps}`, `{right_ms}`, and `{right_triangles}` also work without a split
* Two sides cost more than one: some work, such as shadow maps, is done for each of them. The rest depends on how much of the picture a side has

## Speed and quality

These settings in `project.json` trade looks for speed:

* `render_scale`: 0.67 draws less than half as many pixels, and enlarges the picture with little loss while `antialiasing` is on. If it still looks soft, raise `sharpness` of the camera from 0.25 to 0.5
* `screen_reflections`: false saves time in scenes without smooth surfaces. Reflections then come from `light_probes` and the sky
* `antialiasing`: false gives hard edges and grainy soft shadows, and also turns off `screen_reflections`
* `shadow_resolution`: 1024 instead of 2048 halves the time of the `shadows` pass in games where lamps move
* `ambient_occlusion`: false saves the `occlusion` passes, about a quarter of a frame in `rally`, but things look less connected to the ground
* `bounced_light`: false ignores `light_probes`. Rooms then get the full light of the sky, so only do this outdoors

`"show_statistics": true` in `project.json` always shows what pictures cost and how much memory is in use, in the window and in films. It also says how long the game froze.

`kiln benchmark --size 1920x1080` plays the game without a window and prints how many milliseconds frames cost, on the CPU and the GPU and for every pass. 60 frames per second leave 16.6 ms for each, and both work at the same time.

* `--timeline file.csv` saves the times, memory, and number of triangles of every single frame, and how many things were still `loading`
* Files load in the background while a game runs in a window, so something that a script spawns can appear a moment later than it was spawned. The first frame of a scene waits for everything. To have something ready in time, spawn it earlier, or keep an entity with `"visible": false` in the scene: its files are loaded all the same
* `slowest_by_second` tells when a game is slow: the slowest frame of each second, for the GPU and the CPU
* `--budget 16.6` fails if more than one frame in twenty takes longer. Use `--input keys.txt` to measure a busy moment instead of the menu
* `--baseline before.json` keeps the first result, and fails if a later one is more than 25% slower. Do this before and after a change
* `triangles` is how many the camera got. Far meshes are drawn with fewer triangles, and hidden ones not at all, both without any setting. This works best with many separate meshes of the size of a house or smaller. One mesh for a whole city is always drawn completely
* `lighting`, `occlusion`, and `reflections` cost the same everywhere on the screen, so `render_scale` helps. If `simulate` is high, look at the scripts. `prepare` and `submit` in the list of passes are the parts of `render` that choose what to draw, and that hand it to the driver. If `collect` or `render` is high, there are too many separate entities, so use `copies`

## Lights

* `directional` lights such as the sun reach everything. `point` lights shine in all directions, `spot` lights in a cone, and `area` lights from one side of a rectangle, which suits windows, screens, and neon tubes
* Hundreds of small lights are fine if their `range` is short and `shadows` is false. Only the lights that reach a pixel cost time
* Several `point` and `spot` lights with shadows in exactly the same place cost about as much as one. For a flashlight, combine a narrow, bright cone with a wide, weak one: children of the same entity without a `position` of their own
* A light is invisible itself. Put a mesh with an `emissive` material at the same place, with `casts_shadows` set to false
* Shadows cost far more than the light. Each light with shadows takes about 1.5 ms at 1920x1080 on a GTX 1080 where it covers the screen, also behind walls. A shorter `range` helps, and so does `"shadows": false` on lights that only fill dark corners
* A light with `intensity` 0 costs nothing, so switch lights that way

## Shadows

Every light casts shadows unless its `shadows` is false, and every mesh blocks light unless its `casts_shadows` is false.

* Softness comes from the size of the light: `angle` for directional lights, `radius` for point and spot lights, and the rectangle of area lights
* Set `casts_shadows` to false on a mesh that a light sits inside, such as a lamp
* If shadows look coarse, lower the directional light's `shadow_distance`
* A hundred lights and more can cast shadows at the same time. Each gets shadow maps as detailed as it looks from the camera. If memory runs short, all of them get coarser, and only then do the lights farthest from the camera lose their shadows
* A shadow map is only drawn again when something moves in the light, or the light itself does. If only a few things move, only these are drawn again. So a lamp that swings costs more than one that hangs still

Creases and contact points also darken by themselves, because they see less of the `environment` light. Set its `occlusion_radius` to about the size of the objects in the scene, or to 0 to turn this off. `kiln capture out.png --target occlusion` shows only this effect. `--target shadow_0` with an `.exr` file shows the first shadow map.

## Sound

`"audio_source": {"clip": "sounds/rain.ogg", "loop": true}` plays a `.wav`, `.ogg`, `.mp3`, or `.flac` file as soon as the entity exists. Set `play_on_start` to false to start it from a script instead.

```lua
audio.play(world.find("music"), 2)                              -- fade in over 2 seconds
audio.play_once("sounds/hit.wav", {volume = 0.6, pitch = 0.9 + math.random() * 0.2})
audio.play_once("sounds/boom.wav", {position = entity.world_position, max_distance = 80})
audio.stop(world.find("music"), 2)
```

* `"spatial": true` makes a source come from its entity's position. It is heard from the entity with an `audio_listener`, or else from the camera
* A spatial sound gets higher while it comes closer, and lower while it goes away, whether it or the listener moves. That is right for cars, sirens, and bullets. Set `doppler` to 0 for music, which should stay in tune
* For volume settings, define groups in `project.json`, such as `"audio_groups": {"music": 0.5, "effects": 1}`. Give each source a `group`, and call `audio.set_group_volume("music", 0.2)`
* To crossfade, stop one source with a fade and play another
* You cannot hear the game, so check it in numbers. `kiln run --headless --sounds` lists what is playing and how loud each ear hears it, `audio.playing("sounds/hit.wav")` works in tests, and `--record mix.wav` with `kiln inspect mix.wav` gives length, peak, and average level, also of the low, middle, and high notes by themselves
* If you make sounds with a program of your own, keep it next to them. Peaks near 0.5 leave room for several sounds at once

An `audio_effect` changes how sounds are heard. Every field does nothing until it is set, and scripts can change all of them at any time, without a click:

```json
"knock": {"audio_source": {"clip": "sounds/knock.wav", "spatial": true}, "audio_effect": {"low_pass": 700}},
"helmet": {"audio_effect": {"applies_to": "group", "group": "voices", "high_pass": 400, "low_pass": 3500, "distortion": 0.3}},
"surroundings": {"audio_effect": {"applies_to": "everything", "reverb": 0.3, "reverb_seconds": 2}}
```

```lua
world.find("knock").audio_effect.low_pass = door_open and 20000 or 700       -- a door
world.find("surroundings").audio_effect.reverb = in_cave and 0.6 or 0        -- walking out of a cave
```

* `low_pass` muffles: about 700 for a closed door, 400 under water, and 3000 for a sound around a corner. `high_pass` makes thin. Both with some `distortion` are a radio. Distortion also makes quiet parts louder, so lower the `volume` with it
* Music and menus should mostly stay as they are, so give a group to everything else and change that group, instead of everything
* A sound with its own effect, one for its group, and one for everything goes through the filters of all three. Each reverb gets the sound by itself
* `reverb` goes on after a sound ends, also when its entity is destroyed. 0.1 to 0.4 is a room, and more sounds far away. Small rooms have short `reverb_seconds`, but that alone does not make a room sound small

Without more, walls do nothing to sounds. `"audio_rays": {}` on any entity changes that for all sounds with `spatial`: rays from the listener find out how large and how open the place is, and which sounds are behind something. Then a cellar rings, a field does not, and a knock behind a door gets clear when the door opens, all without a script.

* Rays only hit colliders. Walls, floors, ceilings, and doors need one, and a place without any sounds like open air. Sensors do not count, nor does the body of the listener or of the sound
* `absorption` is the most important setting: 0.03 is bare concrete, 0.15 a furnished room, 0.4 one with carpets
* `kiln run --headless --sounds` lists what the rays found for every sound: `low_pass`, `reverb`, and `reverb_seconds`
* What changes is heard within half a second. A gap of a few centimeters, such as a door that is not quite closed, is often missed
* All surfaces swallow the same share, and there are no single echoes, as from the other side of a canyon
* With 11 sounds in the house of `games/house`, this takes 0.3 ms per tick on a fast processor. The first tick, and one after a jump of the listener, takes several times as much. `rays` changes that
* An `audio_effect` still works, and comes on top

## Screen UI

UI elements are entities with a `ui` component, plus `text`, `image`, or `button`. Nest them with `parent`:

```json
"menu": {"ui": {"anchor": "center", "stack": "column", "gap": 12, "padding": 24, "opacity": 0.9, "corner_radius": 12},
         "script": {"source": "scripts/menu.lua"}},
"title": {"parent": "menu", "ui": {}, "text": {"value": "My game", "size": 40, "bold": true}},
"play": {"parent": "menu", "ui": {"fill_x": true, "padding": 10, "color": [0.05, 0.25, 0.6], "opacity": 1},
         "text": {"value": "Play", "align": "center"}, "button": {}}
```

* Sizes are pixels at the project's `width` and `height`, and scale with the window
* Leave out `width` and `height` to fit the content
* Clicking a button calls `on_click(button)` in its own script, or in the nearest parent's script that has that function
* Enter and a gamepad's A click the selected button. Arrow keys, the directional pad, and the left stick select another one. Set `"selected": true` on the first button of a menu
* `"image": {"source": "images/logo.png"}` shows a picture, which needs a `width` and `height` in `ui`. Change its `rotation` for the needle of a dial
* `text` also takes a `font` file, a `shadow` that keeps it readable over the game, and an `opacity` to fade it
* For a label or health bar over something in the 3D world, make it a child of that entity with `"follow": true`
* Show progress with a box inside another one, and change its `width`. A width of 0 means automatic, so hide it when empty
* Change text with `world.find("score").text.value = tostring(points)`, and show or hide with `.ui.visible`
* Reuse a look with prefabs: put a styled button in `styles/button.prefab.json`, and write `"play": {"prefab": "styles/button.prefab.json", "parent": "menu", "text": {"value": "Play"}}`. Changing the prefab changes all of them
* Add rows from a script with `world.spawn("row_1", {prefab = "styles/button.prefab.json", parent = "list", text = {value = "Level 1"}})`
* `kiln run --headless --ui` lists visible elements with their text and bounds as `[x, y, width, height]`, so you do not need an image
* Click by name with `50 click play` in an input file, or `click("play")` in a test

Elements that hold a value need no `button`. They are selected in the same way, and call `on_change(element)` in the script that is found like for `on_click`:

| Component | Player | Read or change it |
|---|---|---|
| `"slider": {"min": 0, "max": 10, "step": 1}` | Drags the knob, or holds left and right | `.slider.value` |
| `"toggle": {"on": true}` | Clicks it | `.toggle.on` |
| `"text_input": {"placeholder": "Your name"}` with `"text": {}` | Clicks it or presses enter, then types. Enter calls `on_submit(element)` | `.text.value` |

* `"scroll": {}` on a box with a `height` cuts off children that do not fit. The mouse wheel moves them, and selecting one with the keys brings it into view
* For a game where the mouse looks around, set `"capture_mouse": true` in `project.json`. A click in the window then hides the mouse and holds on to it, and `input.mouse()` goes on without limits, so use how far it moved since the last tick. `mouse_sensitivity` and `mouse_smoothing` in `project.json` change how that feels, and every tick gets the movement of its own time, so do not smooth it again in a script. Escape or another window lets go. Menus cannot be clicked in such a game, but keys and gamepads reach them
* To click on things in the world, use `physics.raycast(input.mouse_ray())`, after checking with `input.mouse()` that the mouse is not over a menu
* `on_select(element)` is called when the mouse, keys, or a gamepad reach an element, for example to play a sound
* While `input.typing()` is true, letters belong to a text input, so do not steer with them
* Players without a keyboard cannot type. Offer a list of names for gamepads

## Tests

`kiln test` runs each `test_*` function on a freshly loaded main scene:

```lua
function test_player_moves_right()
    press("right")
    step(60)
    expect(world.find("player").transform.position.x > 4)
end
```

## Robots and ROS 2

A game can be a robot simulator: `kiln run --ros` makes it a ROS 2 node named `/kiln`. The Kiln package does not have this. Kiln must be built for it, with `-DKILN_ENABLE_ROS2=ON` in a shell with ROS 2 Jazzy, or with `colcon build` when this repository is in the `src` folder of a workspace. Then `ros2 run kiln kiln run --ros` works too. In all other builds the `ros_*` components are still checked, but do nothing.

With `--headless`, the game runs in real time without a window until it is stopped.

* `/clock` has the time of the game, so start other nodes with `use_sim_time`
* `/tf` and `/tf_static` have a frame for every entity, with its name, below its parent. The top is `world`
* `ros_camera`, `ros_lidar`, `ros_imu`, `ros_odometry`, and `ros_joint_states` send measurements. Pictures and rays are only made while somebody listens
* `ros_twist` moves a body, and `ros_joint_states` also takes targets for motors
* Until the first message, `ros_twist` leaves its body alone. Afterwards it sets the speed in every tick before the scripts run, so a script on the same body has the last word. That is how a robot can drive by itself until another node takes over
* Sensors send as fast as they can, and drop what does not get through. RViz and other tools that ask for every message get nothing from those: set `reliable` on the sensor for them. Large pictures also arrive more regularly that way
* Two robots from one prefab need topics of their own: give `ros_lidar` and the others another `topic` where you place each robot
* A camera with `ros_camera` is never the one that the player looks through, as long as there is another

ROS has other axes: X is ahead, Y is left, and Z is up. Kiln converts everything that these components, frames, and services use. Messages that a script sends are passed on as they are.

The services are those of `simulation_interfaces`: `get_simulation_state`, `set_simulation_state`, `step_simulation` (while paused), `reset_simulation`, `spawn_entity` (`uri` is the path of a prefab), `delete_entity`, `get_entities`, `get_entity_state`, `set_entity_state`, and `get_simulator_features`.

Scripts can use any message type that is installed:

```lua
function start()
    ros.subscribe("speed_limit", "std_msgs/msg/Float64", function(message) limit = message.data end)
end

function update(dt)
    ros.publish("height", "std_msgs/msg/Float64", {data = entity.world_position.y})
end
```

Without `--ros` these do nothing. If a script's entity can be destroyed, check `entity.alive` in the functions that wait for messages. `tests/ros/game` is a small robot with all of this, and `games/depot` is a whole warehouse, with example nodes and a setup for RViz.

In this repository on Linux, `scripts/ros <command>` runs a command in a container with ROS 2 Jazzy and RViz, for example `scripts/ros kiln run --ros --project games/depot`, and `scripts/ros rviz2` in another terminal.

### Robots from URDF files

`kiln import robot.urdf prefabs/robot.prefab.json` makes a prefab of a robot, and copies its meshes and colors into the project. Add `--fixed` for an arm that is bolted to the floor. For a `.xacro` file, first run `xacro robot.urdf.xacro > robot.urdf`.

* Links that are fixed to each other become one body, and every other joint becomes a `joint` with the limits, friction, and strength of the file
* The motors hold their place at first. Move them with `joint.target` from a script, or with messages to `joint_command`, which use the names of the joints in the URDF file
* The command says what it had to change or leave out, such as `.dae` meshes. The inertia comes from the shapes and the mass, not from the file
* Sensors are not in URDF files. Add `ros_lidar`, `ros_camera`, and `ros_imu` to the prefab
* Meshes are read with the axes of ROS, where Z is up. Write a `.glb` file for a URDF file that way, not with Y up as glTF asks for
* Kiln does not read `.dae` meshes. `assimp export part.dae part.glb -fglb2` converts them. `games/depot/tools/models.sh` does all of this for a UR10e

## Extensions

Native libraries can add components, script functions, and events to a game, for example for a network connection, and they can move the bones and blend shapes of characters, listen to sounds and play their own, and add bodies and joints to an entity. This is experimental. Copy the folder of an extension into the project, and list it in `project.json`:

```json
"extensions": {"extensions/meter/meter.extension.json": {"scale": 3.28}}
```

In the project folder, `kiln schema` then also shows what the extension has. Extensions are programs that can do anything on your computer, and they already run when a project is loaded, so only use those you trust. [extensions.md](extensions.md) says more, also how to write one.

## Give the game to players

`kiln export ../mygame-linux` makes a folder with a program named after the game, and only the files that it needs. Players start the program. They need nothing else but a graphics driver with Vulkan 1.3.

* The program has none of the commands of `kiln`. Values from `saved.set` go to the user's own data folder
* It runs on the platform where Kiln was built, and on newer versions of it. With the Kiln package for Linux, that is Ubuntu 24.04. If you built Kiln yourself, add `--player build/linux-gcc/kiln_player`, which `scripts/ci` builds there
* Extensions need a library for the system of the players
* On macOS, the program is an app, with the files of the game and MoltenVK inside. It runs on macOS 14 and newer, on Macs with the kind of processor that Kiln was built on. It has no signature of an Apple developer, so players have to allow it in System Settings, under "Privacy & Security"
* For Windows, export on Windows, or on Linux with `--player` and the `kiln_player.exe` from the Kiln package for Windows. It must be the same version of Kiln
* Add the licenses of fonts, sounds, and images as `.txt` files to the project. They are copied too, and Kiln's own are in `licenses.txt`

## Not available yet

UI on surfaces in the 3D world. Labels that follow an entity work, see [Screen UI](#screen-ui).
