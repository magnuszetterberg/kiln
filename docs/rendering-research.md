# Rendering research log

For each feature: what was considered, what was chosen and why, and its known limits.

## Shading architecture

* **Considered:** visibility buffer ([Engel, Triangle Visibility Buffer](https://de.slideshare.net/WolfgangEngel/triangle-visibility-buffer)), deferred, and clustered forward ([Khronos comparison](https://docs.vulkan.org/tutorial/latest/Building_a_Simple_Engine/Advanced_Topics/Forward_ForwardPlus_Deferred.html))
* **Chosen:** deferred shading. Meshes are drawn with vertex pulling and indirect draws, grouped by mesh
* **Why:** shading cost does not depend on scene complexity, and depth, normals, and albedo exist as targets that agents can capture and later passes (ambient occlusion, reflections) need. A visibility buffer mainly wins with very dense geometry, which Kiln cannot import yet
* **Limits:** no GPU culling yet. See-through surfaces have a separate forward pass
* **Revisit:** compare against a visibility buffer, with measurements, once mesh import exists

## Depth

* **Chosen:** 32-bit float depth, with 1 at the near plane and 0 at the far plane. This spreads float precision evenly over distance

## Diffuse reflection

* **Considered:** Lambert, Oren-Nayar, and EON ([Portsmouth, Kutz, and Hill 2025](https://arxiv.org/abs/2410.18026))
* **Chosen:** EON. It handles rough surfaces, conserves energy, and has a cheap closed form
* **Limits:** uses the material's one roughness value for both diffuse and specular

## Specular reflection

* **Chosen:** GGX with height-correlated Smith visibility, plus energy compensation ([Turquin 2019](https://blog.selfshadow.com/publications/turquin/ms_comp_final.pdf)). The reflected share is a fit to a numeric integral, off by at most 0.05 (`tools/check_reflection_fits.py`)
* **Verified:** a white sphere in uniform light stays within 1% of the background at all tested roughness values, for metals and non-metals
* **Rejected:** the common fit of [Karis 2014](https://www.unrealengine.com/en-US/blog/physically-based-shading-on-mobile), used until the test below was written. It belongs to another visibility term, and is off by up to 0.44 for rough surfaces. With the energy compensation, rough metal gave off up to 23% more light than it got from a lamp
* **Verified:** lamps from all around a white surface give back no more than they send, for every finish

## Clear coat, skin, cloth, and brushed metal

* **Chosen for the G-buffer:** one more target with the kind and three numbers. It exists only while a scene has such a material, and the shaders for it are separate, so other scenes cost the same as before
* **Clear coat:** a second GGX layer that takes what it reflects from the layer below, as in [Filament](https://google.github.io/filament/Filament.md.html#materialsystem/clearcoatmodel). Screen-space reflections follow the upper layer
* **Cloth:** the sheen of [Estevez and Kulla 2017](https://blog.selfshadow.com/publications/s2017-shading-course/imageworks/s2017_pbs_imageworks_sheen.pdf) with albedo scaling. Its reflected share is a fit to a numeric integral, off by at most 0.013
* **Brushed metal:** anisotropic GGX with Smith visibility. The surroundings are looked up with a normal that is bent toward the viewer, as in Filament
* **Skin:** light that enters is written to a target of its own, and a pass spreads it with the profile of [Christensen and Burley 2015](https://graphics.pixar.com/library/ApproxBSSRDF/), with samples placed as in [Golubev 2018](https://www.advances.realtimerendering.com/s2018/Efficient%20screen%20space%20subsurface%20scattering%20Siggraph%202018.pdf). 28 samples in a disc, turned every frame, for the antialiasing to add up. A background text is [An Introduction To Real-Time Subsurface Scattering](https://therealmjp.github.io/posts/sss-intro)
* **Verified:** a white sphere in uniform light stays within 2% of the background for every finish, strength, and roughness tested
* **Limits:** light only shines through thin parts with `leaf`, not through ears. Surfaces have one finish, so no coated brushed metal. Area lights are not stretched by scratches

## Light falloff

* **Chosen:** inverse square, faded to zero at the light's range ([Karis 2013](https://blog.selfshadow.com/publications/s2013-shading-course/karis/s2013_pbs_epic_notes_v2.pdf))

## Many lights

* **Considered:** clusters in all three dimensions ([Olsson, Billeter, and Assarsson 2012](https://www.cse.chalmers.se/~uffe/clustered_shading_preprint.pdf)), and tiles combined with separate depth bins ([Drobot 2017](https://www.advances.realtimerendering.com/s2017/2017_Sig_Improved_Culling_final.pdf))
* **Chosen:** tiles and depth bins. Each tile of 32 by 32 pixels, and each of 64 distances from the camera, has one bit for every light. A pixel only looks at lights that are in both sets
* **Why:** two small lists instead of thousands of clusters, so the CPU fills them in well under 0.1 ms for 250 lights, and lights need no sorting. The result has the same pixels as before
* **Limits:** a small light that is near in depth to a surface but hidden from it is still evaluated in its tile. Particles look at all lights, but only at their corners

## Area lights

* **Considered:** the most important point of the rectangle ([overview, LearnOpenGL](https://learnopengl.com/Guest-Articles/2022/Area-Lights)), linearly transformed cosines ([Heitz, Dupuy, Hill, and Neubelt 2016](https://www.advances.realtimerendering.com/s2016/s2016_ltc_rnd.pdf)), and their version for stretched reflections ([KT et al. 2022](https://arxiv.org/pdf/2203.11904))
* **Chosen:** linearly transformed cosines, with our own fit in a table of 32 by 32 entries (`tools/fit_area_lights.py`). The outline is cut at the horizon exactly
* **Verified:** against adding up the reflection over the rectangle. Reflections differ by less than 5% in most cases, and by up to 35% at flat viewing angles on rough surfaces
* **Shadows:** the light is multiplied by the visibility from the soft shadow map of a disk with the same area. This is wrong where a part of the light is hidden that matters more than others ([Hill, McGuire, and Heitz 2018](https://www.advances.realtimerendering.com/s2018/s2018_real_time_correct_soft_shadows.pdf))
* **Limits:** wide soft shadows cost much more than the light itself: 4 ms for a light that covers the screen at 1920x1080 on a GTX 1080, against 0.3 ms. The code for area lights makes the shader slower on integrated GPUs, so scenes without them use another one
* **Simplified:** the diffuse part uses the direction of the middle for how rough surfaces scatter, which differs by up to 13% right next to a large light. If the middle is behind a bump that still sees another part, the angle comes from how much it sees. Without that, the division for rough surfaces made some bricks a thousand times too bright. Bounced light treats an area light as a point

## Shadows

* **Considered:** cascaded shadow maps ([Microsoft](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/cascaded-shadow-maps), [survey by Pettineo](https://therealmjp.github.io/posts/shadow-maps)) and virtual shadow maps ([Unreal documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine)), which Epic recommends only together with Nanite
* **Chosen:** four cascades for directional lights, one map for spot lights, and six for point lights. Each cascade is fitted to a sphere and moves by whole texels, so edges do not crawl when the camera moves
* **Large steps:** a cascade is a seventh wider than it needs to be, and moves by an eighth of its width at once. Between these steps it is not drawn again. The simpler versions of meshes in it, and which small copies are left out, depend on the place of the camera rounded to the same steps, and to the coarser side. While walking through `benchmarks/jungle` with 25% of its plants, shadow maps take 0.3 ms instead of 23.2 ms on a GTX 1080 on average
* **Only detail that is there:** if there is no room for the best levels of all meshes, shadows ask for levels that are simpler by the same factor. Before, they got the best level that was there, which changed whenever a mesh was loaded or shortened. In a part of `benchmarks/jungle` along the river, that drew one or two maps again in almost every frame: 7 to 20 ms on a GTX 1080, and less than 1 ms now. If only the detail of maps changes, one of them is drawn in each frame, because all can change at once
* **Rejected:** simpler versions of meshes that are chosen by the size of a texel. If they have more triangles than what the camera sees, surfaces shadow themselves, and if they have far fewer, the shadows of trees get lighter, because leaves disappear
* **Soft edges:** percentage-closer soft shadows ([Fernando, NVIDIA](https://developer.download.nvidia.com/shaderlibrary/docs/shadow_PCSS.pdf)) with samples on a Vogel disk, rotated by noise in each pixel ([overview](https://gamedev.net/tutorials/programming/graphics/contact-hardening-soft-shadows-made-fast-r4906))
* **Our additions:** filter samples are placed on the receiver's own plane, taken from the G-buffer normal, so that wide filters do not make surfaces shadow themselves. Blockers only count if they are close enough to the center to cover part of the light
* **Speed:** 8 samples of 4 texels each look for blockers, and up to 10 soften the edge. The first 5 of these cover the whole disk, and the rest are skipped if they agree. Antialiasing adds up frames with different noise, which hides the difference. Reading the maps takes most of the time, so pixels take turns with only 4 rotations of the samples. Every other pixel then reads almost the same texels, which are still in the cache
* **Tried and dropped:** ending the search for blockers after 4 clear answers, which adds visible noise at sharp edges. Fewer calculations for each sample, which changed nothing. Smaller copies of the maps for wide searches, as [described here](https://assassin-plus.github.io/posts/Percentage-Closer-Soft-Shadows), would help the cache less than the rotations already do
* **Tiles that are sure:** most pixels are either in the full light of a lamp or in its shadow, and only those near the edge of a shadow need the long search. A pass looks at each tile of 4 by 4 pixels once: 32 samples of 4 texels, each for one of its pixels, with the pattern of the full search. If nothing blocks the light, or everything does, and the 8 tiles around it saw the same, the lamp is done for all 16 pixels. All others are put in a list, and get exactly the search from before. Sorting tiles by what they need is an old idea for lighting (as in [this overview](https://www.mcvuk.com/development-news/tutorial-deferred-shading/)), and refining only soft edges is in several papers. The test for a tile is our own
* **Not in grass:** a tile only counts if all its pixels are on one plane and face the same way. At first, it was enough that they were on one plane. A blade of grass that faced away from the moon then made its whole tile black, and the tiles around it, which were not flat, could not object. So nearly every pixel of grass gets the full search, which takes 2.5 of 3 ms in the garden of the house
* **The search has its own pass:** the shader for lighting took 2.5 ms longer just because it contained the search, even where almost no pixel used it. It needs so many registers that the GPU works on fewer pixels at once
* **One look for lamps in one place:** a flashlight is often a narrow bright cone and wide weak ones. The same things are in the way of all of them, so they count as one lamp with the sum of their light. Its map is the one with the finest texels at that place, and its size the average of their sizes, weighted by how much light each gives there
* **Reading the maps:** `textureGrad` with gradients of 0 gives the same result as `textureLod` with level 0, but takes far longer on a GTX 1080. Light shafts went from 4.4 to 2.3 ms from this alone. GLSL has it for shadow maps in `GL_EXT_texture_shadow_lod`. The matrix of a map is also read once for each shadow, and not for each sample
* **Tried and dropped:** samples for a tile that are spread evenly over the area where blockers can be. They missed thin things, and the shadow of a wire had gaps. The average difference to the old picture was tiny, so a test now looks for such gaps
* **Many lights:** all maps are tiles of a few large images, an atlas as in [Unity](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.1/manual/Shadows-in-HDRP) and [Flax](https://docs.flaxengine.com/manual/graphics/lighting/shadows.html). The size of a tile follows from how large the light's reach is on the screen, and all tiles shrink together if they do not fit
* **Only what changed:** a map is kept until something in its light changes, as in [Cyberpunk 2077](https://history.siggraph.org/wp-content/uploads/2022/06/2021-Talks-Dybisz_Shadows-Optimizations-in-Cyberpunk-2077.pdf). There, still and moving things have separate maps. Here, a number is computed from the shape, place, and pose of everything in the light, and the map is drawn again when that number differs. This finds every kind of change without marking anything as still
* **What moves in a map that stays:** curtains in 14 windows had the whole house, its trees, and its fence drawn into every map of the moon, in every frame. Now each map in which something moves gets a copy without it. In each frame, only the rectangle around what moves is filled from the copy, and only that is drawn again. What has changed in the last 30 frames counts as moving, so nobody has to mark anything here either. A map only gets a copy in the second frame in which the rest is the same, because those of a lamp that somebody carries are new in every frame. The copies need up to 16 MB for each layer of 2048 by 2048 pixels
* **Slow things and large texels:** thousands of soft corals sway in `games/reef`, so all four maps of its sun were drawn in every frame. In the last one, a texel is 6 cm wide, and a coral moves by millimeters from one frame to the next. Now a map of the sun waits until something in it can have moved by a texel, but for at most 0.06 seconds. The place of each thing in the frame before tells how far it moved. Shaders do not tell, so they count as crossing their `reach` in a second. Poses, shapes, and shaders without a `reach` are never late, and neither is anything that appears, disappears, or stops. Maps that are due in the same frame take turns
* **What moves among things that sway:** fish swim over the corals of `games/reef`. A fish needs a new shadow sooner than corals do, but drew them all again. So there is a second copy, which also has the corals, and is only made where both are in a map. Until the corals are due, only the rectangle around the fish is drawn. This needs up to 16 MB more for each layer. The shadows of that game went from 3.4 to 1.8 ms
* **Detail that fits the texels:** a mesh in a map of the sun may also be off by half a texel, in addition to what the camera allows. That is less than the distance by which a point is lifted off its surface anyway. The third map of `games/reef` went from 2.7 to 1.6 ms
* **Lights from the same direction:** a sky has a moon, and a scene often adds a stronger one in the same place. If the middle of one is inside of the disk that the other covers, and they are at most a quarter of a degree apart, both use the maps of the brighter one. Shadow tiles and light shafts then look only once for both, as for lamps in the same place
* **Wide suns:** the soft edge of a sun of 3 degrees can need more space than is left in any cascade. Then the one with the most space is used, with a sharper edge. Before, such places had no shadow at all
* **Copies in kept maps:** a map with copies depends on the pages of them that are in it, and on the place of the camera only in steps. Each distance limit has steps of an eighth of itself, so where a tree gets its simple version, each tree is in the map exactly once. Lamps use steps of about an eighth of the distance to the camera. Before, any page that was loaded and any step of the camera drew nearly all maps again
* **Taking turns:** if only copies come or go, or their detail changes, one map is drawn per frame, and up to four of those that have waited for 8 frames. While they wait, nothing is looked up for them. After a jump, when many pages come at once, none waits
* **Shaders that move vertices:** Kiln reads in the source of a shader whether `vertex`, or what it calls, uses the time, the place of the sun, or the camera. Shadows are only drawn again when that has changed. Before, every such shader counted as moving, also one that only turns pictures of trees to the sun
* **Lamps out of sight:** nobody sees their maps, but light probes use them. So such a map is only drawn again when something else than the camera changes near the lamp: copies that change with distance, and patches of a landscape, can wait until it is seen. While a mirror is in view, it can show what is beside the picture, so only lamps that are too small to see count as out of sight then
* **The sun in a world with a moon:** a map of the sun goes from the first thing that casts a shadow to the last one. In `games/odyssey`, there is a base on the moon, so that was 384,400 km. 32 bits are steps of about 20 m then: a roof, the walls, and the floor below had the same depth, the sun shone into the house, and trees had no shadow on the ground. Now a map only looks as far as 256 times its width, or 10 km if that is more, as it already did for light probes without the 10 km. The sun is so wide that smaller things have no shadow from farther away, and mountains need the 10 km. Worlds that are smaller have the same maps as before
* **Lamps on another planet:** a lamp gets no maps if it is a million times as far away as it reaches, both from the camera and from the origin. Numbers are rounded by about as much as it reaches there, so lamps next to each other got the same view, shared a map, and replaced it in every frame
* **Tried:** no updates of light probes while the camera is thousands of times farther away than their volume is large. After the origin of the world moves, they need more than 12 seconds for new pictures, so the light was wrong when the camera arrived. If they finish the pictures first, they never rest in `benchmarks/journey`
* **Limits:** every light with shadows costs time at each pixel it reaches. Slow on integrated GPUs, see Measurements. The maps of a lamp that moves itself are drawn again completely
* **Revisit:** virtual shadow maps, once there is dense geometry. They also help [with many lights](https://www.cse.chalmers.se/~uffe/More%20Efficient%20Virtual%20Shadow%20Maps%20for%20Many%20Lights.pdf)

## Ambient occlusion

* **Considered:** GTAO (Jimenez et al. 2016, open implementation: [XeGTAO](https://github.com/GameTechDev/XeGTAO)) and visibility bitmasks ([Therrien, Levesque, and Gilet 2023](https://arxiv.org/abs/2301.11376))
* **Chosen:** visibility bitmasks. They cost about the same as GTAO, but light can pass behind thin objects, so wide radii do not darken too much
* **Our addition:** sectors are spaced by how much they matter to a diffuse surface, instead of evenly by angle. The result then has known correct values to test against
* **Samples:** 1 slice with 16 samples to each side. What is between two samples counts as open, so too few of them make everything with fine detail too bright. On a floor of fallen leaves in the jungle benchmark, 2 slices with 6 samples to each side let 0.67 of the light through. With 6 slices and 96 samples it is 0.46, and now 0.53, for 0.6 ms more on a GTX 1080 at 1920x1080. Fewer directions only make noise, which the blur and temporal anti-aliasing remove, while too few samples make a mistake that stays
* **Tried and dropped:** treating samples close to each other as one surface, which made no difference
* **Noise:** each pixel in a 4x4 block looks in another direction and starts at a different distance, and a 5x5 blur that respects edges combines them. The distances first came from interleaved gradient noise. It does not repeat every 4 pixels, so the blur left diagonal stripes on walls. The difference along a wall went from 0.055 to 0.012
* **Adding up frames:** the blur keeps an average of up to 16 frames, which follows surfaces by their motion and starts again where the distance does not fit. Next to something close to the camera, the samples are far apart, and each direction shows the edge once more. All neighbors are then wrong in the same way, so antialiasing took the frames before for mistakes, and leaves had a pattern of dots and lines. An old value can only be as dark or bright as what the directions around it find now, so nothing stays dark after something has moved away. Against 24 times as many samples, the pattern is less than half as strong as before. It takes 0.13 ms more on an RTX 4070 Laptop at 1920x1080
* **Speed:** reading 32 places all over the screen took as long as all the maths, and the GPU does both at once, so making only one of them faster changed little. Samples more than 16 pixels away now come from the small copy of the depth buffer that reflections use too, as [XeGTAO](https://github.com/GameTechDev/XeGTAO) does with averages. It has one real pixel of each 4x4 tile, so flat surfaces stay flat. The angles are no longer computed, only their cosines, and a polynomial says which sectors those cover, at most a tenth of a sector off. In `games/reef` at 1920x1080 on an RTX 4070 Laptop, the search went from 2.1 to 1.3 ms. Against 32 times as many samples, the error is the same as before
* **Tried and dropped:** only every other pixel looks, and the others in the next frame, as for reflections. This would take 0.7 ms instead of 1.3, but single pixels on thin corals flickered up to 13% more. For the blur, one image with the visibility, distance, and normal of each pixel was not faster than three
* **Tried and dropped:** noise along a Hilbert curve, as in XeGTAO, and another start for each 4x4 block. Both turned the pattern into grain, which was stronger with the first one
* **Use:** occlusion only affects light from the environment. Diffuse light uses the multi-bounce fit from Jimenez et al. 2016, and reflections the fit from Lagarde and de Rousiers 2014
* **Verified:** close to 0.5 in a right-angled corner, over 0.98 on an open wall and a floor seen at a flat angle, and a sphere in uniform light is unchanged
* **Limits:** only what is on screen can occlude. The radius shrinks when the camera is very close to a surface. Without antialiasing, frames are not added up, and some grain remains
* **Revisit:** the same search can also gather bounced light

## Material images

* **Chosen:** all images are bound at once in one large table, and each material holds its places in it. Draws stay grouped by mesh, whatever images they use
* **Smaller versions:** made when loading. Color is averaged as light and not as sRGB values, and normal maps as directions
* **Normal maps:** MikkTSpace tangents ([Mikkelsen](http://www.mikktspace.com/)), which glTF specifies and baking tools use. Where a pixel covers many bumps, roughness goes up to match (Toksvig 2004, "Mipmapping Normal Maps"), so that shiny bumpy surfaces do not sparkle
* **Two normals:** the G-buffer also stores the normal without bumps. Shadows and ambient occlusion use that one, because they need the real shape of the surface
* **Compression:** BC7 for color, and BC5 for metallic with roughness and for normals, as [Microsoft](https://learn.microsoft.com/en-us/windows/win32/direct3d11/texture-block-compression-in-direct3d-11) recommends. Both take a quarter of the memory. The shader works out Z of a normal, and how much the normals of a smaller version agree is a BC4 image next to it. Every GPU for desktop computers can read these formats, so Kiln requires them
* **Encoder:** [bc7enc](https://github.com/richgel999/bc7enc) with 4 partitions, and stb_dxt for BC5. They are small, and quick enough to compress while loading, so games keep their .png and .jpg files. More partitions take up to three times as long for at most half a decibel. A computer compresses each image once, and keeps the result in the user's cache folder
* **Not compressed:** images in UI, the weights of layers, and everything below 128 by 128 pixels, because small images often have exact colors next to each other
* **Cost:** Long Carry went from 1660 to 905 MB of graphics memory, and from 2.97 to 1.38 GB of main memory. Loading it and drawing 60 frames takes 10.1 seconds the first time and 4.2 seconds after that, where it was 10.7 every time. A frame takes 13.8 instead of 14.3 ms on a GTX 1080, and 107.8 instead of 109.0 ms on a UHD 770
* **Quality:** pictures of all sample games are 49 to 65 dB from those without compression, and look the same enlarged. Sparkle on a bumpy mirror changes the most, at 30 dB
* **Limits:** at most 65,536 images at once, where normals count twice. Colors that change in two directions within 4 pixels lose the most. Only the first UV set is used, and glTF texture transforms are ignored. In .fbx files, metallic and roughness images are ignored

## Light from a sky image

* **Considered:** reading the image many times for every pixel, spherical harmonics ([GPU Gems 3](https://developer.nvidia.com/gpugems/GPUGems3/gpugems3_ch20.html)), and cube maps filtered in advance for each roughness ([Karis 2013](https://blog.selfshadow.com/publications/s2013-shading-course/karis/s2013_pbs_epic_notes_v2.pdf), [Manson and Sloan 2016](https://www.activision.com/cdn/research/paper_egsr.pdf))
* **Chosen:** filtered cube maps, for both reflections and diffuse light. They cost two texture reads per pixel, and unlike spherical harmonics they do not ring around bright spots. The GPU makes them once, with 256 samples per texel that read smaller versions of the image ([Colbert and Krivanek 2007](https://history.siggraph.org/learning/real-time-shading-with-filtered-importance-sampling-by-colbert-and-krivanek))
* **Our addition:** a sun in the image is found when loading, taken out, and added as a directional light with the same total light and size. An image alone cannot cast sharp shadows, and a tiny spot thousands of times brighter than the rest causes noise when filtering
* **Verified:** against exact answers for a sky that changes linearly along each axis, and an even sky image gives the same result as a plain color
* **Limits:** reflections assume a surface seen straight on, so they do not stretch at flat angles. Light from the sky enters closed rooms, apart from what ambient occlusion removes, until there is global illumination

## Sky, time of day, and clouds

* **Considered:** colors fitted to measurements, tables with four dimensions, and the small tables of [Hillaire 2020](https://diglib.eg.org/handle/10.1111/cgf14050)
* **Chosen:** Hillaire's. Three images: how much light comes through the air (256x64), light that bounced more than once (32x32), and the sky as the camera sees it (192x128). The first two only change with the haze. Half of what the last one stores is close to the horizon, where colors change fastest
* **Sun and moon:** two directional lights. The CPU calculates their color with the same air, and a test compares both. The moon is always full and opposite the sun, and far brighter than the real one. Both light the clouds at the same time, and the light of each comes little by little while it rises. Before, clouds only knew the brighter one of the two, so they changed from grey to orange in a single frame at sunrise
* **Clouds:** steps through a layer, with a repeating 3D image of noise (64x64x64) for their shape, as in [Schneider and Vos 2015](https://www.advances.realtimerendering.com/s2015/The%20Real-time%20Volumetric%20Cloudscapes%20of%20Horizon%20-%20Zero%20Dawn%20-%20ARTR.pdf). Light that scatters many times is a sum of four terms that each get weaker and reach farther, after [Wrenninge et al. 2013](https://fpsunflower.github.io/ckulla/data/oz_volumes.pdf)
* **Drawing:** at half the size and only where the sky is visible, or everywhere if the camera is above the clouds, so that they cover the land. Inside of a cloud, the steps start short and grow, 64 in place of 44, and they also cover what is more than 30 meters away. Whatever is closer, such as the cabin around the camera, stays clear. The noise of the steps changes with every frame, and antialiasing averages it. For that, it has to know where the clouds were: a second image keeps how far away they are, and their place then follows from the wind
* **Far from the middle of the world:** the direction of a pixel comes from the axes of the camera. It used to be the difference between a point just in front of the camera and the camera itself, both in the world. A few kilometers out, 32 bits are too coarse for that, and the whole sky shook by up to 40 pixels
* **Adding up clouds:** they keep their own average of up to 16 frames (`cloud_blend.comp`), which follows the wind and the camera. At a flat angle, the steps are 300 meters apart. Antialiasing compares a pixel with those next to it, which show nearly the same step at half the size, so it took the frames before for mistakes, and clouds far away had stripes and ragged edges. Clouds that rush past change their shape, so fewer frames count for them. There, the average of the 3 by 3 pixels around takes the place of the frames that are missing, because the noise is even in any such square. Only for clouds that are some kilometers away: those that are closer have short steps, and would only get soft. Without it, clouds far away had stripes on a climb at some hundred meters per second. They are a little softer there now. In a view that stands still, the noise is a sixth of what it was
* **From high above:** patterns that are smaller than a pixel turn into their average, or they would flicker. The noise repeats after 26 kilometers, which one can see from space, so three larger patterns move it around, and make some countries cloudier than others. Around the camera, they change nothing
* **Shade:** an image of 10 by 10 kilometers around the camera says how much light clouds let through. Every use of a light from the sky reads it. For a higher camera it covers more, up to 600 by 600 kilometers. Beyond it, there is an average. The value at its edge used to go on forever, as dark stripes to the horizon
* **Air in front of land** (`air_before_land`): 12 steps for each pixel, closer together where the air is thicker. Hillaire stores this in a small 3D image instead, which is cheaper, but needs one more image in every pass and does not reach into space. How much sunlight arrives is a formula ([Kasten and Young 1989](https://doi.org/10.1364/AO.28.004735)) in place of the image, so that water and see-through surfaces can use it too
* **Space:** the image of the sky works from any height, because it is stored by the angle to the horizon. Between 30 and 100 kilometers, stars appear
* **Reflections and ambient light:** the same images as for a [sky image](#light-from-a-sky-image), drawn anew in small parts over 13 frames. Over the next 13, what is shown turns into them in equal steps, so clouds in a mirror move in every frame. That costs 0.12 ms on a GTX 1080, and 0.34 ms on a UHD 770. A still, and the first frame after a cut, draws them at once, so pictures do not depend on what came before

## Bounced light

* **Chosen**: a grid of light probes that store light and the distance to surfaces ([DDGI, Majercik et al. 2019](https://research.nvidia.com/publication/2019-05_dynamic-diffuse-global-illumination-ray-traced-irradiance-fields), [scaling it to production, 2020](https://arxiv.org/pdf/2009.10796)), with rasterized pictures in place of traced rays. Every probe draws the scene into 6 views of 12x12 pixels, and keeps color, normal, emitted light, and distance, as in [light field probes](https://research.nvidia.com/sites/default/files/pubs/2017-02_Real-Time-Global-Illumination/light-field-probes-final.pdf). Pictures are only drawn again when something moves. Changes in light only need new light on the old pictures
* **Why**: hardware ray tracing is ruled out, and this needs only plain drawing and small compute passes, so it runs on every Vulkan 1.3 GPU. The distances stop light from passing through walls. All light comes from the scene itself, so there is no noise and nothing to bake
* **Considered**: [ray marching through distance fields (SDFDDGI)](https://arxiv.org/pdf/2007.14394) and [FidelityFX Brixelizer](https://gpuopen.com/download/GDC2024_GI_with_AMD_FidelityFX_Brixelizer.pdf), which need distance fields for every mesh and have trouble with thin walls. [GI-1.0](https://gpuopen.com/download/GPUOpen2022_GI1_0.pdf) needs ray tracing for its best quality and a denoiser
* **Own additions**: the directional light gets more shadow maps that cover the boxes, because cascades only cover what the camera sees. Boxes that are close together share one. With a single map around two places that are far apart, its texels were so large that the sun shone through walls. These maps do not depend on the camera at all, or probes would never rest. Low shares of the visibility test count as none, which removes the last leaks. Probes start dark instead of with the light of the sky, which would take many bounces to fade from a closed room. Until a probe has its first pictures, its place gets the light of the nearest one that is ready. The first pictures are those around the camera, and then of every fourth probe in each direction. Before, large parts of the jungle benchmark were black for 10 seconds after the start. The same probes also store a blurry reflection and how much of the sky is visible in each direction, so the sky reflects through a window but not through a wall
* **Several boxes**: up to 4 grids, from fine to coarse. If a scene has more, those that the camera is in or closest to are used, and one in use stays until another is clearly closer. Before, the first 4 of the scene counted, so the sky shone into the rooms of a house because there was a base on the moon. Boxes that stay keep their pictures and light when others come and go. Those below a millionth of the height of the picture are left out. A finer grid gives way to the next one at its edges, and also where few of its probes can see a surface. Without that, the light jumped from cell to cell there, because the last probe with a view got all the weight. This is simpler than the [moving cascades around the camera](https://arxiv.org/pdf/2009.10796) that open worlds use, and fits levels that somebody has built
* **Moved probes**: a probe inside something, or very close to it, moves by up to 0.45 of the spacing, as in [Majercik et al. 2021](https://jcgt.org/published/0010/02/01/). Those at the sides of a box only move inward, or they would bring in light from outside the walls
* **Movement**: each probe adds up how far things have moved in its view, by distance, and only takes new pictures after about half a pixel. Before, anything that moved anywhere made all pictures out of date, and a game with physics never got to the end. A material that changes only matters to the probes that have something with it in their pictures. Before, one small screen that changed in every frame kept all probes at work. New light is mixed with the old one, so that steps do not show. If a box moves together with what is around it, as when a game puts the origin of its world somewhere else, its probes keep their pictures and light. If everything also turns, they start again
* **Rest**: light is updated until a whole round changes it by less than 0.2%, or 60 times. The GPU finds the largest change, and the CPU reads it 3 frames later. Still pictures always take all rounds, so that they are the same each time
* **Rough reflections**: the blurry reflection in the probes suits a roughness of 0.3. Up to 0.8, it turns into the light that enters the surface, which comes from as wide a cone. Before, rough ground between high walls reflected the sky as if it were in the open, and dry asphalt looked like snow
* **Limits**: light is smooth between probes, so small gaps and thin objects can be missed. A small and very bright thing covers a few pixels of a probe's picture, and more or fewer of them from the next probe, so a fine grid shows blotches around it. It should get a light, and glow less itself. Every probe draws all it can see, also through walls, so scenes with millions of triangles take long to update
* **Speed**: each of the 6 views only draws what is inside it and looks larger than a pixel, with simpler meshes far away. The CPU finds that out, because it has the spheres for other culling anyway. Something large that is all around, such as a building or a planet, is drawn in parts of 1024 triangles, and each view only gets those inside it. For that, the triangles of simpler meshes are sorted into compact parts when they are made. Near a box, patches of a landscape are drawn as 4 by 4 blocks, so only the closest ones need all their points. What can be seen from anywhere in a box is found once per frame, and not for each probe. Work is limited in each frame while a game runs, 16 times higher until all probes have pictures, and 32 times higher for pictures that nobody waits for. Lamps only count as changes if what they light looks large enough from a box, so a lamp that moves far away leaves the probes at rest

## Antialiasing and upscaling

* **Considered**: morphological filters such as SMAA, which cannot smooth noise from shadows and reflections, and temporal accumulation ([survey by Yang et al. 2020](https://research.nvidia.com/labs/rtr/publication/yang2020survey))
* **Chosen**: temporal accumulation. Every frame looks at slightly different places (32 Halton points). Old colors are followed with motion vectors, taken from the closest surface in a 3x3 area, and read with a Catmull-Rom filter. Those unlike the surroundings of the pixel are pulled toward them ([variance clipping, Salvi 2016](https://developer.download.nvidia.com/gameworks/events/GDC2016/msalvi_temporal_supersampling.pdf)). Samples count by how close they are to the pixel, and each pixel remembers how many it has, so the same pass can also produce more pixels than were drawn
* **Even movement**: a frame that looks half a pixel to the side also has surroundings that are half a pixel to the side. Without enlarging, that is the same side for all pixels, so soft detail with little contrast, such as sand and water, stuck and jumped every third frame. The averages are now weighted around the middle of the pixel (`exp(-1.5 d²)`), and what is left of the shift is taken out with the slope of the colors. In a shot of `momentum`, at full size, the movement from frame to frame was off by up to 0.6 pixels before, and by up to 0.1 now. Cost at 1920x1080: 0.56 ms instead of 0.49 ms on a GTX 1080, and 6.0 ms instead of 6.7 ms on a UHD 770
* **Why**: it costs little, and also removes the noise of shadows, ambient occlusion, and see-through shadows, which therefore use new noise in every frame
* **Limits**: see-through surfaces have no motion vectors, so they are softer while they move. Colors are averaged as they are shown, which makes thin, very bright lines slightly darker

### Sharper enlarged pictures

* **Considered**: enlarging one finished picture at a time ([FidelityFX FSR 1](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-spatial/)), which throws away what earlier frames knew, and sharpening by local contrast ([FidelityFX CAS](https://gpuopen.com/fidelityfx-cas/))
* **Chosen**: samples count less the farther they are from the pixel (`exp(-5 d²)` instead of `exp(-2.29 d²)`), and the finished picture is sharpened with the four pixels next to each one, by as much as fits between black and white, as in the second half of FSR 1 (RCAS). `sharpness` of the camera sets how much
* **How it was measured**: 40 pictures of `showcase`, `drone`, and `rally` in motion at 1280x720, against the pictures of the old version at full size. PSNR in dB, higher is closer:

| `render_scale` | showcase before | after | drone before | after | rally before | after |
|---|---|---|---|---|---|---|
| 0.67 | 39.31 | 39.36 | 43.74 | 43.83 | 40.96 | 41.14 |
| 0.5 | 37.04 | 37.41 | 42.16 | 42.59 | 38.94 | 39.89 |

Against pictures that were drawn much larger and then made smaller, SSIM rises by 0.002 to 0.009 at 0.67 and 0.5, and also at full size, so sharpening is always on

* **Speed**: 0.05 ms on a GTX 1080 at 1920x1080, and 0.2 ms on a UHD 770 at 960x540
* **Limits**: these are small steps, because most of the detail was already right. Values above 0.4 look crisper, but are farther from the real picture. Networks such as DLSS guess more detail, and need hardware of one maker

## Reflections

* **Considered**: planar reflections, which only work for flat floors and draw the scene twice, and screen-space rays ([Stachowiak 2015](https://www.ea.com/news/stochastic-screen-space-reflections), [FidelityFX SSSR](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/stochastic-screen-space-reflections/))
* **Chosen**: rays in screen space, in a direction picked from the normals that the viewer can see ([Dupuy and Benyoub 2023](https://arxiv.org/pdf/2306.05044)). Rays take up to 48 growing steps and find the exact hit by halving. Half of the pixels follow a ray in each frame, in a checkerboard. A filter shares rays between similar neighbors and adds up frames. Where no ray hits, light probes answer, and the sky where they see it
* **Speed**: reading the depth buffer all over the screen takes most of the time. Rays from surfaces with a roughness above 0.1 look at a copy with one pixel of every 4x4 once their steps are longer than 8 pixels, and at the depth buffer itself where that shows something in the way. A ray that is far behind something, and was before, does not look for an exact hit, unless it was in front of everything halfway there. Among leaves, that search was most of the work, and nearly always in vain. Pixels without a ray do not take up room in the groups that the GPU works on
* **Verified**: pictures of seven places in a jungle, a house, and the showcase are as close to rays with 384 steps as before: from 0.3 dB further to 0.7 dB closer. Two shortcuts that looked harmless were not: without the look halfway, or without taking the end of a step as a hit if it is close behind a surface, leaves lost up to 2 dB
* **Tried and dropped**: one loop for steps and halving, so that rays do not wait for each other. It was not faster, because all of them wait for memory
* **Why**: rays reflect moving objects without any preparation, and the fallback keeps the sky out of closed rooms
* **Limits**: things outside the screen or behind other things only show as the blurry reflection of the probes. Surfaces rougher than 0.6 always use probes and the sky. See-through surfaces do too. Steps are at fixed places, so very thin objects can be missed. A depth pyramid would fix that

## Fog

* **Considered**: volumes of fog cells ([overview](https://gamedeveloper.com/programming/atmospheric-scattering-and-volumetric-fog-algorithm-part-1)), which can show light shafts, and a full model of the atmosphere ([Hillaire 2020](https://diglib.eg.org/handle/10.1111/cgf14050))
* **Chosen**: fog whose density falls exponentially with height, which has an exact sum along each ray. Its light is the blurred sky at the horizon, plus a glow around the sun (Henyey-Greenstein)
* **Why**: almost free, and distant land blends into any sky image
* **High above it:** the limits that keep numbers small enough for a float are on the density, and the sum along the ray follows from that. Before, the density at the camera had a limit of its own, and from more than 50 falloff lengths above, the thinnest fog hid everything
* **Limits**: no light shafts, and shadows do not reach into the fog

## Glow

* **Chosen**: a pyramid of 7 smaller pictures, made with 13 samples each and combined with a 3x3 tent ([Jimenez 2014](https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare/)). In the first step, single bright pixels count less, which stops flicker
* **Why**: wide and stable, and costs about 0.1 ms. The glow is mixed in instead of added, so it does not brighten the picture

## Transparency

* **Considered:** sorting objects, which fails when they overlap or cut through each other; weighted blending ([overview by Pettineo](https://therealmjp.github.io/posts/weighted-blended-oit)), which gets less exact as surfaces get more solid; moment-based blending ([Münstermann et al. 2018](https://cg.ivd.kit.edu/publications/2018/mboit/Muenstermann2018-MBOIT.pdf)), a better estimate at 2.6 to 5 times the cost of plain blending; and storing every surface to sort them at each pixel ([costs compared in LucidRaster, 2024](https://arxiv.org/pdf/2405.13364))
* **Chosen:** lists of all see-through surfaces at each pixel, sorted when they are combined. The result is exact, so an agent never has to think about drawing order. They are lit by the same shader code as solid surfaces, with shadows
* **Memory:** 16 bytes per surface and pixel, with room for 4 on average, and only once a scene needs it. The GPU counts what it would have needed, and the lists grow within a few frames
* **Cutouts:** a separate shader, so that solid meshes keep the fast depth test. Smaller versions of the image are adjusted so that leaves do not get thinner far away ([Castaño 2010](http://the-witness.net/news/2010/09/computing-alpha-mipmaps/))
* **Shadows:** see-through casters fill a share of the shadow map's texels, which soft shadows then average
* **Limits:** no refraction, no colored shadows, and no ambient occlusion on see-through surfaces. Their shadows are grainy until there is temporal anti-aliasing. At most 8 million stored surfaces and 32 layers

## Glass that bends light

* **Considered:** moving the picture along the normal, as in most games; two refractions with a guess of the thickness, as in [Filament](https://google.github.io/filament/Filament.md.html); two refractions through the real far side, which is drawn first ([Wyman 2005](https://history.siggraph.org/?p=113948)); and ray tracing, which is ruled out
* **Chosen:** Wyman's. A pass draws depth and normal of the nearest far side of all glass that bends light. Light is followed to it in at most 8 steps, bent again, and followed to what the depth buffer says is behind in 4 more. A test compares four ellipsoids with exact results
* **Before:** a guess of the far side from how much the surface curves at each pixel. That was fine for a ball, but tore the picture to pieces behind anything else, such as a head
* **Total reflection:** where light leaves at a flat angle, a share of it by Fresnel's equations is thrown back inside, and once is enough
* **Sparkle:** how far apart neighboring pixels look decides which level of the picture copy they read. Glass is always drawn with all triangles of its mesh, because it enlarges every dent
* **Sheets and hollow things:** a mesh without a far side, or one much deeper than its `thickness`, acts like a pane
* **Rough glass:** both sides together spread light by about 1.4 * (index - 1) times the slope of the surface, a simple form of [de Rousiers et al. 2011](https://inria.hal.science/inria-00545955v5). The blur is a level of the picture copy, with a random offset that the antialiasing smooths
* **Overlaps:** glass subtracts the straight background and adds the bent one, so other see-through surfaces keep their place in between
* **Limits:** only one object thick: glass behind other glass that bends light only reflects. Only what is on the screen, which is continued a little beside it. The rest comes from light probes and the sky. A picture that is split by `compare` draws a side with such glass in its whole width

## Animated meshes

* **Considered:** moving vertices in every vertex shader, or once per frame in a compute shader ([Wicked Engine](https://wickedengine.net/2017/09/skinning-in-compute-shader), [Khronos tutorial](https://docs.vulkan.org/tutorial/latest/Advanced_glTF/Skeletal_Compute_Skinning/03_compute_skinning.html))
* **Chosen:** a compute shader that writes the moved vertices behind those of all meshes. The other passes draw them like any mesh, and the pose of the last frame gives exact motion for antialiasing
* **Weights for text rigs:** each vertex follows the nearest bones, measured in radii of the bone. Spreading weights as heat over the surface ([Baran and Popović 2007](https://people.csail.mit.edu/ibaran/papers/2007-SIGGRAPH-Pinocchio.pdf)) also works when limbs are close together, but needs clean, closed meshes and a solver
* **Limits:** at most 4 bones move a vertex. Joints that twist far get thin, as always when matrices are averaged. Animated meshes do not change bounced light

### Blend shapes

* **Order:** they move vertices before the bones do, as [glTF](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html) demands. Normals become one unit long again afterwards
* **Considered:** one step for each shape that is in use, with changes for all vertices ([Khronos tutorial](https://docs.vulkan.org/tutorial/latest/Advanced_glTF/Morph_Targets_Facial_Animation/01_introduction.html)), or only the vertices that move, sorted by shape or by vertex (Unity has [both](https://docs.unity3d.com/ScriptReference/Mesh.GetBlendShapeBuffer.html)). Turning shapes into many small bones is faster still ([Compressed Skinning for Facial Blendshapes](https://arxiv.org/abs/2406.11597)), but only comes close to the original, and needs a solver that runs beforehand
* **Chosen:** only what moves, sorted by vertex, in the same compute shader as the bones. Each vertex adds up its own changes, so nothing has to wait for the shape before it, and a shape without weight costs one comparison. A change takes 16 bytes, with half floats: most changes are small, and half floats are most exact near 0
* **Measured:** a face of 71,000 vertices with 25 shapes keeps 23% of the changes in its file. Three such characters with 20 shapes that change in every frame take 0.6 ms on a GTX 1080 and 3.8 ms on a UHD 770, for this frame and the last one. Four with 4,600 vertices and 175 shapes take 0.05 and 0.2 ms. Their shadows have to be drawn again too, like those of anything that moves
* **Limits:** without normals in the file, light does not follow the form. Tangents only turn with the normal. Of shapes with steps in between, which only `.fbx` files have, just the last one is used. Simpler levels are chosen for the mesh at rest

## Culling

* **Considered:** testing on the CPU, or in a compute shader that writes draw commands
* **Chosen:** the CPU tests the sphere around every instance against the view of the camera and of every shadow map. Each view gets its own list of visible instances, which shares one vertex shader and one buffer with the others. Things smaller than half a pixel, or 1.5 texels of a shadow map, are left out
* **Why:** the lists are needed on the CPU anyway to group the draws, and 6000 trees with 1000 triangles take 1.1 ms in the G-buffer and 0.7 ms in 4 shadow maps on a GTX 1080
* **Animated meshes:** each bone has a box around the vertices that follow it. The sphere goes around those boxes after the bones have moved them, so a body that physics carries far away from its entity is still found. Before, the box at rest was made larger by half its diagonal, which was too small for such a body and too large for all others: the brawler now draws 20% fewer triangles
* **Shadows:** a directional light has no near limit, because something outside the picture and close to the sun can still cast a shadow into it
* **Limits:** with far more than 10,000 instances that move, a compute shader is the better choice

## Many copies of the same meshes

A forest of 5.8 million plants took 2.4 GB of graphics memory, because each part of each mesh had two matrices for every plant.

* **Considered:** a fixed amount of memory for what is near, with a coarse version that is always there ([Karis et al. 2021, Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf)), clusters that the GPU chooses ([Haar and Aaltonen 2015](https://advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf)), and plants that the GPU places from maps ([van Muijden 2017](https://www.guerrilla-games.com/media/News/Files/GDC2017_VanMuijden_GPUBasedProceduralPlacementInHorizonZeroDawn.pdf))
* **Chosen:** one tree of tiles for everything. `CopyTiles` sorts copies along a curve (Morton 1966), in clusters of 64 and pages of 1024. A tile is left out, loaded, and released as a whole. A copy takes 16 bytes, and all parts of a mesh share it
* **Layers:** the first one has every 64th copy, and each of the next three has three times as many as all before. Far away, only the first ones are needed, and nothing is stored twice
* **Thinning:** where copies are smaller than 4 pixels, fewer of them remain, and those grow, so that together they cover as much. Each one shrinks before it goes, so nothing pops
* **Memory:** `CopyStore` keeps at most 128 MB of pages. If that is not enough, copies are thinned closer to the camera
* **Choice:** the CPU walks through the tree, and planes of the view that a tile is inside of are not tested again for its children ([Assarsson and Möller 2000](https://doi.org/10.1080/10867651.2000.10487517)). With many triangles, `cull_copies.comp` tests single copies, for the camera and for shadow maps
* **Ground cover:** `ground_cover` has the same tiles, but `grow_copies.comp` fills a page when the camera gets near. Only the settings, and a small map of where it grows, are stored. The CPU has the same formula, for mirrors and tests. Light probes leave it out
* **Limits:** at most 2 million pages on one landscape. Copies stand upright, and cannot move

## Loading while the game runs

* **Chosen:** images, meshes, and files with copies load side by side in the background. In real time, nothing waits for them after the first frame of a scene: something is drawn once all of its files are there. Films, captures, and tests wait, so they always show everything
* **Images:** `TextureStore` first sends a version with at most 512 pixels along each side, and then the rest in pieces of 2 MB, 12 MB in each frame. The memory for these pieces is used again, because getting some from the driver takes 3 to 12 ms while other threads are busy, and is given back one piece per frame
* **How many:** 65,536 images at the same time. There were 4096, and all others were white
* **Room:** images may take what is left of 85% of the memory that the driver offers. If they need more, the largest ones lose their largest version, instead of ending the program
* **Room in the first frames:** it is only 65% then, because shadow maps, light probes, and lists of copies come after the images. The `resident` scene of `benchmarks/journey` needed 0.8 GB for them, and stopped in its second frame on a GTX 1080 with 8 GB. After 16 frames, images may grow
* **Getting smaller:** an image and its smaller version are both in memory for 8 frames. If all images did that at once, it took the last memory, so now all smaller versions of 8 frames together take at most a sixteenth of the room. If an image still does not fit, it is made smaller at once, and if there is no memory at all, one image goes for a few frames
* **Meshes:** if all of them need less than 512 MB, they are always there. Otherwise, `MeshStore` only has the levels that the camera needs, from a third closer on, so that nothing changes visibly when a better one arrives. It sends 24 MB in each frame, what looks worst first. New meshes are there at once in the level that they need
* **Order in a mesh:** vertices and triangles are sorted from the simplest level to the best one. A level only needs what comes before it, so detail that is not needed anymore is cut off at the end, and nothing is sent again
* **Room for meshes:** at most 45% of the memory that the driver offers. It is taken once for a scene, because a buffer that grows needs memory for the old one and the new one at the same time, and that ended the program. If all blocks are taken, the gaps between them are closed in place. If the room is not enough, every mesh is allowed to be off by more pixels, until all of them fit. Detail that nobody needs stays until something else needs its place
* **Considered for meshes:** pages of clusters as in [Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf). They also help with single meshes that are both near and far, but need another way to draw everything. Whole levels are enough for many plants, and all shaders stay the same
* **Finished meshes on disk:** meshes with their levels are kept in the cache, so that they are only made at the first start
* **Release:** what nothing has used for 10 seconds is dropped, the oldest first, as soon as it takes more than 1 GB
* **What it brought:** `benchmarks/jungle` with 146 million different triangles did not fit into the 8 GB of a GTX 1080. Now it takes 4.4 GB, and shows its first picture after 4 seconds, from the second start on
* **Limits:** a mesh with a file of `copies`, and one that bends light, is always there with all its detail. Skies, sounds, and shaders still load at once. The first time an image is used, it is compressed, which takes much longer than later on

## What is hidden behind other things

* **Considered:** occlusion queries, which answer a few frames late, and a pyramid of depth values that a compute shader asks, once or twice per frame ([vkguide](https://vkguide.dev/docs/gpudriven/compute_culling/), [VTK](https://www.kitware.com/webgpu-occlusion-culling-in-vtk/))
* **Chosen:** twice. First, everything is drawn that the depth of the last frame does not hide. Then the pyramid is made from this depth, and the rest is asked again. So nothing is ever missing, also when the camera jumps, and the picture is the same with and without it. A test checks this for every pixel
* **Bounds:** the rectangle around a sphere on the screen, after [Mara and McGuire 2013](https://jcgt.org/published/0002/02/05/)
* **When:** only if the camera would get more than 300,000 triangles. Below, making the pyramid takes longer than drawing them. Still pictures do without it, because the order in which the GPU finds things could change single pixels
* **Cost:** nothing that can be measured on a GTX 1080 in the sample games. On a UHD 770, the G-buffer of `rally` goes from 10.2 to 5.9 ms, and that of `drone` from 9.5 to 6.3 ms, at 960x540
* **Limits:** shadow maps still draw everything

## Levels of detail

* **Considered:** clusters of triangles that are chosen one by one, as in [Nanite](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf), a few simpler versions of the whole mesh, both drawn with noise for a moment while one replaces the other ([dithering in Cesium](https://cesium.com/blog/2022/10/20/smoother-lod-transitions-in-cesium-for-unreal/)), and vertices that move until a simpler version fits
* **Chosen:** the last. All of it is Kiln's own code. The ideas come from [progressive meshes, Hoppe 1996](https://www.cs.princeton.edu/courses/archive/fall10/cos526/papers/hoppe96.pdf), where every simpler version comes from moving vertices onto their neighbors, so that the way back is known, from [Hoppe 1997](https://www.cs.princeton.edu/courses/archive/spr01/cs598b/papers/hoppe97.pdf), where parts of one mesh have different detail, and from [progressive buffers, Sander and Mitchell 2005](https://cse.hkust.edu.hk/~psander/docs/progbuffer.pdf), where the vertex shader does the moving, depending on the distance. Dithering draws both versions at once, and does not help shadows
* **Versions:** up to 8, each with half of the triangles of the one before. A simplifier moves vertices onto neighbors, the least harmful first. How much harm that does is measured with quadrics ([Garland and Heckbert 1997](https://www.cs.cmu.edu/~garland/Papers/quadrics.pdf)), also for normals and images ([Hoppe 1999](https://www.hhoppe.com/newqem.pdf)). It remembers where every vertex went. All versions use the vertices of the whole mesh, so they work for animated meshes too
* **Sliding:** every vertex knows the one that it moves to, and the error of the first version without it. The vertex shader moves it there while the allowed error at its own distance goes from 80 to 100% of that. When the simpler version takes over, the triangles that it does not have are flat, so nothing can jump: a test draws the version before instead, and gets the same picture, apart from rounding
* **Regions:** a mesh with more than 2048 triangles is cut into halves again and again, down to 1024 triangles. Each region has its own version. The place of a vertex only depends on its distance, and not on the region, so there are no cracks between them, and nothing has to hide any
* **Which one:** the simplest whose error is below 0.7 pixels. Shadow maps use the same rule with their own rounded place of the camera
* **Shadows of simpler surfaces:** in a hollow, a simpler surface is in front of the finer one, and its shadow would fall on it. So a point is lifted off its surface by the error that the shadow map may have there, before it is compared. That makes thin shadows, such as those under the boards of a wall, lighter, so it only happens where the map can have a simpler version of that mesh. For this, the G-buffer keeps the error of the first simpler version in 4 bits next to the roughness, which has 11
* **Smaller vertices:** 32 instead of 48 bytes, with the slide in them. Normals and tangents are two numbers each ([Meyer et al. 2010](https://doi.org/10.1111/j.1467-8659.2010.01737.x))
* **Weight of normals:** with 0.6, separate statues look as good for the same number of triangles as before (49.4 dB from the picture with all triangles, with 445,000 added up over ten distances, and before 49.8 dB with 465,000). With 0.8 and 1.2, it is about 583,000 and 765,000 triangles, for 50.4 and 51.8 dB
* **Cost:** at 1920x1080 on a GTX 1080, in milliseconds. The canyon is one mesh around the camera. The statues are 126 with a million triangles each

| Scene | Triangles drawn | G-buffer | GPU | CPU |
|---|---|---|---|---|
| Canyon, 8 million triangles | 8.0 to 0.6 million | 3.65 to 0.80 | 10.5 to 7.5 | 0.17 to 0.25 |
| Statues | 5.05 to 4.94 million | 1.32 to 1.50 | 7.5 to 7.7 | 0.22 to 0.44 |

On a UHD 770, the canyon goes from 92.6 to 68.9 ms, and the statues stay at 69 ms

* **In a real scene:** the first 25 seconds of the walk through `benchmarks/jungle` with 25% of its plants draw 6.9 instead of 9.0 million triangles. The G-buffer takes 3.9 instead of 4.4 ms, and meshes need 440 MB less graphics memory. The whole frame stays at 28 ms on the GPU, because light and water take most of it. The CPU needs 6.8 instead of 6.1 ms
* **Jumps:** when a statue 15 meters away changed its version, the picture changed 28 times as much as with a usual step of half a millimeter. Now the largest change is a quarter of that, and no larger than those between two switches before
* **Loading:** the first time, making the versions of the canyon and of the statues takes 31 instead of 28 seconds, and 5.4 instead of 3.6. After that, they come from the cache
* **Meshes that take turns:** a game can have its own simpler mesh for the distance, or a picture of a tree, and no vertex of one fits the other. There, `dissolve` draws both with complementary noise, as in the article about Cesium above. Both calculate the same share from the distance, so no pixel has both or none. `only_shadow` lets one mesh cast the shadow for all. Otherwise the shadow changes too, and for many trees at once, because shadow maps follow the camera in steps. With a still camera in `benchmarks/tree_road`, and distances that grow by half in 3 seconds, the average of 8 by 8 pixels changed by up to 63 of 255 from one frame to the next. Now it is up to 5, as without any change of distance. Seen from above, it costs 1 ms of 15 on an RTX 4070 Laptop
* **Limits:** scenes with little geometry do not get faster, whatever their light costs. Grass and other crowds, and landscapes, still change at once. If a better version is not in graphics memory yet, it also shows up at once when it arrives. A mesh is loaded with all of its regions, so one that is around the camera needs memory for all of its detail
* **Before:** up to 5 versions with 40% of the triangles of the one before, made by [meshoptimizer](https://github.com/zeux/meshoptimizer). 4096 roller coaster rails with 40,000 triangles each took 75.4 ms without any, and 27.1 ms with them on a GTX 1080, and 538 and 194 ms on a UHD 770

### Sharing vertices

* **Stored once:** triangles share vertices through a list of numbers. In 1834 models with 167 million triangles, at most 0.4% of the vertices of a game are there twice. Where triangles need another normal or place in the image, they need another vertex
* **Considered:** triangle strips, where each number after the first two makes a triangle ([Evans et al. 1996](https://www.cs.umd.edu/gvil/papers/av_ts.pdf)), and a better order of separate triangles. GPUs share the vertices of triangles that are drawn soon after each other, and today do so in small groups ([Kerbl et al. 2018](https://doi.org/10.1145/3233302))
* **Strips:** they need 1.6 to 1.8 numbers for each triangle instead of 3, but do not save vertices. For meshes of the jungle in a test without the rest of Kiln, a GTX 1080 takes 5 to 16% longer with them, and a railing of small pieces takes 2.3 times as long. A UHD 770 gets 3 to 4% faster
* **Chosen:** separate triangles, sorted so that those that share vertices follow each other, in all levels of all meshes. Before, plants, small meshes, and meshes with less than 300 triangles were not sorted. In that test, the vertex shader now runs 1.30 instead of 1.42 times for each triangle of the jungle's middle levels
* **Gain:** small. In the house at 1920x1080 on a GTX 1080, shadows take 5.4 instead of 5.8 ms, and the G-buffer 1.73 instead of 1.78 ms. The jungle takes as long as before on both GPUs, because vertices are not what it waits for
* **Not done:** numbers with 16 bits. They take half as much memory at the same speed, but only fit meshes with up to 65,536 vertices. In the jungle, that is 35 of 600 MB, and each pass would have to draw both kinds

### Grass, leaves, and other crowds of small pieces

* **Problem:** a simplifier merges neighbors, and the blades of a tuft of grass have none. It also only sees how far the planes of triangles move, so a blade could lose centimeters of its thin tip for an error of less than a millimeter
* **Chosen:** the idea of [Cook et al. 2007](https://graphics.pixar.com/library/StochasticSimplification), made once when a mesh is loaded: simplify every piece by itself, then leave out more and more pieces, and widen the others so that the surface stays as large. Pieces that have grown together at the root are cut apart first
* **Error:** the distance from every point to the simplified piece, and for a piece that is left out, the distance to the nearest one that stays. A thin piece counts for less, because it changes less of the picture. Kiln makes these levels and the usual ones, and keeps those that need fewer triangles over all distances
* **Thin pieces stay thin:** a blade that is much thinner than a pixel only tints what is behind it. The first version let a blade grow until its edges had moved by the allowed error, which is up to 1.4 pixels of width with the usual 0.7, and the last level of a tuft of long grass had 2 of 28 blades, each 13 times as wide. From 40 meters on these showed as single strokes against the hills. Now what a long piece gains in width counts 4 times, so it stays below about a third of a pixel, and that level is gone. Long Carry, with 104,000 tufts, draws 3.7 instead of 3.4 million triangles, in 14.7 to 14.9 instead of 14.5 ms on a GTX 1080 at 1920x1080. Pieces that are not long, such as leaves, are as before
* **Two sides:** a flat blade is two triangles with the same corners. They stay 1.5% of their width apart. With less, the depth of far blades is not exact enough and their backs show, and with more, one can see in between
* **Cost:** a meadow of 70,000 tufts with 750 to 820 triangles each on a GTX 1080 at 1920x1080 went from 30 to 4.7 million triangles, and from 28.7 to 14.1 ms for the whole frame, together with what is below about landscapes and copies
* **Limits:** grass gets 2 to 7% darker than with all triangles, the most at about 25 meters, because simple blades have thinner tips. Animated meshes do not get these levels

### Blades that the GPU makes

* **Idea:** a blade is a curve with a width, so a vertex shader can make it from a few numbers, as in [Jahrmann and Wimmer 2017](https://www.cg.tuwien.ac.at/research/publications/2017/JAHRMANN-2017-RRTG/). The fields of Ghost of Tsushima also have blades that are generated and animated one by one ([Wohllaib, GDC 2021](https://gdcvault.com/play/1027214/)). The code is our own
* **Chosen for `grass`:** tufts of up to 32 blades, which are copies of one mesh, so placing, culling, and levels work as for `ground_cover`. The mesh only has the number of each blade, its root, and how far up a vertex is. `grass.glsl` makes the rest: a curve with three points that keeps its length in the wind, the height of the ground below each root, and what blades around the same point have in common
* **Levels:** a blade has 7 triangles, then 3, then 1. Vertices slide between these, so nothing jumps. Where a blade would be thinner than a pixel, fewer are left, and those are wider. The ones that go get thinner first. A meadow is as bright as with all blades, within 20% in a test at 6, 20, and 60 meters
* **Thin strips:** one that is seen from its edge turns up to three quarters of the way toward the camera, or it would flicker
* **Light:** the normals of blades lean toward the sky, the more the farther away they are, because light also comes from the blades around. Reflections are only a quarter as strong, because most of what a blade would mirror is behind others. Without that, a field in front of the moon looked frosty
* **Shining through:** a finish of its own, `leaf`, which also works for the leaves of trees. Light from behind leaves the front, most of it straight on, and in more of the color of the leaf. Shadow maps look on the side of the leaf that the lamp is on
* **Limits:** light probes and live mirrors do not see this grass, and nothing pushes it aside

## Shaders of games

* **Considered:** graphs of nodes as in Unreal and Unity, whole shaders written by the game, and functions that are put into the shaders of the engine, as in [Godot](https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/spatial_shader.html) and [Unity's surface shaders](https://docs.unity3d.com/Manual/SL-SurfaceShaders.html)
* **Chosen:** functions in GLSL. Agents write text better than graphs, and a function works in all passes: color, shadows, see-through surfaces, and motion. The game needs to know nothing about the inside of Kiln, which can change
* **Compiler:** [glslang](https://github.com/KhronosGroup/glslang), which already compiles Kiln's own shaders, is now also in the program. It adds about 2 MB. Each function takes some 10 ms, once per file
* **Motion:** the vertex function also runs with the time of the frame before, so antialiasing and motion blur know how things move
* **Slopes of noise:** bumps need to know how noise rises. Looking at it in four places is the simple way, and with several layers of noise this was most of the G-buffer pass in `games/reef`. The exact slope comes from the same eight corners ([Quilez, Noise derivatives](https://iquilezles.org/articles/morenoise)). `random3` mixes three numbers at once ([Jarzynski and Olano 2020](https://jcgt.org/published/0009/03/02/))
* **Limits:** light probes and mirrors ignore shaders. There is one image per material, and no functions for lights

## Decals

* **Considered:** meshes that lie on a surface, boxes that are drawn over the G-buffer ([Unreal](https://dev.epicgames.com/documentation/unreal-engine/decal-actors-in-unreal-engine)), and a list for each tile that the G-buffer shader goes through, as in [clustered rendering](https://advances.realtimerendering.com/s2016/Siggraph2016_idTech6.pdf)
* **Chosen:** the list, with the same tiles and shells as for lights. The surface is still known then, so bumps add up correctly, their order is fixed, and a mesh can refuse decals. There are also none of the wrong pixels at edges that boxes have: how large the image is at a pixel is calculated from the surface, not from neighbors on another one
* **Cost:** nothing that can be measured without decals. 100 decals that cover the picture twice add 0.4 ms on a GTX 1080 and 3.6 ms on a UHD 770, at 1920x1080
* **Limits:** not on see-through surfaces, and not in light probes or mirrors

## Landscapes

* **Considered:** quadtrees with morphing between levels ([CDLOD, Strugar 2010](https://github.com/fstrugar/CDLOD)), rings around the camera ([geometry clipmaps, Losasso and Hoppe 2004](https://www.hhoppe.com/geomclipmap.pdf)), and square parts with fixed levels and strips that hide the gaps between them (Ulrich 2002, described in this [tutorial](https://www.cs.cit.tum.de/fileadmin/w00cfj/cg/Research/Tutorials/Terrain.pdf))
* **Chosen:** square patches of 64 by 64 squares that all share the same triangles. The vertex shader reads their heights, 2 bytes per point, from one buffer. Patches come in 4 sizes, and each can leave out points, up to 15 of 16
* **Which one:** for every patch, Kiln measures how far each version is from the real ground. The picture gets the simplest one that is off by less than 1.4 pixels at its worst point. Before, distance alone decided, and far ridges turned into saw teeth: Long Carry was 33.5 dB from a picture with all triangles, and is 51 dB now
* **Cost:** one landscape of 4097 by 4097 points took 6.7 GB of memory and 5.2 seconds to load and draw 60 frames, and takes 0.22 GB and 1.3 seconds now. It takes 0.3 ms of CPU time per frame, and one of 1025 by 1025 takes 0.2 ms
* **Layers:** the weights are sharpened by the brightness of each layer, so gravel sticks out of grass at the border. Far away, a second, larger and turned copy of the image hides the repetition
* **Order:** the nearest things are drawn first, and land after everything else, so that hidden land is not shaded. With three landscapes behind each other, each pixel of land is shaded 1.2 times. It was 5.8 times before
* **Limits:** patches switch without morphing, and steep cliffs stretch their images

## Water

* **Considered:** waves from a Fourier transform ([Tessendorf 2004](https://jtessen.people.clemson.edu/reports/papers_files/coursenotes2004.pdf), as in [GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves)), a sum of single waves, and moving noise. [Darles et al. 2011](https://arxiv.org/pdf/1109.6494) and [Gamper 2018](https://www.cg.tuwien.ac.at/research/publications/2018/GAMPER-2018-OSG/GAMPER-2018-OSG-thesis.pdf) compare them
* **Chosen:** a Fourier transform, with about 14,000 waves in 4 sizes. The CPU makes all of them, and the GPU only adds them up. So scripts and floating things know the 128 highest ones in the same tick, without reading back from the GPU, and the same on every machine. All others together move the surface by a few centimeters in waves of 2 meters. Before, there was a sum of 192 waves, which looked too smooth and too much alike, for the same time on the GPU
* **Waves:** heights follow measurements of the North Sea (JONSWAP, Hasselmann 1973) for the wind and the open water, and directions those of [Hasselmann, Dunckel, and Ewing 1980](https://doi.org/10.1175/1520-0485(1980)010<1264:DWSODJ>2.0.CO;2). Waves shorter than 30 cm get steeper with more wind, so that slopes vary as much as Cox and Munk measured in 1954 from the glitter of the sun
* **The longest waves** are 48 at places between those of the transform's grid at first, and then moved onto it. A grid alone has only a few waves there, all at the same angles
* **Time:** every wave repeats a whole number of times in 512 seconds, which changes its speed by less than people notice. The GPU counts turns in whole numbers of 32 bits, which start again without an error. So waves are as exact after days as at the start
* **Drawing:** each size repeats after a tile of 256x256. One group of a compute shader transforms a whole line in its own memory, in 4 rounds of 4 numbers at a time ([Cooley and Tukey 1965](https://doi.org/10.1090/S0025-5718-1965-0178586-1)): first the 81 lines that have waves, and then all columns. What comes out are real numbers, so two results share a complex number, and 4 transforms give height, motion to the sides, slopes, stretch, and curve. A grid that is finer near the camera moves with them. Slopes come from the images at each pixel, and those too small to see become roughness
* **Foam:** where waves of all sizes together push the surface together. How much of the sea it covers follows [Monahan](https://doi.org/10.1175/1520-0485(1980)010<2094:OPLDOO>2.0.CO;2) for the wind. Behind large waves it stays and fades. This is found by transforming the waves of 8 moments of the last 2.8 seconds, two in each complex number, so that pictures do not depend on what was drawn before
* **What foam looks like:** lines of bubbles between holes, from distances to random points ([Worley 1996](https://doi.org/10.1145/237170.237267)), which are drawn once at the start. Each texel has how much foam there must be before it is covered, so holes grow while foam fades. Far away, larger holes take over from those too small to see
* **Light through crests:** the higher a place, and the more it faces away from the sun, the more light comes through toward a camera that looks at the sun
* **Light:** what is below is looked up where the bent light comes from, and loses its colors with the way through the water. Reflections come from the screen if possible
* **The net of light on the ground:** waves collect light like lenses. For each place on the ground, three steps look for the place on the surface whose bent light lands there. How much closer together neighboring light gets on the way gives the brightness, separately for red, green, and blue, which bend differently. Before, only the curve of the wave straight toward the sun counted, which gave soft spots but never the thin, crossing lines. Where light arrives from several places at once, only one of them counts. The net fades with depth, because the sun is a disk and water is never quite clear
* **Light on the way down:** below the surface, the light of the sun and the sky loses its colors with depth: half of what a straight look through as much water loses, because the rest only changes its direction. So red things turn grey and then blue. Lamps are already down there, and show the colors that the sun does not
* **Water shines on what is in it:** it glows in all directions, so nothing below the surface has a black shadow. More of this light comes from above than from below, and corners get less of it
* **See-through things, particles, and swarms that glow** are drawn after the water, so they work out by themselves how much of their light gets through. Before, a jellyfish was as bright far away as it was near
* **What water hides is not drawn:** less than 0.4% of any color gets through about three times the `clarity` of the water, and a camera below the surface draws no meshes that are farther away. This only counts with one water in the scene. In `games/reef`, it leaves out only 1% of the triangles, because little is that far away
* **Bent light at the edge of the picture:** what is outside is not known. The closer the edge, the less light bends, by at most 30% of the way there. Repeating the last row made streaks and a hard line in the water in front of the camera, and so did squeezing everything into the last few rows. The light goes down to the depth of the ground that is seen straight, because the length of the straight way is far too much at flat angles
* **Things in front of water:** where bent light comes from can be hidden by a branch above the water. The color is then a mix of what is seen around the branch: up, down, and to both sides, most of it from where the branch ends first, and mirrored there. Before, light did not bend for these pixels, so the water had a second, brighter or darker branch beside the real one. With only the color at its edge, there were streaks
* **Simplified:** the color is that of the straight way through the water, although bent light takes a shorter one
* **Speed:** the depth of the surface is drawn first, so that [shadow tiles](#shadows) can find out where the edges of shadows are on it. Before, each pixel of the water ran the whole search for soft shadows. All pixels first step along their reflections, and then look for the exact hit together, because a GPU repeats that part for every step at which one of a group of pixels hits something. Shaders read single numbers of a water from its buffer: a copy of all of them took 0.2 to 0.4 ms
* **Verified:** pictures of a lake by day, a lake at night with 6 lamps, a jungle, and a camera under water differ by 59 to 71 dB from before. The shadows alone make that difference
* **Tried and dropped:** 24 longer steps for reflections, which looked the same as 14 and took 2 ms more on a GTX 1080. The nearest or farthest depth of small tiles for these steps, which saved nothing. Drawing near waves first, because hardly any are hidden
* **Limits:** a change of the wind makes all waves again, which takes about 2 ms on the CPU. Waves do not get lower or slower toward the shore, or bend around things. Mirrors and light probes do not see water. Light that lamps send through water only loses its colors between the thing and the camera
* **Cheap water:** materials with `waves` stay. They tilt a flat surface with 7 sizes of noise, each moving at the speed that waves of its length have in deep water

## Rings from water that flows into a lake

* **Chosen:** a map of heights around each `water` that a `fluid` reaches, 256 by 256, which follows the wave equation. Drops that cross the surface push it down. Only its slopes are used: they tilt the light on the surface, which itself stays flat there
* **Which drops push:** every 16th, for the whole lump around it. With all of them, the pushes even out, and there is a single long swell in place of rings
* **Size:** 6 to 16 meters wide. On a larger water, the map follows the camera
* **Limits:** rings are at most 4 cm high, do not come back from the shore, and do not move what floats. Only flowing water makes them, not things that fall in

## Water that flows

* **Considered:** heights of columns of water, which are fast, but cannot fall over an edge; particles that push each other (SPH, or position based), which need many rounds to keep their volume; and particles that carry the water through a grid, which keeps it from being squeezed. [Splash](https://github.com/matsuoka-601/Splash) and [this article](https://tympanus.net/codrops/2025/02/26/webgpu-fluid-simulations-high-performance-real-time-rendering/) show a grid with a weak pressure (MLS-MPM), which is the fastest, but bounces like rubber when a pool gets deep
* **Chosen:** particles and a grid with a real solution for the pressure. Particles keep how the speed changes around them ([APIC, Jiang et al. 2015](https://doi.org/10.1145/2766996)), so whirls last. The pressure never pulls, so water comes off a wall. There are 60 steps in a second, with 4 particles in each cell. Between steps, drops are drawn a bit further along their way
* **Volume:** particles slowly gather in some places, and a pool then loses height. A second solution moves them apart again ([Kugelstadt et al. 2019](https://animation.rwth-aachen.de/publication/0566/)). In tests, a pool ends up within a few millimeters of the height that its water should have. With only 4 particles, a cell inside of the water is sometimes empty by chance. It must count as water if those around it fill it, or its neighbors get squeezed into it
* **Walls:** a side of a cell can be partly open ([Batty et al. 2007](https://www.cs.ubc.ca/labs/imager/tr/2007/Batty_VariationalFluids/)), so walls do not have to follow the grid. What several bodies cover adds up, or water would leak where two blocks touch. A side that is less than 12% open is closed
* **Only where there is water:** the grid is cut into tiles of 4 x 4 x 4 cells. Those with water and their neighbors are listed in each step, and all other passes only work on that list. What the bodies cover is only calculated again near those that moved
* **Pressure:** each tile is solved in the fast memory of a compute shader, with 4 rounds at once, and neighbors take turns as on a chessboard. Three such turns are enough, because each step starts with the pressure of the last one. Both solutions, for the pressure and for the volume, run together
* **Drawing:** each drop is a ball in an image of distances. A [narrow-range filter (Truong and Yuksel 2018)](https://www.cemyuksel.com/research/papers/narrowrangefilter.pdf) turns them into one surface without mixing it with what is far behind. On a surface, the distances at both sides of a pixel even out, however flat it is seen. Where they do not, one side is something else, such as a drop in front of a pool, and counts less the more it differs. A hard limit let pools and drops mix along whole columns, which showed as bars below waterfalls. The filter reads every pixel: with every other one, odd and even pixels never mixed, and glints had a pattern of dots. That made no difference to the time in `games/cascade`. A second image sums up how much water there is. Deep inside, only a quarter of the drops are drawn, four times as thick. Drops that fall fast are drawn longer, so that they stay one stream. A film has the slope of what it is on, found from the depth of the picture, because so few drops make it lumpy. Where the slope changes a lot within a pixel, the surface gets rougher ([Tokuyoshi and Kaplanyan 2019](https://www.jp.square-enix.com/tech/library/pdf/ImprovedGeometricSpecularAA.pdf)), or single pixels flash The color, the reflections, and the bent light are those of [water](#water)
* **Foam:** a drop gets white where it is stopped, where it churns, and where it tears apart, and clears up again. This is the idea of [Ihmsen et al. 2012](https://cg.informatik.uni-freiburg.de/publications/2012_CGI_sprayFoamBubbles.pdf), but without particles of its own: foam is a number that each drop carries. Drops that fly alone are drawn small and white, unless they are at a wall
* **Cost:** the first version took 6.4 ms in `games/cascade`, and this one 0.6 ms, at 1920x1080 on an RTX 4070 Laptop. What helped most: half as many steps and drops, sums in packed integers, the pressure as above, and a surface and its light at half the size of the picture. Only refraction and edges have the full size. A detail of 5 cm instead of 4 is a part of it, so falling water breaks into drops a bit earlier
* **Limits:** no surface tension, and films that are thinner than a cell look rough. Water does not cast shadows or collect light on the ground. Several cameras see the same water only if their pictures have the same size

## Particles

* **Considered:** simulation on the GPU, which allows millions, and on the CPU. For light: none, light at every pixel, light at every vertex, and images with light from 6 sides ([Unity](https://unity.com/blog/engine-platform/realistic-smoke-with-6-way-lighting-in-vfx-graph)). [Larsson](https://www.cse.chalmers.se/~uffe/xjobb/Robert%20Larsson-Interactive%20Real-Time%20Smoke%20Rendering.pdf) compares ways to light and shadow smoke
* **Chosen:** simulation on the CPU in the fixed tick, so that runs repeat exactly and tests can read the result. Pictures that face the camera are sorted from far to near, and drawn once over the finished scene
* **Light:** measured at each corner, with one look at the shadow map. The pixel shader then treats the puff as a lumpy ball that is brighter toward the sun. The shape comes from noise, so no images are needed
* **Edges:** particles fade out where they would cut through something, and in front of the camera
* **Limits:** at most 4000 per emitter. Always in front of see-through surfaces, even if they are behind them. They cast no shadows, and leave no trace in motion vectors, so antialiasing blurs fast ones a little

## Swarms of particles

* **Considered:** keeping the state of every particle on the GPU and moving it in each frame ([Latta 2004](https://gamedeveloper.com/programming/building-a-million-particle-system)), and calculating each place from the time alone, which Latta calls stateless
* **Chosen:** the time alone. Nothing has to be stored, a still or a film is the same every time, and a game can jump to any moment. Drag, gravity, and wind have an exact answer. A particle that hits the ground finds that moment by halving the time 12 times, and starts anew from there with less speed, up to 4 times
* **Limits:** they do not hit anything but the ground, and if the entity moves, all of its particles move along. `particles` can do more, up to a few thousand
* **Turbulence:** sums of waves that neither gather nor thin out particles
* **Solid ones** are drawn into the G-buffer, so light, shadows, and fog treat them like everything else. Those smaller than a pixel are left out at random, so that the rest covers as much as all would. **Glowing ones** are made one pixel large and darker instead
* **Drawing:** one triangle around each circle, without instances and without a buffer of vertices. Streaks take two

## Tonemapping

* **Considered:** Khronos PBR Neutral ([specification](https://github.com/KhronosGroup/ToneMapping)), AgX, and GT7 ([SIGGRAPH 2025 course](https://blog.selfshadow.com/publications/s2025-shading-course/pdi/s2025_pbs_pdi_slides.pdf))
* **Chosen:** PBR Neutral. Colors come out as authored, so an agent can predict what a material value will look like
* **For films:** AgX, if a camera has a `film` component with `look` "film". The curve is a [polynomial fit](https://gist.github.com/Sam-Izdat/c1f7ea42a778a10754f1aa167ebf7f35) by Benjamin Wrensch, which is cheaper than a lookup table. AgX alone looks flat and leaves the rest to a look ([darktable manual](https://docs.darktable.org/usermanual/5.6/en/module-reference/processing-modules/agx/)), so contrast and saturation are raised a little
* **Streaks:** 40 samples to both sides of a small level of the glow, with a start that changes for every pixel. Fewer samples or a larger level show a row of copies of each bright point
* **Limits:** without `film`, very bright saturated colors fade less gracefully

## Exposure that adapts

* **Considered:** the average of the smallest version of the picture, which one lamp can change, and counting how many pixels are how bright, as [Unreal Engine](https://dev.epicgames.com/documentation/unreal-engine/auto-exposure-in-unreal-engine) and [Unity](https://docs.unity3d.com/Packages/com.unity.postprocessing@3.4/manual/Auto-Exposure.html) do
* **Chosen:** counting, in 128 steps of a fifth of a stop, at 256 by 144 places whatever the size of the picture. The darkest 30% and the brightest 10% do not count, and the middle of the picture counts up to four times as much as the corners
* **On the CPU:** the counts arrive three frames later, always the same number, so films are the same every time. The CPU then sets the exposure for the whole frame, because antialiasing and reflections also depend on it
* **Cuts and stills:** the first picture is drawn twice. The first one is only measured. This way no picture depends on what came before, at the cost of one long frame after a cut

## Depth of field

* **Considered:** a layered gather at half the size ([Jimenez 2014](https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare/)), diffusion and scattered sprites ([GPU Gems 3](https://developer.nvidia.com/gpugems/GPUGems3/gpugems3_ch28.html)), and tracing many lens rays ([overview](https://www.scitepress.org/Papers/2022/108398/pdf))
* **Chosen:** the gather. 64 samples on a spiral that turns for every pixel. Then an average of 3x3 hides the noise. What is in front of the focus and what is behind it are kept apart, because only the first covers sharp things
* **Size:** from the real numbers of a lens: `f_stop`, `focus`, and a film 24 mm high
* **Edges:** sharp things must not glow into the blur beside them, so samples count by how blurry they are, also in the 3x3 average. Beside a sharp edge at 64x64 pixels, this lowered the light that leaks over it from 11% to 7% at one pixel, and from 0.5% to nothing at two pixels
* **Limits:** at most 3.5% of the height of the picture. Very bright single points are limited, or few samples would find them and show a disk of dots. See-through surfaces have the blur of what is behind them

## Motion blur

* **Considered:** tiles with the fastest motion around them ([Guertin et al. 2013](https://research.nvidia.com/sites/default/files/pubs/2013-11_A-Fast-and/Guertin2013MotionBlur-small.pdf)), and its later refinements ([notes](https://gaukler.github.io/2025/12/09/notes-on-motion-blur-rendering.html))
* **Chosen:** tiles of 16 pixels, and samples along both the motion of the tile and that of the pixel. It runs after antialiasing, so its noise is not smoothed, but nothing smears twice
* **Limits:** at most 64 pixels. Turning things without a pattern, such as chrome balls, smear along their surface, although nobody could see them turn. Do not turn them

## Light shafts

* **Considered:** a grid of cells along the view ([Lords of the Fallen](https://de.slideshare.net/BenjaminGlatzel/volumetric-lighting-for-many-lights-in-lords-of-the-fallen)), extruded shadow maps ([NVIDIA](https://developer.download.nvidia.com/gameworks/events/GDC2016/Fast%20Flexible%20Physically-Based%20Volumetric%20Light%20Scattering%20-%20Notes.pdf)), and a radial blur of the screen ([GPU Gems 3](https://developer.nvidia.com/gpugems/GPUGems3/gpugems3_ch13.html))
* **Chosen:** 20 steps along each ray at half the size, with one look at the shadow map for each light and step. Other places in every frame, which antialiasing evens out. A grid would also serve see-through surfaces, but takes memory all the time
* **Next to lamps:** 20 places for each lamp, chosen by the angle that they are seen at from it ([Kulla and Fajardo 2012](https://doi.org/10.1111/j.1467-8659.2012.03148.x)). With even steps, few rays found the bright fog right next to a lamp, which showed as dots
* **Dust that is smaller than a step** turns into its average. A beam of 100 meters with few places met a cloud of dust in one frame and missed it in the next, so the fog in front of a driving car flickered between white and grey. That is also why there are 20 places for each lamp, where 10 were enough for a camera that moves slowly
* **Fog in front of those places:** from a formula for fog that gets thinner with height, without its clouds of dust, which even out over a distance. An array with the fog up to each of the 20 steps would include them, but reading it at places that are only known while the shader runs is slow. In `benchmarks/quick` on a GTX 1080, six lamps took 4.1 ms with the array, and take 3.4 ms with the formula. The sun alone took 1.9 ms, and takes 1.7 ms. The fog's clouds are only looked up where light of the lamp arrives, which is a small part of the places for a spot light
* **Orderly steps:** neighbors take turns with four places between two steps, and the filter that enlarges the result adds up all four. It is always two of the small pixels wide, so that each of the four counts the same. Between the nearest four pixels, they do not, and fine lines showed around lamps. This takes 0.06 ms more in `benchmarks/quick` on an RTX 4070 Laptop. A place of its own for each pixel took 7.4 instead of 5.7 ms outside of a house. A ray goes through the cascades of the sun in order, so it only looks for the next one when it leaves the last
* **Limits:** beams end at 120 meters. Only lights with shadows have them, but not area lights. They are not in front of see-through surfaces

## Mirrors

* **Considered:** a map of all directions around the thing in every frame, with rays corrected by the distances in it ([Szirmay-Kalos et al. 2005](https://diglib.eg.org/items/ca4aeaad-1547-49b5-beaa-05288ccfaddf)), and other shapes in place of the surroundings ([Popescu et al. 2006](https://www.cs.purdue.edu/xrlab/assets/pdf/popescuGemEG06.pdf))
* **Chosen:** the map. All 6 sides are drawn in one pass next to each other, with simple light and one look at each shadow map. Five steps along the ray find where it meets the surroundings
* **Limits:** one mirror at a time, the nearest one in view. It sees no see-through surfaces and no particles

## Text

* **Considered:** glyphs drawn at their exact size into an atlas, distance fields ([Red Blob Games](https://www.redblobgames.com/articles/sdf-fonts/)), and drawing outlines on the GPU with Slug ([overview](https://gabdube.github.io/articles/rust_slug/rust_slug.html))
* **Chosen:** exact-size glyphs on whole pixels. This is the sharpest option for small UI text, and the simplest
* **Limits:** every size in use takes atlas space, and text cannot be scaled smoothly or placed in the 3D world. Slug is the candidate if that is needed. No support for scripts that need shaping, such as Arabic

## Sound

Not rendering, but found and measured in the same way. All of it is our own implementation.

* **Filters** are state variable filters in the trapezoidal form, because their frequency can change with every sample without a click
* **Reverb** is a feedback delay network: 16 delay lines that feed each other through a [Householder matrix](https://ccrma.stanford.edu/~jos/smith-nam/Householder_Feedback_Matrix.html), which loses nothing by itself. Each line then takes away what its length needs for the wanted decay, and more of the high notes. With 16 lines, the reflections are as dense as noise after 40 ms
* **Rays from the listener**, as in [GSound](http://gamma-web.iacs.umd.edu/GSOUND/gsound_aes41st.pdf), so that their number does not grow with the number of sounds. What a bounce passes on from a sound is calculated as for light in a path tracer
* **Reverb time** comes from the [mean free path](https://ccrma.stanford.edu/~jos/pasp/Mean_Free_Path.html), the average way between two bounces. [P-Reverb](https://arxiv.org/pdf/1902.06880) shows that few bounces are enough for it. Rays that never hit anything count as lost sound. In three empty rooms, the result is within 10% of the formula by Eyring
* **Muffling** from [a single ray to the sound is too abrupt](https://www.microsoft.com/en-us/research/?p=678735). So the straight way is tried from 32 points of the head, and the first two bounces tell how much comes around the corner. Walking through the house in `games/house`, the filter moves by at most 0.4 octaves in a tick
* **Doppler effect**: the ratio of pitches for a [moving source and a moving listener](https://ccrma.stanford.edu/~jos/pasp/Doppler_Simulation.html), from how far both moved in a tick. It only changes how fast a sound plays, without the delay that the way through the air has
* **The same rays come again** after 32 ticks. With new ones each time, the filter of a sound around a corner wavered by an octave while nothing moved. Now it stands still

## Frame budgets

Each frame has 16.6 ms on the CPU and on the GPU for 60 frames per second. `kiln benchmark --budget 16.6` checks this for a game. The slowest 5% of the frames, in milliseconds on the GPU:

| Hardware | Setting | Showcase, lights | Rally | Drone | Brawler | Blocks |
|---|---|---|---|---|---|---|
| GeForce GTX 1080 | 1920x1080 | 15.6 | 11.4 | 6.1 | 12.0 | 3.4 |
| UHD Graphics 770 | 1280x720 | 77.6 | 51.4 | 33.6 | 49.0 | 12.2 |

The film `momentum` took 12.6 on the GTX 1080 at 1920x1080, with a picture of 1920x804 between its bars. Now it also has waves, clouds, rain, decals, glass that bends light, and 52 lamps with shadows, and takes 13.5 at a `render_scale` of 0.85, or 17.1 without it.

A GPU like the GTX 1080 or faster is the target. Integrated GPUs work, but only simple games reach 60 frames per second on them. `scripts/ci` compares the small scene of Blocks with earlier results on the same machine.

## Measurements

First renderer, 6-object scene with 2 lights at 960x540, one frame, GPU time in milliseconds:

| GPU | G-buffer | Lighting | Tonemap |
|---|---|---|---|
| GeForce GTX 1080 | 0.036 | 0.042 | 0.014 |
| UHD Graphics 770 | 0.43 | 0.81 | 0.21 |

Shadows, 11-object scene with one directional light, one frame, GPU time in milliseconds. These are single captures, so the GPU may not have been running at full speed:

| GPU | Size | Shadow maps | Lighting |
|---|---|---|---|
| GeForce GTX 1080 | 900x560 | 0.12 | 0.68 |
| UHD Graphics 770 | 960x540 | 9.2 | 13.1 |

Ambient occlusion, same scene and conditions:

| GPU | Size | Occlusion | Blur |
|---|---|---|---|
| GeForce GTX 1080 | 900x560 | 0.24 | 0.18 |
| UHD Graphics 770 | 960x540 | 9.3 | 5.1 |

Transparency, 5 see-through objects and 3 cutouts at 1100x620, one frame:

| GPU | Drawing | Combining |
|---|---|---|
| GeForce GTX 1080 | 0.19 | 0.03 |
| UHD Graphics 770 | 1.07 | 0.15 |

Light probes, a room of 15 boxes in a box of 847 probes at 960x540, one frame while all light is being updated:

| GPU | Probes | Lighting without probes | Lighting with probes |
|---|---|---|---|
| GeForce GTX 1080 | 0.67 | 1.11 | 1.44 |
| UHD Graphics 770 | 3.6 | not measured | 8.3 |

Gallery scene of 24 objects with a sky image, a wet floor, and fog at 1280x720, one frame:

| GPU | Reflections | Antialiasing | Glow | All passes |
|---|---|---|---|---|
| GeForce GTX 1080 | 0.84 | 0.22 | 0.12 | 3.3 |
| UHD Graphics 770 | 9.0 | 2.7 | 0.42 | 31 |

Fewer samples for shadows and half as many reflection rays, a wet street at night with 50 lights, 10 of them with shadows, at 1920x1080 on a GeForce GTX 1080, one frame:

| | Reflections | Lighting | All passes |
|---|---|---|---|
| Before | 7.0 | 12.0 | 24.1 |
| After | 4.4 | 8.5 | 17.9 |

Fewer and more orderly reads of the shadow maps, at 1920x1080, lighting pass. The error is the difference to 400 samples, as a share of full brightness:

| Scene | GPU | Before | After | Error before | Error after |
|---|---|---|---|---|---|
| Showcase, lights | GeForce GTX 1080 | 31.7 | 13.2 | 0.0019 | 0.0031 |
| Showcase, lights | UHD Graphics 770 | 120 | 74 | | |

All passes of the brawler went from 14.4 to 12.2, and of the rally from 12.7 to 11.2.

Culling for light probes, a still picture of the showcase with 1700 probes, 260 trees, and a landscape at 1280x720, in seconds: 28.9 before and 3.3 after on a GeForce GTX 1080.

A box of 3240 probes on the moon of `benchmarks/journey`: each probe drew 3 million vertices, 2.2 million of them for the moon itself, whose middle is so far below that every probe is inside the ball around it. Only 2 probes per frame were done, so it took half a minute until all had light. Things of that size now use simpler meshes, and the first pictures get twice the time.

Both boxes of the `resident` scene of `benchmarks/journey`, 6376 probes on Earth and on the Moon, on an RTX 4070 Laptop at 1920x1080. A picture of the surroundings of one probe went from about 3.5 million vertices to 0.9 million, and the landscape in it from 2.4 million to 0.17 million. All probes have pictures after 690 frames instead of 2000. The box on the Moon made the hangar on Earth 12% too bright, and now changes it by 0.02%. Median of each stage, for the whole frame and for probes on the GPU:

| Stage | CPU before | after | GPU before | after | Probes before | after |
|---|---|---|---|---|---|---|
| Hangar | 11.1 | 11.2 | 16.5 | 16.9 | 1.6 | 2.1 |
| Land | 9.2 | 8.8 | 14.5 | 14.2 | 1.6 | 1.4 |
| Climb | 3.8 | 3.5 | 8.5 | 8.4 | 1.4 | 1.3 |
| Space | 3.6 | 2.8 | 5.3 | 4.6 | 1.6 | 0.7 |
| Moon | 4.6 | 4.2 | 7.0 | 6.6 | 1.6 | 1.3 |
| Moon base | 5.2 | 4.3 | 16.1 | 15.7 | 1.7 | 1.4 |

The hangar is slower for its first 10 seconds, because more probes get their first pictures in each frame. With half of that limit, places stayed black for too long. Probes do not come to rest during this flight. While the camera climbs, the sky they see changes with its height. In space, their light still changes by up to 0.6% in a round, and we have not looked into why.

Three grids with 3318 probes in place of one with 1700, moved out of walls and shelves. The showcase from its entrance, median of 700 frames at 1920x1080 on the GTX 1080, and of 60 at 960x540 on the UHD 770:

| GPU | Probes before | after | Mirror before | after | Lighting before | after |
|---|---|---|---|---|---|---|
| GeForce GTX 1080 | 1.1 | 1.9 | 1.5 | 1.8 | 7.3 | 8.0 |
| UHD Graphics 770 | 4.4 | 8.2 | 8.4 | 9.9 | 10.1 | 11.2 |

A picture of the surroundings of one probe there went from about 1,000,000 vertices to 160,000 with simpler versions of the landscape and the trees. The light on the stage is there after 80 frames. Before, it was still changing after 600.

Long Carry, a game with three landscapes of up to 4097 by 4097 points and 104,000 tufts of grass, and a meadow with 70,000 tufts, before and after landscapes read their heights, copies stay on the GPU, and grass has levels. At 1920x1080, in milliseconds for the whole frame:

| Scene | GPU | GPU time | CPU time | Million triangles |
|---|---|---|---|---|
| Long Carry | GeForce GTX 1080 | 18.8 to 14.3 | 9.4 to 1.8 | 6.2 to 3.5 |
| Long Carry | UHD Graphics 770 | 164 to 109 | 8.5 to 2.6 | |
| Meadow | GeForce GTX 1080 | 28.7 to 14.1 | 17.8 to 1.8 | 30.0 to 4.7 |
| Meadow | UHD Graphics 770 | 330 to 150 | 20.4 to 2.3 | |
| Rally | GeForce GTX 1080 | 10.7 to 10.6 | 8.9 to 1.4 | 0.6 to 0.7 |

Long Carry needed 12.6 GB of memory before, and needs 2.9 GB now.

Tiles that are sure about shadows, one look for lamps in one place, and faster reads of the maps. A house at night with the moon, mist, and a flashlight of three lights, median of 720 frames of a walk at 1920x1080 on a GeForce GTX 1080:

| Pass | Before | After |
|---|---|---|
| Light shafts | 4.8 | 2.3 |
| Shadow tiles | | 1.5 |
| Lighting | 10.0 | 3.5 |
| All passes | 32.4 | 24.9 |

In its hall, these three passes took 18.7 ms with the flashlight and 11.9 ms without it, and take 7.8 and 4.9 ms now. Scenes of `benchmarks/quick` got up to 20% faster on the GTX 1080. On a UHD 770 at 1280x720, light shafts and lighting of six lamps with fog went from 17.3 to 12.6 ms, and those of moving things from 8.4 to 5.5 ms. Four area lights that are 3 to 5 meters wide went from 12.7 to 14.4 ms there: nearly every pixel is at the edge of a shadow, so looking at tiles first only costs time.

The garden of the same house, seen by somebody who walks sideways through the grass with the flashlight, before and after maps kept what stands still and both moons shared theirs. The fastest tenth of 155 frames at 1920x1080 on a GeForce GTX 1080:

| Pass | Before | After | Without shadows |
|---|---|---|---|
| Shadows | 3.7 | 1.0 | 0 |
| Of these, the moon | 3.2 | 0.2 | 0 |
| Shadow tiles | 3.8 | 3.0 | 0 |
| Light shafts | 3.1 | 2.4 | 0.1 |
| All passes | 26.5 | 22.2 | 15.9 |

Tiles and depth bins for lights, small point lights without shadows on a floor with 60 boxes at 1920x1080, lighting pass:

| GPU | Lights | Before | After |
|---|---|---|---|
| GeForce GTX 1080 | 10 | 0.52 | 0.25 |
| GeForce GTX 1080 | 100 | 3.29 | 0.49 |
| GeForce GTX 1080 | 250 | 8.27 | 0.90 |
| UHD Graphics 770 | 10 | 5.0 | 2.9 |
| UHD Graphics 770 | 100 | 30 | 4.1 |
| UHD Graphics 770 | 250 | 71 | 6.6 |

What the quality settings save, the rally at 1920x1080 on a GeForce GTX 1080 and at 1280x720 on UHD Graphics 770, all passes, median:

| Setting | GeForce GTX 1080 | UHD Graphics 770 |
|---|---|---|
| Defaults | 9.8 | 46.6 |
| `shadow_resolution` 1024 | 9.3 | 43.8 |
| `ambient_occlusion` false | 7.2 | 35.7 |

A picture with bars, the whole film `momentum` at 1920x1080 on a GeForce GTX 1080, slowest 5% of the frames. Before, black boxes covered a complete picture. Then the picture itself became smaller, and then only mirrors in view were drawn:

| | Mirror | Reflections | Lighting | Lens | All passes |
|---|---|---|---|---|---|
| Boxes over the picture | 2.8 | 4.5 | 6.6 | 2.3 | 17.9 |
| Smaller picture | 2.8 | 3.1 | 5.3 | 1.7 | 13.6 |
| Only mirrors in view | 2.7 | 3.1 | 5.3 | 1.8 | 12.6 |

Finishes, the showcase at 1920x1080 on a GeForce GTX 1080 and at 960x540 on UHD Graphics 770, with its four materials that have a `finish` and with the same ones without. Games without any cost the same as before:

| GPU | G-buffer | Lighting | All passes |
|---|---|---|---|
| GeForce GTX 1080, without | 0.24 | 5.4 | 14.0 |
| GeForce GTX 1080, with | 0.27 | 6.7 | 15.4 |
| UHD Graphics 770, without | 0.84 | 9.0 | 65.8 |
| UHD Graphics 770, with | 0.90 | 10.2 | 67.1 |

Shadow maps that are only drawn when something changes, median at 1920x1080 if nothing else is given. The lamps are point lights with a range of 5 meters over 400 objects. Before, only 5 of the 100 had shadows:

| Scene | GPU | Shadows before | after | Lighting before | after | All passes before | after |
|---|---|---|---|---|---|---|---|
| Showcase | GeForce GTX 1080 | 2.2 | 0.3 | | | 18.5 | 16.8 |
| Showcase, 960x540 | UHD Graphics 770 | 35.0 | 2.8 | | | 75.4 | 44.3 |
| 100 lamps, all still | GeForce GTX 1080 | | 0.0 | 1.4 | 6.8 | 6.8 | 11.8 |
| 100 lamps, all still | UHD Graphics 770 | 13.5 | 0.0 | 10.1 | 41.9 | 66.7 | 84.8 |
| 100 lamps, 100 objects move | GeForce GTX 1080 | | 0.6 | 1.4 | 6.8 | 6.8 | 12.4 |
| 100 lamps, 100 objects move | UHD Graphics 770 | 13.5 | 5.0 | 10.0 | 41.8 | 66.8 | 89.8 |

What is far out of sight in `benchmarks/journey`, median CPU milliseconds of a frame at 1920x1080 on an RTX 4070 Laptop, before and after most work for it was left out. Nearly all of it is from the maps of lamps out of sight:

| Stage | `resident`, before and after | `burst`, before and after |
|---|---|---|
| Hangar | 13.2 and 11.2 | 3.2 and 3.2 |
| Land | 13.1 and 9.4 | 10.3 and 7.7 |
| Climb | 9.6 and 3.9 | 1.7 and 0.9 |
| Space | 7.5 and 3.6 | 1.3 and 0.6 |
| Moon | 8.8 and 4.5 | 2.7 and 2.7 |
| Base | 7.0 and 4.9 | 2.5 and 2.5 |

Water, `water` pass in milliseconds. The images of the waves are the part that does not depend on the size of the picture:

| Scene | GeForce GTX 1080, 1920x1080 | UHD Graphics 770, 960x540 |
|---|---|---|
| Images of the waves only | 0.8 | 4.0 |
| Storm, most of the screen | 5.7 | 18.9 |
| Lake with ground below, most of the screen | 6.8 | 21.7 |
| The drone game, before and after, all passes | 6.1 and 11.9 | 20.8 and 35.4 |

The calculated sky, `sky` pass in milliseconds, and all passes:

| Scene | GeForce GTX 1080, 1920x1080 | UHD Graphics 770, 960x540 |
|---|---|---|
| Clouds on most of the screen | 1.0 of 3.0 | 3.3 of 7.0 |
| The garden of the showcase | 0.35 of 11.6 | 1.5 of 37.3 |

A million particles of a `swarm`, the pass that draws them and all passes. The scenes also have a sky and an `auto_exposure`, which take 0.04 ms on the first GPU and 0.2 ms on the second:

| Scene | GeForce GTX 1080, 1920x1080 | UHD Graphics 770, 960x540 |
|---|---|---|
| Solid, bouncing on the ground | 2.7 of 8.5 | 15.9 of 29.9 |
| Solid, snow all around | 0.7 of 7.0 | 5.8 of 20.4 |
| Glowing dots | 0.6 of 4.0 | 5.0 of 13.4 |
| Glowing streaks of an explosion, all over the screen | 3.8 of 8.6 | 24.3 of 36.2 |

Glass that bends light, a ball that fills the height of the picture in front of a wall. Measured before its far side was drawn. The copies of the picture are the fixed cost, while any such glass can be seen:

| Scene | GeForce GTX 1080, 1920x1080 | UHD Graphics 770, 960x540 |
|---|---|---|
| Plain glass, `picture copy` and `transparent` | 0.00 and 0.50 | 0.00 and 2.06 |
| It bends light | 0.22 and 0.62 | 0.24 and 2.10 |
| It also blurs | 0.22 and 0.61 | 0.25 and 2.10 |

With the far side, a view full of glass (a head of 96,512 triangles, a vase, and a ball) at 1920x1080 went from 6.9 to 7.8 for the whole frame on the GTX 1080, and from 53.3 to 60.4 on the UHD 770.

A picture that is split by `compare`, 1920x1080 on a GeForce GTX 1080. The first exhibit of the showcase takes 17.3 without a line and 23.3 with one. The film `divide`, with other things on each side and a `render_scale` of 0.58, has a median of 9.9, and 13.8 for the slowest 5%.

The coral reef of `games/reef` before and after rigid corals got a shader without `vertex`, bumps used the slopes of noise, and shadow maps of slow things could wait. Averages of 90 frames at each of three places along the way, at 1920x1080 on a GeForce RTX 4070 Laptop that only gets about 47 W. Each of the other passes changed by less than 0.2:

| Pass | Before | After |
|---|---|---|
| All | 31.6 | 14.1 |
| All, the slowest 5% | 34.1 | 17.9 |
| Shadows | 17.6 | 1.9 |
| G-buffer | 5.7 | 3.3 |
