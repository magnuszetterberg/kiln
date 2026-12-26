#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"

layout(set = 0, binding = 0) uniform texture2D hdr;
layout(set = 0, binding = 1) uniform texture2D glow;
// The finished left side, if the picture is split.
layout(set = 0, binding = 3) uniform texture2D left_picture;
#ifdef CUSTOM
layout(set = 0, binding = 2) uniform texture2D depth_buffer;
#endif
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

// AgX by Troy Sobotka: bright colors fade to white like film. The numbers are the fit by Benjamin
// Wrensch, copyright (c) 2024 Missing Deadlines, MIT license, see cmake/licenses.cmake.
vec3 agx(vec3 color) {
    const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                            0.0784335999999992, 0.878468636469772, 0.0784336,
                            0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const vec3 stops = log2(max(inset * color, vec3(1e-10)));
    const vec3 x = clamp((stops + 12.47393) / (4.026069 + 12.47393), 0.0, 1.0);
    const vec3 x2 = x * x;
    const vec3 x4 = x2 * x2;
    return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 +
           0.1191 * x - 0.00232;
}

vec3 agx_to_linear(vec3 value) {
    const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                             -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                             -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    return pow(clamp(outset * value, 0.0, 1.0), vec3(2.2));
}

float luminance(vec3 color) {
    return dot(color, vec3(0.2126, 0.7152, 0.0722));
}

// Bends values around the middle, and leaves black and white where they are.
vec3 add_contrast(vec3 value, float contrast) {
    const float middle = 0.45;
    const vec3 low = middle * pow(clamp(value / middle, 0.0, 1.0), vec3(contrast));
    const vec3 high = 1.0 - (1.0 - middle) * pow(clamp((1.0 - value) / (1.0 - middle), 0.0, 1.0),
                                                 vec3(contrast));
    return mix(high, low, lessThan(value, vec3(middle)));
}

float grain_noise(vec2 pixel, float seed) {
    const vec3 q = fract(vec3(pixel.xyx + seed * 17.13) * vec3(0.1031, 0.1030, 0.0973));
    const float s = dot(q, q.yzx + 33.33);
    return fract((q.x + q.y + 2.0 * s) * (q.z + s));
}

vec3 read_picture(vec2 uv) {
    return textureLod(sampler2D(hdr, smooth_sampler), uv, 0.0).rgb;
}

