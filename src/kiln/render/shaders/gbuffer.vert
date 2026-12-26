#version 460
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"
#include "geometry.glsl"
#include "visible.glsl"

layout(location = 0) out vec3 out_normal;
layout(location = 1) flat out uint out_material;
layout(location = 2) out vec4 out_tangent;
layout(location = 3) out vec2 out_uv;
layout(location = 4) flat out float out_side;  // -1 if the instance is mirrored
layout(location = 5) out vec3 out_previous;     // place in the last frame, before division by z

void main() {
    const Vertex vertex = vertices[gl_VertexIndex];
    const Instance instance = instances[visible[gl_InstanceIndex]];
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
    out_side = side;
    const vec4 previous = frame.previous_view_projection *
                          (instance.previous_world *
                           vec4(vertices[gl_VertexIndex + instance.material.y].position_u.xyz, 1.0));
    out_previous = previous.xyw;
}
