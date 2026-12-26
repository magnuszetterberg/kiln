// Waves that repeat after a tile. Must match Wave in assets/waves.h and GpuWave in water.cpp.
const uint kWaveSizes = 4;
const uint kWavesPerSize = 48;

struct Wave {
    ivec2 count;
    vec2 direction;
    float height;
    float per_meter;
    float per_second;
    float now;  // radians at the middle of the water
};

layout(push_constant) uniform Job {
    uint first_wave;
    uint waters;
    uvec2 unused;
} job;

layout(set = 0, binding = 0, std430) readonly buffer Waves { Wave waves[]; };

// Cosine and sine of a wave in the middle of a texel. Counts whole steps around the circle, so that
// the edges of the tile match exactly.
vec2 wave_at(Wave wave, ivec2 texel, int size, float seconds_ago) {
    const ivec2 middle = 2 * texel + 1;
    const int steps = (wave.count.x * middle.x + wave.count.y * middle.y) & (2 * size - 1);
    const float angle =
        3.14159265359 * float(steps) / float(size) + wave.now + wave.per_second * seconds_ago;
    return vec2(cos(angle), sin(angle));
}
