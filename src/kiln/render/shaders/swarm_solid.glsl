#include "frame.glsl"
#include "directions.glsl"
#include "roughness.glsl"

layout(location = 0) in vec2 in_corner;
layout(location = 1) flat in vec3 in_color;
layout(location = 2) flat in vec3 in_moved;
layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out vec2 out_surface_normal;
layout(location = 4) out vec2 out_velocity;
#ifdef RICH
layout(location = 5) out vec4 out_finish;
#endif

void main() {
    const float distance2 = dot(in_corner, in_corner);
    if (distance2 > 1.0) discard;
    const vec3 right = frame.camera_right_occlusion_radius.xyz;
    const vec3 up = frame.camera_up_pixel_scale.xyz;
    const vec3 toward = cross(right, up);
    // A ball, if it is large enough to see that. Otherwise it is lit from above and the front.
    const vec3 ball = right * in_corner.x + up * in_corner.y + toward * sqrt(1.0 - distance2);
    const vec3 normal = normalize(mix(vec3(0.0, 0.8, 0.0) + toward, ball, in_moved.z));
    out_albedo_metallic = vec4(in_color, 0.0);
    out_normal_roughness = vec4(normal, pack_roughness(0.9, 0));
    out_emissive = vec4(0.0, 0.0, 0.0, 1.0);
    out_surface_normal = encode_direction(normal);
    out_velocity = in_moved.xy;
#ifdef RICH
    out_finish = vec4(0.0);
#endif
}
