// Soft shadows that are sharp at contact and blur with distance (PCSS). Sources are listed in
// docs/rendering-research.md. Include after declaring shadow_maps, shadow_sampler, and shadow_views.
#include "noise.glsl"

// Antialiasing adds up frames with different noise, so that few samples are enough.
const int kBlockerSamples = 8;  // of 4 texels each
const int kFilterSamples = 10;
const int kFirstSamples = 5;

// Points spread evenly over a disk with radius 1.
vec2 disk_point(int i, int count, float rotation) {
    const float angle = float(i) * 2.39996323 + rotation;
    return sqrt((float(i) + 0.5) / float(count)) * vec2(cos(angle), sin(angle));
}

struct ShadowReceiver {
    vec3 position;
    vec3 normal;
    vec3 to_light;
    vec3 light_position;
    float light_distance;  // 0 for directional lights
    uint first_view;
    uint view_count;
    float first_error;  // from which on maps can show a simpler level of it, in meters
};

// Which cube face a direction from the light goes through.
uint cube_face(vec3 direction) {
    const vec3 size = abs(direction);
    if (size.x >= size.y && size.x >= size.z) return direction.x > 0.0 ? 0 : 1;
    if (size.y >= size.z) return direction.y > 0.0 ? 2 : 3;
    return direction.z > 0.0 ? 4 : 5;
}

// Where to read the map of a view. Stays inside of it, because other maps are next to it.
vec3 shadow_place(uint view, vec2 place) {
    const vec4 tile = shadow_views[view].tile;
    const float margin = 1.0 / float(textureSize(shadow_maps, 0).x);
    return vec3(tile.xy + clamp(place * tile.z, margin, tile.z - margin), tile.w);
}

// How much is closer to the light than a point, 0 to 1. Blends the 4 nearest texels.
float shadow_at(uint view, vec3 point) {
    return textureGrad(sampler2DArrayShadow(shadow_maps, shadow_sampler),
                       vec4(shadow_place(view, point.xy), point.z), vec2(0.0), vec2(0.0));
}

vec3 shadow_position(uint view, vec3 position) {
    const vec4 clip = shadow_views[view].view_projection * vec4(position, 1.0);
    const vec3 ndc = clip.xyz / clip.w;
    // Depth is 0 where nothing was drawn. Receivers past the far plane must not go below that.
    return vec3(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y, max(ndc.z, 0.0));
}

// Moves a point sideways as seen from the light, but along the receiver's own surface, so that a
// wide filter does not make flat surfaces shadow themselves.
vec3 shadow_sample(ShadowReceiver r, mat2x3 basis, vec2 offset, out uint view) {
    const vec3 side = basis * offset;
    const float limit = r.light_distance > 0.0 ? 0.5 * r.light_distance : 1e6;
    const float slide = -dot(side, r.normal) / max(dot(r.to_light, r.normal), 0.1);
    const vec3 position = r.position + side + r.to_light * clamp(slide, -limit, limit);
    view = r.first_view;
    if (r.light_distance > 0.0 && r.view_count > 1) {
        view += cube_face(position - r.light_position);
    }
    return shadow_position(view, position);
}

vec4 perspective_distance(uint view, vec4 depth) {
    const float near = shadow_views[view].scale.y;
    const float far = shadow_views[view].scale.z;
    return near * far / (near + depth * (far - near));
}

// Width of the soft edge at the receiver, given the distance from there to the blocker.
vec4 blur_radius(float light_size, vec4 gap, float light_distance) {
    return light_distance == 0.0 ? light_size * gap
                                 : light_size * gap / max(light_distance - gap, vec4(1e-3));
}

