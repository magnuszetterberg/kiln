#version 460
#extension GL_GOOGLE_include_directive : require
#include "geometry.glsl"
#include "visible.glsl"
#include "shadow_views.glsl"

layout(push_constant) uniform Push { uint view; } push;

void main() {
    const vec4 position = vec4(vertices[gl_VertexIndex].position_u.xyz, 1.0);
    gl_Position =
        shadow_views[push.view].view_projection * (instances[visible[gl_InstanceIndex]].world * position);
}
