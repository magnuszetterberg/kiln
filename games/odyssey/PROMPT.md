# The prompt

Odyssey is built by an AI agent (Claude) from what Magnus writes. His words are here as he wrote them, in order, so that anybody can see what the demo was made from. New ones are added at the end.

## The idea, 2027-01-01

> im thinking of doing a demo which showcases all the engine strongpoints...  all in one large 5min demo...  like.. starting in the woods with the stream of water during night with a flashlight, walking down to the road, jumping into a car and driving, the sun rises to 11:00, driving fast on the road, parking the car, going out, jumping down in a lake, swimming underwater with fishes, old trees, swimming back up to the other side, walking up into the horror house, looking through it, walking out again, seeing a spaceship.. jumping into it, flying out over the forrest, with the road clearly visible, up into space, slowly passing by the ISS, heading towards the moon and entering a moonbase...

The agent suggested:

* No cut in the whole film. One engine handles a stone in front of your feet and a flight to the moon in a single shot
* A film that plays by itself, in which a player can take over with a key later
* A house that is dark inside while it is day outside, with one short way through it
* The whole way in simple shapes first, to feel the tempo before any work on details

## The tempo first, 2027-01-01

> if the demo goes longer then 5min, that is fine.. max 8mnutes..
>
> yeah, build the tempo of this without effects or high detail assets first, to get the tempo of it..make sure to write down the prompt we are using to build this large demo, so its documentet into its folder

> it would be cool if you could commit each 'milestone' of this demo we are doing, so we can record the progress as we expand up it

## The woods, 2027-01-01

After watching the whole rough version:

> tempo is good, start with the real forest and stream, but commit first

## The drive, 2027-01-01

After the woods were done:

> when the demo is over, it needs to shutdown itself after 10seconds..
>
> commit and continue

After the drive was done:

> Make sure to use treegen for the trees in the demo... There are notes how to implement it

> Also the fade between the billboards and the meshes must work with the viewer can detect the difference during the switch... Check the last demo we did, it has a a good setup for this

The agent understood this as: without the viewer noticing the switch.

## After watching the drive, 2027-01-01

> at 22seconds in, you snap the camera to look at the fire... that snap in to fast, OR incorrect.. you should pan to it
>
> The fluid simulation from the stream coming into the small pond should have ripples from the watersim
>
> When just starting to drive the car, the fog infront of you shakes and flickers between white and grey(before the sun rises)
>
> When driving the car, the clouds which the sun shines on turns from white to orange in 1 frame, instead of gradually  beeing lit up by the sun (at 1:15m into the demo)
>
> When the sun comes up during the drive, the shading of the tress changes their shaded color on and off all the time(1:30)
>
> During the drive, the shadowmaps on the trees are terrible
>
> at 5:40'ish, when traveling through the clouds, when you are inside them you see straight through the cloudes, when they should actually have 'fog' inside them so to speak

> please note, that if you find any engine bugs when building the demo, please add them as tickets into the repo, so we can address them one by one

After watching the next version:

> the trees during the driving session still changes from dark to light foliege, look at 1:30 into the demo when driving...

> the performance has gone to shit now.. im not sure if my laptop and the power cap, if I should restart the computer or you fixing effects in the demo, which brought the performance down to a standstill.. maybe 15fps

> carry on with the building of the demo

About the first fish in the lake:

> the perch fish does look very plastic.. are you using pbr materials for this demo in general??

> and also.. they seems to not be affected by the murky water at all? they stick out

After the lake was done:

> the pike looks incorrect on the tail of it

> continue with the horror house now

About the sun in the house:

> ok, the house.. it has terrible light leaks from the outside sun.... that is not good...

After the first try to fix it:

> the house still looks broken lightwise... I think the resolution of how we are handling the shadowmaps or something is off

> specifically the corners of every room, both on the walls and walls the cieling is light with leaking light coming into the house from the outside

After the corners of the house were dark:

> Ok, carry on with the flight and spaceship and moonbase

When the base on the moon and all sounds were done:

> ok, I want to start the demo, with a someone walking up to a telescope, and look through a telescope.. he should finds the moon through its lens, then zooms up against the moon, the air should vibrate like it does through the lense, and he should see the moonbase that you have designed(which we will fly to later in the demo.. and the person will se some small movement outside the base with aliens of some sort...

> then at the end of the demo, he should do the same, but vice versa, from the moon, go to the telescope, and zoom into the earth, and zoom all the way into the cabin and creek he just left from during the night

> also, there are a lot of flickering on the spaceship model, and the forrest during the driving and at the horror house, th woods are completely flat, no shade, not depth, just plain ugly trees..

> the flicker on the spaceship is primarly around in the cockpit and on the windshield in the spaceship

When the telescope and the aliens were there:

> The first alien should record the other alien when it twearking and doing the robot dance

> And when the guy looking the Telescope, a subtitles saying ...wtf should show... Then wait 5seconds, and then he leaves the Telescope and walk like previous along the water streams to the car

When both telescopes and the dances had been there for the first time:

> the phase when he looks into the telescope must be seemsless and not a black cut inbetween.. and the twerk and robot dance is terrible..

> also, lower the audio for the water in the stream.. its super loud

After the telescope without a cut:

> the moonbase has the same flicker that the space ship had when you exit the. When you arrive to the moonbase, you still see the cameras and light stands that the aliens used when doing the twerk, but they should be gone..
>
> and wnen you look at your house on earth.. you should see them walking up to the your house by the waterstream
>
> The peripherals the aliens are using shall still be there when you arrive though... They are missing atm

After the visitors:

> when I run it on my 1080 nvidia card, and Im landing on the moon and stepping outside, the performance is really really poor...  on my 4070(this laptop) there is no problem.. I dont understand why the low resolution scenen is so broken on the moon
>
> please note that any engine bugs you identify, report them as tickets in the repo please

After the base for older graphics cards:

> When that is done, then you need to focus on gfx fidelity of the demo...  Right its fairly ok... The tempo works, the effects are working, but gfx quality is not at the level we need it to be. Hyperrealism is what we are striving for.  Im going to bed, keep at it. The lighting, texture and detail/polygon work on all the assets are super important. Work autonmously on this. You decide when its good enough(remember hyperrealism), break it down in sections. Good luck, and perform well!

After the graphics:

> I think kiln is calculating on things the user cant see, and chokes the framerates due to it. Run each scene separately( without loading any other scene) in full detail so we can get each scenes cost

After what nobody sees was gone:

> it all looks good..  please remove the chapter text (all of it) by default, and only show it when I press F1 on..
>
> you have removed the '....WTF' text when he sees the dancing'
>
> there some plants that are outside for the moonbase, move those into the base instead
