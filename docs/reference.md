# Reference

Written by `scripts/reference.py` from `kiln schema`. Do not edit. For how to use all of this, see [building-games.md](building-games.md).

## Commands

Every command accepts `--project <folder>`, which is the current folder by default, and `--json`.

### `kiln new`

`kiln new <folder>`

Create a project with a small example: a scene, a script, a test, and AGENTS.md with the most important commands.

### `kiln validate`

`kiln validate`

Check every file of the project.

### `kiln inspect`

`kiln inspect [scene|mesh file|sound file] [entity] [component]`

List entities, or print one entity or component. Uses the main scene by default. Given a mesh file instead, print its size, triangles, and materials, and the simpler versions that are drawn from far away, with how many meters they are off. Given a sound file, print its length and loudness, also of the notes below 250 Hz, above 4000 Hz, and between them.

### `kiln capture`

`kiln capture <file.png|file.exr> [scene] [--target <name>] [--size <WxH>] [--crop <x,y,width,height>] [--gpu <name>]`

Render a scene without a window. Targets: final, hdr, albedo, normal, occlusion, velocity, depth, and the shadow maps shadow_0, shadow_1, and so on. --crop saves only a part, such as the bounds that `run --ui` prints.

### `kiln run`

`kiln run [scene] [--headless] [--listen] [--ros] [--frames <n>] [--input <file>] [--seed <n>] [--inspect <entity>] [--ui] [--sounds] [--record <file.wav>] [--film <file.y4m>] [--capture <file>] [--target <name>] [--size <WxH>] [--crop <x,y,width,height>] [--gpu <name>]`

Play a scene in a window until it is closed. With --headless, simulate --frames ticks (default 60) without a window as fast as possible. --input names a file with lines like "30 press left", "40 mouse 640 360", or "50 click play_button". Afterwards, --inspect prints an entity, --ui lists visible UI with text and bounds, --sounds lists sounds with their state and volume, and --capture saves an image. --record saves everything that was heard, and --film every tick as a picture of an uncompressed video, which can be a named pipe to a program such as ffmpeg. With --listen, the game takes commands from `kiln send`, and changed scenes, prefabs, and scripts are loaded while it runs. Together with --headless, it stands still between commands. With --ros, the game is a ROS 2 node, and with --headless it then runs in real time until it is stopped.

### `kiln send`

`kiln send [command]...`

Give commands to a game that was started with --listen. Put each in quotes, for example kiln send "step 60" "show player". Without any, reads one per line from standard input.

| Command to a running game | Meaning |
|---|---|
| `step [ticks]` | Advance the game, by 1 tick if there is no number |
| `until <Lua expression>` | Advance until this is true, for example until shared.score > 10. Gives up after 3600 ticks |
| `press <key>` | Hold a key or button. release <key> lets go |
| `release <key>` | Let go of a key or button |
| `tap <key>` | Press a key for one tick, which starts with the next step |
| `axis <name> <value>` | Move a stick or trigger, from -1 to 1 |
| `mouse <x> <y>` | Move the mouse |
| `type <text>` | Type into the text_input that was clicked |
| `click <button entity>` | Click a button of the UI in the next step |
| `list` | All entities with the names of their components |
| `show <entity> [component]` | Current values of an entity |
| `lua <code>` | Run Lua that can use everything scripts can, and print the result. For example lua world.find("car").transform.position |
| `ui` | Visible UI with text and bounds |
| `sounds` | Sounds with their state and volume |
| `visible` | Entities in front of the camera, nearest first, with their distance and their bounds on the screen as [x, y, width, height] |
| `pick <x> <y>` | The entity at a pixel, and where in the world that is |
| `capture <file> [target] [WxH] [x,y,width,height]` | Save a picture, or only the given part of it |
| `pause` | Let a game in a window stand still, so that step works |
| `resume` | Go on after pause. After a mistake in a script, correcting the file is enough |
| `reset [scene]` | Start again from tick 0, with this scene or the first one |
| `quit` | End the game |

### `kiln benchmark`

`kiln benchmark [scene] [--frames <n>] [--input <file>] [--size <WxH>] [--gpu <name>] [--budget <ms>] [--baseline <file>] [--threshold <percent>] [--timeline <file.csv>]`

Play a scene without a window and measure the milliseconds that its frames cost, by default over 300 frames. Fails if the slowest 5% are over --budget, on the CPU or the GPU. --baseline keeps the first result in a file, and fails if later ones are slower by more than --threshold, which is 25 by default. --timeline writes a line for every frame, from the very first, with its times, triangles, and memory, to find single slow frames.

### `kiln test`

`kiln test [name]`

Run the test_* functions in every .test.lua file, or only those whose name contains the given text.

### `kiln format`

`kiln format <file>...`

Rewrite files in Kiln's canonical layout.

### `kiln import`

`kiln import <robot.urdf|scene.blend> <prefab or scene> [--fixed] [--detailed] [--images <pixels>] [--blender <program>]`

Turn a file of another program into one for Kiln, and print what is different. A URDF file becomes the prefab of a robot, with its meshes and colors. Links become bodies, and joints get motors as strong as their effort limit. With --fixed, the base does not move. A Blender file becomes a scene, with its meshes, materials, images, lights, and camera. This needs Blender 4.2 or later. Images that Kiln can read are copied, and mixtures of several become new ones of at most --images pixels in width, 2048 by default. With --detailed, it is 4096, and painted surfaces get images of their own, which takes longer. Use --blender if the program is not found by itself.

### `kiln export`

`kiln export <folder> [--player <file>]`

Make a folder that can be given to players: a program with the name of the game, and the files that it needs. It works on the platform where Kiln was built. For another one, name the kiln_player program that was built there.

### `kiln schema`

`kiln schema`

Print all components, file formats, and commands as JSON.

### `kiln batch`

`kiln batch`

Run one command per line from standard input.

## Components

### `transform`

Place in the world, relative to the parent. Y is up, -Z is forward, units are meters

| Field | Type | Default | Meaning |
|---|---|---|---|
| `position` | \[x, y, z] | `[0, 0, 0]` | Position in meters |
| `rotation` | \[x, y, z] | `[0, 0, 0]` | Rotation in degrees around X, then Y, then Z |
| `scale` | \[x, y, z] | `[1, 1, 1]` | Scale factor per axis |

### `camera`

Renders the scene, looking along -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `fov` | number, 1 to 179 | `60` | Vertical field of view in degrees |
| `near` | number, at least 0.001 | `0.1` | Closest visible distance in meters |
| `far` | number, at least 0.01 | `1000` | Farthest visible distance in meters |
| `exposure` | number, -20 to 20 | `0` | Brightness in stops: 1 doubles it, -1 halves it |
| `bloom` | number, 0 to 1 | `0.04` | Share of the light that glows around bright things |
| `f_stop` | number, at least 0 | `0` | Opening of the lens, as on a film camera. What is not in focus gets blurry: 1.4 a lot, 16 hardly. 0 keeps everything sharp |
| `focus` | number, at least 0.001 | `5` | Distance in meters that is sharp, if there is an f_stop |
| `shutter` | number, 0 to 0.2 | `0` | Seconds that each picture is exposed, which blurs what moves. Films use 0.02. 0 turns this off |
| `sharpness` | number, 0 to 1 | `0.25` | How much fine detail is brought out that antialiasing makes soft. 0 is off, and does nothing else. Has no effect without antialiasing |

### `auto_exposure`

Lets a camera get used to dark and bright places, as eyes do. Goes on the entity with the camera, whose own exposure is added. After world.cut() it is right at once

| Field | Type | Default | Meaning |
|---|---|---|---|
| `strength` | number, 0 to 1 | `0.7` | 1 makes every place equally bright, 0 changes nothing. In between, a night still looks darker than a day |
| `min` | number | `-4` | The most it darkens bright places, in stops |
| `max` | number | `6` | The most it brightens dark places, in stops |
| `to_dark` | number, at least 0 | `2.5` | Seconds to get used to a darker place |
| `to_bright` | number, at least 0 | `0.8` | Seconds to get used to a brighter place |

### `compare`

Splits the picture in two, to show the same place with and without something. Goes on the entity with the camera. Entities with compare_side are only seen on one side. The game runs once, and both sides look from the same place

| Field | Type | Default | Meaning |
|---|---|---|---|
| `split` | number, 0 to 1 | `0.5` | How much of the width belongs to the left side. 0 only shows the right side, and costs nothing |
| `angle` | number, -60 to 60 | `0` | Degrees that the line between the sides leans |
| `line` | number, 0 to 100 | `3` | Width of the line in pixels of the finished picture |
| `line_color` | \[x, y, z] | `[1, 1, 1]` | Color of the line, from 0 to 1 |
| `left_camera` | string | `""` | Name of an entity with another camera. The left side uses its camera, film, and auto_exposure, but not its place. Empty uses those of this one |
| `left_draws_all` | bool | `false` | The left side also draws what is hidden behind other things, and all triangles of things that are far away. Looks the same, and shows what this costs |

