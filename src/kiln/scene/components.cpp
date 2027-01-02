#include "kiln/scene/components.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace kiln {
namespace {

template <typename T>
ComponentType component(StructType layout) {
    return {std::move(layout), &component_id<T>,
            [] { return std::make_unique<ComponentStorage<T>>(); }};
}

std::vector<ComponentType> make_component_types() {
    std::vector<ComponentType> types;
    types.push_back(component<Transform>(
        StructBuilder<Transform>("transform",
                                 "Place in the world, relative to the parent. Y is up, -Z is "
                                 "forward, units are meters")
            .field(&Transform::position, "position", "Position in meters")
            .field(&Transform::rotation, "rotation", "Rotation in degrees around X, then Y, then Z")
            .field(&Transform::scale, "scale", "Scale factor per axis")
            .build()));
    types.push_back(component<Camera>(
        StructBuilder<Camera>("camera", "Renders the scene, looking along -Z")
            .field(&Camera::fov, "fov", "Vertical field of view in degrees",
                   {.min = 1.0f, .max = 179.0f})
            .field(&Camera::near_plane, "near", "Closest visible distance in meters",
                   {.min = 0.001f})
            .field(&Camera::far_plane, "far", "Farthest visible distance in meters", {.min = 0.01f})
            .field(&Camera::exposure, "exposure", "Brightness in stops: 1 doubles it, -1 halves it",
                   {.min = -20.0f, .max = 20.0f})
            .field(&Camera::bloom, "bloom", "Share of the light that glows around bright things",
                   {.min = 0.0f, .max = 1.0f})
            .field(
                &Camera::f_stop, "f_stop",
                "Opening of the lens, as on a film camera. What is not in focus gets blurry: 1.4 "
                "a lot, 16 hardly. 0 keeps everything sharp",
                {.min = 0.0f})
            .field(&Camera::focus, "focus",
                   "Distance in meters that is sharp, if there is an f_stop", {.min = 0.001f})
            .field(
                &Camera::shutter, "shutter",
                "Seconds that each picture is exposed, which blurs what moves. Films use 0.02. 0 "
                "turns this off",
                {.min = 0.0f, .max = 0.2f})
            .field(&Camera::sharpness, "sharpness",
                   "How much fine detail is brought out that antialiasing makes soft. 0 is off, "
                   "and does nothing else. Has no effect without antialiasing",
                   {.min = 0.0f, .max = 1.0f})
            .build()));
    types.push_back(component<AutoExposure>(
        StructBuilder<AutoExposure>(
            "auto_exposure",
            "Lets a camera get used to dark and bright places, as eyes do. Goes on the entity with "
            "the camera, whose own exposure is added. After world.cut() it is right at once")
            .field(&AutoExposure::strength, "strength",
                   "1 makes every place equally bright, 0 changes nothing. In between, a night "
                   "still looks darker than a day",
                   {.min = 0.0f, .max = 1.0f})
            .field(&AutoExposure::min, "min", "The most it darkens bright places, in stops")
            .field(&AutoExposure::max, "max", "The most it brightens dark places, in stops")
            .field(&AutoExposure::to_dark, "to_dark", "Seconds to get used to a darker place",
                   {.min = 0.0f})
            .field(&AutoExposure::to_bright, "to_bright", "Seconds to get used to a brighter place",
                   {.min = 0.0f})
            .build()));
    types.push_back(component<Compare>(
        StructBuilder<Compare>(
            "compare",
            "Splits the picture in two, to show the same place with and without something. Goes on "
            "the entity with the camera. Entities with compare_side are only seen on one side. The "
            "game runs once, and both sides look from the same place")
            .field(&Compare::split, "split",
                   "How much of the width belongs to the left side. 0 only shows the right side, "
                   "and costs nothing",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Compare::angle, "angle", "Degrees that the line between the sides leans",
                   {.min = -60.0f, .max = 60.0f})
            .field(&Compare::line, "line", "Width of the line in pixels of the finished picture",
                   {.min = 0.0f, .max = 100.0f})
            .field(&Compare::line_color, "line_color", "Color of the line, from 0 to 1")
            .field(
                &Compare::left_camera, "left_camera",
                "Name of an entity with another camera. The left side uses its camera, film, and "
                "auto_exposure, but not its place. Empty uses those of this one")
            .field(&Compare::left_draws_all, "left_draws_all",
                   "The left side also draws what is hidden behind other things, and all triangles "
                   "of things that are far away. Looks the same, and shows what this costs")
            .build()));
    types.push_back(component<CompareSide>(
        StructBuilder<CompareSide>(
            "compare_side",
            "Only shows this entity, and those below it, on one side of a picture that is split by "
            "compare. Where no picture is split, everything is on the right. Only for what is "
            "seen: "
            "sounds, physics, and scripts are the same for both sides")
            .choice(&CompareSide::side, "side", {"left", "right"}, "The side that shows it")
            .build()));
    types.push_back(component<Film>(
        StructBuilder<Film>("film",
                            "Finishes the picture like film. Goes on the entity with the camera")
            .choice(&Film::look, "look", {"neutral", "film"},
                    "neutral: colors stay as they are in materials, as without this component. "
                    "film: bright things fade softly to white, as in movies")
            .field(&Film::contrast, "contrast", "1 changes nothing, 0 is gray",
                   {.min = 0.0f, .max = 3.0f})
            .field(&Film::saturation, "saturation", "1 changes nothing, 0 is black and white",
                   {.min = 0.0f, .max = 3.0f})
            .field(&Film::shadows, "shadows", "Color that dark parts are multiplied by",
                   {.min = 0.0f, .max = 2.0f})
            .field(&Film::highlights, "highlights", "Color that bright parts are multiplied by",
                   {.min = 0.0f, .max = 2.0f})
            .field(&Film::vignette, "vignette", "How much darker the corners are",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Film::grain, "grain", "Strength of the moving grain. 0.03 is modern film",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Film::fringe, "fringe",
                   "Colored edges toward the corners, as from a wide lens. 1 is a lot",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Film::streaks, "streaks",
                   "Horizontal lines of light from very bright things, as from the lenses of wide "
                   "movies",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Film::shader, "shader",
                   "Path of a .glsl file of your own that changes the finished picture")
            .field(&Film::parameters, "parameters",
                   "Numbers for the shader, by the names of its uniforms")
            .build()));
    types.push_back(component<Mesh>(
        StructBuilder<Mesh>("mesh", "Draws a mesh at the entity's transform")
            .field(
                &Mesh::source, "source",
                "cube, sphere, cylinder, plane, or the path of a .glb, .gltf, .fbx, .obj, or .stl "
                "file",
                {.required = true})
            .field(&Mesh::material, "material",
                   "Path of a .material.json file. Empty uses the materials in the mesh file")
            .field(&Mesh::visible, "visible", "false hides it. Its children and collider stay")
            .field(&Mesh::casts_shadows, "casts_shadows", "Whether it blocks light")
            .field(&Mesh::rig, "rig",
                   "Path of a .rig.json file with bones, for a mesh file without a skeleton. An "
                   "animator moves them")
            .field(&Mesh::copies, "copies",
                   "Path of a .copies.json file. Shows the mesh at each of its places instead, "
                   "relative to the entity. A collider is repeated too. Much faster than an entity "
                   "for each")
            .field(&Mesh::min_distance, "min_distance",
                   "Hides it closer to the camera than this, in meters. With max_distance on "
                   "another entity, a simpler mesh can take over far away",
                   {.min = 0.0f})
            .field(&Mesh::max_distance, "max_distance",
                   "Hides it farther from the camera than this. 0 always shows it", {.min = 0.0f})
            .field(&Mesh::dissolve, "dissolve",
                   "With copies: around min_distance and max_distance, each one comes and goes "
                   "pixel by pixel. This is how far it takes, as a share of that distance: 0.3 is "
                   "15% to both sides. With the same number on the mesh that takes over, nobody "
                   "sees the change. Not for materials that are see-through",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Mesh::only_shadow, "only_shadow",
                   "Shows nothing but its shadow. So one simple mesh can cast the shadow for "
                   "several that take turns, and it stays the same")
            .field(&Mesh::parameters, "parameters",
                   "Numbers for the shader of the material, instead of those in its file")
            .field(&Mesh::decals, "decals", "Whether decals can be on it")
            .field(&Mesh::blend_shapes, "blend_shapes",
                   "How much of each blend shape (shape key, morph target) of the mesh file to "
                   "show, such as {\"smile\": 0.5}. 0 is none and 1 is all of it. Those that are "
                   "not here follow the animation, or stay as in the file")
            .build()));
    types.push_back(component<GroundCover>(
        StructBuilder<GroundCover>(
            "ground_cover",
            "Grass, flowers, or pebbles all over a landscape. Goes on a child of the entity with "
            "the .terrain.json mesh. The GPU places them while the camera moves, so even a "
            "very large landscape needs no file with places, and little memory. Scripts and "
            "physics "
            "do not know them")
            .field(&GroundCover::source, "source",
                   "What grows: the path of a mesh file, or a built-in mesh. Its origin is on the "
                   "ground",
                   {.required = true})
            .field(&GroundCover::material, "material",
                   "Path of a .material.json file. Empty uses the materials in the mesh file")
            .field(&GroundCover::density, "density", "How many there are on each square meter",
                   {.min = 0.0001f, .max = 1000.0f})
            .field(&GroundCover::distance, "distance",
                   "How far from the camera they grow, in meters. They get smaller over the last "
                   "third",
                   {.min = 1.0f})
            .field(&GroundCover::min_size, "min_size", "Smallest size, as a multiple",
                   {.min = 0.01f})
            .field(&GroundCover::max_size, "max_size", "Largest size", {.min = 0.01f})
            .field(&GroundCover::layer, "layer",
                   "Only where this layer of the landscape's material is, counted from 1. 0 is "
                   "everywhere",
                   {.min = 0.0f, .max = 4.0f})
            .field(&GroundCover::max_slope, "max_slope",
                   "Nothing grows where the ground is steeper than this, in degrees",
                   {.min = 0.0f, .max = 90.0f})
            .field(&GroundCover::casts_shadows, "casts_shadows",
                   "Whether they block light. Costs a lot for grass")
            .field(&GroundCover::seed, "seed", "Another number gives other random places")
            .build()));
    types.push_back(component<Grass>(
        StructBuilder<Grass>(
            "grass",
            "Blades of grass all over a landscape. Goes on a child of the entity with the "
            ".terrain.json mesh, and needs no files. The GPU gives each blade its own shape, bends "
            "it in the wind, and draws it with fewer triangles in the distance. Scripts, physics, "
            "and light probes do not know it")
            .field(&Grass::density, "density",
                   "How many blades there are on each square meter. A lawn has thousands, but some "
                   "hundreds of wider ones cover the ground too",
                   {.min = 0.1f, .max = 10000.0f})
            .field(&Grass::distance, "distance",
                   "How far from the camera it grows, in meters. It gets lower over the last third",
                   {.min = 1.0f})
            .field(&Grass::height, "height",
                   "Length of a blade, in meters. Each one is up to a third longer or shorter",
                   {.min = 0.01f, .max = 10.0f})
            .field(&Grass::width, "width", "Width of a blade at the ground, in meters",
                   {.min = 0.0005f, .max = 0.5f})
            .field(&Grass::bend, "bend", "0 for straight blades, 1 for tips that hang down",
                   {.min = 0.0f, .max = 2.0f})
            .field(&Grass::clumping, "clumping",
                   "How much blades that are close to each other have the same height and "
                   "direction. 0 is a lawn, and 1 a wild meadow",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::clump_size, "clump_size",
                   "How far apart the middles of these clumps are, in meters", {.min = 0.05f})
            .field(&Grass::color, "color", "Linear RGB color at the ground, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::tip_color, "tip_color", "Color at the tips", {.min = 0.0f, .max = 1.0f})
            .field(&Grass::dry, "dry", "About which share of the blades is dry",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::dry_color, "dry_color", "Color of the dry ones",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::roughness, "roughness", "Low makes blades shine",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::translucency, "translucency",
                   "How much light shines through a blade, so that it glows in front of the sun",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Grass::wind, "wind",
                   "Speed of the wind in meters per second. 0 is still, 3 a breeze, 12 a storm",
                   {.min = 0.0f})
            .field(&Grass::wind_direction, "wind_direction",
                   "Where it blows to, in degrees around Y. 0 is along -Z")
            .field(&Grass::layer, "layer",
                   "Only where this layer of the landscape's material is, counted from 1. 0 is "
                   "everywhere",
                   {.min = 0.0f, .max = 4.0f})
            .field(&Grass::max_slope, "max_slope",
                   "Nothing grows where the ground is steeper than this, in degrees",
                   {.min = 0.0f, .max = 90.0f})
            .field(&Grass::casts_shadows, "casts_shadows",
                   "Whether blades block light. Costs a lot")
            .field(&Grass::seed, "seed", "Another number gives other random places")
            .build()));
    types.push_back(component<Light>(
        StructBuilder<Light>("light", "Lights the scene. All but point lights shine along -Z")
            .choice(&Light::type, "type", {"directional", "point", "spot", "area"},
                    "Kind of light. An area light is a glowing rectangle, such as a window or a "
                    "screen, and shines from one side")
            .field(&Light::color, "color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Light::intensity, "intensity",
                   "Brightness: lux for directional lights, candela for the others. For an area "
                   "light, this is straight ahead, whatever its size",
                   {.min = 0.0f})
            .field(&Light::range, "range",
                   "Distance in meters where all but directional lights end", {.min = 0.001f})
            .field(&Light::inner_angle, "inner_angle",
                   "Spot light: degrees from the center to where it starts to fade",
                   {.min = 0.0f, .max = 89.0f})
            .field(&Light::outer_angle, "outer_angle",
                   "Spot light: degrees from the center to where it ends",
                   {.min = 0.1f, .max = 89.0f})
            .field(&Light::shadows, "shadows", "Whether objects block this light")
            .field(&Light::angle, "angle",
                   "Directional light: how wide it looks in the sky, in degrees. The sun is 0.5. "
                   "Larger is softer",
                   {.min = 0.0f, .max = 20.0f})
            .field(&Light::radius, "radius",
                   "Point and spot light: size of the glowing part in meters. Larger is softer",
                   {.min = 0.0f})
            .field(&Light::width, "width", "Area light: size along its X axis in meters",
                   {.min = 0.001f})
            .field(&Light::height, "height", "Area light: size along its Y axis in meters",
                   {.min = 0.001f})
            .field(
                &Light::shadow_distance, "shadow_distance",
                "Directional light: how far from the camera shadows reach, in meters. Shorter is "
                "sharper",
                {.min = 1.0f})
            .build()));
    types.push_back(component<Environment>(
        StructBuilder<Environment>("environment",
                                   "Light from every direction, also shown as the background")
            .field(&Environment::color, "color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Environment::intensity, "intensity", "Brightness in nits", {.min = 0.0f})
            .field(&Environment::occlusion_radius, "occlusion_radius",
                   "Surfaces closer than this many meters darken each other. 0 turns this off",
                   {.min = 0.0f})
            .field(
                &Environment::image, "image",
                "Path of an .hdr panorama, such as those from polyhaven.com. Multiplied by color "
                "and intensity. Its middle is toward -Z")
            .field(&Environment::rotation, "rotation",
                   "Turns the image around the vertical axis, in degrees")
            .field(
                &Environment::sun, "sun",
                "If the image shows a sun, replace it with a directional light, so that it casts "
                "shadows")
            .field(&Environment::sun_shadow_distance, "sun_shadow_distance",
                   "How far from the camera the sun's shadows reach, in meters", {.min = 1.0f})
            .build()));
    types.push_back(component<Atmosphere>(
        StructBuilder<Atmosphere>(
            "atmosphere",
            "The sky of a day and a night: air that colors sunsets, clouds with volume whose shade "
            "moves over the land, the sun, the moon, and stars. The light in the scene follows. "
            "Takes the place of the image of an environment. The sea is at the height of the "
            "entity")
            .field(&Atmosphere::time, "time",
                   "Hour of the day. 0 is midnight, 12 is noon, and 18.5 is half past six in the "
                   "evening. Scripts can change it at any speed",
                   {.min = 0.0f, .max = 24.0f})
            .field(&Atmosphere::latitude, "latitude",
                   "Degrees north of the equator. How high the sun gets, and how long days are",
                   {.min = -90.0f, .max = 90.0f})
            .field(&Atmosphere::day, "day", "Of the year. 172 is the longest one in the north",
                   {.min = 1.0f, .max = 366.0f})
            .field(&Atmosphere::north, "north",
                   "Where north is, in degrees around Y. 0 is along -Z")
            .field(&Atmosphere::sunlight, "sunlight", "Brightness of the sun", {.min = 0.0f})
            .field(&Atmosphere::moonlight, "moonlight",
                   "Brightness of the moon. 1 is far brighter than the real one, so that players "
                   "see something at night",
                   {.min = 0.0f})
            .field(&Atmosphere::stars, "stars", "Brightness of the stars", {.min = 0.0f})
            .field(&Atmosphere::haze, "haze",
                   "Dust and moisture in the air. 0 is a perfectly clear day, and 5 a hazy one",
                   {.min = 0.0f, .max = 20.0f})
            .field(&Atmosphere::clouds, "clouds", "Share of the sky that clouds cover",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Atmosphere::cloud_height, "cloud_height", "Of the bottom of clouds, in meters",
                   {.min = 100.0f, .max = 10000.0f})
            .field(&Atmosphere::cloud_thickness, "cloud_thickness",
                   "From the bottom to the top of the largest clouds, in meters",
                   {.min = 50.0f, .max = 6000.0f})
            .field(&Atmosphere::cloud_density, "cloud_density",
                   "How much light clouds hold back. 0.2 is a thin veil",
                   {.min = 0.0f, .max = 10.0f})
            .field(&Atmosphere::wind, "wind", "How fast clouds move, in meters per second")
            .field(&Atmosphere::wind_direction, "wind_direction",
                   "Where they go, in degrees around Y. 0 is along -Z")
            .field(&Atmosphere::shadow_distance, "shadow_distance",
                   "How far from the camera the shadows of the sun reach, in meters", {.min = 1.0f})
            .field(&Atmosphere::air_before_land, "air_before_land",
                   "How much the air hides what is far away, for landscapes of many kilometers and "
                   "for flights into space. 1 is as on Earth. 0 leaves that to fog",
                   {.min = 0.0f, .max = 10.0f})
            .build()));
    types.push_back(component<LightProbes>(
        StructBuilder<LightProbes>(
            "light_probes",
            "A box in which light bounces between surfaces, and the sky only lights what it can "
            "reach. Centered on the entity. Boxes with a smaller spacing count first where several "
            "overlap. The 4 that the camera is in or closest to are used")
            .field(&LightProbes::size, "size", "Full size of the box in meters", {.min = 0.0f})
            .field(&LightProbes::spacing, "spacing",
                   "Meters between probes. Made larger if the box would need more than 4096",
                   {.min = 0.1f})
            .build()));
    types.push_back(component<Fog>(
        StructBuilder<Fog>("fog",
                           "Fog in the whole scene, lit by the environment and directional lights. "
                           "Only the first one in a scene is used")
            .field(&Fog::color, "color", "Tint, each 0 to 1", {.min = 0.0f, .max = 1.0f})
            .field(&Fog::density, "density",
                   "How much light is lost per meter. Things vanish at about 4 / density meters",
                   {.min = 0.0f})
            .field(&Fog::height, "height",
                   "Meters above the entity where the density holds. Below it is thicker")
            .field(&Fog::falloff, "falloff",
                   "How fast fog gets thinner with height. At 1 / falloff meters above height, 37% "
                   "is left. 0 is the same everywhere",
                   {.min = 0.0f})
            .field(&Fog::shafts, "shafts",
                   "Shows beams of light and the shadows in them, from lights that cast shadows. 1 "
                   "is as bright as the fog really is, more is easier to see. 0 turns this off",
                   {.min = 0.0f})
            .build()));
    types.push_back(component<Decal>(
        StructBuilder<Decal>(
            "decal",
            "Projects a material onto all solid surfaces in a box, such as a poster, dirt, a road "
            "marking, or a bullet hole. It looks along -Z, like a light")
            .field(&Decal::material, "material",
                   "Path of a .material.json file. The alpha of its base_color_texture gives the "
                   "shape. Its bumps are added to those of the surface")
            .field(&Decal::size, "size",
                   "Width, height, and depth of the box in meters. Only surfaces inside of it are "
                   "changed",
                   {.min = 0.001f})
            .field(&Decal::opacity, "opacity", "Fades it out", {.min = 0.0f, .max = 1.0f})
            .field(&Decal::angle, "angle",
                   "It is gone where a surface is turned away by more degrees than this",
                   {.min = 1.0f, .max = 180.0f})
            .field(&Decal::order, "order", "Decals with a higher number are on top of others")
            .build()));
    types.push_back(component<Mirror>(
        StructBuilder<Mirror>(
            "mirror",
            "Draws the surroundings of this entity in all directions in every frame, so that "
            "smooth surfaces near it reflect them, also what is outside the picture. For one shiny "
            "thing, such as a chrome ball. The entity itself is left out. Only the nearest one "
            "that the camera can see is used")
            .field(&Mirror::radius, "radius",
                   "Surfaces up to this many meters from the middle of the entity use it",
                   {.min = 0.001f})
            .field(&Mirror::resolution, "resolution", "Pixels across each of its 6 pictures",
                   {.min = 16.0f, .max = 1024.0f})
            .build()));
    types.push_back(component<Water>(
        StructBuilder<Water>(
            "water",
            "The surface of a lake, a river, or the sea, with the waves that wind makes. It is "
            "level, "
            "and the entity is in its middle. What is below shows through it, and things with a "
            "rigid_body float. Scripts get the height of the waves from water.height")
            .field(&Water::width, "width", "Size along X in meters",
                   {.min = 0.1f, .max = 100000.0f})
            .field(&Water::length, "length", "Size along Z in meters",
                   {.min = 0.1f, .max = 100000.0f})
            .field(&Water::color, "color", "Color of deep water in white light",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Water::clarity, "clarity",
                   "How many meters one can see through it. A muddy river has 0.5, and a tropical "
                   "sea 25",
                   {.min = 0.01f})
            .field(
                &Water::wind, "wind",
                "Speed of the wind in meters per second. 2 ripples a lake, 10 makes a rough sea, "
                "and 20 is a storm",
                {.min = 0.0f, .max = 40.0f})
            .field(&Water::direction, "direction",
                   "Where the waves go, in degrees around Y. 0 is along -Z")
            .field(&Water::fetch, "fetch",
                   "How many meters of open water the wind blew over. More makes longer and higher "
                   "waves: 100000 for an ocean. 0 uses the size of this water",
                   {.min = 0.0f})
            .field(&Water::waves, "waves", "Makes all waves higher or lower",
                   {.min = 0.0f, .max = 10.0f})
            .field(&Water::choppiness, "choppiness",
                   "How pointed the waves are. 0 makes them round", {.min = 0.0f, .max = 2.0f})
            .field(&Water::foam, "foam", "How much foam there is on waves and at the shore",
                   {.min = 0.0f, .max = 10.0f})
            .build()));
    types.push_back(component<Fluid>(
        StructBuilder<Fluid>(
            "fluid",
            "A box in which water flows: it falls, fills hollows, runs over edges, and finds its "
            "way around colliders, also those that move. Pour it with fluid_source. The entity is "
            "in the middle, and turning it changes nothing. Water that leaves the box is gone, so "
            "give it a floor. The GPU calculates it, so scripts and physics do not know where it "
            "is. Colliders with a mesh or hull do not stop it")
            .field(&Fluid::size, "size", "Size of the box in meters", {.min = 0.1f, .max = 100.0f})
            .field(&Fluid::detail, "detail",
                   "Size of the smallest things that water flows around, in meters. Half of it "
                   "needs 8 times as much of the count, and 8 times as much work",
                   {.min = 0.005f, .max = 2.0f})
            .field(&Fluid::count, "count",
                   "Most particles of water. Each cubic detail has 4, so 200000 with a detail of "
                   "0.05 are 6 cubic meters. Sources wait while there are this many",
                   {.min = 64.0f, .max = 2000000.0f})
            .field(&Fluid::color, "color", "Color of deep water in white light",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Fluid::clarity, "clarity", "How many meters one can see through it",
                   {.min = 0.01f})
            .field(&Fluid::foam, "foam", "How much foam and spray there is where water hits",
                   {.min = 0.0f, .max = 10.0f})
            .build()));
    types.push_back(component<FluidSource>(
        StructBuilder<FluidSource>("fluid_source",
                                   "Pours water into the fluid around it, along its -Z")
            .field(&FluidSource::flow, "flow",
                   "Liters per second. A garden hose has 0.3, and a small waterfall 50",
                   {.min = 0.0f, .max = 100000.0f})
            .field(&FluidSource::radius, "radius",
                   "Of the pipe in meters. The same flow is faster from a narrow one. Not less "
                   "than the detail of the fluid",
                   {.min = 0.001f, .max = 50.0f})
            .build()));
    types.push_back(component<Collider>(
        StructBuilder<Collider>("collider",
                                "Physical shape, scaled by the transform. Does not move unless the "
                                "entity also has a rigid_body")
            .choice(&Collider::shape, "shape",
                    {"box", "sphere", "capsule", "cylinder", "mesh", "hull"},
                    "mesh: every triangle of a mesh, for things that never move. hull: the shape "
                    "that a mesh has when wrapped tightly, which can move")
            .field(&Collider::size, "size", "Box: full size in meters", {.min = 0.0f})
            .field(&Collider::radius, "radius", "Sphere, capsule, and cylinder: radius in meters",
                   {.min = 0.001f})
            .field(&Collider::height, "height",
                   "Capsule and cylinder: full height in meters, along Y", {.min = 0.001f})
            .field(&Collider::source, "source",
                   "Mesh and hull: a mesh as in the mesh component. Empty uses that of this entity")
            .field(&Collider::friction, "friction", "0 slides freely, 1 grips", {.min = 0.0f})
            .field(&Collider::bounce, "bounce", "0 does not bounce, 1 keeps all speed",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Collider::sensor, "sensor", "Reports collisions without blocking anything")
            .field(&Collider::part, "part",
                   "Adds this shape to the body of the nearest parent that has one, instead of "
                   "being a body of its own. Friction, bounce, and sensor are those of that body")
            .build()));
    types.push_back(component<RigidBody>(
        StructBuilder<RigidBody>(
            "rigid_body",
            "Makes an entity move that has a collider, or parents of colliders "
            "that are a part")
            .choice(&RigidBody::type, "type", {"dynamic", "kinematic", "static"},
                    "dynamic: moved by forces. kinematic: moved by scripts, pushes others")
            .field(&RigidBody::mass, "mass", "Mass in kilograms", {.min = 0.001f})
            .field(&RigidBody::gravity, "gravity", "How strongly gravity pulls: 0 floats")
            .field(&RigidBody::lock_rotation, "lock_rotation", "Keeps the body from turning")
            .field(&RigidBody::damping, "damping", "Share of its speed that it loses per second",
                   {.min = 0.0f})
            .field(&RigidBody::angular_damping, "angular_damping",
                   "Share of its turning speed that it loses per second", {.min = 0.0f})
            .field(
                &RigidBody::center_of_mass, "center_of_mass",
                "Moves the balance point away from the middle of the shape, in meters. Lower keeps "
                "cars from tipping over")
            .field(
                &RigidBody::buoyancy, "buoyancy",
                "How strongly water carries it. 1 is what its mass and the size of its colliders "
                "give, and 0 sinks like a stone",
                {.min = 0.0f})
            .build()));
    types.push_back(component<Animator>(
        StructBuilder<Animator>("animator",
                                "Moves the bones of the entity's mesh. Changing the animation "
                                "fades to the new one")
            .field(&Animator::animation, "animation",
                   "Path of an .animation.json file, or \"#Name\" for one inside the entity's own "
                   "mesh file, or \"meshes/other.glb#Name\"")
            .field(&Animator::speed, "speed", "1 is as fast as it was made", {.min = 0.0f})
            .field(&Animator::fade, "fade", "Seconds that a change to another animation takes",
                   {.min = 0.0f})
            .field(&Animator::once, "once", "Stops at the end, even if the animation is a loop")
            .field(&Animator::blend_animation, "blend_animation",
                   "Second animation that is mixed in, step by step with the first. For example "
                   "running, to go with walking")
            .field(&Animator::blend, "blend", "0 shows only the first animation, 1 only the second",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Animator::from, "from",
                   "Second of the first animation at which it begins, to play only a part of it. "
                   "Changing the part is like changing the animation",
                   {.min = 0.0f})
            .field(&Animator::to, "to", "Second at which that part ends. 0 is the end of all of it",
                   {.min = 0.0f})
            .build()));
    types.push_back(component<Particles>(
        StructBuilder<Particles>("particles",
                                 "Many small pictures for smoke, dust, sparks, rain, and leaves. "
                                 "They start at the entity and fly along its -Z")
            .choice(&Particles::look, "look", {"smoke", "spark", "image"},
                    "smoke: soft clouds that light and shadows fall on. spark: small bright dots, "
                    "or streaks with stretch. image: a picture of your own")
            .field(&Particles::image, "image",
                   "Image: path of a .png file. What is see-through in it stays see-through")
            .field(&Particles::emitting, "emitting",
                   "Whether new ones keep coming. Without it, only entity:emit(count) makes some")
            .field(&Particles::rate, "rate", "New particles per second",
                   {.min = 0.0f, .max = 5000.0f})
            .field(&Particles::life, "life", "Seconds until they are gone, on average",
                   {.min = 0.01f, .max = 60.0f})
            .field(&Particles::speed, "speed", "Meters per second at the start, on average")
            .field(&Particles::spread, "spread",
                   "How far they fly away from the direction of the entity, in degrees. 180 is "
                   "everywhere",
                   {.min = 0.0f, .max = 180.0f})
            .field(&Particles::radius, "radius", "They start anywhere in a ball of this size",
                   {.min = 0.0f})
            .field(&Particles::inherit, "inherit",
                   "Share of the entity's own movement that they start with")
            .field(&Particles::gravity, "gravity",
                   "1 falls like a stone. Negative rises, like hot smoke")
            .field(&Particles::drag, "drag", "How quickly air slows them down", {.min = 0.0f})
            .field(&Particles::size, "size", "Width in meters at the start", {.min = 0.0f})
            .field(&Particles::end_size, "end_size", "Width in meters at the end", {.min = 0.0f})
            .field(&Particles::stretch, "stretch",
                   "Makes streaks as long as they fly in this many seconds", {.min = 0.0f})
            .field(&Particles::color, "color", "Linear RGB color at the start", {.min = 0.0f})
            .field(&Particles::end_color, "end_color", "Linear RGB color at the end", {.min = 0.0f})
            .field(&Particles::opacity, "opacity", "How much they hide, at most",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Particles::glow, "glow",
                   "Light they give off, as a multiple of the color. For fire and sparks",
                   {.min = 0.0f})
            .build()));
    types.push_back(component<Swarm>(
        StructBuilder<Swarm>(
            "swarm",
            "Up to two million tiny particles, for snow, sand, sparks, dust, and magic. The GPU "
            "places them by itself, so scripts and physics do not know them, and they cast no "
            "shadows. They start at the entity and fly along its -Z, or fill a box")
            .choice(&Swarm::look, "look", {"solid", "glow"},
                    "solid: small balls that light and shadows fall on. glow: dots that add light")
            .field(&Swarm::count, "count", "How many there are at a time",
                   {.min = 0.0f, .max = 2000000.0f})
            .field(&Swarm::box, "box", "Size in meters of where they start, or of what they fill",
                   {.min = 0.0f})
            .field(&Swarm::round, "round", "Whether the box is a ball instead")
            .field(&Swarm::fill, "fill",
                   "For snow, rain, and dust in the air: they are everywhere in the box and never "
                   "end. Those that leave on one side come back on the other. speed is how fast "
                   "they fall")
            .field(&Swarm::around_camera, "around_camera",
                   "With fill: the box moves with the camera, but not what is in it")
            .field(&Swarm::life, "life", "Longest time until one ends, in seconds",
                   {.min = 0.01f, .max = 1000.0f})
            .field(&Swarm::loop, "loop",
                   "false lets all of them start once, at start, as in an explosion")
            .field(&Swarm::start, "start",
                   "Without loop: when, as in time.seconds. Set it in a script for the next one")
            .field(&Swarm::speed, "speed", "Fastest speed at the start, in meters per second")
            .field(&Swarm::spread, "spread",
                   "Widest angle to -Z in degrees. 180 is in all directions",
                   {.min = 0.0f, .max = 180.0f})
            .field(&Swarm::gravity, "gravity", "1 falls like a stone, -0.1 rises slowly")
            .field(&Swarm::drag, "drag", "How quickly air slows them down, and wind takes them",
                   {.min = 0.0f})
            .field(&Swarm::wind, "wind",
                   "In meters per second. Without fill it needs some drag to have an effect")
            .field(&Swarm::turbulence, "turbulence",
                   "How far they are carried from their way, in meters", {.min = 0.0f})
            .field(&Swarm::turbulence_size, "turbulence_size", "Size of its whirls in meters",
                   {.min = 0.01f})
            .field(&Swarm::turbulence_speed, "turbulence_speed", "How fast the whirls change")
            .field(&Swarm::swirl, "swirl",
                   "Turns them around the upright axis of the entity, in degrees per second near "
                   "the middle, and slower farther out")
            .field(&Swarm::lands, "lands", "Without fill: whether they stop at the ground")
            .field(&Swarm::ground, "ground", "Its height in meters, from the entity")
            .field(&Swarm::bounce, "bounce", "Share of the speed that they keep there",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Swarm::size, "size", "Diameter in meters", {.min = 0.0f})
            .field(&Swarm::end_size, "end_size", "How many times larger they are in the end",
                   {.min = 0.0f})
            .field(&Swarm::stretch, "stretch", "Seconds of their way that show as a streak",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Swarm::color, "color", "Color at the start", {.min = 0.0f})
            .field(&Swarm::end_color, "end_color", "Color in the end", {.min = 0.0f})
            .field(&Swarm::brightness, "brightness", "Multiplies both colors", {.min = 0.0f})
            .field(&Swarm::seed, "seed", "Another number gives other random places")
            .build()));
    types.push_back(component<BoneAttachment>(
        StructBuilder<BoneAttachment>("bone_attachment",
                                      "Keeps the entity at a bone of its parent, for example a "
                                      "weapon in a hand. Put children below it to place them")
            .field(&BoneAttachment::bone, "bone", "Name of the bone", {.required = true})
            .build()));
    types.push_back(component<Joint>(
        StructBuilder<Joint>("joint",
                             "Holds a dynamic rigid_body to another body, for doors, chains, "
                             "machines, and robots")
            .choice(&Joint::type, "type", {"fixed", "hinge", "slide", "ball", "rope"},
                    "fixed glues them together, hinge turns around the axis, slide moves along the "
                    "axis, ball turns freely around the anchor, rope lets the anchors be at most "
                    "length apart")
            .field(&Joint::to, "to",
                   "Entity to hold on to. Empty is the nearest parent with a body, or the "
                   "world if there is none")
            .field(&Joint::anchor, "anchor", "Where the joint is, in this entity's own space")
            .field(&Joint::to_anchor, "to_anchor",
                   "Where the other end of a rope is, in the space of the other entity")
            .field(&Joint::axis, "axis", "Direction of a hinge or slide in this entity's own space")
            .field(&Joint::min, "min",
                   "Lowest degrees of a hinge or meters of a slide. The same min and max mean no "
                   "limits")
            .field(&Joint::max, "max", "Highest degrees or meters")
            .field(&Joint::start, "start",
                   "Degrees or meters that the joint is at where the entities are at the start")
            .field(&Joint::length, "length", "Length of a rope in meters", {.min = 0.0f})
            .choice(&Joint::motor, "motor", {"none", "speed", "position"},
                    "speed keeps a hinge or slide moving, position brings it to a place and holds "
                    "it there")
            .field(&Joint::target, "target",
                   "What the motor aims for: degrees or meters, or for a speed motor degrees or "
                   "meters per second")
            .field(&Joint::strength, "strength",
                   "Most that the motor can do, in newton-meters for a hinge and newtons for a "
                   "slide",
                   {.min = 0.0f})
            .field(&Joint::speed, "speed",
                   "Fastest that a position motor moves, in degrees or meters per second. 0 is as "
                   "fast as its strength allows",
                   {.min = 0.0f})
            .field(&Joint::friction, "friction",
                   "Slows a hinge or slide without a motor, in newton-meters or newtons",
                   {.min = 0.0f})
            .field(&Joint::collide, "collide", "Whether the two entities also bump into each other")
            .field(&Joint::name, "name", "Name in ROS 2 messages. Empty is the name of the entity")
            .build()));
    types.push_back(component<Vehicle>(
        StructBuilder<Vehicle>("vehicle",
                               "Drives a dynamic rigid_body on the entities below it that have a "
                               "wheel. Set the controls from scripts. Forward is -Z")
            .field(&Vehicle::throttle, "throttle",
                   "1 is full speed ahead. Negative brakes first, and then drives backward",
                   {.min = -1.0f, .max = 1.0f})
            .field(&Vehicle::steer, "steer", "-1 is left, 1 is right", {.min = -1.0f, .max = 1.0f})
            .field(&Vehicle::brake, "brake", "Brake pedal", {.min = 0.0f, .max = 1.0f})
            .field(&Vehicle::handbrake, "handbrake", "Handbrake", {.min = 0.0f, .max = 1.0f})
            .field(&Vehicle::setup, &Vehicle::Setup::engine_torque, "engine_torque",
                   "Strength of the engine in newton-meters", {.min = 0.0f})
            .field(&Vehicle::setup, &Vehicle::Setup::max_rpm, "max_rpm",
                   "Highest speed of the engine in turns per minute", {.min = 1500.0f})
            .field(&Vehicle::setup, &Vehicle::Setup::gear_ratio, "gear_ratio",
                   "Turns of the gearbox for one turn of a wheel. Higher pulls away harder, lower "
                   "goes faster",
                   {.min = 0.1f})
            .field(&Vehicle::setup, &Vehicle::Setup::shift_seconds, "shift_seconds",
                   "How long changing gears takes", {.min = 0.0f})
            .field(&Vehicle::setup, &Vehicle::Setup::anti_roll, "anti_roll",
                   "How strongly left and right wheels hold each other level, in newtons per meter",
                   {.min = 0.0f})
            .build()));
    types.push_back(component<Wheel>(
        StructBuilder<Wheel>("wheel",
                             "A wheel of the vehicle that is its parent. Physics moves and turns "
                             "the entity. Its axle is along X, and its position is where it is at "
                             "rest")
            .field(&Wheel::radius, "radius", "Radius in meters", {.min = 0.01f})
            .field(&Wheel::width, "width", "Width in meters", {.min = 0.01f})
            .field(&Wheel::max_steer, "max_steer", "How far it steers, in degrees",
                   {.min = 0.0f, .max = 90.0f})
            .field(&Wheel::driven, "driven", "Whether the engine turns it")
            .field(&Wheel::brake_torque, "brake_torque", "Strength of the brake in newton-meters",
                   {.min = 0.0f})
            .field(&Wheel::handbrake_torque, "handbrake_torque",
                   "Strength of the handbrake in newton-meters", {.min = 0.0f})
            .field(&Wheel::travel, "travel", "How far the suspension moves, in meters",
                   {.min = 0.01f})
            .field(&Wheel::stiffness, "stiffness",
                   "Swings of the suspension per second. 1 is soft, 3 is hard", {.min = 0.1f})
            .field(&Wheel::damping, "damping", "0 keeps swinging, 1 stops at once", {.min = 0.0f})
            .field(&Wheel::grip, "grip",
                   "Friction of the tire. Combined with the friction of the ground", {.min = 0.0f})
            .build()));
    types.push_back(component<AudioSource>(
        StructBuilder<AudioSource>(
            "audio_source", "Plays a sound. Control it from scripts with the audio functions")
            .field(&AudioSource::clip, "clip",
                   "Path of a .wav, .ogg, .mp3, or .flac file. A change is heard the next time it "
                   "plays. Empty if only an extension plays through it")
            .field(&AudioSource::volume, "volume", "1 is as loud as the file, 0 is silent",
                   {.min = 0.0f, .max = 10.0f})
            .field(&AudioSource::pitch, "pitch", "Speed: 2 is twice as fast and an octave higher",
                   {.min = 0.05f, .max = 20.0f})
            .field(&AudioSource::loop, "loop", "Start again at the end, without a gap")
            .field(&AudioSource::play_on_start, "play_on_start",
                   "Play as soon as the entity exists, instead of waiting for audio.play")
            .field(&AudioSource::group, "group",
                   "Name from audio_groups in project.json, whose volume also applies")
            .field(&AudioSource::spatial, "spatial",
                   "Comes from the entity's position: quieter with distance, and from its side")
            .field(&AudioSource::min_distance, "min_distance",
                   "Spatial: full volume within this many meters. Halves with every doubling of it",
                   {.min = 0.001f})
            .field(&AudioSource::max_distance, "max_distance",
                   "Spatial: silent beyond this many meters", {.min = 0.001f})
            .field(&AudioSource::doppler, "doppler",
                   "Spatial: how much higher it gets while it and the listener come closer, and "
                   "lower while they part. 1 is as in reality, 0 turns this off, as for music",
                   {.min = 0.0f, .max = 10.0f})
            .build()));
    types.push_back(component<AudioListener>(
        StructBuilder<AudioListener>("audio_listener",
                                     "Where spatial sounds are heard from. Without one, that is "
                                     "the camera")
            .field(&AudioListener::volume, "volume", "Volume of the whole game",
                   {.min = 0.0f, .max = 10.0f})
            .build()));
    types.push_back(component<AudioRays>(
        StructBuilder<AudioRays>(
            "audio_rays",
            "Finds out how the place around the listener sounds, with rays that bounce off "
            "colliders. Large rooms then have a long reverb, open places have next to none, and "
            "sounds behind walls are muffled until a door opens. Only for sounds with spatial set, "
            "and only the first one in a scene is used")
            .field(&AudioRays::reverb, "reverb", "How loud rooms answer. 0 turns this off",
                   {.min = 0.0f, .max = 2.0f})
            .field(&AudioRays::muffling, "muffling",
                   "How much walls hold back. At 1 a sound behind them is dull and quiet, 0 turns "
                   "this off",
                   {.min = 0.0f, .max = 1.0f})
            .field(
                &AudioRays::absorption, "absorption",
                "Share of the sound that surfaces swallow, which makes the reverb shorter. "
                "0.03 is bare concrete, 0.15 a furnished room, 0.4 one with carpets and curtains",
                {.min = 0.01f, .max = 1.0f})
            .field(&AudioRays::damping, "damping",
                   "How much sooner high notes are gone, like reverb_damping of audio_effect",
                   {.min = 0.0f, .max = 1.0f})
            .field(&AudioRays::rays, "rays",
                   "New rays in every tick. More follow changes more exactly, and cost more time",
                   {.min = 1.0f, .max = 256.0f})
            .build()));
    types.push_back(component<AudioEffect>(
        StructBuilder<AudioEffect>(
            "audio_effect",
            "Changes how sounds are heard, such as behind a door, on a radio, or in a cave. All "
            "fields can change while the game runs. For each group, and for everything, only the "
            "first one counts")
            .choice(&AudioEffect::applies_to, "applies_to", {"source", "group", "everything"},
                    "source: what the audio_source of this entity plays. group: all sounds in a "
                    "group. everything: all sounds of the game. A sound can have one of each")
            .field(&AudioEffect::group, "group",
                   "Group: its name from audio_groups in project.json")
            .field(&AudioEffect::low_pass, "low_pass",
                   "Takes away what is higher than this frequency in Hz, which muffles. 700 is "
                   "behind a door, 20000 changes nothing",
                   {.min = 20.0f, .max = 20000.0f})
            .field(&AudioEffect::high_pass, "high_pass",
                   "Takes away what is lower than this frequency in Hz, which makes thin. 400 is a "
                   "small speaker, 0 changes nothing",
                   {.min = 0.0f, .max = 20000.0f})
            .field(&AudioEffect::distortion, "distortion",
                   "Overdrives the sound like a cheap speaker, before the filters. 0 is clean",
                   {.min = 0.0f, .max = 1.0f})
            .field(
                &AudioEffect::reverb, "reverb",
                "How loud the room answers. At 1 it is as loud as the sound itself, 0 is no room",
                {.min = 0.0f, .max = 4.0f})
            .field(&AudioEffect::reverb_seconds, "reverb_seconds",
                   "How long the room takes to become silent (60 decibels). A furnished room has "
                   "0.5, a hall 2, a cathedral 6",
                   {.min = 0.05f, .max = 30.0f})
            .field(&AudioEffect::reverb_damping, "reverb_damping",
                   "How much sooner high notes are gone, as with carpets and curtains. At 0.5 they "
                   "take half the time, at 0 the same",
                   {.min = 0.0f, .max = 1.0f})
            .build()));
    types.push_back(component<Script>(
        StructBuilder<Script>("script", "Runs a Lua script for this entity")
            .field(&Script::source, "source", "Path of a .lua file", {.required = true})
            .build()));
    types.push_back(component<UiBox>(
        StructBuilder<UiBox>(
            "ui",
            "A rectangle on the screen, inside the parent's ui if it has one. Sizes "
            "are pixels at the project's width and height, and scale with the window")
            .choice(&UiBox::anchor, "anchor",
                    {"top_left", "top", "top_right", "left", "center", "right", "bottom_left",
                     "bottom", "bottom_right"},
                    "Point of the parent that the same point of this element is placed on")
            .field(&UiBox::x, "x", "Moves right from the anchor")
            .field(&UiBox::y, "y", "Moves down from the anchor")
            .field(&UiBox::width, "width", "0 fits the content. Text wraps at this width",
                   {.min = 0.0f})
            .field(&UiBox::height, "height", "0 fits the content", {.min = 0.0f})
            .field(&UiBox::fill_x, "fill_x", "Take the parent's full width")
            .field(&UiBox::fill_y, "fill_y", "Take the parent's full height")
            .choice(&UiBox::stack, "stack", {"none", "row", "column"},
                    "Place children one after another instead of by their anchors")
            .field(&UiBox::gap, "gap", "Space between stacked children", {.min = 0.0f})
            .field(&UiBox::padding, "padding", "Space between the edge and the content",
                   {.min = 0.0f})
            .field(&UiBox::color, "color", "Linear RGB background color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&UiBox::opacity, "opacity", "Background opacity: 0 shows no background",
                   {.min = 0.0f, .max = 1.0f})
            .field(&UiBox::corner_radius, "corner_radius", "Rounds the corners", {.min = 0.0f})
            .field(&UiBox::follow, "follow",
                   "Place this over the parent, an entity in the 3D world, instead of at a fixed "
                   "place on the screen. Hidden while the parent is behind the camera")
            .field(&UiBox::visible, "visible", "false hides this element and its children")
            .build()));
    types.push_back(component<UiImage>(
        StructBuilder<UiImage>("image", "A picture that fills the entity's ui rectangle")
            .field(&UiImage::source, "source", "Path of a .png or other image", {.required = true})
            .field(&UiImage::color, "color", "Linear RGB tint", {.min = 0.0f, .max = 1.0f})
            .field(&UiImage::opacity, "opacity", "Lower it to fade the picture out",
                   {.min = 0.0f, .max = 1.0f})
            .field(&UiImage::rotation, "rotation",
                   "Turns it clockwise around its middle, in degrees")
            .build()));
    types.push_back(component<Text>(
        StructBuilder<Text>("text", "Text inside the entity's ui rectangle")
            .field(&Text::value, "value",
                   "The text. Use \\n for a new line. {fps}, {right_ms}, and {right_triangles} "
                   "become the pictures per second, and how many milliseconds of the GPU and "
                   "triangles a picture takes. With compare, there are also {left_ms} and "
                   "{left_triangles}")
            .field(&Text::size, "size", "Font size in pixels", {.min = 1.0f, .max = 512.0f})
            .field(&Text::color, "color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Text::bold, "bold", "Use the bold font")
            .field(&Text::font, "font", "Path of a .ttf or .otf file to use instead")
            .field(&Text::opacity, "opacity", "Lower it to fade the text out",
                   {.min = 0.0f, .max = 1.0f})
            .field(
                &Text::shadow, "shadow",
                "Opacity of a soft, dark shadow around the letters, to read them on any background",
                {.min = 0.0f, .max = 1.0f})
            .choice(&Text::align, "align", {"left", "center", "right"}, "Horizontal alignment")
            .build()));
    types.push_back(component<Button>(
        StructBuilder<Button>(
            "button",
            "Makes the entity's ui clickable. Calls on_click(button) in its script, "
            "or in the nearest parent's script that has that function")
            .field(&Button::hover_color, "hover_color",
                   "Background while the mouse is over it, or while it is selected",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Button::pressed_color, "pressed_color", "Background while it is held down",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Button::enabled, "enabled", "false ignores clicks")
            .field(&Button::selected, "selected",
                   "Whether enter and a gamepad's A click this one first. Arrow keys, the "
                   "directional pad, and the left stick select another one")
            .build()));
    types.push_back(component<Slider>(
        StructBuilder<Slider>(
            "slider",
            "A knob on a line inside the entity's ui rectangle, which the mouse drags, and left "
            "and "
            "right move while it is selected. Calls on_change(element), found like on_click")
            .field(&Slider::value, "value", "Where the knob is")
            .field(&Slider::min, "min", "Value at the left end")
            .field(&Slider::max, "max", "Value at the right end")
            .field(&Slider::step, "step", "Allows only values this far apart. 0 allows all",
                   {.min = 0.0f})
            .field(&Slider::track_color, "track_color", "Linear RGB color of the line",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Slider::fill_color, "fill_color", "Color of the line left of the knob",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Slider::knob_color, "knob_color", "Color of the knob",
                   {.min = 0.0f, .max = 1.0f})
            .build()));
    types.push_back(component<Toggle>(
        StructBuilder<Toggle>(
            "toggle",
            "A switch that fills the entity's ui rectangle. Calls on_change(element), found like "
            "on_click")
            .field(&Toggle::on, "on", "Whether it is switched on")
            .field(&Toggle::off_color, "off_color", "Linear RGB background color while it is off",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Toggle::on_color, "on_color", "Background color while it is on",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Toggle::knob_color, "knob_color", "Color of the knob",
                   {.min = 0.0f, .max = 1.0f})
            .build()));
    types.push_back(component<TextInput>(
        StructBuilder<TextInput>(
            "text_input",
            "Lets the player change the entity's text, after a click or enter. Calls "
            "on_change(element) for every change and on_submit(element) for enter, found like "
            "on_click")
            .field(&TextInput::placeholder, "placeholder", "Shown while there is no text")
            .field(&TextInput::max_length, "max_length", "Most characters that fit",
                   {.min = 1.0f, .max = 10000.0f})
            .build()));
    types.push_back(component<Scroll>(
        StructBuilder<Scroll>(
            "scroll",
            "Cuts off the children outside the entity's ui rectangle, which needs a height, and "
            "lets the mouse wheel move them")
            .field(&Scroll::offset, "offset", "How far down it is, in pixels", {.min = 0.0f})
            .field(&Scroll::bar_color, "bar_color",
                   "Linear RGB color of the bar that shows the position",
                   {.min = 0.0f, .max = 1.0f})
            .build()));
    types.push_back(component<RosCamera>(
        StructBuilder<RosCamera>(
            "ros_camera",
            "Sends what the camera of this entity sees to ROS 2, as topic/image_raw and "
            "topic/camera_info. The frame of the pictures has _optical added to it")
            .field(&RosCamera::out, &RosTopic::topic, "topic", "Name of the topic")
            .field(&RosCamera::out, &RosTopic::frame, "frame",
                   "Name of the frame in its messages. Empty is the name of the entity")
            .field(&RosCamera::out, &RosTopic::rate, "rate",
                   "Messages per second of game time, at most one per tick", {.min = 0.01f})
            .field(&RosCamera::width, "width", "Width of the picture in pixels",
                   {.min = 1.0f, .max = 8192.0f})
            .field(&RosCamera::height, "height", "Height of the picture in pixels",
                   {.min = 1.0f, .max = 8192.0f})
            .field(&RosCamera::depth, "depth",
                   "Also send distances in meters, as topic/depth/image_raw")
            .field(&RosCamera::out, &RosTopic::reliable, "reliable",
                   "Repeat messages that get lost, instead of only sending new ones")
            .build()));
    types.push_back(component<RosLidar>(
        StructBuilder<RosLidar>(
            "ros_lidar",
            "Measures distances to colliders all around, and sends them to ROS 2: a LaserScan with "
            "one ring, a PointCloud2 with more. Ignores the body that it is mounted on")
            .field(&RosLidar::out, &RosTopic::topic, "topic", "Name of the topic")
            .field(&RosLidar::out, &RosTopic::frame, "frame",
                   "Name of the frame in its messages. Empty is the name of the entity")
            .field(&RosLidar::out, &RosTopic::rate, "rate",
                   "Messages per second of game time, at most one per tick", {.min = 0.01f})
            .field(&RosLidar::samples, "samples", "Rays in each ring",
                   {.min = 1.0f, .max = 65536.0f})
            .field(&RosLidar::rings, "rings", "Rings above each other",
                   {.min = 1.0f, .max = 256.0f})
            .field(&RosLidar::min_angle, "min_angle",
                   "Start of a ring in degrees. 0 is ahead, 90 left",
                   {.min = -360.0f, .max = 360.0f})
            .field(&RosLidar::max_angle, "max_angle", "End of a ring in degrees",
                   {.min = -360.0f, .max = 360.0f})
            .field(&RosLidar::min_elevation, "min_elevation", "Angle of the lowest ring in degrees",
                   {.min = -90.0f, .max = 90.0f})
            .field(&RosLidar::max_elevation, "max_elevation",
                   "Angle of the highest ring in degrees", {.min = -90.0f, .max = 90.0f})
            .field(&RosLidar::min_range, "min_range", "Closest distance in meters", {.min = 0.0f})
            .field(&RosLidar::max_range, "max_range", "Farthest distance in meters", {.min = 0.01f})
            .field(&RosLidar::out, &RosTopic::reliable, "reliable",
                   "Repeat messages that get lost, instead of only sending new ones")
            .build()));
    types.push_back(component<RosImu>(
        StructBuilder<RosImu>("ros_imu",
                              "Sends how a moving body turns and accelerates to ROS 2, as an Imu")
            .field(&RosImu::out, &RosTopic::topic, "topic", "Name of the topic")
            .field(&RosImu::out, &RosTopic::frame, "frame",
                   "Name of the frame in its messages. Empty is the name of the entity")
            .field(&RosImu::out, &RosTopic::rate, "rate",
                   "Messages per second of game time, at most one per tick", {.min = 0.01f})
            .field(&RosImu::out, &RosTopic::reliable, "reliable",
                   "Repeat messages that get lost, instead of only sending new ones")
            .build()));
    types.push_back(component<RosOdometry>(
        StructBuilder<RosOdometry>(
            "ros_odometry",
            "Sends where a moving body is and how fast it moves to ROS 2, without "
            "any error, as an Odometry")
            .field(&RosOdometry::out, &RosTopic::topic, "topic", "Name of the topic")
            .field(&RosOdometry::out, &RosTopic::frame, "frame",
                   "Frame that the position is given in")
            .field(&RosOdometry::out, &RosTopic::rate, "rate",
                   "Messages per second of game time, at most one per tick", {.min = 0.01f})
            .field(&RosOdometry::out, &RosTopic::reliable, "reliable",
                   "Repeat messages that get lost, instead of only sending new ones")
            .build()));
    types.push_back(component<RosJointStates>(
        StructBuilder<RosJointStates>(
            "ros_joint_states",
            "Sends the hinges and slides of this entity and all below it to ROS 2, as a "
            "JointState in radians and meters")
            .field(&RosJointStates::out, &RosTopic::topic, "topic", "Name of the topic")
            .field(&RosJointStates::out, &RosTopic::frame, "frame",
                   "Name of the frame in its messages. Empty is the name of the entity")
            .field(&RosJointStates::out, &RosTopic::rate, "rate",
                   "Messages per second of game time, at most one per tick", {.min = 0.01f})
            .field(&RosJointStates::command_topic, "command_topic",
                   "Listens here for a JointState with targets for the motors of the named joints")
            .field(&RosJointStates::out, &RosTopic::reliable, "reliable",
                   "Repeat messages that get lost, instead of only sending new ones")
            .build()));
    types.push_back(component<RosTwist>(
        StructBuilder<RosTwist>("ros_twist",
                                "Moves the body as a Twist from ROS 2 says: ahead, sideways, and "
                                "turning around the vertical axis")
            .field(&RosTwist::topic, "topic", "Name of the topic")
            .field(&RosTwist::timeout, "timeout",
                   "Stops after this many seconds without a message. 0 never does", {.min = 0.0f})
            .build()));
    return types;
}

}  // namespace

// glm::eulerAngles loses three digits near a yaw of 90 degrees, which makes cameras shake.
glm::vec3 to_degrees(const glm::quat& rotation) {
    const glm::mat3 m = glm::mat3_cast(rotation);
    const float y = std::atan2(-m[0][2], std::hypot(m[0][0], m[0][1]));
    const float z = std::atan2(m[0][1], m[0][0]);
    // At exactly 90 degrees X and Z do the same. This finds the X that belongs to the chosen Z.
    const float sine = std::sin(z);
    const float cosine = std::cos(z);
    const float x =
        std::atan2(sine * m[2][0] - cosine * m[2][1], cosine * m[1][1] - sine * m[1][0]);
    return glm::degrees(glm::vec3(x, y, z));
}

glm::mat4 Transform::matrix() const {
    const glm::mat4 moved = glm::translate(glm::mat4(1.0f), position);
    const glm::mat4 rotated = moved * glm::mat4_cast(glm::quat(glm::radians(rotation)));
    return glm::scale(rotated, scale);
}

const ComponentTypes& builtin_component_types() {
    static const ComponentTypes types =
        std::make_shared<const std::vector<ComponentType>>(make_component_types());
    return types;
}

const std::vector<ComponentType>& component_types() {
    return *builtin_component_types();
}

const ComponentType* find_component_type(const std::string& name) {
    for (const ComponentType& type : component_types()) {
        if (type.layout.name == name) return &type;
    }
    return nullptr;
}

const std::vector<std::string>& builtin_meshes() {
    static const std::vector<std::string> names = {"cube", "sphere", "plane", "cylinder"};
    return names;
}

bool is_builtin_mesh(const std::string& name) {
    const std::vector<std::string>& names = builtin_meshes();
    return std::find(names.begin(), names.end(), name) != names.end();
}

}  // namespace kiln
