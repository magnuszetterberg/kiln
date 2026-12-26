#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "fragments.glsl"

layout(set = 0, binding = 0, std430) readonly buffer Heads { uint heads[]; };
layout(set = 0, binding = 1, std430) readonly buffer Fragments { Fragment fragments[]; };

layout(set = 0, binding = 2) uniform texture2D behind;
layout(location = 0) out vec4 out_color;  // alpha is how much of what is behind stays visible

// If more surfaces than this overlap, the farthest ones are left out.
const int kMaxLayers = 32;

void main() {
    uint index = heads[head_index(gl_FragCoord.xy)];
    if (index == 0) discard;
    // Sorted from near to far. Depth is larger when closer.
    uint layers[kMaxLayers];
    float depths[kMaxLayers];
    int count = 0;
    for (; index != 0; index = fragments[index].next) {
        const float depth = fragments[index].depth;
        int place = min(count, kMaxLayers - 1);
        if (count == kMaxLayers && depths[place] >= depth) continue;
        for (; place > 0 && depths[place - 1] < depth; --place) {
            depths[place] = depths[place - 1];
            layers[place] = layers[place - 1];
        }
        depths[place] = depth;
        layers[place] = index;
        count = min(count + 1, kMaxLayers);
    }
    vec3 color = vec3(0.0);
    float visible = 1.0;
    for (int i = 0; i < count; ++i) {
        const uvec2 packed = fragments[layers[i]].color;
        const vec4 layer = vec4(unpackHalf2x16(packed.x), unpackHalf2x16(packed.y));
        color += layer.rgb * visible;
        visible *= 1.0 - layer.a;
    }
    // Glass that bends light takes away what is behind it, which something else may hide already.
    if (any(lessThan(color, vec3(0.0)))) {
        color = max(color, -visible * texelFetch(behind, ivec2(gl_FragCoord.xy), 0).rgb);
    }
    out_color = vec4(color, visible);
}
