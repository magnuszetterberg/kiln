// Where the data of each light probe is stored. Must match probes.cpp. Include after frame.glsl and
// directions.glsl.

const int kProbesPerRow = 128;
const int kFaceSize = 12;         // of the pictures that a probe takes in 6 directions
const int kIrradianceTile = 8;    // tiles are octahedral maps with a border of one texel
const int kDetailTile = 16;

ivec2 probe_tile(uint probe, ivec2 tile) {
    return ivec2(probe % kProbesPerRow, probe / kProbesPerRow) * tile;
}

// How far each probe was moved out of what it was in. The last number is 0 if it cannot be used, 1 if
// it can, and 2 or more if it has no pictures yet. Then it has the light of the probe with the number
// that is left after taking away 2.
layout(set = 0, binding = 22) uniform texture2D probe_places;

vec4 probe_place(uint probe) { return texelFetch(probe_places, probe_tile(probe, ivec2(1)), 0); }

#ifdef PROBE_LIST
// What a shader works on: numbers of probes, with a mark on those whose old light is wrong.
layout(set = 0, binding = 23, std430) readonly buffer ProbeList { uint probe_list[]; };
const uint kFresh = 0x80000000u;
#endif

// The grid that a probe belongs to.
uint probe_grid(uint probe) {
    uint grid = uint(frame.clock.w) - 1;
    while (grid > 0 && probe < frame.probe_counts[grid].w) --grid;
    return grid;
}

float probe_spacing(uint probe) { return frame.probe_origin[probe_grid(probe)].w; }

uvec3 probe_cell(uint probe, uint grid) {
    const uvec3 counts = frame.probe_counts[grid].xyz;
    probe -= frame.probe_counts[grid].w;
    return uvec3(probe % counts.x, probe / counts.x % counts.y, probe / (counts.x * counts.y));
}

vec3 probe_position(uint probe) {
    const uint grid = probe_grid(probe);
    return frame.probe_origin[grid].xyz +
           vec3(probe_cell(probe, grid)) * frame.probe_origin[grid].w + probe_place(probe).xyz;
}