### `compare_side`

Only shows this entity, and those below it, on one side of a picture that is split by compare. Where no picture is split, everything is on the right. Only for what is seen: sounds, physics, and scripts are the same for both sides

| Field | Type | Default | Meaning |
|---|---|---|---|
| `side` | `left`, `right` | `"left"` | The side that shows it |

### `film`

Finishes the picture like film. Goes on the entity with the camera

| Field | Type | Default | Meaning |
|---|---|---|---|
| `look` | `neutral`, `film` | `"film"` | neutral: colors stay as they are in materials, as without this component. film: bright things fade softly to white, as in movies |
| `contrast` | number, 0 to 3 | `1` | 1 changes nothing, 0 is gray |
| `saturation` | number, 0 to 3 | `1` | 1 changes nothing, 0 is black and white |
| `shadows` | \[x, y, z], 0 to 2 | `[1, 1, 1]` | Color that dark parts are multiplied by |
| `highlights` | \[x, y, z], 0 to 2 | `[1, 1, 1]` | Color that bright parts are multiplied by |
| `vignette` | number, 0 to 1 | `0` | How much darker the corners are |
| `grain` | number, 0 to 1 | `0` | Strength of the moving grain. 0.03 is modern film |
| `fringe` | number, 0 to 1 | `0` | Colored edges toward the corners, as from a wide lens. 1 is a lot |
| `streaks` | number, 0 to 1 | `0` | Horizontal lines of light from very bright things, as from the lenses of wide movies |
| `shader` | string | `""` | Path of a .glsl file of your own that changes the finished picture |
| `parameters` | {name: number} | `{}` | Numbers for the shader, by the names of its uniforms |

### `mesh`

Draws a mesh at the entity's transform

| Field | Type | Default | Meaning |
|---|---|---|---|
| `source` | string | required | cube, sphere, cylinder, plane, or the path of a .glb, .gltf, .fbx, .obj, or .stl file |
| `material` | string | `""` | Path of a .material.json file. Empty uses the materials in the mesh file |
| `visible` | bool | `true` | false hides it. Its children and collider stay |
| `casts_shadows` | bool | `true` | Whether it blocks light |
| `rig` | string | `""` | Path of a .rig.json file with bones, for a mesh file without a skeleton. An animator moves them |
| `copies` | string | `""` | Path of a .copies.json file. Shows the mesh at each of its places instead, relative to the entity. A collider is repeated too. Much faster than an entity for each |
| `min_distance` | number, at least 0 | `0` | Hides it closer to the camera than this, in meters. With max_distance on another entity, a simpler mesh can take over far away |
| `max_distance` | number, at least 0 | `0` | Hides it farther from the camera than this. 0 always shows it |
| `dissolve` | number, 0 to 1 | `0` | With copies: around min_distance and max_distance, each one comes and goes pixel by pixel. This is how far it takes, as a share of that distance: 0.3 is 15% to both sides. With the same number on the mesh that takes over, nobody sees the change. Not for materials that are see-through |
| `only_shadow` | bool | `false` | Shows nothing but its shadow. So one simple mesh can cast the shadow for several that take turns, and it stays the same |
| `parameters` | {name: number} | `{}` | Numbers for the shader of the material, instead of those in its file |
| `decals` | bool | `true` | Whether decals can be on it |
| `blend_shapes` | {name: number} | `{}` | How much of each blend shape (shape key, morph target) of the mesh file to show, such as {"smile": 0.5}. 0 is none and 1 is all of it. Those that are not here follow the animation, or stay as in the file |

### `ground_cover`

Grass, flowers, or pebbles all over a landscape. Goes on a child of the entity with the .terrain.json mesh. The GPU places them while the camera moves, so even a very large landscape needs no file with places, and little memory. Scripts and physics do not know them

| Field | Type | Default | Meaning |
|---|---|---|---|
| `source` | string | required | What grows: the path of a mesh file, or a built-in mesh. Its origin is on the ground |
| `material` | string | `""` | Path of a .material.json file. Empty uses the materials in the mesh file |
| `density` | number, 0.0001 to 1000 | `4` | How many there are on each square meter |
| `distance` | number, at least 1 | `60` | How far from the camera they grow, in meters. They get smaller over the last third |
| `min_size` | number, at least 0.01 | `0.8` | Smallest size, as a multiple |
| `max_size` | number, at least 0.01 | `1.2` | Largest size |
| `layer` | int, 0 to 4 | `0` | Only where this layer of the landscape's material is, counted from 1. 0 is everywhere |
| `max_slope` | number, 0 to 90 | `40` | Nothing grows where the ground is steeper than this, in degrees |
| `casts_shadows` | bool | `false` | Whether they block light. Costs a lot for grass |
| `seed` | int | `0` | Another number gives other random places |

### `grass`

Blades of grass all over a landscape. Goes on a child of the entity with the .terrain.json mesh, and needs no files. The GPU gives each blade its own shape, bends it in the wind, and draws it with fewer triangles in the distance. Scripts, physics, and light probes do not know it

| Field | Type | Default | Meaning |
|---|---|---|---|
| `density` | number, 0.1 to 10000 | `500` | How many blades there are on each square meter. A lawn has thousands, but some hundreds of wider ones cover the ground too |
| `distance` | number, at least 1 | `60` | How far from the camera it grows, in meters. It gets lower over the last third |
| `height` | number, 0.01 to 10 | `0.3` | Length of a blade, in meters. Each one is up to a third longer or shorter |
| `width` | number, 0.0005 to 0.5 | `0.006` | Width of a blade at the ground, in meters |
| `bend` | number, 0 to 2 | `0.5` | 0 for straight blades, 1 for tips that hang down |
| `clumping` | number, 0 to 1 | `0.5` | How much blades that are close to each other have the same height and direction. 0 is a lawn, and 1 a wild meadow |
| `clump_size` | number, at least 0.05 | `0.6` | How far apart the middles of these clumps are, in meters |
| `color` | \[x, y, z], 0 to 1 | `[0.02, 0.05, 0.01]` | Linear RGB color at the ground, each 0 to 1 |
| `tip_color` | \[x, y, z], 0 to 1 | `[0.12, 0.2, 0.04]` | Color at the tips |
| `dry` | number, 0 to 1 | `0.05` | About which share of the blades is dry |
| `dry_color` | \[x, y, z], 0 to 1 | `[0.3, 0.24, 0.1]` | Color of the dry ones |
| `roughness` | number, 0 to 1 | `0.6` | Low makes blades shine |
| `translucency` | number, 0 to 1 | `0.5` | How much light shines through a blade, so that it glows in front of the sun |
| `wind` | number, at least 0 | `3` | Speed of the wind in meters per second. 0 is still, 3 a breeze, 12 a storm |
| `wind_direction` | number | `0` | Where it blows to, in degrees around Y. 0 is along -Z |
| `layer` | int, 0 to 4 | `0` | Only where this layer of the landscape's material is, counted from 1. 0 is everywhere |
| `max_slope` | number, 0 to 90 | `40` | Nothing grows where the ground is steeper than this, in degrees |
| `casts_shadows` | bool | `false` | Whether blades block light. Costs a lot |
| `seed` | int | `0` | Another number gives other random places |

### `light`

Lights the scene. All but point lights shine along -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `type` | `directional`, `point`, `spot`, `area` | `"directional"` | Kind of light. An area light is a glowing rectangle, such as a window or a screen, and shines from one side |
| `color` | \[x, y, z], 0 to 1 | `[1, 1, 1]` | Linear RGB color, each 0 to 1 |
| `intensity` | number, at least 0 | `1` | Brightness: lux for directional lights, candela for the others. For an area light, this is straight ahead, whatever its size |
| `range` | number, at least 0.001 | `10` | Distance in meters where all but directional lights end |
| `inner_angle` | number, 0 to 89 | `20` | Spot light: degrees from the center to where it starts to fade |
| `outer_angle` | number, 0.1 to 89 | `30` | Spot light: degrees from the center to where it ends |
| `shadows` | bool | `true` | Whether objects block this light |
| `angle` | number, 0 to 20 | `0.5` | Directional light: how wide it looks in the sky, in degrees. The sun is 0.5. Larger is softer |
| `radius` | number, at least 0 | `0.05` | Point and spot light: size of the glowing part in meters. Larger is softer |
| `width` | number, at least 0.001 | `1` | Area light: size along its X axis in meters |
| `height` | number, at least 0.001 | `1` | Area light: size along its Y axis in meters |
| `shadow_distance` | number, at least 1 | `100` | Directional light: how far from the camera shadows reach, in meters. Shorter is sharper |

### `environment`

Light from every direction, also shown as the background

