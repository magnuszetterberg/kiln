# Build the abandoned house for a first-person horror game

I'm making a small first-person horror game in Kiln, and I need its only location: an abandoned two-storey house that the player explores room by room with a flashlight. Please build the whole house (geometry, textures and PBR materials) as a Kiln project I can walk through. Gameplay, monsters and sound come later and are not part of this task.

The player spends almost all their time indoors, at eye height, an arm's length from the walls, seeing only what a narrow beam of light falls on. That sets the priorities. Interiors matter more than the exterior. Surfaces have to hold up at close range. Everything must be at real human scale and physically walkable. And the decay should tell what happened to the house instead of being sprinkled evenly: for example, the roof failed over one corner, and the water ran down through the attic, a bedroom and the kitchen below it, so that corner is ruined on every floor while other rooms are merely dusty and faded.

## Where things are

* Work in the Kiln repo. Read `docs/building-games.md` first, look names up in `docs/reference.md` instead of guessing, and follow the `build-kiln-game` skill in `.claude/skills`. A built `kiln` is at `build/local/kiln`; check that it is the newest one under `build/`
* Make the project with `kiln new games/house`
* Meshes are made with Sculta 0.5.1, never with Blender or by hand. `sculta spec` prints the language, and `sculta spec --topic uv` (also `scene`, `patterns`, `curves`, `deform`, `limits`) prints the rest. Read them before writing any script, because the language differs between versions. If `sculta` is not on the PATH, get the 0.5.1 release from https://github.com/wrong-nebula/sculta and keep it outside the repo: it is GPL, so it must not be vendored
* Use Python with numpy, without Pillow. The other games write images through `magick`: see `games/brawler/tools/make_images.py`, which also has a noise function that repeats at the edges. `games/brawler/tools/make_city.py` and `games/divide/tools/make_meshes.py` show how a Python tool writes Sculta scripts and builds them

## The house

A timber family house from the early 1900s, empty for about forty years. Choose the footprint and floor plan yourself, and keep it believable: ceilings around 2.6 m, door openings about 0.85 by 2.05 m, outer walls about 0.2 m thick and inner walls about 0.1 m, stairs a person could really climb. Walls, floors and ceilings need real thickness everywhere, since the player sees both sides of nearly everything.

**Outside.** Clapboard siding with peeling paint on a stone foundation. A pitched shingle roof with some shingles gone, and a brick chimney. A covered front porch with a plank deck, posts, steps, and a railing that has lost some balusters. A paved patio at the back, off the kitchen, with cracked slabs. Windows with glazing bars, some panes broken, a few boarded up from the inside.

**Ground floor.** An entrance hall with the main staircase. A living room with a brick fireplace. A dining room. A kitchen with counters, a sink, an old stove, a pantry cupboard, and the back door to the patio. A small toilet under the stairs.

**Upper floor.** A landing. A main bedroom, a child's bedroom, and a small third bedroom. A bathroom with a clawfoot tub, a sink and a toilet.

**Attic.** Reached by a steep, narrow stair from the landing. Unfinished: exposed rafters, collar ties, purlins, tie beams and the ridge, the underside of the roof boards, bare floorboards with a few missing so the joists show, the chimney passing through, and one small gable window. Structure should show elsewhere too: ceiling joists where plaster has come down, and the framing of the porch roof.

**Decay.** Wallpaper with a different pattern in each room, torn and peeling, with plaster behind it and bare lath in the worst places. Water stains under windows and on ceilings. Cracked ceiling plaster, and one ceiling partly fallen with the rubble still on the floor below. Warped floorboards. A broken stair baluster. Doors hanging crooked. Pale rectangles on the wallpaper where pictures hung. Mould in the bathroom, grease and soot in the kitchen, rust on the tub and the stove.

**Furniture.** Sparse and simple: bed frames, a wardrobe, a table and chairs, the kitchen and bathroom fittings. It matters less than the rooms themselves.

## Things I checked that will save you time

**Kiln gives a mesh entity one material file.** A `.glb` keeps the plain colours set with `mat` in Sculta, but images come only from the entity's `.material.json`. So a part that is wallpaper on one side and siding on the other cannot be textured. Build the house the way a real one is built: a frame, a lining for each room, cladding outside, each exported as its own `.glb` with its own material.

