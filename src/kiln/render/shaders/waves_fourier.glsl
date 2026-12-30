// Adds up thousands of waves at every texel of a tile, with a fast Fourier transform: first along
// X, then along Z (Tessendorf 2004). Each place has four complex numbers, whose parts are eight
// different things about the surface. Must match water.cpp.

const uint kSize = 256;  // texels along a tile
const uint kWaveSizes = 4;
// Must match assets/waves.h.
const int kMostRepeats = 40;
const uint kCellsInRow = 81;
const uint kWaveCells = kCellsInRow * kCellsInRow;
const float kPi = 3.14159265359;

layout(push_constant) uniform Job {
    uint now;      // the time as a share of the time after which waves repeat, times 2 to the 32
    uint between;  // the same for the moments at which foam is looked for
    uint foam;     // 1 to look for foam
    uint unused;
} job;

// After the first step: for each size of waves, number of repeats along Z, and texel along X.
layout(set = 0, binding = 384, std430) buffer Rows { vec4 rows[]; };

#ifdef WAVE_TILES
struct Tile {
    float width;
    float usual_push;  // together, all waves of this size. 0 if they leave no foam.
    float limit;       // how many times that breaks
    float unused;
};
layout(set = 0, binding = 1, std430) readonly buffer Tiles { Tile tiles[]; };

bool leaves_foam(Tile tile) {
    return tile.usual_push > 0.0 && tile.limit < 5.0;
}
#endif

uint row_place(uint layer, uint cell_z, uint x) {
    return ((layer * kCellsInRow + cell_z) * kSize + x) * 2;
}

vec2 times(vec2 a, vec2 b) {
    return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}
vec4 times_both(vec4 a, vec2 b) {
    return vec4(times(a.xy, b), times(a.zw, b));
}

shared vec4 line[2][kSize];

// Four numbers at a time, so that there are only four rounds (Cooley and Tukey 1965). They start in
// an order where the digits of their place, to base 4, are reversed. Then each round can write its
// results to where it read from.
uint reversed(uint place) {
    return (place & 3u) << 6 | (place & 12u) << 2 | (place & 48u) >> 2 | place >> 6;
}

void transform(uint index) {
    for (uint span = 1; span < kSize; span *= 4) {
        barrier();
        const uint within = index % span;
        const uint first = (index - within) * 4 + within;
        const float angle = 2.0 * kPi * float(within) / float(4 * span);
        const vec2 turn = vec2(cos(angle), sin(angle));
        const vec2 turn_2 = times(turn, turn);
        const vec2 turn_3 = times(turn_2, turn);
        for (uint i = 0; i < 2; ++i) {
            const vec4 a = line[i][first];
            const vec4 b = times_both(line[i][first + span], turn);
            const vec4 c = times_both(line[i][first + 2 * span], turn_2);
            const vec4 d = times_both(line[i][first + 3 * span], turn_3);
            const vec4 even = a + c;
            const vec4 odd = a - c;
            const vec4 both = b + d;
            const vec4 apart = (b - d).yxwz * vec4(-1, 1, -1, 1);  // times i
            line[i][first] = even + both;
            line[i][first + span] = odd + apart;
            line[i][first + 2 * span] = even - both;
            line[i][first + 3 * span] = odd - apart;
        }
    }
    barrier();
}

// Fills the line with everything the first step found for a texel along X.
void read_rows(uint index, uint layer, uint x) {
    for (uint i = 0; i < 4; ++i) {
        const uint place = index * 4 + i;
        const uint number = reversed(place);
        const int z = int(number) - (number >= kSize / 2 ? int(kSize) : 0);
        if (abs(z) > kMostRepeats) {
            line[0][place] = vec4(0.0);
            line[1][place] = vec4(0.0);
            continue;
        }
        const float middle = kPi * float(z) / float(kSize);
        const vec2 shift = vec2(cos(middle), sin(middle));
        const uint from = row_place(layer, uint(z + kMostRepeats), x);
        line[0][place] = times_both(rows[from], shift);
        line[1][place] = times_both(rows[from + 1], shift);
    }
}
