// Soft shadows that are sharp at contact and blur with distance (PCSS). Sources are listed in
// docs/rendering-research.md. Include after declaring shadow_maps, shadow_sampler, and shadow_views.
#extension GL_EXT_texture_shadow_lod : require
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

// How much is closer to the light than a point, 0 to 1. Blends the 4 nearest texels. Point is the
// place in the layers, and the depth. The level is given, because gradients take longer.
float read_shadow(vec4 point) {
    return textureLod(sampler2DArrayShadow(shadow_maps, shadow_sampler), point, 0.0);
}

float shadow_at(uint view, vec3 point) {
    return read_shadow(vec4(shadow_place(view, point.xy), point.z));
}

vec3 shadow_position(uint view, vec3 position) {
    const vec4 clip = shadow_views[view].view_projection * vec4(position, 1.0);
    const vec3 ndc = clip.xyz / clip.w;
    // Depth is 0 where nothing was drawn. Receivers past the far plane must not go below that.
    return vec3(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y, max(ndc.z, 0.0));
}

// What all samples of one shadow have in common. Reading the view from its buffer for each of them
// takes longer than reading the map.
struct ShadowSearch {
    vec3 position;  // of the receiver, lifted off its surface
    uint view;      // the one that is in kept_view
    mat2x3 basis;   // sideways as seen from the light
    float radius;   // how far to the sides to look for blockers
    float texel;    // width of a texel there, in meters
    float fade;     // from the last cascade to light without shadows
    float margin;   // half of the space between maps, as a share of a layer
};
ShadowView kept_view;

bool is_directional(ShadowReceiver r) { return r.light_distance == 0.0; }

// Moves a point sideways as seen from the light, but along the receiver's own surface, so that a
// wide filter does not make flat surfaces shadow themselves. Returns the place in the layers, and
// the depth there.
vec4 shadow_sample(ShadowReceiver r, inout ShadowSearch s, vec2 offset) {
    const vec3 side = s.basis * offset;
    const float limit = is_directional(r) ? 1e6 : 0.5 * r.light_distance;
    const float slide = -dot(side, r.normal) / max(dot(r.to_light, r.normal), 0.1);
    const vec3 position = s.position + side + r.to_light * clamp(slide, -limit, limit);
    if (!is_directional(r) && r.view_count > 1) {
        const uint view = r.first_view + cube_face(position - r.light_position);
        if (view != s.view) {
            s.view = view;
            kept_view = shadow_views[view];
        }
    }
    const vec4 clip = kept_view.view_projection * vec4(position, 1.0);
    const vec3 ndc = clip.xyz / clip.w;
    const vec2 place = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y) * kept_view.tile.z;
    // Depth is 0 where nothing was drawn. Receivers past the far plane must not go below that.
    return vec4(kept_view.tile.xy + clamp(place, s.margin, kept_view.tile.z - s.margin),
                kept_view.tile.w, max(ndc.z, 0.0));
}

vec4 perspective_distance(vec4 depth) {
    const float near = kept_view.scale.y;
    const float far = kept_view.scale.z;
    return near * far / (near + depth * (far - near));
}

// Width of the soft edge at the receiver, given the distance from there to the blocker.
vec4 blur_radius(float light_size, vec4 gap, float light_distance) {
    return light_distance == 0.0 ? light_size * gap
                                 : light_size * gap / max(light_distance - gap, vec4(1e-3));
}

