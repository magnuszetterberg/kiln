#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// For scenes with clear coat, skin, cloth, or brushed metal.
#define AREA_LIGHTS
#define RICH
#include "lighting.glsl"
