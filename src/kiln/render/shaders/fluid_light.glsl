// The light on flowing water. Its shape has half the size of the picture, so its light does not
// need
// more. This is most of the work.
#define SIMPLE_SHADOWS
#define MIRROR_STEPS 8
#define SHARP_MIRROR
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
float first_error() {
    return 0.0;
}
#include "light_surface.glsl"
#include "refraction.glsl"
#include "water_mirror.glsl"
#include "fluid_surface.glsl"
#include "fluid_images.glsl"

layout(location = 0) out vec4 out_reflected;  // and the share that does not enter the water
layout(location = 1) out vec4 out_diffuse;    // and how much of it is foam

void main() {
    const ivec2 small = ivec2(gl_FragCoord.xy);
    const vec4 shape = texelFetch(fluid_shape, small, 0);
    const vec4 sums = texelFetch(fluid_sums, small, 0);
    const vec2 pixel = 2.0 * gl_FragCoord.xy;
    // Pixels beside the water go on for a while, because those at its edge compare with them.
    const bool is_water = shape.w > 0.0 && sums.x > 0.01 * looks[0].more.x;
    const vec3 position = frame.camera_position.xyz + toward_pixel(pixel) * (is_water ? shape.w : 1.0);
    const vec3 view = normalize(frame.camera_position.xyz - position);
    const float foam = foam_of(sums);
    const vec3 normal = is_water ? water_normal(shape.xyz, view, foam) : view;
    // Where the surface turns a lot within a pixel, as on small drops, it is no mirror. Otherwise,
    // a few
    // pixels would flash (Tokuyoshi and Kaplanyan 2019, "Improved geometric specular
    // antialiasing").
    const vec3 across = dFdx(normal);
    const vec3 down = dFdy(normal);
    const float turns = min(dot(across, across) + dot(down, down), 0.5);
    const float roughness = pow(pow(mix(0.08, 0.6, foam), 4.0) + 0.5 * turns, 0.25);
    if (!is_water) discard;
    Surface surface = make_surface(vec3(1.0), 0.0, roughness, normal);
    surface.f0 = vec3(0.02);
    vec4 on_picture = vec4(0.0);
    // Water that is seen from above hardly reflects anything, so that is not worth a search.
    const float grazing = 1.0 - smoothstep(0.35, 0.5, dot(normal, view));
    if (grazing > 0.0 && roughness < 0.6) {
        on_picture = grazing * reflected_on_screen(position, reflect(-view, normal), roughness,
                                                   gradient_noise(gl_FragCoord.xy));
    }
    const Lit lit = light_surface(surface, normal, position, 1.0, on_picture, pixel);
    out_reflected = vec4(lit.specular * (1.0 - foam), lit.reflectance.r);
    out_diffuse = vec4(lit.diffuse, foam);
}