| Field | Type | Default | Meaning |
|---|---|---|---|
| `color` | \[x, y, z], 0 to 1 | `[1, 1, 1]` | Linear RGB color, each 0 to 1 |
| `intensity` | number, at least 0 | `1` | Brightness in nits |
| `occlusion_radius` | number, at least 0 | `1` | Surfaces closer than this many meters darken each other. 0 turns this off |
| `image` | string | `""` | Path of an .hdr panorama, such as those from polyhaven.com. Multiplied by color and intensity. Its middle is toward -Z |
| `rotation` | number | `0` | Turns the image around the vertical axis, in degrees |
| `sun` | bool | `true` | If the image shows a sun, replace it with a directional light, so that it casts shadows |
| `sun_shadow_distance` | number, at least 1 | `100` | How far from the camera the sun's shadows reach, in meters |

### `atmosphere`

The sky of a day and a night: air that colors sunsets, clouds with volume whose shade moves over the land, the sun, the moon, and stars. The light in the scene follows. Takes the place of the image of an environment. The sea is at the height of the entity

| Field | Type | Default | Meaning |
|---|---|---|---|
| `time` | number, 0 to 24 | `12` | Hour of the day. 0 is midnight, 12 is noon, and 18.5 is half past six in the evening. Scripts can change it at any speed |
| `latitude` | number, -90 to 90 | `50` | Degrees north of the equator. How high the sun gets, and how long days are |
| `day` | number, 1 to 366 | `172` | Of the year. 172 is the longest one in the north |
| `north` | number | `0` | Where north is, in degrees around Y. 0 is along -Z |
| `sunlight` | number, at least 0 | `1` | Brightness of the sun |
| `moonlight` | number, at least 0 | `1` | Brightness of the moon. 1 is far brighter than the real one, so that players see something at night |
| `stars` | number, at least 0 | `1` | Brightness of the stars |
| `haze` | number, 0 to 20 | `1` | Dust and moisture in the air. 0 is a perfectly clear day, and 5 a hazy one |
| `clouds` | number, 0 to 1 | `0.35` | Share of the sky that clouds cover |
| `cloud_height` | number, 100 to 10000 | `1500` | Of the bottom of clouds, in meters |
| `cloud_thickness` | number, 50 to 6000 | `1300` | From the bottom to the top of the largest clouds, in meters |
| `cloud_density` | number, 0 to 10 | `1` | How much light clouds hold back. 0.2 is a thin veil |
| `wind` | number | `10` | How fast clouds move, in meters per second |
| `wind_direction` | number | `0` | Where they go, in degrees around Y. 0 is along -Z |
| `shadow_distance` | number, at least 1 | `100` | How far from the camera the shadows of the sun reach, in meters |
| `air_before_land` | number, 0 to 10 | `0` | How much the air hides what is far away, for landscapes of many kilometers and for flights into space. 1 is as on Earth. 0 leaves that to fog |

### `light_probes`

A box in which light bounces between surfaces, and the sky only lights what it can reach. Centered on the entity. Boxes with a smaller spacing count first where several overlap. The 4 that the camera is in or closest to are used

| Field | Type | Default | Meaning |
|---|---|---|---|
| `size` | \[x, y, z], at least 0 | `[20, 5, 20]` | Full size of the box in meters |
| `spacing` | number, at least 0.1 | `1` | Meters between probes. Made larger if the box would need more than 4096 |

### `fog`

Fog in the whole scene, lit by the environment and directional lights. Only the first one in a scene is used

| Field | Type | Default | Meaning |
|---|---|---|---|
| `color` | \[x, y, z], 0 to 1 | `[1, 1, 1]` | Tint, each 0 to 1 |
| `density` | number, at least 0 | `0` | How much light is lost per meter. Things vanish at about 4 / density meters |
| `height` | number | `0` | Meters above the entity where the density holds. Below it is thicker |
| `falloff` | number, at least 0 | `0` | How fast fog gets thinner with height. At 1 / falloff meters above height, 37% is left. 0 is the same everywhere |
| `shafts` | number, at least 0 | `0` | Shows beams of light and the shadows in them, from lights that cast shadows. 1 is as bright as the fog really is, more is easier to see. 0 turns this off |

### `decal`

Projects a material onto all solid surfaces in a box, such as a poster, dirt, a road marking, or a bullet hole. It looks along -Z, like a light

| Field | Type | Default | Meaning |
|---|---|---|---|
| `material` | string | `""` | Path of a .material.json file. The alpha of its base_color_texture gives the shape. Its bumps are added to those of the surface |
| `size` | \[x, y, z], at least 0.001 | `[1, 1, 0.5]` | Width, height, and depth of the box in meters. Only surfaces inside of it are changed |
| `opacity` | number, 0 to 1 | `1` | Fades it out |
| `angle` | number, 1 to 180 | `70` | It is gone where a surface is turned away by more degrees than this |
| `order` | int | `0` | Decals with a higher number are on top of others |

### `mirror`

Draws the surroundings of this entity in all directions in every frame, so that smooth surfaces near it reflect them, also what is outside the picture. For one shiny thing, such as a chrome ball. The entity itself is left out. Only the nearest one that the camera can see is used

| Field | Type | Default | Meaning |
|---|---|---|---|
| `radius` | number, at least 0.001 | `1` | Surfaces up to this many meters from the middle of the entity use it |
| `resolution` | int, 16 to 1024 | `256` | Pixels across each of its 6 pictures |

### `water`

The surface of a lake, a river, or the sea, with the waves that wind makes. It is level, and the entity is in its middle. What is below shows through it, and things with a rigid_body float. Scripts get the height of the waves from water.height

| Field | Type | Default | Meaning |
|---|---|---|---|
| `width` | number, 0.1 to 100000 | `100` | Size along X in meters |
| `length` | number, 0.1 to 100000 | `100` | Size along Z in meters |
| `color` | \[x, y, z], 0 to 1 | `[0.02, 0.1, 0.12]` | Color of deep water in white light |
| `clarity` | number, at least 0.01 | `5` | How many meters one can see through it. A muddy river has 0.5, and a tropical sea 25 |
| `wind` | number, 0 to 40 | `5` | Speed of the wind in meters per second. 2 ripples a lake, 10 makes a rough sea, and 20 is a storm |
| `direction` | number | `0` | Where the waves go, in degrees around Y. 0 is along -Z |
| `fetch` | number, at least 0 | `0` | How many meters of open water the wind blew over. More makes longer and higher waves: 100000 for an ocean. 0 uses the size of this water |
| `waves` | number, 0 to 10 | `1` | Makes all waves higher or lower |
| `choppiness` | number, 0 to 2 | `1` | How pointed the waves are. 0 makes them round |
| `foam` | number, 0 to 10 | `1` | How much foam there is on waves and at the shore |

### `fluid`

A box in which water flows: it falls, fills hollows, runs over edges, and finds its way around colliders, also those that move. Pour it with fluid_source. The entity is in the middle, and turning it changes nothing. Water that leaves the box is gone, so give it a floor. The GPU calculates it, so scripts and physics do not know where it is. Colliders with a mesh or hull do not stop it

| Field | Type | Default | Meaning |
|---|---|---|---|
| `size` | \[x, y, z], 0.1 to 100 | `[4, 3, 4]` | Size of the box in meters |
| `detail` | number, 0.005 to 2 | `0.05` | Size of the smallest things that water flows around, in meters. Half of it needs 8 times as much of the count, and 8 times as much work |
| `count` | int, 64 to 2e+06 | `200000` | Most particles of water. Each cubic detail has 4, so 200000 with a detail of 0.05 are 6 cubic meters. Sources wait while there are this many |
| `color` | \[x, y, z], 0 to 1 | `[0.02, 0.1, 0.12]` | Color of deep water in white light |
| `clarity` | number, at least 0.01 | `5` | How many meters one can see through it |
| `foam` | number, 0 to 10 | `1` | How much foam and spray there is where water hits |

### `fluid_source`

Pours water into the fluid around it, along its -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `flow` | number, 0 to 100000 | `20` | Liters per second. A garden hose has 0.3, and a small waterfall 50 |
| `radius` | number, 0.001 to 50 | `0.1` | Of the pipe in meters. The same flow is faster from a narrow one. Not less than the detail of the fluid |

### `collider`

Physical shape, scaled by the transform. Does not move unless the entity also has a rigid_body

| Field | Type | Default | Meaning |
|---|---|---|---|
| `shape` | `box`, `sphere`, `capsule`, `cylinder`, `mesh`, `hull` | `"box"` | mesh: every triangle of a mesh, for things that never move. hull: the shape that a mesh has when wrapped tightly, which can move |
| `size` | \[x, y, z], at least 0 | `[1, 1, 1]` | Box: full size in meters |
| `radius` | number, at least 0.001 | `0.5` | Sphere, capsule, and cylinder: radius in meters |
| `height` | number, at least 0.001 | `2` | Capsule and cylinder: full height in meters, along Y |
| `source` | string | `""` | Mesh and hull: a mesh as in the mesh component. Empty uses that of this entity |
| `friction` | number, at least 0 | `0.5` | 0 slides freely, 1 grips |
| `bounce` | number, 0 to 1 | `0` | 0 does not bounce, 1 keeps all speed |
| `sensor` | bool | `false` | Reports collisions without blocking anything |
| `part` | bool | `false` | Adds this shape to the body of the nearest parent that has one, instead of being a body of its own. Friction, bounce, and sensor are those of that body |

