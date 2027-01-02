# Progress

One entry and one commit for each milestone, with pictures from the same seconds of the film where possible, so that they can be compared.

## 1. The tempo, 2027-01-01

![Twenty small pictures, from a dark forest to the moon base](progress/1_tempo.jpg)

The whole way from the stream to the moon base in simple shapes, without a cut: 7 minutes and 48 seconds.

* One world in real size: the road is 1.9 km long, the space station is 400 km up, and the moon is 384,400 km away
* The house has the floor plan of `games/house`, so the real one fits in later
* No sound, no flowing water, and no detailed meshes yet. The car, the ship, and the camera follow a path instead of physics

## 2. The woods, 2027-01-01

![Twelve pictures of a walk through a forest at night with a flashlight, from a campfire along a stream to a road with a car](progress/2_woods.jpg)

The first minute is real: the stream of `games/forest` with its flowing water, at night.

* The way goes past the spring, two falls, and a campfire, over the bridge, around the pond, and along a path to the road
* A flashlight that follows the eyes a little late, with a beam in the mist. The sounds of the stream, the fire, and the night
* The house of the forest is gone, so that there is only one house in the film
* Everything small is only there until the car has left. It comes from `zones/woods.prefab.json`
* 18 ms for a frame at 1920x1080 on an RTX 4070 Laptop during the first 5 seconds. The forest itself takes 15 on the same day
* Still simple shapes: the car, the road, and the trees farther away

## 3. The drive, 2027-01-01

![Twelve pictures: a red station wagon at night, its cabin, a drive with headlights into a red sunrise and on through a sunny forest, and the forest from above](progress/3_drive.jpg)

Real from the moment the flashlight finds the car until it stops at the lake. The flight back over the forest got the same trees.

* A car made for this film, with a cabin, because the camera sits in it for more than a minute. The speedometer and the rev counter show what the car does, the wheels and the steering wheel turn with the road, and the body leans in bends
* The sun rises in front of the car, through mist that goes away in the morning
* An asphalt road of 1.9 km, and 86,676 trees from TreeGen Studio, with pictures of trees in the distance
* An engine with five gears, wind, and the sound of the tires
* 13 to 21 ms for a frame at 1920x1080 on an RTX 4070 Laptop. The sun moves, so all shadows are drawn again in every frame. That took up to 76 ms at first. Trees farther away than 90 m cast none now, and 40 m while it is night
* Not real yet: the mirrors. The sky in them is a reflection, but the road and the trees are painted

### Trees from TreeGen everywhere, and switches that nobody sees

![Twelve pictures of the walk at night, now between large birches and spruces](progress/3b_treegen_woods.jpg)

* The woods at the start have trees from TreeGen Studio too: 146 large ones instead of 371 small ones, with a level of up to 350,000 triangles for those beside the path
* The billboards are made again, with the same light on the leaves as the meshes. Without this, those of spruces would have been 50% too bright. Now all levels are between 97% and 103% as bright as the one before
* Trees become billboards at 85 m, and shadows reach 110 m, so a tree does not lose its shadow before it changes
* `tools/switches.py` measures what is left. The camera stands still, and only the distances of the switches move:

| Average of 8 by 8 pixels | Largest change in a frame, of 255 | Worst frame: blocks that change by more than 2 | The same while no tree changes |
|---|---|---|---|
| Night, on the road | 3 | 0.01% | 3, 0.01% |
| Sunrise, on the road | 5 | 0.06% | 3, 0.04% |
| Day, on the road | 9 | 0.16% | 7, 0.11% |
| Day, above the trees | 9 | 0.46% | 7, 0.39% |

* 12 to 22 ms for a frame, and 26 ms during the first seconds, where the most trees are close
* Not perfect yet: seen from above, birches change a little in brightness, because the levels are compared from the side

## 4. Seven fixes after watching the drive, 2027-01-01

![Twelve pictures: a campfire and a pond at night, a drive from starlight into an orange sunrise and a green forest, and a cloud from the inside of a ship](progress/4_fixes.jpg)

