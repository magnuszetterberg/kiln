// What the shaders of games can use, in addition to all of GLSL. The functions that Kiln calls are
// described in docs/building-games.md.
#include "mesh_surface.glsl"

struct Place {
    vec3 position;  // in the world, in meters
    vec3 local;     // in the mesh
    vec3 middle;    // of the entity, in the world
    vec3 normal;    // without bumps
    vec3 view;      // direction to the camera
    vec2 uv;
    float time;     // in seconds
};

float kiln_parameter(int index);

// Different for every place, from 0 to 1.
float random(vec3 p) {
    uvec3 q = floatBitsToUint(p + 0.0) * uvec3(1597334673u, 3812015801u, 2798796415u);
    q ^= q.yzx >> 15;
    uint n = (q.x ^ q.y ^ q.z) * 1597334673u;
    n ^= n >> 16;
    n *= 2246822519u;
    return float(n >> 8) / 16777216.0;
}
float random(vec2 p) {
    return random(vec3(p, 0.0));
}

// Smooth hills and valleys that are about 1 wide, from 0 to 1.
float noise(vec3 p) {
    const vec3 cell = floor(p);
    const vec3 f = p - cell;
    const vec3 t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const vec2 e = vec2(0.0, 1.0);
    return mix(mix(mix(random(cell), random(cell + e.yxx), t.x),
                   mix(random(cell + e.xyx), random(cell + e.yyx), t.x), t.y),
               mix(mix(random(cell + e.xxy), random(cell + e.yxy), t.x),
                   mix(random(cell + e.xyy), random(cell + e.yyy), t.x), t.y), t.z);
}
float noise(vec2 p) {
    return noise(vec3(p, 0.5));
}

// Noise with smaller noise on top, like clouds. From 0 to 1.
float clouds(vec3 p, int layers) {
    float sum = 0.0;
    float share = 0.5;
    float all = 0.0;
    for (int i = 0; i < layers; ++i) {
        sum += share * noise(p);
        all += share;
        share *= 0.5;
        p = p * 2.03 + 17.1;
    }
    return sum / max(all, 1e-4);
}

// The base_color_texture of the material. White in picture().
vec4 image(vec2 uv);

// Only for picture(): what the camera sees at another place, with all other effects. Uv goes from
// the top left to the bottom right.
vec3 seen(vec2 uv);
// Only for picture(): meters from the camera plane. A very large number where there is only sky.
float distance_at(vec2 uv);
