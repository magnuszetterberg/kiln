#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// For scenes with area lights. Their code makes the shader slower on integrated GPUs, even where no
// such light reaches.
#define AREA_LIGHTS
#include "lighting.glsl"