### `rigid_body`

Makes an entity move that has a collider, or parents of colliders that are a part

| Field | Type | Default | Meaning |
|---|---|---|---|
| `type` | `dynamic`, `kinematic`, `static` | `"dynamic"` | dynamic: moved by forces. kinematic: moved by scripts, pushes others |
| `mass` | number, at least 0.001 | `1` | Mass in kilograms |
| `gravity` | number | `1` | How strongly gravity pulls: 0 floats |
| `lock_rotation` | bool | `false` | Keeps the body from turning |
| `damping` | number, at least 0 | `0.05` | Share of its speed that it loses per second |
| `angular_damping` | number, at least 0 | `0.05` | Share of its turning speed that it loses per second |
| `center_of_mass` | \[x, y, z] | `[0, 0, 0]` | Moves the balance point away from the middle of the shape, in meters. Lower keeps cars from tipping over |
| `buoyancy` | number, at least 0 | `1` | How strongly water carries it. 1 is what its mass and the size of its colliders give, and 0 sinks like a stone |

### `animator`

Moves the bones of the entity's mesh. Changing the animation fades to the new one

| Field | Type | Default | Meaning |
|---|---|---|---|
| `animation` | string | `""` | Path of an .animation.json file, or "#Name" for one inside the entity's own mesh file, or "meshes/other.glb#Name" |
| `speed` | number, at least 0 | `1` | 1 is as fast as it was made |
| `fade` | number, at least 0 | `0.15` | Seconds that a change to another animation takes |
| `once` | bool | `false` | Stops at the end, even if the animation is a loop |
| `blend_animation` | string | `""` | Second animation that is mixed in, step by step with the first. For example running, to go with walking |
| `blend` | number, 0 to 1 | `0` | 0 shows only the first animation, 1 only the second |
| `from` | number, at least 0 | `0` | Second of the first animation at which it begins, to play only a part of it. Changing the part is like changing the animation |
| `to` | number, at least 0 | `0` | Second at which that part ends. 0 is the end of all of it |

### `particles`

Many small pictures for smoke, dust, sparks, rain, and leaves. They start at the entity and fly along its -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `look` | `smoke`, `spark`, `image` | `"smoke"` | smoke: soft clouds that light and shadows fall on. spark: small bright dots, or streaks with stretch. image: a picture of your own |
| `image` | string | `""` | Image: path of a .png file. What is see-through in it stays see-through |
| `emitting` | bool | `true` | Whether new ones keep coming. Without it, only entity:emit(count) makes some |
| `rate` | number, 0 to 5000 | `20` | New particles per second |
| `life` | number, 0.01 to 60 | `1` | Seconds until they are gone, on average |
| `speed` | number | `1` | Meters per second at the start, on average |
| `spread` | number, 0 to 180 | `25` | How far they fly away from the direction of the entity, in degrees. 180 is everywhere |
| `radius` | number, at least 0 | `0` | They start anywhere in a ball of this size |
| `inherit` | number | `0` | Share of the entity's own movement that they start with |
| `gravity` | number | `0` | 1 falls like a stone. Negative rises, like hot smoke |
| `drag` | number, at least 0 | `0` | How quickly air slows them down |
| `size` | number, at least 0 | `0.3` | Width in meters at the start |
| `end_size` | number, at least 0 | `1` | Width in meters at the end |
| `stretch` | number, at least 0 | `0` | Makes streaks as long as they fly in this many seconds |
| `color` | \[x, y, z], at least 0 | `[1, 1, 1]` | Linear RGB color at the start |
| `end_color` | \[x, y, z], at least 0 | `[1, 1, 1]` | Linear RGB color at the end |
| `opacity` | number, 0 to 1 | `0.5` | How much they hide, at most |
| `glow` | number, at least 0 | `0` | Light they give off, as a multiple of the color. For fire and sparks |

### `swarm`

Up to two million tiny particles, for snow, sand, sparks, dust, and magic. The GPU places them by itself, so scripts and physics do not know them, and they cast no shadows. They start at the entity and fly along its -Z, or fill a box

| Field | Type | Default | Meaning |
|---|---|---|---|
| `look` | `solid`, `glow` | `"glow"` | solid: small balls that light and shadows fall on. glow: dots that add light |
| `count` | int, 0 to 2e+06 | `10000` | How many there are at a time |
| `box` | \[x, y, z], at least 0 | `[0, 0, 0]` | Size in meters of where they start, or of what they fill |
| `round` | bool | `false` | Whether the box is a ball instead |
| `fill` | bool | `false` | For snow, rain, and dust in the air: they are everywhere in the box and never end. Those that leave on one side come back on the other. speed is how fast they fall |
| `around_camera` | bool | `false` | With fill: the box moves with the camera, but not what is in it |
| `life` | number, 0.01 to 1000 | `2` | Longest time until one ends, in seconds |
| `loop` | bool | `true` | false lets all of them start once, at start, as in an explosion |
| `start` | number | `0` | Without loop: when, as in time.seconds. Set it in a script for the next one |
| `speed` | number | `1` | Fastest speed at the start, in meters per second |
| `spread` | number, 0 to 180 | `25` | Widest angle to -Z in degrees. 180 is in all directions |
| `gravity` | number | `0` | 1 falls like a stone, -0.1 rises slowly |
| `drag` | number, at least 0 | `0` | How quickly air slows them down, and wind takes them |
| `wind` | \[x, y, z] | `[0, 0, 0]` | In meters per second. Without fill it needs some drag to have an effect |
| `turbulence` | number, at least 0 | `0` | How far they are carried from their way, in meters |
| `turbulence_size` | number, at least 0.01 | `1` | Size of its whirls in meters |
| `turbulence_speed` | number | `1` | How fast the whirls change |
| `swirl` | number | `0` | Turns them around the upright axis of the entity, in degrees per second near the middle, and slower farther out |
| `lands` | bool | `false` | Without fill: whether they stop at the ground |
| `ground` | number | `0` | Its height in meters, from the entity |
| `bounce` | number, 0 to 1 | `0` | Share of the speed that they keep there |
| `size` | number, at least 0 | `0.02` | Diameter in meters |
| `end_size` | number, at least 0 | `1` | How many times larger they are in the end |
| `stretch` | number, 0 to 1 | `0` | Seconds of their way that show as a streak |
| `color` | \[x, y, z], at least 0 | `[1, 1, 1]` | Color at the start |
| `end_color` | \[x, y, z], at least 0 | `[1, 1, 1]` | Color in the end |
| `brightness` | number, at least 0 | `1` | Multiplies both colors |
| `seed` | int | `0` | Another number gives other random places |

### `bone_attachment`

Keeps the entity at a bone of its parent, for example a weapon in a hand. Put children below it to place them

| Field | Type | Default | Meaning |
|---|---|---|---|
| `bone` | string | required | Name of the bone |

### `joint`

Holds a dynamic rigid_body to another body, for doors, chains, machines, and robots

| Field | Type | Default | Meaning |
|---|---|---|---|
| `type` | `fixed`, `hinge`, `slide`, `ball`, `rope` | `"hinge"` | fixed glues them together, hinge turns around the axis, slide moves along the axis, ball turns freely around the anchor, rope lets the anchors be at most length apart |
| `to` | string | `""` | Entity to hold on to. Empty is the nearest parent with a body, or the world if there is none |
| `anchor` | \[x, y, z] | `[0, 0, 0]` | Where the joint is, in this entity's own space |
| `to_anchor` | \[x, y, z] | `[0, 0, 0]` | Where the other end of a rope is, in the space of the other entity |
| `axis` | \[x, y, z] | `[0, 1, 0]` | Direction of a hinge or slide in this entity's own space |
| `min` | number | `0` | Lowest degrees of a hinge or meters of a slide. The same min and max mean no limits |
| `max` | number | `0` | Highest degrees or meters |
| `start` | number | `0` | Degrees or meters that the joint is at where the entities are at the start |
| `length` | number, at least 0 | `1` | Length of a rope in meters |
| `motor` | `none`, `speed`, `position` | `"none"` | speed keeps a hinge or slide moving, position brings it to a place and holds it there |
| `target` | number | `0` | What the motor aims for: degrees or meters, or for a speed motor degrees or meters per second |
| `strength` | number, at least 0 | `100` | Most that the motor can do, in newton-meters for a hinge and newtons for a slide |
| `speed` | number, at least 0 | `0` | Fastest that a position motor moves, in degrees or meters per second. 0 is as fast as its strength allows |
| `friction` | number, at least 0 | `0` | Slows a hinge or slide without a motor, in newton-meters or newtons |
| `collide` | bool | `false` | Whether the two entities also bump into each other |
| `name` | string | `""` | Name in ROS 2 messages. Empty is the name of the entity |

### `vehicle`

