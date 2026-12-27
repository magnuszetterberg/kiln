// Meshes and where they are, for vertex shaders. Must match the structs in renderer.cpp.
#include "copies.glsl"
struct Vertex {
    vec4 position_u;
    vec4 normal_v;
    vec4 tangent;
};
struct Instance {
    mat4 world;
    mat4 previous_world;  // in the last frame
    // x: index of the material. z: not 0 if decals leave it out.
    // For a mesh, y: how much further on in the vertices those of the last frame are. w: 0.
    // For a patch of a landscape, y: which one, as two bytes for its place in X and Z, and one for
    // its size. w: where the landscape starts in the heights, plus 1.
    uvec4 material;
};
layout(set = 0, binding = 0, std430) readonly buffer Vertices { Vertex vertices[]; };
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };

// What to draw: an instance, and 0, or a copy. For a copy, the second number has the number of its
// field plus 1 in the lower half, and how much it is enlarged as a half float in the upper one.
Instance read_instance(uvec2 entry) {
    if (entry.y == 0) return instances[entry.x];
    const CopyField field = copy_fields[(entry.y & 0xFFFF) - 1];
    const PackedCopy copy = packed_copies[entry.x];
    const mat4 world =
        field.world * packed_copy_matrix(copy, packed_copy_size(copy) * unpackHalf2x16(entry.y).y);
    return Instance(world, world, uvec4(field.material.xyz, 0));
}

// Landscapes, one after the other. Each starts with the number of its points along each side, and its
// size in meters. Then follow the heights, two in each number.
layout(set = 0, binding = 7, std430) readonly buffer Heights { uint heights[]; };

const uint kPatchSquares = 64;

vec3 ground_position(uint start, uvec2 point) {
    const uint points = heights[start];
    const vec3 size = uintBitsToFloat(uvec3(heights[start + 1], heights[start + 2],
                                            heights[start + 3]));
    const uint index = point.y * points + point.x;
    const uint height = heights[start + 4 + index / 2] >> (index % 2 * 16) & 0xFFFF;
    const vec2 share = vec2(point) / float(points - 1);
    return vec3((share.x - 0.5) * size.x, float(height) / 65535.0 * size.y,
                (share.y - 0.5) * size.z);
}

// All patches share the same triangles. See make_patch_triangles.
Vertex ground_vertex(uint start, uint patch_place, uint number) {
    const uint row = kPatchSquares + 1;
    uvec2 place = uvec2(number % row, number / row);
    const uint edge = number < row * row ? 4 : (number - row * row) / row;
    if (edge < 4) {
        const uint along = (number - row * row) % row;
        if (edge == 0) place = uvec2(along, kPatchSquares);
        if (edge == 1) place = uvec2(along, 0);
        if (edge == 2) place = uvec2(0, along);
        if (edge == 3) place = uvec2(kPatchSquares, along);
    }
    const uint last = heights[start] - 1;
    const uint skip = 1u << (patch_place >> 16);
    const uvec2 corner = uvec2(patch_place & 0xFF, patch_place >> 8 & 0xFF);
    const uvec2 point = min((corner * kPatchSquares + place) * skip, uvec2(last));
    vec3 position = ground_position(start, point);
    const uvec2 before = max(point, uvec2(1)) - 1;
    const uvec2 after = min(point + 1, uvec2(last));
    const vec3 along_x = ground_position(start, uvec2(after.x, point.y)) -
                         ground_position(start, uvec2(before.x, point.y));
    const vec3 along_z = ground_position(start, uvec2(point.x, after.y)) -
                         ground_position(start, uvec2(point.x, before.y));
    const vec3 normal = normalize(cross(along_z, along_x));
    if (edge < 4) {
        position.y -= 2.0 * float(skip) * uintBitsToFloat(heights[start + 1]) / float(last);
    }
    const vec2 uv = vec2(point) / float(last);
    return Vertex(vec4(position, uv.x), vec4(normal, uv.y),
                  vec4(normalize(vec3(1.0, 0.0, 0.0) - normal * normal.x), 1.0));
}

// The number is gl_VertexIndex.
Vertex read_vertex(Instance instance, uint number) {
    if (instance.material.w == 0) return vertices[number];
    return ground_vertex(instance.material.w - 1, instance.material.y, number);
}

// Where a vertex was in the last frame, before the mesh was moved to its place.
vec3 vertex_before(Instance instance, uint number, Vertex now) {
    if (instance.material.w != 0) return now.position_u.xyz;
    return vertices[number + instance.material.y].position_u.xyz;
}
