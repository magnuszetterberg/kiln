#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "gbuffer.glsl"

// Separate from gbuffer.frag, because a shader that can discard makes the depth test slower.
void main() {
    const MeshSurface surface = read_surface();
    if (surface.base_color.a < materials[in_material].transparency.y) discard;
    write_surface(surface);
}