**Sculta's UVs cannot carry a repeating image.** I tested `unwrap()` on a wall. It packs the faces of a part into one 0 to 1 atlas with no overlaps (about three quarters of it used). The scale depends on the size of the part, and some faces come out turned by 90 degrees. Kiln's `tiling` only multiplies those UVs, so a repeating wallpaper image would have a different scale on every wall and lie sideways on some. Use the atlas for what it is good at instead: bake a set of images for each part. Read the exported `.glb` (positions, normals, tangents, UVs), find the point in the house behind each pixel, and paint it from functions written in metres. Patterns then come out upright and at one scale everywhere, and damage can sit exactly where it belongs: the tear next to the door frame, the stain under the window, the dirt in the corner. If you find a simpler way that looks as good in captures, use it, but check it on a whole room first.

**Coordinates.** Z is up in Sculta, Y is up in the `.glb` and in Kiln: Sculta's `(x, y, z)` becomes `(x, z, -y)`.

**Limits.** `--strict` wants every part watertight. A script holds 4096 statements and a part 200 000 faces. Do not write one huge script. Keep the floor plan as one table of numbers in a Python tool that writes a Sculta script per piece, so that walls, floors, door openings and the stair hole always agree. Use `inst` for repeated things such as balusters, rafters and shingles.

**Things that move or change are their own meshes.** Doors with the pivot on the hinge line, window glass, light fittings, furniture, loose boards. The game will swing, flicker, move or remove them later. Give entities plain names such as `door_kitchen`. The fixed house gets `"collider": {"shape": "mesh"}`.

## Textures and materials

Every textured part needs a base colour image, a normal map and a metallic-roughness image, and they must agree with each other. The reliable way is to describe each surface once, as a height and a kind of material at every point, and derive all three images from that. The gap between two floorboards is then dark, recessed and rough in the same place, and the edge of torn wallpaper is a small step in the normal map exactly where the colour changes from paper to plaster.

* Kiln's conventions: green points up in normal maps, and the metallic-roughness image has roughness in green and metallic in blue. Set `base_color` to `[1, 1, 1]` and `roughness` to 1 in the material so that the images show unchanged
* Do not paint light or shadow into the base colour. The only light is a flashlight that moves, and painted shadows would stay where they are. Dirt that collects in corners is fine, because it is dirt
* Vary roughness on purpose. Under a flashlight it does more than colour: damp plaster, greasy tiles, dusty wood and the glazed enamel of the tub should each catch the beam differently
* Aim for about 300 pixels per metre on what the player gets close to, and less on the roof and the outside. A 4096 atlas holds about 140 m² at that density, which is roughly one room. Check memory and frame time with `kiln benchmark` before settling on sizes
* Torn wallpaper works best as both image and shape. The image holds the tear and what is behind it. A few curled strips of thin geometry hanging off the worst tears give it an outline against the light. A `cutout` material gives those strips ragged edges
* Kiln also has a `decal` component. It suits marks the game may want to add or remove later, such as handprints

## How to work

Start with the plan of the whole house in flat colours, and walk through it before adding any detail. Then finish one room completely, with shapes, baked images and materials, and look at it in Kiln. The kitchen is a good choice, since it has the most kinds of surface. That proves the whole pipeline while a mistake is still cheap. Only then do the other rooms.

Sculta's own renders (`--render`, `--critique --profile visual`) show shape but not images, so judge the result in Kiln. Capture every room from eye height, 1.6 m, twice: once under plain bright light, to check the images, and once in the dark with a flashlight on the camera and a little moonlight through the windows, to check the mood. Look at every capture before going on.

A house that looks right from outside is often broken inside. Look for these:

* A gap where the sky or the next room shows through, at corners and where walls meet ceilings
* Surfaces that flicker because two of them lie in the same plane
* An upper floor that does not match the ceiling below it, or a stair with no hole above it
* A door opening or a stair that the player cannot get through
* Wallpaper that is sideways, stretched, or has a seam in the middle of a wall
* Bumps that look like dents, which means the green of the normal map is flipped
* Everything equally dirty, which reads as a filter and not as a history

Write a test in which a bot walks from the porch through every door, up both stairs into the attic, and out to the patio, so that walking the house is proven and stays proven.

## What to hand back

The project in `games/house`: the tools that make the meshes and the images, every Sculta script next to its `.glb`, the images, the materials, a scene with the whole house and a player who can walk and has a flashlight, the walking test, and a README with the floor plan and the commands that rebuild everything from the tools.

End with a short report: what is there, the captures of each room, the triangle count and frame time, and anything that is weaker than the rest or that you could not check. I would rather hear that a room is unfinished than find it out by walking in.