* **The camera** pans. The way that the head turns is planned for the whole film, at most 47 degrees in a second where it was 634. A test checks it
* **Rings** spread over the pond where the stream runs into it. This is new in Kiln, and every `fluid` that reaches a `water` has them
* **The fog** in front of the headlights no longer flickers
* **Clouds** get their sunlight little by little when the sun rises, and are thick from the inside
* **Shadows of trees** reach 450 m, where it was 110 m. By day, each tree casts the shadow of a picture of it that turns to the sun
* **Trees keep their color** when the car comes closer. Billboards were only half as bright as real trees with the sun in front of the car, because they were matched for the average of three places of the sun. Now there is a curve for where the sun is, and both are within about 5% at 12 places of it. Trees have no shadow of their own on their leaves by day, because it looked different at each distance. A formula darkens the side away from the sun in place of it
* 21.6 ms for a frame in the woods, and 16.2 ms in the drive at 1:32, at 1920x1080 on an RTX 4070 Laptop. On the same day, the version before had 24.0 and 19.1. The pictures that cast shadows took 25 ms more in the woods at first: a shader moves them, so Kiln drew all shadows again in every frame. Now they are only there after sunrise

## 5. The lake, 2027-01-01

![Twelve pictures: the jetty, the jump, perch and roach between sunken trees and plants, a pike, and the surface from below on the way out](progress/5_lake.jpg)

Real from the moment the car stops until the other shore.

* A jetty, a boat, reeds, and water lilies. Steps sound on the boards, and bubbles come up after the jump
* About 1,050 fish of three kinds: perch, roach, and one pike that crosses the way of the swimmer. A shader moves and paints them, with bars, scales, and a mouth
* 11 dead trees from TreeGen Studio, without leaves and with algae on top. Some of them still stand and reach out of the water
* Murky water. One sees through about 20 m of it, and red is lost first. It was clearer at first, and the fish stuck out of it like plastic toys
* 12 to 16 ms for a frame at 1920x1080 on an RTX 4070 Laptop. When the lake is loaded during the drive, one frame takes 33 ms

## 6. The house, 2027-01-01

![Twelve pictures: an old house behind a broken fence, dark rooms in the light of a torch, a figure at the end of a corridor, a hole in the roof, and a ship behind a window](progress/6_house.jpg)

Real from the lake to the back door.

* The abandoned house of `games/house`, with an old fence and two dead trees in front. It is dark inside while it is day outside
* The front door falls shut behind the camera, and the torch flickers. A music box plays upstairs and gets slower. A chair moves by itself, and somebody walks on the floor above
* At the end of the upper corridor stands a woman, until the torch fails. Later she looks out of a window at the back
* The ship is hidden until one sees it through a window upstairs. The back door opens by itself
* 76 MB more, mostly images. They are at most 2048 pixels wide, and smaller for rooms that nobody enters
* About 11 ms for a frame at 1920x1080 on an RTX 4070 Laptop. The rooms are loaded in six parts during the swim, because all at once stopped the picture for 84 ms. Now the slowest frame takes 35 ms

### No more sun through the walls

![Four pictures, before on the left and after on the right: a lake where the spruce now has a shadow on the grass, and a room that was bright and is now only lit by a torch and a window](progress/6b_sun.jpg)

* The cause was the base on the moon. The engine made one depth range for all shadows of the sun, from here to there, so that a roof and the floor below it had the same depth. Fixed in the engine
* The same fault took nearly all shadows from the ground outside, during the whole film by day. Now trees, the house, and the ship have them
* The front door and the back door hang straight when they are shut. Before, daylight came in along their edges
* As fast as before: 10 to 13 ms for a frame at 1920x1080 on an RTX 4070 Laptop

### Dark corners

![Four pictures, four times as bright as in the film, before on the left and after on the right: a kitchen and a hall, whose corners and edges shone and are now dark](progress/6c_corners.jpg)

* The corners of all rooms shone, because some light probes stood in the open air behind the walls. Now those of the rooms are all inside, and the walls outside have probes of their own. So no corner of the front is black either
* The mist inside is a third of what it was. It took its light from the sky, also in closed rooms, which looked like grey haze
* The wide part of the torch has shadows in the house. Before, it went through walls
* About 11 ms for a frame at 1920x1080 on an RTX 4070 Laptop, as before

## 7. The ship, and the flight back over the forest, 2027-01-01

