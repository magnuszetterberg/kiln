#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "frame.glsl"
#include "geometry.glsl"
#include "visible.glsl"
#include "shadow_views.glsl"
#ifdef CUSTOM_VERTEX
#include "custom_vertex.glsl"
#endif

layout(push_constant) uniform Push { uint view; } push;

void main() {
    const uvec2 entry = visible[gl_InstanceIndex];
    const Instance instance = read_instance(entry);
    const ShadowView view = shadow_views[push.view];
    vec3 before;
    const Vertex vertex = sliding_vertex(entry, instance, gl_VertexIndex,
                                         Sight(view.eye.xyz, view.eye.w, view.scale.w), before);
    vec3 position = (instance.world * vec4(vertex.position_u.xyz, 1.0)).xyz;
#ifdef CUSTOM_VERTEX
    vec3 normal = normalize(mat3(instance.world) * vertex.normal_v.xyz);
    move_vertex(instance.world, instance.material.x, vertex.position_u.xyz,
                vec2(vertex.position_u.w, vertex.normal_v.w), frame.clock.x, position, normal);
#endif
    gl_Position = view.view_projection * vec4(position, 1.0);
}
