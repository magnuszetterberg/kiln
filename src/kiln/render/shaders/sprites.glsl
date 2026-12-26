// Particles, from far to near. Must match GpuSprite in renderer.cpp.
struct Sprite {
    vec4 position_size;
    vec4 color_opacity;
    vec4 motion_glow;  // how far it is stretched, in meters
    uvec4 look;        // kind, material of the image, seed
};
layout(set = 0, binding = 0, std430) readonly buffer Sprites { Sprite sprites[]; };

const uint kSmoke = 0;
const uint kSpark = 1;
const uint kImage = 2;