// Around is how far to the sides the receiver reaches, if it is more than a point. Returns false if
// no map covers it. Light_size is as in light_visibility.
bool start_search(ShadowReceiver r, float light_size, float around, float noise,
                  out ShadowSearch s) {
    // How far to the sides something can be and still cover part of the light. Blockers farther
    // away than this allows for give a sharper shadow than they should.
    s.radius = is_directional(r) ? light_size * 50.0 : min(light_size * 4.0, 0.3 * r.light_distance);
    s.fade = 0.0;
    s.margin = 1.0 / float(textureSize(shadow_maps, 0).x);
    uint cascade = 0;
    if (is_directional(r)) {
        // The sharpest cascade that holds the whole filter. The noise hides the switch.
        // The one with the most space around this point, but not the last, which fades out.
        uint widest = 0;
        float space = 0.0;
        for (; cascade < r.view_count; ++cascade) {
            const uint view = r.first_view + cascade;
            s.texel = shadow_views[view].scale.x;
            const float half_size =
                0.5 * s.texel * float(textureSize(shadow_maps, 0).x) * shadow_views[view].tile.z;
            const vec2 center = abs(shadow_position(view, r.position).xy * 2.0 - 1.0);
            const float edge =
                max(center.x, center.y) + max(s.radius, 4.0 * s.texel) / half_size;
            const bool last = cascade + 1 == r.view_count;
            const float room = (1.0 - max(center.x, center.y)) * half_size - 2.0 * s.texel;
            if (!last && room > space) {
                space = room;
                widest = cascade;
            }
            if (last) s.fade = clamp((edge - 0.9) * 10.0, 0.0, 1.0);
            if (edge < (last ? 1.0 : 1.0 - 0.1 * noise)) break;
        }
        if (space > 0.0 && (cascade == r.view_count || s.fade > 0.0)) {
            // The light is so wide that the filter does not fit into any. A sharper shadow is better
            // than none.
            cascade = widest;
            s.radius = min(s.radius, space);
            s.fade = 0.0;
        }
        if (cascade == r.view_count) return false;
    }
    s.view = r.first_view + cascade;
    kept_view = shadow_views[s.view];
    s.texel = kept_view.scale.x * (is_directional(r) ? 1.0 : r.light_distance);

    // A texel stores the depth at its center, which on a slope differs from the depth at the point
    // that is compared. Lifting the point off the surface covers that difference.
    const float slope = sqrt(clamp(1.0 - pow(dot(r.normal, r.to_light), 2.0), 0.0, 1.0));
    // The map can also show a simpler level than the surface has here, because it is not drawn again
    // with every step of the camera. Where the surface is hollow, that one is in front of it.
    const vec4 eye = kept_view.eye;
    const float simpler = kept_view.scale.w * (distance(r.position, eye.xyz) + eye.w);
    s.position = r.position + r.normal * (s.texel * (0.5 + 2.0 * slope) +
                                          (simpler >= r.first_error ? simpler : 0.0));
    const vec3 up = abs(r.to_light.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    const vec3 tangent = normalize(cross(up, r.to_light));
    s.basis = mat2x3(tangent, cross(r.to_light, tangent));
    s.radius = max(s.radius, 2.0 * s.texel) + around;
    return true;
}

// Looks at 4 texels. X is how many of them cover part of the light, y the sum of their distances
// from the receiver, and z how many are in front of it at all. Start is where on the receiver the
// offset begins, and around how far from there it still matters.
vec3 find_blockers(ShadowReceiver r, inout ShadowSearch s, float light_size, float around,
                   vec2 offset, vec2 start) {
    const vec4 point = shadow_sample(r, s, start + offset);
    const vec4 depth = textureGather(sampler2DArray(shadow_maps, sky_sampler), point.xyz);
    const vec4 gap = is_directional(r)
                         ? (depth - point.w) * kept_view.scale.y
                         : r.light_distance * (1.0 - perspective_distance(depth) /
                                                         perspective_distance(vec4(point.w)));
    // Skip what is too far to the side to cover any part of the light.
    const vec4 reach =
        1.5 * blur_radius(light_size, gap, r.light_distance) + 2.0 * s.texel + around;
    const vec4 closer = vec4(greaterThan(depth, vec4(point.w)));
    const vec4 blocks = closer * vec4(greaterThanEqual(reach, vec4(length(offset))));
    return vec3(dot(blocks, vec4(1.0)), dot(blocks, gap), dot(closer, vec4(1.0)));
}

// Returns the fraction of the light that reaches the receiver. For directional lights, light_size is
// the tangent of half the angle the light covers in the sky. For others, it is the radius.
float light_visibility(ShadowReceiver r, float light_size, vec2 pixel) {
    ShadowSearch s;
    if (!start_search(r, light_size, 0.0, gradient_noise(pixel), s)) return 1.0;
    // Neighbors take turns with four rotations, so that every other pixel reads almost the same
    // texels. That is much faster than a rotation for each. All of them turn with every frame.
    const ivec2 place = ivec2(pixel) & 1;
    const float rotation = (float(place.x * 2 + (place.x ^ place.y)) * 0.25 +
                            0.618034 * mod(frame.jitter.z, 64.0)) * 2.0 * kPi;
#ifdef SIMPLE_SHADOWS
    // The same small blur everywhere, for surfaces that move too much to see how soft it should be.
    float covered = 0.0;
    for (int i = 0; i < 3; ++i) {
        covered += read_shadow(shadow_sample(r, s, disk_point(i, 3, rotation) * 2.0 * s.texel));
    }
    return mix(1.0 - covered / 3.0, 1.0, s.fade);
#else
    vec3 found = vec3(0.0);
    for (int i = 0; i < kBlockerSamples; ++i) {
        // Denser toward the middle, so that a wide search still finds small, close blockers.
        const vec2 disk = disk_point(i, kBlockerSamples, rotation);
        found += find_blockers(r, s, light_size, 0.0, disk * dot(disk, disk) * s.radius, vec2(0.0));
    }
    if (found.x == 0.0) return 1.0;
    const float radius = clamp(blur_radius(light_size, vec4(found.y / found.x), r.light_distance).x,
                               s.texel, s.radius);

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
        shadow += read_shadow(shadow_sample(r, s, disk * radius));
    }
    return mix(1.0 - shadow / float(samples), 1.0, s.fade);
#endif
}
