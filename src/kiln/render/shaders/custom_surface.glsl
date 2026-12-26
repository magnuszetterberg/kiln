// Lets the shader of a game change surfaces. Include after material.glsl.
layout(location = 6) in vec3 in_local;
layout(location = 7) flat in vec3 in_middle;

float kiln_parameter(int index) {
    return materials[in_material].parameters[index / 4][index % 4];
}

#include "custom.glsl"

vec4 image(vec2 uv) {
    return sample_texture(materials[in_material].textures.x, uv);
}
vec3 seen(vec2 uv) {
    return vec3(0.0);
}
float distance_at(vec2 uv) {
    return 0.0;
}

void change_surface(inout MeshSurface surface, vec3 position, vec2 uv) {
    const Place at = Place(position, in_local, in_middle, surface.surface_normal,
                           normalize(frame.camera_position.xyz - position), uv, frame.clock.x);
    custom_surface(surface, at);
    surface.normal = normalize(surface.normal);
    surface.metallic = clamp(surface.metallic, 0.0, 1.0);
    surface.roughness = clamp(surface.roughness, 0.0, 1.0);
}
