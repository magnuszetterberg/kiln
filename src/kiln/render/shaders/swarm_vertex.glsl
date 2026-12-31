// The corners of each particle. With SOLID, they are lit like everything else.
#include "frame.glsl"
#include "fog_share.glsl"
#include "swarm.glsl"
#ifndef SOLID
#include "under_water.glsl"
#endif

layout(location = 0) out vec2 out_corner;
layout(location = 1) flat out vec3 out_color;
layout(location = 2) flat out vec3 out_moved;  // on the screen since the last picture. z: roundness

void main() {
    const Swarm swarm = swarms[job.swarm];
    const bool streaks = (swarm.what.y & kStreaks) != 0u;
    const uint corners = streaks ? 6u : 3u;
    const Particle p = particle(swarm, uint(gl_VertexIndex) / corners);
    // Outside of the picture.
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    if (p.age < 0.0) return;
    const vec3 position = place_of(swarm, p, 0.0);
    const vec4 clip = frame.view_projection * vec4(position, 1.0);
    float size = mix(swarm.color.w, swarm.end_color.w, p.share) *
                 (0.6 + 0.8 * fract(p.random.z * 7.31));
    // Snow right in front of the camera would look like large balls.
    if ((swarm.what.y & kAroundCamera) != 0u) size *= smoothstep(0.2, 3.0, clip.w);
    if (clip.w < 0.05 || size <= 0.0) return;

    // Smaller than a pixel, they would flicker.
    const float kSmallest = 0.75;
    const float exact = 0.5 * size * frame.camera_up_pixel_scale.w / clip.w;
    const float radius = max(exact, kSmallest);
    const float share = exact * exact / (radius * radius);
    if (any(greaterThan(abs(clip.xy), clip.w * (1.1 + 2.0 * radius / frame.target_size)))) return;
#ifdef SOLID
    // Fewer of them cover as much as all would.
    if (fract(p.random.y * 53.17) > share) return;
    const float light = 0.75 + 0.5 * fract(p.random.x * 91.7);
#else
    const float light = share * fog_share(position) * smoothstep(0.05, 0.4, clip.w) *
                        smoothstep(0.0, 0.05, 1.0 - p.share);
#endif
    out_color = mix(swarm.color.rgb, swarm.end_color.rgb, p.share) * light;
#ifndef SOLID
    out_color *= under_water(position, vec3(0.0)).left;
#endif
    out_moved = vec3(0.0, 0.0, smoothstep(1.0, 3.0, radius));

    const vec2 to_place = 2.0 * radius / frame.target_size;
    if (streaks) {
        const vec2 kCorners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1),
                                        vec2(1, 1), vec2(-1, 1));
        out_corner = kCorners[gl_VertexIndex % 6];
        const vec4 tail = frame.view_projection *
                          vec4(place_of(swarm, p, swarm.start.w), 1.0);
        vec2 along = (tail.w > 0.05 ? clip.xy / clip.w - tail.xy / tail.w : vec2(0.0)) *
                     frame.target_size;
        const float length_now = length(along);
        along = length_now > 1e-3 ? along / length_now : vec2(0.0, 1.0);
        const vec2 across = vec2(-along.y, along.x);
        // From the tail to the head, with a round end on both sides.
        const vec2 offset = across * out_corner.x * 2.0 * radius / frame.target_size +
                            along * (out_corner.y * (radius + 0.25 * length_now) -
                                     0.25 * length_now) * 2.0 / frame.target_size;
        gl_Position = vec4(clip.xy + offset * clip.w, clip.zw);
        // The same light on a longer way.
#ifndef SOLID
        out_color *= radius / (radius + 0.25 * length_now);
#endif
    } else {
        // A triangle around the circle.
        const vec2 kCorners[3] = vec2[](vec2(-1.7320508, -1.0), vec2(1.7320508, -1.0),
                                        vec2(0.0, 2.0));
        out_corner = kCorners[gl_VertexIndex % 3];
        gl_Position = vec4(clip.xy + out_corner * to_place * clip.w, clip.zw);
    }
#ifdef SOLID
    const vec3 then = swarm.clock.y > 0.0 ? place_of(swarm, p, swarm.clock.y) : position;
    const vec4 before = frame.previous_view_projection * vec4(then, 1.0);
    const vec2 jitter = frame.jitter.xy * vec2(2.0, -2.0) / frame.target_size;
    out_moved.xy = (clip.xy / clip.w - jitter - before.xy / before.w) * vec2(0.5, -0.5);
#endif
}
