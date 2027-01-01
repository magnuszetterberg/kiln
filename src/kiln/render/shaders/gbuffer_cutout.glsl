// Surfaces with holes, and solid ones that dissolve. Separate from gbuffer.frag, because a shader that
// can discard makes the depth test slower.
#include "gbuffer.glsl"
#include "noise.glsl"

layout(location = 8) flat in vec2 in_shown;  // see gbuffer.vert

void main() {
    // All images are read first, because the size of a pixel in them comes from those next to it.
    const MeshSurface surface = read_surface();
    const vec4 transparency = materials[in_material].transparency;
    if (uint(transparency.z) == kCutout && surface.base_color.a < transparency.y) discard;
    const float noise = gradient_noise(gl_FragCoord.xy);
    if (noise < in_shown.x || noise >= in_shown.y) discard;
    write_surface(surface);
}