Drives a dynamic rigid_body on the entities below it that have a wheel. Set the controls from scripts. Forward is -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `throttle` | number, -1 to 1 | `0` | 1 is full speed ahead. Negative brakes first, and then drives backward |
| `steer` | number, -1 to 1 | `0` | -1 is left, 1 is right |
| `brake` | number, 0 to 1 | `0` | Brake pedal |
| `handbrake` | number, 0 to 1 | `0` | Handbrake |
| `engine_torque` | number, at least 0 | `500` | Strength of the engine in newton-meters |
| `max_rpm` | number, at least 1500 | `7000` | Highest speed of the engine in turns per minute |
| `gear_ratio` | number, at least 0.1 | `3.42` | Turns of the gearbox for one turn of a wheel. Higher pulls away harder, lower goes faster |
| `shift_seconds` | number, at least 0 | `0.15` | How long changing gears takes |
| `anti_roll` | number, at least 0 | `1000` | How strongly left and right wheels hold each other level, in newtons per meter |

### `wheel`

A wheel of the vehicle that is its parent. Physics moves and turns the entity. Its axle is along X, and its position is where it is at rest

| Field | Type | Default | Meaning |
|---|---|---|---|
| `radius` | number, at least 0.01 | `0.35` | Radius in meters |
| `width` | number, at least 0.01 | `0.25` | Width in meters |
| `max_steer` | number, 0 to 90 | `0` | How far it steers, in degrees |
| `driven` | bool | `false` | Whether the engine turns it |
| `brake_torque` | number, at least 0 | `1500` | Strength of the brake in newton-meters |
| `handbrake_torque` | number, at least 0 | `0` | Strength of the handbrake in newton-meters |
| `travel` | number, at least 0.01 | `0.3` | How far the suspension moves, in meters |
| `stiffness` | number, at least 0.1 | `1.8` | Swings of the suspension per second. 1 is soft, 3 is hard |
| `damping` | number, at least 0 | `0.6` | 0 keeps swinging, 1 stops at once |
| `grip` | number, at least 0 | `1` | Friction of the tire. Combined with the friction of the ground |

### `audio_source`

Plays a sound. Control it from scripts with the audio functions

| Field | Type | Default | Meaning |
|---|---|---|---|
| `clip` | string | `""` | Path of a .wav, .ogg, .mp3, or .flac file. A change is heard the next time it plays. Empty if only an extension plays through it |
| `volume` | number, 0 to 10 | `1` | 1 is as loud as the file, 0 is silent |
| `pitch` | number, 0.05 to 20 | `1` | Speed: 2 is twice as fast and an octave higher |
| `loop` | bool | `false` | Start again at the end, without a gap |
| `play_on_start` | bool | `true` | Play as soon as the entity exists, instead of waiting for audio.play |
| `group` | string | `""` | Name from audio_groups in project.json, whose volume also applies |
| `spatial` | bool | `false` | Comes from the entity's position: quieter with distance, and from its side |
| `min_distance` | number, at least 0.001 | `1` | Spatial: full volume within this many meters. Halves with every doubling of it |
| `max_distance` | number, at least 0.001 | `50` | Spatial: silent beyond this many meters |
| `doppler` | number, 0 to 10 | `1` | Spatial: how much higher it gets while it and the listener come closer, and lower while they part. 1 is as in reality, 0 turns this off, as for music |

### `audio_listener`

Where spatial sounds are heard from. Without one, that is the camera

| Field | Type | Default | Meaning |
|---|---|---|---|
| `volume` | number, 0 to 10 | `1` | Volume of the whole game |

### `audio_rays`

Finds out how the place around the listener sounds, with rays that bounce off colliders. Large rooms then have a long reverb, open places have next to none, and sounds behind walls are muffled until a door opens. Only for sounds with spatial set, and only the first one in a scene is used

| Field | Type | Default | Meaning |
|---|---|---|---|
| `reverb` | number, 0 to 2 | `0.5` | How loud rooms answer. 0 turns this off |
| `muffling` | number, 0 to 1 | `1` | How much walls hold back. At 1 a sound behind them is dull and quiet, 0 turns this off |
| `absorption` | number, 0.01 to 1 | `0.15` | Share of the sound that surfaces swallow, which makes the reverb shorter. 0.03 is bare concrete, 0.15 a furnished room, 0.4 one with carpets and curtains |
| `damping` | number, 0 to 1 | `0.5` | How much sooner high notes are gone, like reverb_damping of audio_effect |
| `rays` | int, 1 to 256 | `16` | New rays in every tick. More follow changes more exactly, and cost more time |

### `audio_effect`

Changes how sounds are heard, such as behind a door, on a radio, or in a cave. All fields can change while the game runs. For each group, and for everything, only the first one counts

| Field | Type | Default | Meaning |
|---|---|---|---|
| `applies_to` | `source`, `group`, `everything` | `"source"` | source: what the audio_source of this entity plays. group: all sounds in a group. everything: all sounds of the game. A sound can have one of each |
| `group` | string | `""` | Group: its name from audio_groups in project.json |
| `low_pass` | number, 20 to 20000 | `20000` | Takes away what is higher than this frequency in Hz, which muffles. 700 is behind a door, 20000 changes nothing |
| `high_pass` | number, 0 to 20000 | `0` | Takes away what is lower than this frequency in Hz, which makes thin. 400 is a small speaker, 0 changes nothing |
| `distortion` | number, 0 to 1 | `0` | Overdrives the sound like a cheap speaker, before the filters. 0 is clean |
| `reverb` | number, 0 to 4 | `0` | How loud the room answers. At 1 it is as loud as the sound itself, 0 is no room |
| `reverb_seconds` | number, 0.05 to 30 | `1` | How long the room takes to become silent (60 decibels). A furnished room has 0.5, a hall 2, a cathedral 6 |
| `reverb_damping` | number, 0 to 1 | `0.5` | How much sooner high notes are gone, as with carpets and curtains. At 0.5 they take half the time, at 0 the same |

### `script`

Runs a Lua script for this entity

| Field | Type | Default | Meaning |
|---|---|---|---|
| `source` | string | required | Path of a .lua file |

### `ui`

A rectangle on the screen, inside the parent's ui if it has one. Sizes are pixels at the project's width and height, and scale with the window

| Field | Type | Default | Meaning |
|---|---|---|---|
| `anchor` | `top_left`, `top`, `top_right`, `left`, `center`, `right`, `bottom_left`, `bottom`, `bottom_right` | `"top_left"` | Point of the parent that the same point of this element is placed on |
| `x` | number | `0` | Moves right from the anchor |
| `y` | number | `0` | Moves down from the anchor |
| `width` | number, at least 0 | `0` | 0 fits the content. Text wraps at this width |
| `height` | number, at least 0 | `0` | 0 fits the content |
| `fill_x` | bool | `false` | Take the parent's full width |
| `fill_y` | bool | `false` | Take the parent's full height |
| `stack` | `none`, `row`, `column` | `"none"` | Place children one after another instead of by their anchors |
| `gap` | number, at least 0 | `0` | Space between stacked children |
| `padding` | number, at least 0 | `0` | Space between the edge and the content |
| `color` | \[x, y, z], 0 to 1 | `[0, 0, 0]` | Linear RGB background color, each 0 to 1 |
| `opacity` | number, 0 to 1 | `0` | Background opacity: 0 shows no background |
| `corner_radius` | number, at least 0 | `0` | Rounds the corners |
| `follow` | bool | `false` | Place this over the parent, an entity in the 3D world, instead of at a fixed place on the screen. Hidden while the parent is behind the camera |
| `visible` | bool | `true` | false hides this element and its children |

### `image`

A picture that fills the entity's ui rectangle

| Field | Type | Default | Meaning |
|---|---|---|---|
| `source` | string | required | Path of a .png or other image |
| `color` | \[x, y, z], 0 to 1 | `[1, 1, 1]` | Linear RGB tint |
| `opacity` | number, 0 to 1 | `1` | Lower it to fade the picture out |
| `rotation` | number | `0` | Turns it clockwise around its middle, in degrees |

### `text`

Text inside the entity's ui rectangle

| Field | Type | Default | Meaning |
|---|---|---|---|
| `value` | string | `""` | The text. Use \n for a new line. {fps}, {right_ms}, and {right_triangles} become the pictures per second, and how many milliseconds of the GPU and triangles a picture takes. With compare, there are also {left_ms} and {left_triangles} |
| `size` | number, 1 to 512 | `24` | Font size in pixels |
| `color` | \[x, y, z], 0 to 1 | `[1, 1, 1]` | Linear RGB color, each 0 to 1 |
| `bold` | bool | `false` | Use the bold font |
| `font` | string | `""` | Path of a .ttf or .otf file to use instead |
| `opacity` | number, 0 to 1 | `1` | Lower it to fade the text out |
| `shadow` | number, 0 to 1 | `0` | Opacity of a soft, dark shadow around the letters, to read them on any background |
| `align` | `left`, `center`, `right` | `"left"` | Horizontal alignment |

### `button`

Makes the entity's ui clickable. Calls on_click(button) in its script, or in the nearest parent's script that has that function

