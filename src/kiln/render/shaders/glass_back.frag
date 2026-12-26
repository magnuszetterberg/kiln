#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
// The far side of glass that bends light, for refraction.glsl.
#include "frame.glsl"
#include "material.glsl"
#include "glass_number.glsl"

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;
layout(location = 0) out vec4 out_side;

void main() {
    const Material material = materials[in_material];
    if (uint(material.transparency.z) != kGlass || material.finish.x <= 1.0) discard;
    out_side = vec4(normalize(in_normal), glass_number(in_material));
}
