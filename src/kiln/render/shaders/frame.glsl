// Data shared by all passes. Must match the structs in renderer.cpp.
layout(set = 0, binding = 256, std140) uniform Frame {
    mat4 view_projection;
    mat4 inverse_view_projection;
    vec4 camera_position;
    vec4 environment;
    uint light_count;
    float exposure;
    vec2 target_size;
    vec4 camera_right_occlusion_radius;
    vec4 camera_up_pixel_scale;  // w: how many pixels a meter covers at a distance of 1 meter
    vec4 sky;  // cosine and sine of its rotation, and the number of versions for reflections
    vec4 probe_origin[4];   // of each grid: position of its first light probe, and the distance
                            // between them. From the finest to the coarsest
    uvec4 probe_counts[4];  // in each direction, and the number of the first one
    mat4 previous_view_projection;  // without jitter
    vec4 jitter;  // how far the picture is moved in pixels, number of the frame, and whether there
                  // was one before it
    vec4 depth_to_distance;  // see reflections.glsl
    vec4 output_size_bloom;  // size of the final picture, strength of the glow
    vec4 fog_color_density;
    vec4 fog_shape;  // height where the density holds, how much thinner it gets per meter, the time in
                     // seconds, and the strength of light shafts
    vec4 lens;       // see blur_radius in lens.glsl. w: how much of the motion between two frames is
                     // exposed
    vec4 film;       // look, contrast, saturation, and vignette
    vec4 film_noise;  // grain, colored edges, streaks, and a number that changes with every frame
    vec4 film_shadows;
    vec4 film_highlights;
    vec4 clock;  // time in seconds now, and at the last picture. z: number of decals. w: number of
                 // grids of light probes
    vec4 picture_parameters[2];  // for a shader of the game that changes the finished picture
    // See SkyPainter::Constants.
    vec4 air_sun;        // toward the sun. w: 1 if the scene has an atmosphere
    vec4 air_sunlight;   // before the air. w: haze
    vec4 air_moon;       // toward the moon. w: how bright stars are
    vec4 air_moonlight;  // w: how bright the darkest night is
    vec4 clouds;         // how much of the sky they cover, their height, thickness, and density
    vec4 cloud_move;     // along X and Z. z: how far stars turned
    vec4 cloud_shade;    // middle of the shade of clouds along X and Z, half its width, and height
    vec4 mirror;  // middle and radius of what reflects its surroundings. No radius if there is none
    vec4 seen;    // which part of the width is seen, from and to. z: where the line is that splits
                  // the picture, or below 0. w: how far it goes to the side for each pixel down
    vec4 compare_line;  // color and half of the width of that line
} frame;

// For what is drawn by somebody else. Takes a share of the width.
bool is_out_of_sight(float across) {
    return across < frame.seen.x || across > frame.seen.y;
}

// Where a pixel's surface is, given its position in pixels and its depth.
vec3 world_position(vec2 pixel, float depth) {
    const vec2 uv = pixel / frame.target_size;
    const vec4 world = frame.inverse_view_projection *
                       vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return world.xyz / world.w;
}

const float kPi = 3.14159265359;
