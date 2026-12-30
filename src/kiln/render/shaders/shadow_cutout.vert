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
layout(location = 0) out vec2 out_uv;
layout(location = 1) flat out uint out_material;
#ifdef CUSTOM_SURFACE
layout(location = 2) out vec3 out_normal;
layout(location = 3) out vec3 out_position;
layout(location = 6) out vec3 out_local;
layout(location = 7) flat out vec3 out_middle;
#endif

void main() {
    const uvec2 entry = visible[gl_InstanceIndex];
    const Instance instance = read_instance(entry);
    const ShadowView view = shadow_views[push.view];
    vec3 before;
    const Vertex vertex = sliding_vertex(entry, instance, gl_VertexIndex,
                                         Sight(view.eye.xyz, view.eye.w, view.scale.w), before);
    vec3 position = (instance.world * vec4(vertex.position_u.xyz, 1.0)).xyz;
    vec3 normal = normalize(mat3(instance.world) * vertex.normal_v.xyz);
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;
#ifdef CUSTOM_VERTEX
    move_vertex(instance.world, instance.material.x, vertex.position_u.xyz, out_uv, frame.clock.x,
                position, normal);
#endif
#ifdef CUSTOM_SURFACE
    out_normal = normal;
    out_position = position;
    out_local = vertex.position_u.xyz;
    out_middle = instance.world[3].xyz;
#endif
    gl_Position = view.view_projection * vec4(position, 1.0);
}
