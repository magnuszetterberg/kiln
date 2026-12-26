#version 460
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#include "material.glsl"

struct Quad {
    vec4 rect;
    vec4 color;
    vec2 atlas;
    float radius;
    float kind;
    float turn;
    float image;
    vec2 unused;
    vec4 clip;
};
layout(set = 0, binding = 0, std430) readonly buffer Quads { Quad quads[]; };
layout(set = 0, binding = 1) uniform texture2D glyph_atlas;

layout(location = 0) in vec2 in_position;
layout(location = 1) flat in uint in_quad;
layout(location = 2) in vec2 in_screen;
layout(location = 0) out vec4 out_color;

void main() {
    const Quad quad = quads[in_quad];
    if (any(lessThan(in_screen, quad.clip.xy)) || any(greaterThan(in_screen, quad.clip.zw))) {
        discard;
    }
    float coverage;
    vec4 color = quad.color;
    if (quad.kind == 1.0) {
        coverage = texelFetch(glyph_atlas, ivec2(quad.atlas + in_position), 0).r;
    } else {
        // Distance to the edge of a box with rounded corners.
        const vec2 half_size = quad.rect.zw * 0.5;
        const float radius = min(quad.radius, min(half_size.x, half_size.y));
        const vec2 corner = abs(in_position - half_size) - half_size + radius;
        const float outside = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - radius;
        coverage = clamp(0.5 - outside, 0.0, 1.0);
        // The edges of a turned box lie between pixels, and its quad ends there.
        if (quad.turn != 0.0) coverage = clamp(-outside, 0.0, 1.0);
        if (quad.kind == 2.0) {
            color *= sample_texture(materials[uint(quad.image)].textures.x,
                                    in_position / quad.rect.zw);
        }
    }
    const float alpha = color.a * coverage;
    out_color = vec4(color.rgb * alpha, alpha);
}
