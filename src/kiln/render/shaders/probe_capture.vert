#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "geometry.glsl"
#include "directions.glsl"
#include "cube.glsl"
#include "probe_layout.glsl"

// Three numbers each: what is seen, as in read_instance, and the face that sees it, counting six
// for every probe.
layout(set = 0, binding = 6, std430) readonly buffer Seen { uint seen[]; };

// Draws all faces of all new probes into one large picture.
layout(push_constant) uniform Capture {
    vec2 target_size;
} capture;

layout(location = 0) out vec3 out_normal;
layout(location = 1) flat out uint out_material;
layout(location = 2) out vec2 out_uv;
layout(location = 3) out vec3 out_offset;  // from the probe

out gl_PerVertex {
    vec4 gl_Position;
    float gl_ClipDistance[4];
};

const float kNear = 0.01;

void main() {
    const uint start = gl_InstanceIndex * 3;
    const Instance instance = read_instance(uvec2(seen[start], seen[start + 1]));
    const uint picture = seen[start + 2];
    const uint probe = picture / 6;
    const uint face = picture % 6;
    const Vertex vertex = read_vertex(instance, gl_VertexIndex);

    const vec3 position = (instance.world * vec4(vertex.position_u.xyz, 1.0)).xyz;
    out_offset = position - probe_position(probe);
    const mat3 m = mat3(instance.world);
    const mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    out_normal = cofactor * vertex.normal_v.xyz * sign(determinant(m));
    out_uv = vec2(vertex.position_u.w, vertex.normal_v.w);
    out_material = instance.material.x;

    const vec3 p = cube_project(out_offset, face);
    // Cut off at the edges of the face, because its neighbors in the picture are other views.
    gl_ClipDistance[0] = p.z - p.x;
    gl_ClipDistance[1] = p.z + p.x;
    gl_ClipDistance[2] = p.z - p.y;
    gl_ClipDistance[3] = p.z + p.y;
    const vec2 corner = vec2(probe_tile(probe, ivec2(kFaceSize * 6, kFaceSize))) +
                        vec2(face * kFaceSize, 0.0);
    const vec2 pixel = corner * p.z + (p.xy + p.z) * 0.5 * float(kFaceSize);
    const vec2 clip = pixel / capture.target_size * 2.0 - p.z;
    gl_Position = vec4(clip.x, -clip.y, kNear, p.z);
}
