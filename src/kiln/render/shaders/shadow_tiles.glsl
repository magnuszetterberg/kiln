// Most places are either in the full light of a lamp, or in its shadow. Finding out which it is once
// for all pixels of a small tile saves the long search for blockers at each of them. Only tiles near
// the edge of a shadow need that. Must match shadow_tiles.h.
const int kShadowTile = 4;  // in pixels

// Two bits for each of the first lamps with shadows.
const uint kUnsure = 0;
const uint kLit = 1;
const uint kDark = 2;  // or out of its reach
const uint kUnknown = 3;  // to the tile itself, which says nothing about others. Not in the result
const uint kTileLights = 64;

// Number is cone.w of a light: 1 for the first one with shadows, and 0 for those without.
uint tile_state(uvec4 states, float number) {
    const uint bit = uint(number) * 2 - 2;
    return bit >= kTileLights * 2 ? kUnsure : states[bit / 32] >> (bit % 32) & 3;
}

// The unsure tiles, which come in groups: Y * kGroupsInRow + X is the number of one.
const uint kTilesInGroup = 4;
const uint kGroupsInRow = 32768;

// What pixels in unsure tiles found out, 16 bits for each lamp: its number, and how much of its light
// arrives. A pixel has room for 4 lamps in each layer.
const float kVisibilitySteps = 63.0;

// Noise from 0 to 1 decides whether to round up, so that the average of many frames is exact.
uint pack_visibility(float number, float visible, float noise) {
    return uint(number) << 6 | uint(min(visible * kVisibilitySteps + noise, kVisibilitySteps));
}

bool find_visibility(uvec2 four, float number, out float visible) {
    const uvec4 found = uvec4(four & 0xFFFFu, four >> 16);
    const bvec4 same = equal(found >> 6, uvec4(uint(number)));
    visible = dot(vec4(found & 63u) * vec4(same), vec4(1.0 / kVisibilitySteps));
    return any(same);
}
