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
