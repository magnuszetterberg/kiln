#ifndef COPIES_GLSL
#define COPIES_GLSL
// Copies of meshes, such as the trees of a forest. Must match PackedCopy in copies.h, and GpuField in
// copy_store.cpp. The shaders of games are compiled together with this, so no name here may be one
// that a game could use.
struct PackedCopy {
    vec3 position;
    uint turn_and_size;
};
// What the copies of one mesh have in common.
struct CopyField {
    mat4 world;
    vec4 sphere;     // around the mesh, before scaling
    uvec4 material;  // as in Instance, but w is the number of simpler versions of the mesh
    float errors[8];  // of those
    float least;      // distances from the camera
    float most;
    float full;           // from here on there are fewer, or 0
    float reach;          // how far a shader moves vertices
    float scale;          // of world
    float allowed_error;  // of simpler versions, for each meter of distance
    float fades;          // over so many meters before the end of most
    uint ground;          // where the landscape starts in the heights, plus 1, or 0
    vec4 least_eye;  // where shadow maps measure these limits from. w: how far outside of them, as a
                     // share of each, the camera still sees some pixels
    vec4 most_eye;
};
layout(set = 0, binding = 40, std430) readonly buffer Copies { PackedCopy packed_copies[]; };
layout(set = 0, binding = 41, std430) readonly buffer CopyFields { CopyField copy_fields[]; };

float packed_copy_size(PackedCopy copy) {
    return unpackHalf2x16(copy.turn_and_size).y;
}
mat4 packed_copy_matrix(PackedCopy copy, float size) {
    const float angle = float(copy.turn_and_size & 0xFFFF) * (6.283185307 / 65536.0);
    const float c = cos(angle) * size;
    const float s = sin(angle) * size;
    return mat4(c, 0, -s, 0, 0, size, 0, 0, s, 0, c, 0, copy.position, 1);
}
#endif
