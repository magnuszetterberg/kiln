// Water that flows: particles carry it, and a grid keeps it from being squeezed. See fluids.h.
// All steps of the simulation share these buffers. Must match fluids.cpp.

// Packed, because all particles are read and written in every step.
struct Particle {
    float place[3];  // in cells of the grid
    uint state;      // see pack_state
    uint moves[6];   // see unpack_moves
};

// The speed of a particle in meters per second, and in each row how that part of it changes along
// x,
// y, and z for each cell (Jiang et al. 2015, "The affine particle-in-cell method").
struct Moves {
    vec3 speed;
    vec3 change[3];
};
Moves unpack_moves(uint stored[6]) {
    const vec2 a = unpackHalf2x16(stored[0]);
    const vec2 b = unpackHalf2x16(stored[1]);
    const vec2 c = unpackHalf2x16(stored[2]);
    const vec2 d = unpackHalf2x16(stored[3]);
    const vec2 e = unpackHalf2x16(stored[4]);
    const vec2 f = unpackHalf2x16(stored[5]);
    return Moves(vec3(a, b.x), vec3[](vec3(b.y, c), vec3(d, e.x), vec3(e.y, f)));
}
uint[6] pack_moves(Moves m) {
    return uint[](packHalf2x16(m.speed.xy), packHalf2x16(vec2(m.speed.z, m.change[0].x)),
                  packHalf2x16(m.change[0].yz), packHalf2x16(m.change[1].xy),
                  packHalf2x16(vec2(m.change[1].z, m.change[2].x)), packHalf2x16(m.change[2].yz));
}

// How much of a drop is foam, from 0 to 1, and how much water is around it, from 0 to 1.
// The foam, how much company it has, and a random number below 256 that it keeps.
uint pack_state(float foam, float company, uint number) {
    return packUnorm2x16(vec2(foam, 0.0)) | uint(clamp(company, 0.0, 1.0) * 255.0 + 0.5) << 16 | number << 24;
}
float foam_of(uint state) {
    return unpackUnorm2x16(state).x;
}

struct Body {
    mat4 to_local;  // from the grid, in meters
    mat4 past;      // from local to where that was in the last picture
    vec4 size;      // half of a box. w: how much rounder and larger it is
    vec4 shape;     // whether it is a cylinder, whether it moves, and the radius around all of it
};

struct Source {
    mat4 place;  // in the grid, in meters. Pours along -Z
    vec4 shape;  // radius, speed
};

// Sums of particles around each place. Whole numbers, because only those can be added atomically,
// and
// two in each, because that is most of the work with particles.
struct Sums {
    uint faces[3];  // momentum in the upper 20 bits, with a sign, and weight in the lower 12
    uint filled;    // how many particles are in the cell in the upper 8, and weight around its middle
};
const uint kWeightBits = 12;
const float kWeightScale = 128.0;     // enough for eight times as many particles as usual
const float kMomentumScale = 1024.0;  // enough for that many at 16 meters per second
const uint kOneParticle = 1u << 24;
const float kFillScale = 32768.0;

uint count_in(uint filled) {
    return filled >> 24;
}

struct Balance {
    float flows_out;  // what would leave the cell, in meters per second
    float too_much;   // how much too full it is, in cells
    uint low;         // how open its lower faces are, 8 bits each. Bit 24 is set if there is water
    uint high;        // the same for its upper ones
};
struct Face {
    float speed[3];  // through the lower faces of the cell, in meters per second
    uint more;       // see pack_more
};
struct Solid {
    // How much of the lower faces is covered, and then how much of the space around the middle of
    // the
    // cell where particles would count as being in it. 8 bits each.
    uint closed;
    // Up to eight bodies, the nearest first, 8 bits each. 0 for none. In a corner, seven can meet.
    uint nearby[2];
};

const uint kTileSide = 4;
const uint kTileCells = 64;
const float kUsualCount = 4.0;  // particles in a cell of calm water

layout(push_constant) uniform Job {
    uvec4 tiles;  // of the grid along each axis. w: most particles
    float cell;   // in meters
    float dt;
    float gravity;
    float passed;     // seconds in which bodies moved to where they are
    uint bodies;
    uint step_number;
    uint option;    // which cells, or which source
    uint amount;    // how many particles are poured
    float foam;
} job;

