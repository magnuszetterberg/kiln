#version 460
#extension GL_GOOGLE_include_directive : require
// A triangle around one drop. Most drops are only a few pixels wide, and then two triangles for
// each
// take the GPU much longer.
#include "frame.glsl"
#include "fluid_surface.glsl"

struct Particle {
    float place[3];
    uint state;
    uint moves[6];
};
layout(set = 0, binding = 41, std430) readonly buffer Particles { Particle particles[]; };
layout(push_constant) uniform Job { uint look; float least; } job;  // least radius, in shares of the distance

layout(location = 0) out vec2 out_corner;
layout(location = 1) flat out vec2 out_ball;  // the distance of its middle, and its radius
layout(location = 2) flat out vec4 out_about;  // how thick, how white, and motion on the screen

const float kStretchSeconds = 0.012;

void main() {
    const vec2 corners[3] = vec2[](vec2(-1.7321, -1.0), vec2(1.7321, -1.0), vec2(0.0, 2.0));
    const FluidLook look = looks[job.look];
    const Particle p = particles[gl_VertexIndex / 3];
    const float foam = unpackUnorm2x16(p.state).x;
    const float company = float(p.state >> 16 & 0xFFu) / 255.0;
    // Drops deep in the water only make it thicker. A quarter of them, four times as thick, is
    // enough.
    const float drawn = mix(1.0, 0.25, smoothstep(0.75, 0.95, company));
    if (float(p.state >> 24) >= 256.0 * drawn) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }
    const vec3 speed = vec3(unpackHalf2x16(p.moves[0]), unpackHalf2x16(p.moves[1]).x);
    const vec3 middle = look.corner_cell.xyz +
                        vec3(p.place[0], p.place[1], p.place[2]) * look.corner_cell.w +
                        speed * look.size_ahead.w;
    const vec4 center = frame.view_projection * vec4(middle, 1.0);
    // Lone drops are small. In company, they have to touch.
    const float real = look.more.x * mix(0.35, 1.0, smoothstep(0.05, 0.5, company));
    const float radius = max(real, job.least * center.w);
    out_corner = corners[gl_VertexIndex % 3];
    out_ball = vec2(center.w, radius);
    // Where water falls fast, its drops move apart. Drawn as long as their way in a moment, and
    // thinner,
    // they still are one stream.
    const vec3 right = frame.camera_right_occlusion_radius.xyz;
    const vec3 up = frame.camera_up_pixel_scale.xyz;
    const vec2 way = vec2(dot(speed, right), dot(speed, up)) * kStretchSeconds;
    const float far = length(way);
    const float longer = 1.0 + min(far / radius, 2.5) * smoothstep(1.0, 3.0, length(speed));
    const vec2 along = far > 1e-5 ? way / far : vec2(1, 0);
    const vec2 at = radius * (along * out_corner.x * longer + vec2(-along.y, along.x) * out_corner.y / sqrt(longer));
    gl_Position = frame.view_projection * vec4(middle + right * at.x + up * at.y, 1.0);

    const vec4 before = frame.previous_view_projection * vec4(middle - speed * look.more.z, 1.0);
    const vec2 now_uv = center.xy / center.w * vec2(0.5, -0.5) + 0.5 - frame.jitter.xy / frame.target_size;
    const vec2 before_uv = before.xy / before.w * vec2(0.5, -0.5) + 0.5;
    // Spray scatters light like foam does.
    const float white = max(foam, 1.0 - smoothstep(0.1, 0.5, company));
    // Drops that are drawn larger than they are get thinner instead.
    const float thick = look.more.w * real * real / (radius * radius * sqrt(longer) * drawn);
    out_about = vec4(thick, white, now_uv - before_uv);
}
