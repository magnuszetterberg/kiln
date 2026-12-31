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
// Three of them, for much less than calling random three times (PCG3D, Jarzynski and Olano 2020).
vec3 random3(vec3 p) {
    uvec3 q = floatBitsToUint(p + 0.0);
    // Other factors for each, or places on a diagonal would get the same number twice.
    q = (q ^ (q >> 16)) * uvec3(1597334673u, 3812015801u, 2798796415u) + 1013904223u;
    q.x += q.y * q.z;
    q.y += q.z * q.x;
    q.z += q.x * q.y;
    q ^= q >> 16;
    q.x += q.y * q.z;
    q.y += q.z * q.x;
    q.z += q.x * q.y;
    return vec3(q >> 8) / 16777216.0;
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
// The same noise, and how much it rises in each direction. For bumps, this is four times as fast as
// comparing the noise with that of three places next to it.
float noise(vec3 p, out vec3 slope) {
    const vec3 cell = floor(p);
    const vec3 f = p - cell;
    const vec3 t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const vec2 e = vec2(0.0, 1.0);
    // The corners at the lower end of X, and at the upper one.
    const vec4 low = vec4(random(cell), random(cell + e.xyx), random(cell + e.xxy),
                          random(cell + e.xyy));
    const vec4 high = vec4(random(cell + e.yxx), random(cell + e.yyx), random(cell + e.yxy),
                           random(cell + e.yyy));
    const vec4 along_x = mix(low, high, t.x);
    const vec2 along_y = mix(along_x.xz, along_x.yw, t.y);
    const vec2 rise_x = mix((high - low).xz, (high - low).yw, t.y);
    slope = 30.0 * f * f * (f - 1.0) * (f - 1.0) *
            vec3(mix(rise_x.x, rise_x.y, t.z),
                 mix(along_x.y - along_x.x, along_x.w - along_x.z, t.z), along_y.y - along_y.x);
    return mix(along_y.x, along_y.y, t.z);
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
