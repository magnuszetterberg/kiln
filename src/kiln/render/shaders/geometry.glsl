// Meshes and where they are, for vertex shaders. Must match the structs in renderer.cpp.
#include "copies.glsl"
#include "vertices.glsl"
struct Instance {
    mat4 world;
    mat4 previous_world;  // in the last frame
    // x: index of the material. z: 1 if decals leave it out, plus 2 times the code
    // of the error of its first simpler level, see vertices.glsl.
    // For a mesh, y: how much further on in the vertices those of the last frame are. w: 0.
    // For a patch of a landscape, y: which one, as two bytes for its place in X and Z, and one for
    // its size. w: where the landscape starts in the heights, plus 1.
    uvec4 material;
};
layout(set = 0, binding = 0, std430) readonly buffer Vertices { PackedVertex vertices[]; };
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };

// Set in the first number of what to draw if its vertices slide toward simpler levels.
const uint kSlides = 0x80000000u;

// What to draw: an instance, and 0, or a copy. For a copy, the second number has the number of its
// field plus 1 in the lower half, and how much it is enlarged as a half float in the upper one.
Instance read_instance(uvec2 entry) {
    entry.x &= ~kSlides;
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

// All patches share the same triangles, and so do all blocks. See make_patch_triangles.
Vertex ground_vertex(uint start, uint patch_place, uint number) {
    const uint row = kPatchSquares + 1;
    const bool hangs = number >= row * row;
    if (hangs) number -= row * row;
    const uvec2 place = uvec2(number % row, number / row);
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
    if (hangs) {
        position.y -= 2.0 * float(skip) * uintBitsToFloat(heights[start + 1]) / float(last);
    }
    const vec2 uv = vec2(point) / float(last);
    return Vertex(vec4(position, uv.x), vec4(normal, uv.y),
                  vec4(normalize(vec3(1.0, 0.0, 0.0) - normal * normal.x), 1.0));
}

// The number is gl_VertexIndex.
Vertex read_vertex(Instance instance, uint number) {
    if (instance.material.w == 0) return unpack_vertex(vertices[number]);
    return ground_vertex(instance.material.w - 1, instance.material.y, number);
}

// Where levels of detail are looked at from.
struct Sight {
    vec3 eye;
    float more;       // is added to each distance, in meters
    float per_meter;  // how large errors may be for each meter of distance. 0 without levels
};

float scale_of(Instance instance) {
    const mat3 m = mat3(instance.world);
    return max(max(length(m[0]), length(m[1])), max(length(m[2]), 1e-6));
}

// Like read_vertex, but the vertex is on its way to where simpler levels have it. How far depends on nothing
// but its own place and the eye, and then on those of the vertex that it slides to. So all regions
// of a mesh have the same vertices along their borders, whatever their levels are, and a mesh is
// exactly like its next level when that takes over. Before is where it was in the last frame,
// before the mesh was moved to its place, but as far on its way as now: a sliding vertex takes the
// image along, so what is seen on the surface stands still.
Vertex sliding_vertex(uvec2 entry, Instance instance, uint number, Sight sight, out vec3 before) {
    if (instance.material.w != 0) {
        const Vertex vertex = read_vertex(instance, number);
        before = vertex.position_u.xyz;
        return vertex;
    }
    PackedVertex packed = vertices[number];
    const bool can_slide = (entry.x & kSlides) != 0 && sight.per_meter > 0.0 && slides(packed);
    before = instance.material.y == 0 ? packed.position
                                      : vertices[number + instance.material.y].position;
    if (!can_slide) return unpack_vertex(packed);

    const float per_meter = sight.per_meter / scale_of(instance);
    Vertex sum = Vertex(vec4(0.0), vec4(0.0), vec4(0.0));
    vec3 sum_before = vec3(0.0);
    float rest = 1.0;
    // Every level has at most one step.
    for (int i = 0; i < 9; ++i) {
        float way = 0.0;
        if (slides(packed)) {
            const vec3 place = (instance.world * vec4(packed.position, 1.0)).xyz;
            const float allowed = (distance(place, sight.eye) + sight.more) * per_meter;
            way = clamp((allowed / slide_error(packed) - kSlideStart) / (1.0 - kSlideStart), 0.0,
                        1.0);
        }
        if (way == 0.0 && i == 0) return unpack_vertex(packed);
        if (way < 1.0) {
            const Vertex vertex = unpack_vertex(packed);
            const float share = rest * (1.0 - way);
            sum.position_u += share * vertex.position_u;
            sum.normal_v += share * vertex.normal_v;
            sum.tangent += share * vertex.tangent;
            sum_before += share * (instance.material.y == 0
                                       ? packed.position
                                       : vertices[number + instance.material.y].position);
        }
        if (way == 0.0) break;
        rest *= way;
        number += packed.slide;
        packed = vertices[number];
    }
    before = sum_before;
    if (dot(sum.normal_v.xyz, sum.normal_v.xyz) > 1e-12) {
        sum.normal_v.xyz = normalize(sum.normal_v.xyz);
    }
    if (dot(sum.tangent.xyz, sum.tangent.xyz) > 1e-12 && sum.tangent.w != 0.0) {
        sum.tangent = vec4(normalize(sum.tangent.xyz), sum.tangent.w > 0.0 ? 1.0 : -1.0);
    } else {
        sum.tangent = vec4(0.0);
    }
    return sum;
}