// Averaging over many frames makes pictures softer, above all those that are enlarged. This takes
// away some of what is next to a pixel, but never so much that the result would have to be cut off
// at black or white (after RCAS of AMD FidelityFX, see docs/rendering-research.md).
vec3 read_sharp(ivec2 pixel) {
    const float strength = frame.output_size_bloom.w;
    const vec3 middle = texelFetch(hdr, pixel, 0).rgb;
    // Works from 0 to 1, about as it is shown.
    if (strength <= 0.0) return middle;
    const ivec2 last = textureSize(hdr, 0) - 1;
    vec3 low = vec3(1.0);
    vec3 high = vec3(0.0);
    vec3 sum = vec3(0.0);
    const ivec2 kSides[4] = ivec2[](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    for (int i = 0; i < 4; ++i) {
        vec3 color = texelFetch(hdr, clamp(pixel + kSides[i], ivec2(0), last), 0).rgb;
        color *= frame.exposure;
        color = sqrt(color / (1.0 + max(color.r, max(color.g, color.b))));
        low = min(low, color);
        high = max(high, color);
        sum += color;
    }
    vec3 color = middle * frame.exposure;
    color = sqrt(color / (1.0 + max(color.r, max(color.g, color.b))));
    const vec3 until_black = low / max(4.0 * high, vec3(1e-4));
    const vec3 until_white = (1.0 - high) / max(4.0 - 4.0 * low, vec3(1e-4));
    const vec3 room = min(until_black, until_white);
    const float taken = clamp(min(room.r, min(room.g, room.b)), 0.0, 0.1875) * strength;
    color = (color - taken * sum) / (1.0 - 4.0 * taken);
    color = max(color, 0.0);
    color *= color;
    color /= max(1.0 - max(color.r, max(color.g, color.b)), 1e-3);
    return min(color / frame.exposure, vec3(65000.0));
}

// The picture at one place. Pixel is where the noise of the film is taken from.
vec3 finish(vec2 uv, vec2 pixel) {
    const float fringe = frame.film_noise.y;
    const vec2 from_middle = uv - 0.5;
    const ivec2 whole_pixel = ivec2(uv * frame.output_size_bloom.xy);
    vec3 radiance;
    if (fringe > 0.0) {
        const vec2 shift = from_middle * dot(from_middle, from_middle) * 0.02 * fringe;
        radiance = vec3(read_picture(uv - shift).r, read_picture(uv).g,
                        read_picture(uv + shift).b);
        if (frame.output_size_bloom.w > 0.0) {
            radiance += read_sharp(whole_pixel) - texelFetch(hdr, whole_pixel, 0).rgb;
            radiance = max(radiance, 0.0);
        }
    } else {
        radiance = textureSize(hdr, 0) == ivec2(frame.output_size_bloom.xy)
                       ? read_sharp(whole_pixel)
                       : read_picture(uv);
    }
    const float strength = frame.output_size_bloom.z;
    if (strength > 0.0) {
        radiance =
            mix(radiance, textureLod(sampler2D(glow, smooth_sampler), uv, 0.0).rgb, strength);
    }
    const float streaks = frame.film_noise.z;
    if (streaks > 0.0 && strength > 0.0) {
        // Far to both sides, in a version of the glow that is small enough to miss nothing between
        // two samples. Otherwise each bright thing shows up as a row of copies.
        const int kSide = 20;
        const float start = grain_noise(pixel, frame.film_noise.w);
        vec3 light = vec3(0.0);
        for (int i = -kSide; i < kSide; ++i) {
            const float away = (float(i) + start) / float(kSide);
            const vec2 place = uv + vec2(away * 0.3, 0.0);
            const vec3 bright = textureLod(sampler2D(glow, smooth_sampler), place, 2.5).rgb;
            light += max(bright - 3.0 / frame.exposure, 0.0) * exp(-4.0 * abs(away));
        }
        radiance += light * vec3(0.35, 0.6, 1.0) * streaks * 0.03;
    }
    const float aspect = frame.output_size_bloom.x / frame.output_size_bloom.y;
    const vec2 round_place = from_middle * vec2(mix(1.0, aspect, 0.6), 1.0);
    radiance *= mix(1.0, exp(-3.2 * dot(round_place, round_place)), frame.film.w);
    radiance *= frame.exposure;

    const bool film = frame.film.x > 0.5;
    vec3 value = film ? agx(radiance) : pbr_neutral(radiance);
    const float contrast = frame.film.y;
    const float saturation = frame.film.z;
    if (film || contrast != 1.0 || saturation != 1.0 || frame.film_shadows.w > 0.0) {
        if (!film) value = pow(max(value, 0.0), vec3(1.0 / 2.2));
        // On its own, AgX looks flat, because it leaves this to a look.
        value = add_contrast(value, film ? contrast * 1.25 : contrast);
        const float light = luminance(value);
        value *= mix(frame.film_shadows.rgb, frame.film_highlights.rgb, smoothstep(0.0, 1.0, light));
        value = mix(vec3(luminance(value)), value, film ? saturation * 1.15 : saturation);
        value = film ? agx_to_linear(value) : pow(clamp(value, 0.0, 1.0), vec3(2.2));
    }
    return value;
}

#ifdef CUSTOM
float kiln_parameter(int index) {
    return frame.picture_parameters[index / 4][index % 4];
}
#include "custom.glsl"

vec4 image(vec2 uv) {
    return vec4(1.0);
}

vec3 seen(vec2 uv) {
    return finish(uv, uv * frame.output_size_bloom.xy);
}

float distance_at(vec2 uv) {
    const float depth = texelFetch(depth_buffer, ivec2(clamp(uv, 0.0, 0.9999) * frame.target_size),
                                   0).r;
    return depth > 0.0 ? 1.0 / (depth * frame.depth_to_distance.x + frame.depth_to_distance.y) : 1e9;
}
#endif

void main() {
    const bool split = frame.seen.z >= 0.0;
    // How far to the right of the line this is, in pixels.
    const vec2 from_line = (in_uv - vec2(frame.seen.z, 0.5)) * frame.output_size_bloom.xy;
    const float right = (from_line.x - from_line.y * frame.seen.w) /
                        sqrt(1.0 + frame.seen.w * frame.seen.w);
    const float line = split ? clamp(frame.compare_line.w - abs(right) + 0.5, 0.0, 1.0) *
                                   min(2.0 * frame.compare_line.w, 1.0)
                             : 0.0;
    if (split && right < 0.0) {
        const vec3 left = texelFetch(left_picture, ivec2(gl_FragCoord.xy), 0).rgb;
        out_color = vec4(mix(left, frame.compare_line.rgb, line), 1.0);
        return;
    }
#ifdef CUSTOM
    vec3 value = max(custom_picture(in_uv), 0.0);
#else
    vec3 value = finish(in_uv, gl_FragCoord.xy);
#endif
    const float grain = frame.film_noise.x;
    if (grain > 0.0) {
        vec3 shown = pow(max(value, 0.0), vec3(1.0 / 2.2));
        const float noise = grain_noise(gl_FragCoord.xy, frame.film_noise.w) +
                            grain_noise(gl_FragCoord.yx + 91.7, frame.film_noise.w) - 1.0;
        // Hardly any in white, where film is fully exposed.
        shown += noise * grain * (1.0 - 0.7 * luminance(shown));
        value = pow(clamp(shown, 0.0, 1.0), vec3(2.2));
    }
    // The target is sRGB, so the hardware applies the transfer curve.
    out_color = vec4(mix(value, frame.compare_line.rgb, line), 1.0);
}