| Field | Type | Default | Meaning |
|---|---|---|---|
| `hover_color` | \[x, y, z], 0 to 1 | `[0.25, 0.25, 0.25]` | Background while the mouse is over it, or while it is selected |
| `pressed_color` | \[x, y, z], 0 to 1 | `[0.1, 0.1, 0.1]` | Background while it is held down |
| `enabled` | bool | `true` | false ignores clicks |
| `selected` | bool | `false` | Whether enter and a gamepad's A click this one first. Arrow keys, the directional pad, and the left stick select another one |

### `slider`

A knob on a line inside the entity's ui rectangle, which the mouse drags, and left and right move while it is selected. Calls on_change(element), found like on_click

| Field | Type | Default | Meaning |
|---|---|---|---|
| `value` | number | `0` | Where the knob is |
| `min` | number | `0` | Value at the left end |
| `max` | number | `1` | Value at the right end |
| `step` | number, at least 0 | `0` | Allows only values this far apart. 0 allows all |
| `track_color` | \[x, y, z], 0 to 1 | `[0.05, 0.05, 0.05]` | Linear RGB color of the line |
| `fill_color` | \[x, y, z], 0 to 1 | `[0.1, 0.35, 0.9]` | Color of the line left of the knob |
| `knob_color` | \[x, y, z], 0 to 1 | `[0.9, 0.9, 0.9]` | Color of the knob |

### `toggle`

A switch that fills the entity's ui rectangle. Calls on_change(element), found like on_click

| Field | Type | Default | Meaning |
|---|---|---|---|
| `on` | bool | `false` | Whether it is switched on |
| `off_color` | \[x, y, z], 0 to 1 | `[0.05, 0.05, 0.05]` | Linear RGB background color while it is off |
| `on_color` | \[x, y, z], 0 to 1 | `[0.1, 0.35, 0.9]` | Background color while it is on |
| `knob_color` | \[x, y, z], 0 to 1 | `[0.9, 0.9, 0.9]` | Color of the knob |

### `text_input`

Lets the player change the entity's text, after a click or enter. Calls on_change(element) for every change and on_submit(element) for enter, found like on_click

| Field | Type | Default | Meaning |
|---|---|---|---|
| `placeholder` | string | `""` | Shown while there is no text |
| `max_length` | int, 1 to 10000 | `100` | Most characters that fit |

### `scroll`

Cuts off the children outside the entity's ui rectangle, which needs a height, and lets the mouse wheel move them

| Field | Type | Default | Meaning |
|---|---|---|---|
| `offset` | number, at least 0 | `0` | How far down it is, in pixels |
| `bar_color` | \[x, y, z], 0 to 1 | `[0.5, 0.5, 0.5]` | Linear RGB color of the bar that shows the position |

### `ros_camera`

Sends what the camera of this entity sees to ROS 2, as topic/image_raw and topic/camera_info. The frame of the pictures has _optical added to it

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"camera"` | Name of the topic |
| `frame` | string | `""` | Name of the frame in its messages. Empty is the name of the entity |
| `rate` | number, at least 0.01 | `30` | Messages per second of game time, at most one per tick |
| `width` | int, 1 to 8192 | `640` | Width of the picture in pixels |
| `height` | int, 1 to 8192 | `480` | Height of the picture in pixels |
| `depth` | bool | `false` | Also send distances in meters, as topic/depth/image_raw |
| `reliable` | bool | `false` | Repeat messages that get lost, instead of only sending new ones |

### `ros_lidar`

Measures distances to colliders all around, and sends them to ROS 2: a LaserScan with one ring, a PointCloud2 with more. Ignores the body that it is mounted on

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"scan"` | Name of the topic |
| `frame` | string | `""` | Name of the frame in its messages. Empty is the name of the entity |
| `rate` | number, at least 0.01 | `10` | Messages per second of game time, at most one per tick |
| `samples` | int, 1 to 65536 | `360` | Rays in each ring |
| `rings` | int, 1 to 256 | `1` | Rings above each other |
| `min_angle` | number, -360 to 360 | `-180` | Start of a ring in degrees. 0 is ahead, 90 left |
| `max_angle` | number, -360 to 360 | `180` | End of a ring in degrees |
| `min_elevation` | number, -90 to 90 | `-15` | Angle of the lowest ring in degrees |
| `max_elevation` | number, -90 to 90 | `15` | Angle of the highest ring in degrees |
| `min_range` | number, at least 0 | `0.1` | Closest distance in meters |
| `max_range` | number, at least 0.01 | `30` | Farthest distance in meters |
| `reliable` | bool | `false` | Repeat messages that get lost, instead of only sending new ones |

### `ros_imu`

Sends how a moving body turns and accelerates to ROS 2, as an Imu

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"imu"` | Name of the topic |
| `frame` | string | `""` | Name of the frame in its messages. Empty is the name of the entity |
| `rate` | number, at least 0.01 | `60` | Messages per second of game time, at most one per tick |
| `reliable` | bool | `false` | Repeat messages that get lost, instead of only sending new ones |

### `ros_odometry`

Sends where a moving body is and how fast it moves to ROS 2, without any error, as an Odometry

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"odom"` | Name of the topic |
| `frame` | string | `"world"` | Frame that the position is given in |
| `rate` | number, at least 0.01 | `30` | Messages per second of game time, at most one per tick |
| `reliable` | bool | `true` | Repeat messages that get lost, instead of only sending new ones |

### `ros_joint_states`

