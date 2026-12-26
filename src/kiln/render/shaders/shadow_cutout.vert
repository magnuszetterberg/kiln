#version 460
#extension GL_GOOGLE_include_directive : require
#include "geometry.glsl"
#include "visible.glsl"
#include "shadow_views.glsl"

layout(push_constant) uniform Push { uint view; } push;
layout(location = 0) out vec2 out_uv;
layout(location = 1) flat out uint out_material;

void main() {
    const Vertex vertex = vertices[gl_VertexIndex];
    const Instance instance = instances[visible[gl_InstanceIndex]];
    gl_Position = shadow_views[push.view].view_projection *
                  (instance.world * vec4(vertex.position_u.xyz, 1.0));
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;
}
