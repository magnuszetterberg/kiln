// Lets the shader of a game move vertices. Include after frame.glsl and geometry.glsl.
#include "material.glsl"

uint custom_material = 0;

float kiln_parameter(int index) {
    return materials[custom_material].parameters[index / 4][index % 4];
}

#include "custom.glsl"

vec4 image(vec2 uv) {
    const uint index = materials[custom_material].textures.x;
    if (index == kNoTexture) return vec4(1.0);
    return textureLod(sampler2D(textures[nonuniformEXT(index)], material_sampler), uv, 0.0);
}
vec3 seen(vec2 uv) {
    return vec3(0.0);
}
float distance_at(vec2 uv) {
    return 0.0;
}

void move_vertex(mat4 world, uint material, vec3 local, vec2 uv, float time, inout vec3 position,
                 inout vec3 normal) {
    custom_material = material;
    const Place at = Place(position, local, world[3].xyz, normal,
                           normalize(frame.camera_position.xyz - position), uv, time);
    custom_vertex(position, normal, at);
}