Sends the hinges and slides of this entity and all below it to ROS 2, as a JointState in radians and meters

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"joint_states"` | Name of the topic |
| `frame` | string | `""` | Name of the frame in its messages. Empty is the name of the entity |
| `rate` | number, at least 0.01 | `30` | Messages per second of game time, at most one per tick |
| `command_topic` | string | `"joint_command"` | Listens here for a JointState with targets for the motors of the named joints |
| `reliable` | bool | `true` | Repeat messages that get lost, instead of only sending new ones |

### `ros_twist`

Moves the body as a Twist from ROS 2 says: ahead, sideways, and turning around the vertical axis

| Field | Type | Default | Meaning |
|---|---|---|---|
| `topic` | string | `"cmd_vel"` | Name of the topic |
| `timeout` | number, at least 0 | `0.5` | Stops after this many seconds without a message. 0 never does |

## Files

### `project`

Project settings, stored in project.json

| Field | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | required | Name of the game |
| `main_scene` | string | required | Path of the scene the game starts with |
| `width` | int, 1 to 16384 | `1280` | Window width in pixels |
| `height` | int, 1 to 16384 | `720` | Window height in pixels |
| `tick_rate` | int, 1 to 1000 | `60` | Fixed simulation steps per second |
| `antialiasing` | bool | `true` | Smooth edges and noise by adding up frames |
| `screen_reflections` | bool | `true` | Smooth surfaces reflect what is on the screen. Needs antialiasing |
| `picture_aspect` | number, 0 to 10 | `0` | Shape of the picture as width / height, with black bars around it: 2.39 for cinema, 1.78 for television. Everything, also UI, stays between the bars, and what they cover costs no time. 0 fills the window |
| `render_scale` | number, 0.25 to 1 | `1` | Draw at this share of the window's width and height, then enlarge. 0.67 is about twice as fast as 1 |
| `shadow_resolution` | int, 128 to 8192 | `2048` | Largest width and height of a shadow map in pixels. 1024 is faster than 2048, but shadow edges are softer and less exact |
| `ambient_occlusion` | bool | `true` | Darken corners and gaps that little light from around gets into |
| `bounced_light` | bool | `true` | Use the light_probes of scenes. Without them, light from the sky is everywhere |
| `show_statistics` | bool | `false` | Always show the time that pictures take on the GPU and the CPU, the memory in use, and how long the game froze, in the window and in films |
| `capture_mouse` | bool | `false` | For games where the mouse looks around: a click in the window hides the mouse and holds on to it, so that input.mouse() has no limits. Escape lets go. Until the click, the mouse does nothing in the game |
| `raw_mouse` | bool | `true` | While the mouse is captured, use what it really measures, without the acceleration of the desktop, where the system can do that |
| `mouse_sensitivity` | number, 0.01 to 100 | `1` | How far a captured mouse moves: 2 is twice as far |
| `mouse_smoothing` | number, 0 to 500 | `10` | Spreads each movement of a captured mouse, and of the one that turns the free camera, over about this many milliseconds. More is smoother, but feels slower. 0 turns it off |
| `audio_groups` | {name: number}, 0 to 10 | `{}` | Volume of each group of sounds, for example {"music": 0.5, "effects": 1} |
| `actions` | {name: \[string]} | `{}` | Names for things the player can do, each with the keys, buttons, and axes that do it. A - in front turns the value around, for example {"jump": ["space", "pad1_a"], "steer": ["pad1_left_x", "d", "-a"]} |
| `view_keys` | {name: \[string]} | `{}` | Other keys for what every game has: help (f1), statistics (f3), free_camera (f4), shadows (f5), ambient_occlusion (f6), textures (f7), wireframe (f8), reflections (f9), bounced_light (f10), and fullscreen (f11), for example {"shadows": ["b"], "wireframe": []}. An empty list turns one off. Keys that actions use stay with the game |
| `view_keys_in_export` | bool | `false` | Whether exported games have all view_keys. Otherwise, they only have fullscreen |
| `extensions` | {path: {setting: value}} | `{}` | Native libraries that add to Kiln: paths of .extension.json files, each with its settings, for example {"extensions/face/face.extension.json": {}}. Their code runs whenever the project is loaded, also by kiln validate, so only use those you trust |

### `scene`

Entities by unique name, stored in a .scene.json file

| Field | Type | Default | Meaning |
|---|---|---|---|
| `entities` | object | required | Each entity is an object of components, plus an optional "parent" name. With "prefab": "file.prefab.json", it starts as a copy of that file's entities, and its components only list what is different |

### `prefab`

Entities to copy into scenes, stored in a .prefab.json file. Same layout as a scene, but only one entity has no parent. That one gets the name of the copy, and the others become "copy/name"

### `copies`

Places for a mesh, stored in a .copies.json file and used by "copies" of mesh

| Field | Type | Default | Meaning |
|---|---|---|---|
| `copies` | array | required | One [x, y, z, turn, size] for each copy, in the space of the entity. Turn is in degrees around Y. Turn and size may be left out |

### `material`

Surface appearance, stored in a .material.json file

| Field | Type | Default | Meaning |
|---|---|---|---|
| `base_color` | \[x, y, z], 0 to 1 | `[0.8, 0.8, 0.8]` | Linear RGB color, each 0 to 1 |
| `metallic` | number, 0 to 1 | `0` | 0 for non-metals, 1 for metals |
| `roughness` | number, 0 to 1 | `0.5` | 0 is mirror-smooth, 1 is fully rough |
| `emissive` | \[x, y, z], at least 0 | `[0, 0, 0]` | Linear RGB light given off; may exceed 1 |
| `base_color_texture` | string | `""` | Path of an image, multiplied by base_color. Set that to [1, 1, 1] to see the image as it is |
| `metallic_roughness_texture` | string | `""` | Path of an image whose green is multiplied by roughness, and blue by metallic |
| `normal_texture` | string | `""` | Path of a normal map. Green points up in the image, as in glTF and OpenGL |
| `emissive_texture` | string | `""` | Path of an image, multiplied by emissive |
| `normal_strength` | number, at least 0 | `1` | How deep the normal map looks |
| `tiling` | number, at least 0.001 | `1` | How many times the images repeat |
| `transparency` | `none`, `cutout`, `fade`, `glass` | `"none"` | cutout: hides parts below cutoff, for leaves and fences. fade: everything gets fainter with opacity. glass: like fade, but reflections stay |
| `opacity` | number, 0 to 1 | `1` | 0 is invisible, 1 is solid. Multiplied by the alpha of base_color_texture |
| `cutoff` | number, 0 to 1 | `0.5` | Cutout: parts with less opacity than this are gone |
| `refraction` | number, 1 to 3 | `1` | Glass: refractive index, which bends what is behind. 1 for none, 1.33 for water, 1.5 for glass. Rough glass then blurs too |
| `thickness` | number, at least 0 | `0.01` | Glass with refraction: how many meters of glass light goes through. At least the depth of the mesh if it is solid, and less if it is a sheet or hollow |
| `finish` | `plain`, `clear_coat`, `skin`, `cloth`, `brushed`, `leaf` | `"plain"` | clear_coat: a second, glossy layer, as on car paint. skin: light spreads below the surface, also in wax and marble. cloth: soft light on the edges, as on velvet. brushed: metal whose highlights are stretched across fine scratches, which run along U of the images. leaf: light shines through, as through leaves, grass, and paper |
| `finish_strength` | number, 0 to 1 | `1` | How much of the finish there is |
| `finish_roughness` | number, 0 to 1 | `0.05` | Clear coat: roughness of the upper layer. Cloth: how far the soft light reaches in from the edges; try 0.3 |
| `finish_tint` | number, 0 to 1 | `0` | Cloth: 0 for white light on the edges, 1 for the color of the cloth |
| `spread` | number, 0 to 0.1 | `0.01` | Skin: how many meters light spreads. About 0.01 for a face, more for wax |
| `double_sided` | bool | `false` | Shows the back of surfaces too, for thin things such as leaves |
| `layers` | \[string] | `[]` | Up to 4 other material files to blend, such as grass, gravel, and rock. Their own tiling applies, and the color of this material tints the result |
| `layer_weights` | string | `""` | Path of an image that covers the mesh once. Red shows the first layer, green the second, blue the third, and alpha the fourth |
| `waves` | number, 0 to 2 | `0` | Moves like water: 0.05 for a pond, 0.2 for a lake, 0.5 for the sea. The waves change how light falls on the surface, but not its shape |
| `wave_length` | number, at least 0.01 | `12` | Size of the largest waves in meters |
| `shader` | string | `""` | Path of a .glsl file of your own that changes the surface, or moves its vertices |
| `parameters` | {name: number} | `{}` | Numbers for the shader, by the names of its uniforms, for example {"speed": 2} |
| `reach` | number, at least 0 | `0` | How many meters the shader moves vertices at most. Without it, things can vanish at the edge of the picture |

### `extension`

Where the libraries of an extension are, stored in a .extension.json file. Paths start in the folder of this file

| Field | Type | Default | Meaning |
|---|---|---|---|
| `linux_x64` | string | `""` | Library for Linux, such as libface.so |
| `windows_x64` | string | `""` | Library for Windows, such as face.dll |
| `macos` | string | `""` | Library for macOS, such as libface.dylib |

### `terrain`

A landscape, stored in a .terrain.json file. Use it as the source of a mesh, and give the mesh a material. Its images cover the landscape once, with the top toward -Z

| Field | Type | Default | Meaning |
|---|---|---|---|
| `heights` | string | required | Path of a square gray .png. White is high. 16 bits per pixel avoid steps, and 65, 129, 257, 513, 1025, 2049, or 4097 pixels fit best |
| `size` | \[x, y, z], at least 0.001 | `[1000, 100, 1000]` | Size in meters. Y is the height of white above black, which is at 0. The middle is at 0 in X and Z |

### `rig_bone`

One entry of "bones" in a .rig.json file, by bone name

| Field | Type | Default | Meaning |
|---|---|---|---|
| `parent` | string | `""` | Bone that it hangs on. Empty for the first bone |
| `position` | \[x, y, z] | required | Its joint, around which it turns, in the space of the mesh |
| `tail` | \[x, y, z] | `[0, 0, 0]` | Its other end. Without it, the joint of its first child |
| `radius` | number, at least 0.001 | `0.1` | About half the thickness of the mesh there. Each vertex follows the bones that are nearest, counted in radii |

### `animation`

Movement of bones and blend shapes, stored in a .animation.json file. "poses" has, by time in seconds, the bones that reach a certain rotation at that time: {"0.2": {"arm": [0, 0, 90]}}. "blend_shapes" has weights by time in the same way: {"0.2": {"smile": 1}}. "events" has names by time, which are passed to on_animation_event

| Field | Type | Default | Meaning |
|---|---|---|---|
| `length` | number, at least 0.01 | `1` | Seconds |
| `loop` | bool | `true` | Whether it starts again at its end. Give the last pose the same values as the first |
| `smooth` | bool | `true` | Speeds up and slows down between poses. False moves at an even speed |

### `animation_bone`

One bone in a pose of an animation. An array of three numbers is short for only a rotation

| Field | Type | Default | Meaning |
|---|---|---|---|
| `rotation` | \[x, y, z] | `[0, 0, 0]` | Degrees around X, Y, and Z, compared to how the mesh was made |
| `position` | \[x, y, z] | `[0, 0, 0]` | Meters away from where the mesh was made |

## Scripts

Lua 5.5. A script is attached with the script component, and its global variables belong to that entity.

| Function that a script can have | Meaning |
|---|---|
| `start()` | Called once, before the first update |
| `update(dt)` | Called every tick, before physics. dt is in seconds |
| `on_collision(other, point, speed)` | Called when this entity's collider starts touching another. Speed is how hard they hit each other, in meters per second |
| `on_animation_event(name)` | Called when this entity's animation passes one of its events |
| `on_animation_end(animation)` | Called when this entity's animation reached its end, and does not repeat |
| `on_click(button)` | Called when this entity's button is clicked, or a button below it whose own script does not handle clicks |
| `on_change(element)` | Called when the player has changed a slider, toggle, or text_input. Found like on_click |
| `on_submit(element)` | Called when the player presses enter in a text_input |
| `on_select(element)` | Called when the mouse, keys, or a gamepad reach an element that can be clicked |

| Value | Meaning |
|---|---|
| `entity` | The entity this script belongs to |
| `entity.<component>.<field>` | Read or assign any component field, for example entity.transform.position. entity.<component> is nil if the entity does not have it |
| `entity.name, entity.parent, entity.alive, entity.world_position` | Only parent can be assigned |
| `time.tick, time.dt, time.seconds` | Current tick, tick length, and simulated time |
| `time.scale` | How fast the game runs, from the next tick on. 0.1 is slow motion, 0 stands still, and 2 is the most. Changes the dt that update gets, but not time.dt. Sounds go on as usual |
| `shared` | A table that all scripts can use to share data |

| Function to call | Meaning |
|---|---|
| `log(...)` | Print values |
| `vec3(x, y, z) -> vec3` | Create a vector. Has x, y, z, the operators + - * / ==, and the methods length(), normalized(), dot(v), and cross(v). Cannot be changed after creation |
| `world.find(name) -> entity or nil` | Find an entity by name |
| `world.spawn(name, {component = {fields}}) -> entity` | Create an entity. The name must be unused. With prefab = "file.prefab.json" among the components, it starts as a copy of that file, and the others only list what is different. parent can be an entity or its name |
| `world.load_scene(path)` | At the end of this tick, replace all entities by those of another scene. The shared table keeps its values |
| `world.cut()` | Cut to another view, as in films: call it in the tick in which you move the camera somewhere else or change a lot at once. Nothing glides over or shines through from before |
| `world.quit()` | End the game after this tick, and close its window |
| `input.mouse() -> x, y` | Mouse position in screen pixels from the top left corner |
| `input.mouse_ray() -> origin, direction` | The line from the camera through the mouse, for physics.raycast. Finds what the player points at. nil without a camera |
| `input.down(name) -> bool` | Whether a key, button, or action is held |
| `input.pressed(name) -> bool` | Whether it went down this tick |
| `input.released(name) -> bool` | Whether it went up this tick |
| `input.value(name) -> number` | Position of an axis or action from -1 to 1. Right and up are positive, and triggers go from 0 to 1. Keys are 0 or 1 |
| `input.typing() -> bool` | Whether the player is writing into a text_input, so letters should not move anything |
| `input.connected(number) -> bool` | Whether gamepad 1 to 4 is plugged in |
| `physics.raycast(origin, direction, max_distance, ignored_entity) -> {entity, point, normal, distance} or nil` | Find the nearest collider along a ray |
| `physics.overlap(center, radius) -> {entities}` | All entities whose collider touches a sphere |
| `water.height(position) -> number or nil` | Height of the water above or below a place, with its waves. Nil where there is no water |
| `water.normal(position) -> vec3 or nil` | Direction away from the surface of the water above or below a place |
| `audio.play(entity, fade_seconds)` | Play the entity's audio_source from the start, at once or fading in |
| `audio.play_once(clip, {volume, pitch, group, position})` | Play a sound file once, without an entity. With a position it comes from there, and min_distance, max_distance, and doppler can be set as in audio_source |
| `audio.stop(entity, fade_seconds)` | Stop at once, or fade out first |
| `audio.pause(entity)` | Hold the sound where it is |
| `audio.resume(entity)` | Continue a paused sound |
| `audio.fade(entity, volume, seconds)` | Move the volume of the audio_source to a new value over time |
| `audio.playing(entity or clip) -> bool` | Whether the entity's sound, or any sound with this file, is playing. False while paused |
| `audio.group_volume(group) -> number` | Volume of an audio group |
| `audio.set_group_volume(group, volume)` | Change the volume of all sounds in an audio group |
| `ros.active() -> bool` | Whether the game runs with --ros. Otherwise the other functions do nothing |
| `ros.publish(topic, type, {message})` | Send a message, for example ros.publish("speed", "std_msgs/msg/Float64", {data = 3}). Fields that are left out keep their default |
| `ros.subscribe(topic, type, function(message))` | Call a function with every message, until the scene changes |
| `ros.call(service, type, {request}, function(response))` | Ask another program for something. The function gets the answer in a later tick, or nil if nobody offers the service |
| `saved.get(name) -> value or nil` | Read what was saved under this name, also by an earlier run of the game |
| `saved.set(name, value)` | Keep a number, string, boolean, or table for the next time the game runs. nil removes it. Without a window, such as in tests, nothing is kept after the run |
| `entity:destroy()` | Remove the entity and its children |
| `entity:add(component, {fields})` | Add a component, or change the given fields if it exists |
| `entity:remove(component)` | Remove a component |
| `entity:velocity() -> vec3` | Speed of a moving body in meters per second |
| `entity:set_velocity(vec3)` | Set the speed of a moving body |
| `entity:push(vec3, point)` | Apply an impulse in newton-seconds to a dynamic body, at its center of mass or at a point in the world |
| `entity:spin(vec3)` | Apply a turning impulse around the world axes to a dynamic body |
| `entity:angular_velocity() -> vec3` | Turning speed of a moving body around the world axes, in radians per second |
| `entity:set_angular_velocity(vec3)` | Set the turning speed of a moving body |
| `entity:vehicle_state() -> {speed, rpm, gear, wheels = {{entity, ground, slip}}} or nil` | What a vehicle is doing. Speed is forward in meters per second, gear -1 is reverse, ground is what the wheel touches or nil, and slip is how fast the tire slides over it |
| `entity:joint_state() -> {position, speed} or nil` | Where a hinge or slide is, in degrees or meters from where it started, and how fast it moves |
| `entity:animate(animation)` | Play an animation from its beginning, even if it is already playing. Fades like setting animator.animation |
| `entity:emit(count)` | Make this many particles at once, also while its particles are not emitting |
| `entity:animation_time() -> number` | Seconds since its animation started or repeated |
| `entity:bone_position(name) -> vec3` | Where a bone of its mesh was in the world at the end of the last tick |
| `entity:forward() -> vec3` | The direction it faces in the world (its -Z) |
| `entity:right() -> vec3` | The direction to its right in the world |
| `entity:up() -> vec3` | Its up direction in the world |
| `entity:to_world(vec3) -> vec3` | Turn a position relative to it into one in the world |
| `entity:to_local(vec3) -> vec3` | Turn a position in the world into one relative to it |
| `entity:look_at(point, up)` | Turn it to face a point in the world. Up is optional |
| `entity:child(name) -> entity` | An entity that came with this one from its prefab. The same as world.find(entity.name .. "/" .. name), but raises an error if there is none |
| `entity:call(function_name, ...) -> results` | Call a function defined in another entity's script |

Libraries: math, string, table, and utf8 from standard Lua. math.random is seeded.

## Tests

`kiln test` runs every function named test_* in files ending in .test.lua. Each one gets a freshly loaded main scene and can use everything scripts can, plus these functions.

| Function | Meaning |
|---|---|
| `step(n)` | Advance the game by n ticks (default 1) |
| `press(key)` | Hold a key down |
| `release(key)` | Let go of a key |
| `set_axis(name, value)` | Move a stick or trigger, for example pad1_left_x |
| `tap(key, n)` | Press and release a key n times (default 1), taking 2 ticks each |
| `click(name)` | Click the visible UI button of this entity, and advance one tick. Selects a slider, and starts typing in a text_input |
| `type_text(text)` | Type into the text_input that was clicked, in one tick |
| `move_mouse(x, y)` | Move the mouse to this pixel |
| `expect(condition, message)` | Fail the test if the condition is false or nil |

## Keys and axes

Keys: `left`, `right`, `up`, `down`, `space`, `enter`, `escape`, `tab`, `backspace`, `shift`, `ctrl`, `alt`, `insert`, `delete`, `home`, `end`, `page_up`, `page_down`, `comma`, `period`, `slash`, `semicolon`, `apostrophe`, `left_bracket`, `right_bracket`, `minus`, `equal`, `backquote`, `backslash`, `numpad_enter`, `numpad_add`, `numpad_subtract`, `mouse_left`, `mouse_right`, `mouse_middle`, `a`, `b`, `c`, `d`, `e`, `f`, `g`, `h`, `i`, `j`, `k`, `l`, `m`, `n`, `o`, `p`, `q`, `r`, `s`, `t`, `u`, `v`, `w`, `x`, `y`, `z`, `0`, `1`, `2`, `3`, `4`, `5`, `6`, `7`, `8`, `9`, `numpad_0`, `numpad_1`, `numpad_2`, `numpad_3`, `numpad_4`, `numpad_5`, `numpad_6`, `numpad_7`, `numpad_8`, `numpad_9`, `f1`, `f2`, `f3`, `f4`, `f5`, `f6`, `f7`, `f8`, `f9`, `f10`, `f11`, `f12`.

Gamepads 1 to 4: `pad1_a`, `pad1_b`, `pad1_x`, `pad1_y`, `pad1_left_shoulder`, `pad1_right_shoulder`, `pad1_back`, `pad1_start`, `pad1_guide`, `pad1_left_stick`, `pad1_right_stick`, `pad1_up`, `pad1_right`, `pad1_down`, `pad1_left`, `pad1_left_x`, `pad1_left_y`, `pad1_right_x`, `pad1_right_y`, `pad1_left_trigger`, `pad1_right_trigger`.

The mouse wheel is the axis `wheel`.
