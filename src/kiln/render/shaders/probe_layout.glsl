// Where the data of each light probe is stored. Must match probes.cpp. Include after frame.glsl and
// directions.glsl.

const int kProbesPerRow = 128;
const int kFaceSize = 12;         // of the pictures that a probe takes in 6 directions
const int kIrradianceTile = 8;    // tiles are octahedral maps with a border of one texel
const int kDetailTile = 16;

ivec2 probe_tile(uint probe, ivec2 tile) {
    return ivec2(probe % kProbesPerRow, probe / kProbesPerRow) * tile;
}

uvec3 probe_cell(uint probe) {
    const uvec3 counts = frame.probe_counts.xyz;
    return uvec3(probe % counts.x, probe / counts.x % counts.y, probe / (counts.x * counts.y));
}

vec3 probe_position(uvec3 cell) {
    return frame.probe_origin.xyz + vec3(cell) * frame.probe_origin.w;
}
