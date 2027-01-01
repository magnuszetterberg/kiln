#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "frame.glsl"
#include "geometry.glsl"
#include "roughness.glsl"
#include "visible.glsl"
#ifdef CUSTOM_VERTEX
#include "custom_vertex.glsl"
#endif

layout(location = 0) out vec3 out_normal;
layout(location = 1) flat out uint out_material;
layout(location = 2) out vec4 out_tangent;
layout(location = 3) out vec2 out_uv;
layout(location = 4) flat out float out_side;  // see about_mesh() in surface.glsl
layout(location = 5) out vec3 out_previous;     // place in the last frame, before division by z
#ifdef CUSTOM_SURFACE
layout(location = 6) out vec3 out_local;
layout(location = 7) flat out vec3 out_middle;
#endif
layout(location = 8) flat out vec2 out_shown;  // pixels whose noise is from x to y are drawn

// Where one mesh takes over from another, both are drawn, and each pixel has one of them. They
// calculate the same number, so that no pixel has both or none.
vec2 shown_part(uvec2 entry, vec3 place) {
    if (entry.y == 0) return vec2(0.0, 2.0);
    const CopyField field = copy_fields[(entry.y & 0xFFFF) - 1];
    const float margin = field.least_eye.w;
    if (margin <= 0.0) return vec2(0.0, 2.0);
    const vec2 limits = max(vec2(field.most, field.least), 1e-6);
    const vec2 passed = distance(place, frame.camera_position.xyz) / limits - 1.0;
    const vec2 share = clamp(0.5 + 0.5 * passed / margin, 0.0, 1.0);
    return vec2(share.x, share.y >= 1.0 ? 2.0 : share.y);
}

void main() {
    const uvec2 entry = visible[gl_InstanceIndex];
    const Instance instance = read_instance(entry);
    vec3 local;
    const Vertex vertex =
        sliding_vertex(entry, instance, gl_VertexIndex,
                       Sight(frame.camera_position.xyz, 0.0, frame.levels.x), local);
    vec3 position = (instance.world * vec4(vertex.position_u.xyz, 1.0)).xyz;

    // The cofactor matrix keeps normals perpendicular under non-uniform and mirrored scale.
    const mat3 m = mat3(instance.world);
    const mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    const float side = sign(determinant(m));
    vec3 normal = normalize(cofactor * vertex.normal_v.xyz) * side;
    out_tangent = vertex.tangent.w == 0.0
                      ? vec4(0.0)
                      : vec4(normalize(m * vertex.tangent.xyz), vertex.tangent.w * side);
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;
    const uint code = instance.material.z >> 1;
    const uint first_error =
        code == 0 ? 0 : pack_first_error(slide_error(code) * kSlideStart * scale_of(instance));
    out_side = side * float(1u + (instance.material.z & 1u) + 2u * first_error);
    vec3 before = (instance.previous_world * vec4(local, 1.0)).xyz;
#ifdef CUSTOM_VERTEX
    vec3 normal_before = normal;
    move_vertex(instance.previous_world, instance.material.x, local, out_uv, frame.clock.y, before,
                normal_before);
    move_vertex(instance.world, instance.material.x, vertex.position_u.xyz, out_uv, frame.clock.x,
                position, normal);
    normal = normalize(normal);
#endif
#ifdef CUSTOM_SURFACE
    out_local = vertex.position_u.xyz;
    out_middle = instance.world[3].xyz;
#endif
    out_shown = shown_part(entry, instance.world[3].xyz);
    out_normal = normal;
    gl_Position = frame.view_projection * vec4(position, 1.0);
    out_previous = (frame.previous_view_projection * vec4(before, 1.0)).xyw;
}
