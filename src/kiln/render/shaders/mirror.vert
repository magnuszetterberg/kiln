#version 460
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"
#include "geometry.glsl"
#include "cube.glsl"

// Three numbers each: what is seen, as in read_instance, and one of the six directions that see it.
layout(set = 0, binding = 6, std430) readonly buffer Seen { uint seen[]; };

// Draws what is around a point, with all six views next to each other in one picture.
layout(location = 0) out vec3 out_normal;
layout(location = 1) flat out uint out_material;
layout(location = 2) out vec4 out_tangent;
layout(location = 3) out vec2 out_uv;
layout(location = 4) flat out float out_side;
layout(location = 5) out vec3 out_offset;  // from the point

out gl_PerVertex {
    vec4 gl_Position;
    float gl_ClipDistance[4];
};

const float kNear = 0.001;

void main() {
    const uint start = gl_InstanceIndex * 3;
    const Instance instance = read_instance(uvec2(seen[start], seen[start + 1]));
    const uint picture = seen[start + 2];
    const Vertex vertex = read_vertex(instance, gl_VertexIndex);
    out_offset = (instance.world * vec4(vertex.position_u.xyz, 1.0)).xyz - frame.mirror.xyz;
    const mat3 m = mat3(instance.world);
    const mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    out_side = sign(determinant(m));
    out_normal = normalize(cofactor * vertex.normal_v.xyz) * out_side;
    out_tangent = vertex.tangent.w == 0.0
                      ? vec4(0.0)
                      : vec4(normalize(m * vertex.tangent.xyz), vertex.tangent.w * out_side);
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;

    const vec3 p = cube_project(out_offset, picture);
    // Cut off at the edges, because the neighbors in the picture are other views.
    gl_ClipDistance[0] = p.z - p.x;
    gl_ClipDistance[1] = p.z + p.x;
    gl_ClipDistance[2] = p.z - p.y;
    gl_ClipDistance[3] = p.z + p.y;
    const float x = (float(picture) * p.z + (p.x + p.z) * 0.5) / 6.0 * 2.0 - p.z;
    gl_Position = vec4(x, -p.y, kNear, p.z);
}