// Returns the fraction of the light that reaches the receiver. For directional lights, light_size is
// the tangent of half the angle the light covers in the sky. For others, it is the radius.
float light_visibility(ShadowReceiver r, float light_size, vec2 pixel) {
    const float noise = gradient_noise(pixel);
    const bool directional = r.light_distance == 0.0;
    // How far to the sides something can be and still cover part of the light. Blockers farther
    // away than this allows for give a sharper shadow than they should.
    float search = directional ? light_size * 50.0 : min(light_size * 4.0, 0.3 * r.light_distance);
    float texel = shadow_views[r.first_view].scale.x * r.light_distance;
    float fade = 0.0;
    if (directional) {
        // The sharpest cascade that holds the whole filter. The noise hides the switch.
        uint cascade = 0;
        // The one with the most space around this point, but not the last, which fades out.
        uint widest = 0;
        float space = 0.0;
        for (; cascade < r.view_count; ++cascade) {
            const uint view = r.first_view + cascade;
            texel = shadow_views[view].scale.x;
            const float half_size =
                0.5 * texel * float(textureSize(shadow_maps, 0).x) * shadow_views[view].tile.z;
            const vec2 center = abs(shadow_position(view, r.position).xy * 2.0 - 1.0);
            const float edge = max(center.x, center.y) + max(search, 4.0 * texel) / half_size;
            const bool last = cascade + 1 == r.view_count;
            const float around = (1.0 - max(center.x, center.y)) * half_size - 2.0 * texel;
            if (!last && around > space) {
                space = around;
                widest = cascade;
            }
            if (last) fade = clamp((edge - 0.9) * 10.0, 0.0, 1.0);
            if (edge < (last ? 1.0 : 1.0 - 0.1 * noise)) break;
        }
        if (space > 0.0 && (cascade == r.view_count || fade > 0.0)) {
            // The light is so wide that the filter does not fit into any. A sharper shadow is better
            // than none.
            cascade = widest;
            texel = shadow_views[r.first_view + cascade].scale.x;
            search = min(search, space);
            fade = 0.0;
        }
        if (cascade == r.view_count) return 1.0;
        r.first_view += cascade;
    }

    // A texel stores the depth at its center, which on a slope differs from the depth at the point
    // that is compared. Lifting the point off the surface covers that difference.
    const float slope = sqrt(clamp(1.0 - pow(dot(r.normal, r.to_light), 2.0), 0.0, 1.0));
    // The map can also show a simpler level than the surface has here, because it is not drawn again
    // with every step of the camera. Where the surface is hollow, that one is in front of it.
    const vec4 eye = shadow_views[r.first_view].eye;
    const float simpler = shadow_views[r.first_view].scale.w * (distance(r.position, eye.xyz) + eye.w);
    r.position += r.normal * (texel * (0.5 + 2.0 * slope) + (simpler >= r.first_error ? simpler : 0.0));

    const vec3 up = abs(r.to_light.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    const vec3 tangent = normalize(cross(up, r.to_light));
    const mat2x3 basis = mat2x3(tangent, cross(r.to_light, tangent));
    // Neighbors take turns with four rotations, so that every other pixel reads almost the same
    // texels. That is much faster than a rotation for each. All of them turn with every frame.
    const ivec2 place = ivec2(pixel) & 1;
    const float rotation = (float(place.x * 2 + (place.x ^ place.y)) * 0.25 +
                            0.618034 * mod(frame.jitter.z, 64.0)) * 2.0 * kPi;
    search = max(search, 2.0 * texel);

    float gap = 0.0;
    float blockers = 0.0;
    for (int i = 0; i < kBlockerSamples; ++i) {
        // Denser toward the middle, so that a wide search still finds small, close blockers.
        const vec2 disk = disk_point(i, kBlockerSamples, rotation);
        const vec2 offset = disk * dot(disk, disk) * search;
        uint view;
        const vec3 point = shadow_sample(r, basis, offset, view);
        const vec4 depth = textureGather(sampler2DArray(shadow_maps, sky_sampler),
                                         shadow_place(view, point.xy));
        const vec4 sample_gap =
            directional ? (depth - point.z) * shadow_views[view].scale.y
                        : r.light_distance * (1.0 - perspective_distance(view, depth) /
                                                        perspective_distance(view, vec4(point.z)));
        // Skip what is too far to the side to cover any part of the light.
        const vec4 reach = 1.5 * blur_radius(light_size, sample_gap, r.light_distance) + 2.0 * texel;
        const vec4 blocks = vec4(greaterThan(depth, vec4(point.z))) *
                            vec4(greaterThanEqual(reach, vec4(length(offset))));
        blockers += dot(blocks, vec4(1.0));
        gap += dot(blocks, sample_gap);
    }
    if (blockers == 0.0) return 1.0;
    const float radius =
        clamp(blur_radius(light_size, vec4(gap / blockers), r.light_distance).x, texel, search);

    float shadow = 0.0;
    int samples = 0;
    while (samples < kFilterSamples) {
        // The first samples cover the whole disk. If they agree, the rest would too.
        if (samples == kFirstSamples && (shadow == 0.0 || shadow == float(samples))) break;
        const vec2 disk = samples < kFirstSamples
                              ? disk_point(samples, kFirstSamples, rotation)
                              : disk_point(samples - kFirstSamples, kFilterSamples - kFirstSamples,
                                           rotation + 1.0);
        ++samples;
        uint view;
        const vec3 point = shadow_sample(r, basis, disk * radius, view);
        shadow += shadow_at(view, point);
    }
    return mix(1.0 - shadow / float(samples), 1.0, fade);
}
