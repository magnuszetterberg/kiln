#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "frame.glsl"
#include "material.glsl"
#include "noise.glsl"

layout(location = 0) in vec2 in_uv;
layout(location = 1) flat in uint in_material;

void main() {
    const Material material = materials[in_material];
    const float opacity = sample_base_color(material, in_uv).a;
    // See-through surfaces fill only a part of the texels. Soft shadows average many of them, so
    // the shadow gets as dark as the surface is opaque.
    const float limit = uint(material.transparency.z) == kCutout ? material.transparency.y
                                                                 : gradient_noise(gl_FragCoord.xy);
    if (opacity <= limit) discard;
}
