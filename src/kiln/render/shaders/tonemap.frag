#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"

layout(set = 0, binding = 0) uniform texture2D hdr;
layout(set = 0, binding = 1) uniform texture2D glow;
layout(set = 0, binding = 128) uniform sampler smooth_sampler;
layout(location = 0) in vec2 in_uv;
layout(location = 0) out vec4 out_color;

// Khronos PBR Neutral: keeps colors as authored and only compresses highlights.
vec3 pbr_neutral(vec3 color) {
    const float kStart = 0.8 - 0.04;
    const float kDesaturation = 0.15;
    const float low = min(color.r, min(color.g, color.b));
    color -= low < 0.08 ? low - 6.25 * low * low : 0.04;
    const float peak = max(color.r, max(color.g, color.b));
    if (peak < kStart) return color;
    const float range = 1.0 - kStart;
    const float new_peak = 1.0 - range * range / (peak + range - kStart);
    color *= new_peak / peak;
    return mix(vec3(new_peak), color, 1.0 / (kDesaturation * (peak - new_peak) + 1.0));
}

void main() {
    vec3 radiance = textureSize(hdr, 0) == ivec2(frame.output_size_bloom.xy)
                        ? texelFetch(hdr, ivec2(gl_FragCoord.xy), 0).rgb
                        : textureLod(sampler2D(hdr, smooth_sampler), in_uv, 0.0).rgb;
    const float strength = frame.output_size_bloom.z;
    if (strength > 0.0) {
        radiance =
            mix(radiance, textureLod(sampler2D(glow, smooth_sampler), in_uv, 0.0).rgb, strength);
    }
    // The target is sRGB, so the hardware applies the transfer curve.
    out_color = vec4(pbr_neutral(radiance * frame.exposure), 1.0);
}
