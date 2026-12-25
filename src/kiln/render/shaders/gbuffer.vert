#version 460
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

struct Vertex {
    vec4 position_u;
    vec4 normal_v;
    vec4 tangent;
};
struct Instance {
    mat4 world;
    uvec4 material;
};
layout(set = 0, binding = 0, std430) readonly buffer Vertices { Vertex vertices[]; };
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };

layout(location = 0) out vec3 out_normal;
layout(location = 1) flat out uint out_material;
layout(location = 2) out vec4 out_tangent;
layout(location = 3) out vec2 out_uv;

void main() {
    const Vertex vertex = vertices[gl_VertexIndex];
    const Instance instance = instances[gl_InstanceIndex];
    gl_Position = frame.view_projection * (instance.world * vec4(vertex.position_u.xyz, 1.0));

    // The cofactor matrix keeps normals perpendicular under non-uniform and mirrored scale.
    const mat3 m = mat3(instance.world);
    const mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    const float side = sign(determinant(m));
    out_normal = normalize(cofactor * vertex.normal_v.xyz) * side;
    out_tangent = vertex.tangent.w == 0.0
                      ? vec4(0.0)
                      : vec4(normalize(m * vertex.tangent.xyz), vertex.tangent.w * side);
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;
}