layout(set = 0, binding = 0, std430) readonly buffer Bodies { Body bodies[]; };
layout(set = 0, binding = 1, std430) readonly buffer Sources { Source sources[]; };
layout(set = 0, binding = 2, std430) readonly buffer Changed { uint changed_tiles[]; };
layout(set = 0, binding = 384, std430) buffer From { Particle particles[]; };
layout(set = 0, binding = 385, std430) buffer To { Particle moved[]; };
layout(set = 0, binding = 386, std430) buffer Counts { uint alive; uint next_alive; uint tile_count; uint spare; } counts;
layout(set = 0, binding = 387, std430) buffer Marks { uint marks[]; };
layout(set = 0, binding = 388, std430) buffer TileList { uint tile_list[]; };
layout(set = 0, binding = 389, std430) buffer Grid { Sums sums[]; };
layout(set = 0, binding = 390, std430) buffer Faces { Face faces[]; };
layout(set = 0, binding = 391, std430) buffer Solids { Solid solids[]; };  // only made when bodies move
layout(set = 0, binding = 392, std430) buffer Pressures { vec2 pressures[]; };  // and what makes room
layout(set = 0, binding = 393, std430) buffer Balances { Balance balances[]; };

// Cells that are close to each other are close in memory.
uint tile_index(uvec3 tile) {
    return (tile.z * job.tiles.y + tile.y) * job.tiles.x + tile.x;
}
uint cell_index(ivec3 cell) {
    const uvec3 c = uvec3(cell);
    const uvec3 inside = c % kTileSide;
    return tile_index(c / kTileSide) * kTileCells + (inside.z * kTileSide + inside.y) * kTileSide +
           inside.x;
}
// The cell of an invocation in a shader that works on tiles.
ivec3 cell_of_tile(uint tile, uvec3 inside) {
    const uvec3 place = uvec3(tile % job.tiles.x, tile / job.tiles.x % job.tiles.y,
                              tile / (job.tiles.x * job.tiles.y));
    return ivec3(place * kTileSide + inside);
}

const ivec3 kAxes[3] = ivec3[](ivec3(1, 0, 0), ivec3(0, 1, 0), ivec3(0, 0, 1));

// Where the lower face of the first cell of an axis is.
vec3 face_offset(int axis) {
    return vec3(0.5) - 0.5 * vec3(kAxes[axis]);
}
// 1 if there is as much water as usual.
float fill_of(uint filled) {
    return float(filled & 0xFFFFFFu) / kFillScale / kUsualCount;
}

// From 0 to 1, for all three axes.
vec3 shares_of(uint bytes) {
    return unpackUnorm4x8(bytes).xyz;
}

// How far a particle is moved to make room, in cells, and how full the cell is.
uint pack_more(vec3 shift, float fill) {
    return packSnorm4x8(vec4(2.0 * shift, fill));
}
vec4 unpack_more(uint more) {
    return unpackSnorm4x8(more) * vec4(0.5, 0.5, 0.5, 1.0);
}

// Bodies move steadily between pictures.
vec3 body_speed(uint body, vec3 place) {
    if (bodies[body].shape.y == 0.0) return vec3(0.0);
    const vec3 local = (bodies[body].to_local * vec4(place, 1.0)).xyz;
    const vec3 way = place - (bodies[body].past * vec4(local, 1.0)).xyz;
    const vec3 speed = way / max(job.passed, 1e-4);
    // Water that is hit by something faster would only disappear.
    const float most = 6.0;
    return speed * min(1.0, most / max(length(speed), 1e-4));
}

// The direction out of a body, or away from it, and how far away a place is. Below 0 inside.
vec4 away_from(uint body, vec3 place) {
    const vec3 p = (bodies[body].to_local * vec4(place, 1.0)).xyz;
    const vec4 size = bodies[body].size;
    vec3 way;
    float far;
    if (bodies[body].shape.x > 0.5) {
        const float across = max(length(p.xz), 1e-6);
        const vec2 d = vec2(across - size.x, abs(p.y) - size.y);
        const vec2 beyond = max(d, 0.0);
        far = length(beyond);
        vec2 to = beyond / max(far, 1e-6);
        if (far == 0.0) {
            to = d.x > d.y ? vec2(1, 0) : vec2(0, 1);
            far = max(d.x, d.y);
        }
        way = vec3(p.x / across * to.x, p.y < 0.0 ? -to.y : to.y, p.z / across * to.x);
    } else {
        const vec3 d = abs(p) - size.xyz;
        const vec3 beyond = max(d, 0.0);
        far = length(beyond);
        way = beyond / max(far, 1e-6);
        if (far == 0.0) {
            far = max(d.x, max(d.y, d.z));
            way = far == d.y ? vec3(0, 1, 0) : far == d.x ? vec3(1, 0, 0) : vec3(0, 0, 1);
        }
        way *= mix(vec3(1.0), vec3(-1.0), lessThan(p, vec3(0.0)));
        far -= size.w;
    }
    // Its inverse only turns, so the other way around it is the transposed one.
    return vec4(way * mat3(bodies[body].to_local), far);
}

uint next_random(inout uint state) {
    state = state * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
    return word >> 22 ^ word;
}
float next_share(inout uint state) {
    return float(next_random(state) >> 8) / 16777216.0;
}
