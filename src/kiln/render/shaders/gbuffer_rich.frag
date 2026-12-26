#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#define RICH
#include "gbuffer.glsl"

void main() {
    write_surface(read_surface());
}