![Twelve pictures: a small white ship on a meadow, its cabin with seats and lockers, the view from the pilot's seat with living screens, the lake and the road from above, mountains on the horizon, and a cloud ahead](progress/7_ship.jpg)

Real from the back door of the house until the ship is above the clouds.

* A ship with a cabin that one walks through: a ramp, seats with belts, lockers, a hatch, and a desk with keys and switches. All of it is made with Sculta
* Six screens that follow the flight: horizon, speed, height, a map, engines, doors, and the way to the moon. One shader draws them
* Dust when it takes off, and light in the engines
* Forest, lakes, and mountains with snow as far as one can see. Before, there was a flat green plain behind the last tree. The mountains are in the west, so that they do not hide the sunrise
* 10 to 14 ms for a frame at 1920x1080 on an RTX 4070 Laptop
* Still without sounds

## 8. Space, the station, and the way to the moon, 2027-01-01

![Twelve pictures: the Earth bends below the ship, Norway with snow, the space station from far away and close up, the moon as it gets larger, and craters](progress/8_space.jpg)

Real from the clouds until just before the base on the moon.

* The Earth below is the real one: satellite pictures of Dalarna in Sweden, and of Norway and the Atlantic when the ship is higher. The air gets thinner for the camera on the way up, or a blue veil would hide the land
* The space station is the model of NASA. 43 MB became 16 MB with smaller images
* The moon has NASA's map, and craters of many sizes down to 2 m. They are there from far away, so that nothing appears suddenly
* The sky of the Earth ends between the Earth and the moon. Stars, sunlight, and the instruments go over softly there, so that it stays one shot
* 7 to 9 ms for a frame at 1920x1080 on an RTX 4070 Laptop
* Still without sounds

## 9. The base on the moon, 2027-01-01

![Twelve pictures: a base in the distance between craters, its hangar behind a blue force field, the number Kiln 01 on a lit wall, the way out of the ship, a passage with orange handrails, a warm room with plants and a wide window, and the Earth](progress/9_base.jpg)

Real to the last second. Now no place is made of simple shapes any more.

* A hangar with a crane, a gallery, pipes, and things that people left there. A force field keeps the air in, and flashes when the ship flies through
* A passage with ribs and handrails, and a room with couches, plants, and a game of chess that nobody finished
* The film ends at the window, with the Earth. Europe and Africa are in front, because that is where it began
* Three long lamps light the hangar. Six short ones looked the same, and cost nearly 3 ms more
* The screens of the ship no longer mirror lamps, which hid their pictures in the hangar
* 7 to 14.5 ms for a frame at 1920x1080 on an RTX 4070 Laptop. Single frames took up to 19 ms while the ship landed
* Still without sounds

## 10. Sounds from the garden to the end, 2027-01-01

* The meadow has wind, birds, and steps in the grass. The ramp and the ship sound like metal, and the base like a large hall
* The ship: switches and fans, the jets that lift it, the engines, and the air outside, which gets quieter with every kilometer until there is none
* A radio with the two tones of the flights to the moon, a hum in the force field, and the legs as they take the weight
* Quiet music in space. It stops for the landing, and comes back at the window
* All of it is made from numbers by `tools/make_ship_sounds.py`
* Loudness was only measured: nothing is cut off, and the engines are the loudest part of the film. Nobody has listened to it yet

## 11. Woods with depth, and a ship that does not flicker, 2027-01-01

![Three places of the film, before on the left and after on the right: two on the road, where pale, even trees became dark ones with sunny tops, and the meadow with the ship, where grass grows now](progress/11_woods.jpg)

* The trees were flat, because nothing in them was in the shade of their own branches. Shadow maps would change with every level of a tree, so now a formula follows the sunlight through the shape of the crown. It is the same for leaves, bark, and the pictures of trees far away
* Dark leaves mirrored the sky at full strength, which looked grey. Shaders can change that now, with `surface.shine`
* Needles lie below the trees, with moss and ferns around them, and grass grows where it is open
* About 1 ms more for a frame by day: 13 to 16 ms at 1920x1080 on an RTX 4070 Laptop
* The ship flickered around its windows and its door, because the seals were in exactly the same place as the walls behind them

## 12. Two telescopes, 2027-01-01

![Nine pictures: a red cabin with a telescope in front of it, the moon over its roof, the moon in the lens, two dances in front of the base while somebody films them, the moment when they notice, the telescope at the window of the base, the Earth in the lens, and the cabin from above](progress/12_telescope.jpg)

* The film starts at a cabin by the spring. Somebody looks through a telescope, finds the moon, and goes closer until the base is there. Its air shimmers, the more the closer one looks, and the glass has colored edges and a dark one
* Outside of the base, one of three does the robot, and then twerks. The first one films it. Then they notice who is looking, and the one at the telescope has only one word for it
* At the end, it goes the other way: from the window of the base to the Earth, over towns at night, and down to the cabin and the stream. From the globe to the moss, it is one way without a cut
* The eye really goes there. It starts hundreds of thousands of kilometers away and gets closer by the same share in every moment, which looks the same as a stronger lens. The place only changes while the eyepiece is black
* The film is still just below 8 minutes, because most chapters are a bit shorter now
* At 1920x1080 on an RTX 4070 Laptop: 15 to 19 ms at the cabin, 8 to 11 ms at the moon and the Earth, and 21 ms for the last look at the woods. The walk along the stream is as before, 15 to 27 ms. Trees at night are what costs the most
* Three new sounds: the knob of the telescope, the way through the lens, and a greeting. Nobody has listened to them yet

## 13. Into the telescope without a cut, and dances worth filming, 2027-01-01

![Nine pictures: the moon in the eyepiece while the night is still around it, the eyepiece fills the view, the moon in the telescope, three poses of a robot dance, a twerk that is filmed from a crouch, all three look back, and the gray glass as the eye leaves](progress/13_telescope.jpg)

* The view no longer goes black on the way into a telescope. The eyepiece has a glass now, and the moon is already in it while the night is around it. It grows until it is as large as the view through the telescope, and there the real one takes over, at the same place, size, light, and blur. On the way out, everything melts to gray, and the eye moves back from that. The telescope at the end does the same with the Earth
* New bodies: hips and chest are two parts, and there are hands and feet. A pose only says where hips, chest, hands, and feet are, and knees and elbows follow, so that feet stay on the ground
* The robot snaps from one right angle to the next, first the head, then the chest, then the arms, and stands still in between. The twerk moves the hips by 17 cm, and the shoulders stay where they are. The one with the camera goes down into a crouch for it, and the third claps until it sees us
* The stream is much quieter: the loudest part of the walk was 8 dB louder than the rest of it
* As fast as before: 7 to 13 ms at 1920x1080 on the way in and through the telescope. One picture takes 35 ms when the woods come back, as before

## 14. They come to visit, 2027-01-01

![Four pictures: a lamp stand and a camera on a tripod outside of the window of the base, and three views from far above of the cabin at night, where three of them walk up along the stream with lamps](progress/14_visitors.jpg)

* When one arrives at the base, the three are gone, but their lamp and their camera still stand outside of the window. The last look through the telescope shows why: they walk up along the stream to the cabin, two of them with a lamp
* The base no longer flickers: the frame of the doorway and the walls around it were in the same place, and so were parts of the walkway in the hangar and some corners outside. A script compared all 50000 triangles of the base, and those of the ship, and found no other ones that one can see. The rail at the window was thinner than a pixel in front of the bright ground, and is now below the window
* Two fallen trunks lay across the path in the woods, and the film went through one of them. They lie beside it now
* The last look takes 22 ms at 1920x1080, as before

## 15. A base for older graphics cards, 2027-01-01

![Six pictures, before above and after below: the door of the ship, the doorway to the passage, and the passage with the window at its end. They look nearly the same](progress/15_base.jpg)

* On a GTX 1080, the landing and the base were very slow. They look simple, but the time does not go into shapes. It goes into light, for each pixel: lamps with soft shadows, light that bounces between the walls, and glass
* The ship has no glass in its windows any more. Nobody could see it, but every lamp was worked out a second time for it
* One large lamp lights the hangar in place of three, and the lamps in the passage and the room reach less far. The floor at the end of the passage is a little darker
* Light probes measure the light that bounces. The screens of the parked ship changed in every frame, and that kept all 2570 probes at work. The screens stand still now, and Kiln only wakes the probes that can see a change (ticket #63). The ball of the moon below the base was half of what they drew, and is hidden near the ground
* Measured on a slow chip, the Iris Xe in a laptop, at 1920x1080: 53 to 55 ms in place of 107 to 121 at the end of the landing, and 46 to 52 ms in place of 51 to 63 on the walk to the room. The GTX 1080 itself has not been measured yet
* By day, the pictures of trees that cast the shadows only follow the sun. Kiln draws the shadows again only when that moves (ticket #58): 2.0 ms in place of 6.2 on the walk to the ship, on the same slow chip. Clouds have no stripes on the climb into space any more (ticket #52)

## 16. Real plants and a low sun, 2027-01-02

![Six pictures, before above and after below: the drive, the lake, and the meadow with the ship. Before, the light is flat and the trees are bright green. After, a low sun stands over the road and the water, and the meadow has tufts and herbs](progress/16_daylight.jpg)

The film works, but it did not look real. From here on, each section makes one part of it look more like a photo, and starts with what is on the screen for the longest time.

* **The light:** it was 11 o'clock for the whole day, with the flat light of noon. Now it is a quarter past six at the lake, and the sun stands over the road and glitters on the water. It climbs to half past eight while the camera is under water, where nobody sees shadows move, so that it reaches the meadow with the ship
* **The trees:** their leaves gave back twice as much light as real ones, in a green that is too strong. Now they are as leaves are measured, and no two trees have the same green. `tools/match_trees.py` and `tools/switches.py` ran again, and nobody sees a switch: 11 of 255 at most
* **The ground:** tufts of grass with seeds, dandelions, sorrel, ferns, dry branches, and rocks with moss are scans of real ones, from [Poly Haven](https://polyhaven.com). `tools/scans.py` makes single plants and tufts of them. Blades of grass from the GPU stand between them
* **Time:** on an Iris Xe at 1920x1080, the lake, the garden, and the flight take 2 to 6% longer. The drive takes 77 ms in place of 67, because a low sun makes long shadows

## 17. A car that somebody has used for forty years, 2027-01-02

![Six pictures, before above and after below: the open door at night, the instruments by headlight, and the drive by day. Before, everything is a smooth shape in one color. After, there are grained plastic, stitched leather, woven seats, numbers on the instruments, and a map on the dashboard](progress/17_car.jpg)

The film spends 86 seconds in and at the car, and all of it was smooth shapes in one color.

* **Surfaces:** Sculta gives a mesh materials, but no places for photos. `tools/surfaces.py` makes one mesh for each material, and lays photos on it in meters. So the plastic has a grain, the wheel and the seats leather, and the middle of the seats wool. `shaders/worn.glsl` adds dust where it can lie, and places that hands have made smooth
* **Shapes:** new dashboard with a stitched edge, vents with slats and fins, switches, a radio for cassettes, heater dials, a glove box, seats with rolls and bolsters, belts, a key with a ring, a cup, a map, and a little tree below the mirror. The wheels have tires with lugs and letters, and rims with holes
* **Instruments:** numbers, an odometer, rings, and needles that cast a shadow
* **Mirrors:** the glass is flat in its housing, and the shader turns what it shows to the eyes of the driver: the road, the edge of the forest, and in the inner one the rear window and the seats. All of it moves as the car does. Before, the side mirror was a gray plate
* **Paint:** gaps between the doors, dirt behind the wheels, dust, and rubber around the windows
* **Time:** on an Iris Xe at 1920x1080, 77 ms at the open door in place of 73, and as before in the drive

## 18. A cabin that one can look into, 2027-01-02

![Eight pictures, before above and after below: the cabin, the telescope, the path by the stream, and the pond. Before, the cabin is a box with glowing squares, and moss and ferns are neon green. After, it has boards, curtains, a lamp on a table, stones, and firewood, and the ground is that of a forest at night](progress/18_cabin.jpg)

* **Cabin:** `meshes/hut.sculta` and `meshes/hut_stones.sculta`. Upright boards with narrow ones over the gaps, a door with iron bands, corrugated iron, a gutter, a chimney of single bricks, a foundation of single stones, steps, and 255 pieces of firewood
* **Windows:** behind them is a room with curtains, a table with a lamp, books, and a candle. `shaders/hut_room.glsl` works out the light of these lamps itself. Real ones would shine through the walls, and cost more
* **Boards:** `boards()` in `tools/surfaces.py` turns the photo along each board, and gives each its own part of it and its own number. So no two boards look the same, and paint comes off along the grain
* **Ground:** moss in the colors of real moss. Ferns, stones, stumps, dead trunks, branches, and shoots of moss are scans. 18 layers of moss are gone, because the scanned stones have their own
* **Telescope:** leather with a grain and a seam, old brass with scratches and fingerprints, rings with a grip
* **Torch:** weaker when it points at the ground before one's feet, where it was only white
* **Time:** on an Iris Xe at 1920x1080, 5 % more at the cabin, and as before at the stream

## 19. A ship that has flown, and a moon of dust, 2027-01-02

![Eight pictures, before above and after below: the ship in the meadow, the landing, the passage, and the room with the window. Before, everything is smooth and in one color. After, the ship has seams, signs, and dirt, the walls have plates and pads, and sunlight falls across the room from a field of stones](progress/19_moon.jpg)

* **Ship:** `shaders/ship_hull.glsl` draws plates with gaps and rivets, the name, a stripe that has lost paint, warnings, runs of dirt, and dark tiles below. All signs are on one sheet, `textures/ship_marks.png`. The hull is rounder, and has latches, covers, vents, grab rails, and a probe
* **Inside the ship:** quilted pads, lockers, signs, and seats of leather with belts
* **Base:** plates with hatches, pads between the frames, a floor with a grate, and steel, rubber, wood, and wool from photos. `shaders/painted.glsl` is for everything painted: chips at edges that hands and boots reach, and dust on top
* **Moon:** dust, tracks of wheels, and footprints are scans, and so are its rocks. The sun is low, so each stone has a long shadow, and light falls into the room. The Earth in the window has the same day as in the telescope
* **Time:** on an Iris Xe at 1920x1080, 3 to 5 % more at the ship, in the landing, and in the base. The graphics card needs 400 MB more

## 20. Aliens with skin, 2027-01-02

![Four pictures of the dance on the moon, two before and two after. Before, the aliens are smooth like plastic dolls. After, they have ribs, knees, fingers, toes, and spotted skin, and their feet have left tracks](progress/20_aliens.jpg)

* **Bodies:** the same parts and sizes, so they dance as before. Each part is now one skin, where muscles, ribs, collarbones, a spine, knees, and knuckles melt together (`smooth_add` in Sculta). The eyes lie in sockets
* **Skin:** `shaders/alien_skin.glsl` has spots as on a toad, veins, pores, and folds, and light spreads below it. No two of them have the same spots
* **Gear:** the camera, its tripod, and the mast with the lamp have joints, clamps, rubber feet, a cable, and a box for power
* **Ground:** tracks of their feet, and pebbles
* **Telescope:** the glass of the eyepiece is round. Since the new telescope, one saw the black corners of its picture when the eye left
* **Time:** on an Iris Xe at 1920x1080, 34 ms in place of 31

## 21. The Earth from above, 2027-01-02

![Eight pictures, before above and after below: the plain from the ship, and three moments of the zoom onto the Earth. Before, the plain is smooth and green, and the maps are squares with hard edges. After, there are fields and lakes, and cities with streets that no edge cuts off](progress/21_earth.jpg)

* **The zoom to the Earth at the end:** it went through four maps, and each was a square with its own light. Now all have the same night. Cities have streets and grow along their roads, and villages and single farms follow as the eye comes closer
* **The edge of the real forest:** it is three kilometers wide. Painted woods, `woods_from_above`, lie over its edge, and over all of it from far away. They dissolve into the real trees in fine grains
* **The land behind the forest:** woods with clearings, fields in rows, roads, and lakes, up to the mountains. Before, one saw a satellite picture there, far too close. What a pixel covers is now measured in both directions, because land that one sees from the side is stretched
* **The real ground:** `shaders/land.glsl` changes its color from place to place, so its photos no longer repeat when one sees them from the air
* **Faster:** two black plates stand beside the round picture of the telescope, where one sees nothing anyway. Leaves behind them cost nothing: on an Iris Xe at 1920x1080, the last look takes 97 ms in place of 130. The flight takes 60 in place of 54

## 22. The lake, 2027-01-02

![Eight pictures, before above and after below: under water. Before, the bottom is bare, and the water dark and the same everywhere. After, beams of sunlight come down through green water onto mossy stones, branches, and water plants, and the pike swims by](progress/22_lake.jpg)

* **Light:** beams of sunlight come down from the waves (`shaders/lake_rays.glsl`), and move with them. They are two balls around the camera that only add light
* **Bottom:** scanned stones with moss, branches, sunken trunks, a stump, and pebbles in groups. Mud and algae cover what lies below the water, and there is three times as much eelgrass
* **Water:** green and a bit clearer, as in a small lake in summer
* **Sun:** it no longer climbs during the whole dive, but jumps in the moment in which the camera goes through the surface. That saves 13 ms, because shadows stay as they are
* **Pike:** it has a fixed place, and no large stone lies before it
* **Time:** on an Iris Xe at 1920x1080, 125 ms in the densest plants in place of 94. Most of it is the eelgrass and the beams

## 23. A real forest around the house, 2027-01-02

![Eight pictures, before above and after below: the meadow with the house, the house behind its fence, the ship, and the sky during the climb. Before, smooth green walls with a flat top stand around the meadow, with few trees on them. After, a dense forest stands there, flowers grow in the grass, and the ship climbs toward a deck of clouds](progress/23_meadow.jpg)

* **Land:** the lake and the house lay in a pit with walls of 45 degrees. Now they lie in a wide valley with soft slopes, where many more trees stand
* **Spruces:** TreeGen makes simpler trees with larger sheets, and then a needle was 5 cm long, and a branch looked like one broad leaf. `tools/make_sprays.py` paints whole branches of many small twigs from TreeGen's own twigs, and spruces farther away than 32 meters use those. Needles that are thinner than a pixel no longer melt together: each pixel decides by chance, and antialiasing takes the average
* **Meadow:** buttercups and ox-eye daisies (`meshes/meadow_daisy.sculta`) stand above the grass
* **Clouds:** higher, smaller, and lighter, so they look like those of a summer day. The ship flies up through them
* **Time:** on an Iris Xe at 1920x1080, 86 ms in place of 80 before the house, and 77 in place of 76 at the ship. The light probes of the house go as soon as one has left it, which pays for the trees

## 24. A house that is eighty years old, 2027-01-02

![Eight pictures, before above and after below: the house from outside, its front wall, the fireplace, and a door. Before, the paint is clean, the porch orange, and the bricks bright red. After, dirt has run down the walls, algae grow at their feet, the porch is gray, and the fireplace has soot](progress/24_house.jpg)

* **Surfaces:** `shaders/old_house.glsl` adds what one sees up close: grain and cracks in painted wood, runs of dirt, algae where it stays wet, gray wood where the paint is gone, pits in bricks, soot above the fire, and burnt logs. `AGED` in `tools/old_house.py` says what gets which. The rooms of `games/house` stay as they were
* **Time:** as before on an Iris Xe

## 25. Morning mist, and a path that feet made, 2027-01-02

![Eight pictures, before above and after below: two moments of the sunrise, the stream at night, and the last look through the telescope. Before, the mist is a red wall, and the path a dark band with sharp edges. After, the mist is gray and rose, one sees trees in it, and the path is worn and uneven](progress/25_morning.jpg)

* **Mist:** Kiln lights it with the sun alone, which is deep red when it rises. `MORNING` in `scripts/film.lua` gives it back the blue of the sky, and it thins out earlier
* **Ground of the woods:** the path and the moss have ragged edges, with patches from 10 centimeters to a meter, and leaves lie on the path. The ground is lighter, so one sees the visitors walk on it

## 26. Nothing that nobody sees, 2027-01-02

![Six pictures, before above and after below: the lake from below, the house behind its fence, and the stairs in the house. The lake looks the same. Before, the walls of the house are pale and the stairs are bright everywhere. After, the front of the house is darker, and on the stairs, there is only the light of the flashlight](progress/26_unseen.jpg)

Each place was measured in the whole film, and alone with everything else taken out of the scene. The difference is what Kiln spends on things that nobody sees.

* **Fish:** the 1050 fish of the shoals were 10 of the 12.6 million triangles of the lake. They swim up to 38 meters from where they stand in the file, so for Kiln each is always near. They now have simple meshes with 600 to 700 triangles, and the pike and its details stay
* **Forest:** it is hidden under water, except when the view goes up steeply enough to see it through the surface
* **Light in the house:** Kiln uses the first 4 boxes with light probes of a scene (ticket #66), and the moon base had 3 of them. So the upper floor and the front of the house had no bounced light, and shone. The boxes of the base now come and go with the camera. Kiln has since learned to use the boxes around the camera, so they are always there again
* **Colors of the ground:** light probes see the photos of the ground without its shader, which gave the front an olive light. They are more neutral now, and `shaders/land.glsl` takes that back for the eye
* **Time:** on an RTX 4070 Laptop at 1920x1080, in the lake 13.5 ms in place of 23.1 at 187 s, and 15.7 in place of 20.7 at 203 s. The view up through the surface at 212 s still takes 19.1 ms, in place of 20.4. The woods at night take 18.8 ms, and nearly all of that is for what one sees
