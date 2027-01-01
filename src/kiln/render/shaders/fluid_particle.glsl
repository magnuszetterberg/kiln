// A drop of a fluid. Must match Fluids::Particle.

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
