#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// For scenes with area lights.
#define AREA_LIGHTS
#include "fluid_light.glsl"
