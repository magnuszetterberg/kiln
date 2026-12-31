// Lights everything that is in the G-buffer.
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "roughness.glsl"
#ifdef RICH
#include "finish.glsl"
Finish finish = Finish(kPlain, 0.0, 0.0, 0.0);
#endif
layout(set = 0, binding = 1) uniform texture2D normal_roughness;
// Where simpler levels of the surface begin to show, for light_surface.glsl. Read again for each
// shadow: when the loop over all lamps has to keep it, a GTX 1080 takes a fifth longer for lighting.
float first_error() {
    return stored_first_error(texelFetch(normal_roughness, ivec2(gl_FragCoord.xy), 0).w);
}
#include "shadow_tiles.glsl"
layout(set = 0, binding = 20) uniform utexture2D shadow_tiles;
layout(set = 0, binding = 21) uniform utexture2DArray shadow_edges;
#include "known_shadows.glsl"
#include "light_surface.glsl"
#include "fog.glsl"
#include "sky_seen.glsl"

layout(set = 0, binding = 0) uniform texture2D albedo_metallic;
layout(set = 0, binding = 2) uniform texture2D depth_buffer;
layout(set = 0, binding = 6) uniform texture2D occlusion;
layout(set = 0, binding = 7) uniform texture2D surface_normals;
layout(set = 0, binding = 14) uniform texture2D screen_reflections;

layout(set = 0, binding = 18) uniform texture2D light_shafts;

layout(location = 0) out vec4 out_radiance;
#ifdef RICH
layout(set = 0, binding = 19) uniform texture2D finishes;
// Light that enters skin, without its color. Alpha is how far it spreads in meters.
layout(location = 1) out vec4 out_skin_light;
#endif

// Light from beams in the fog. They have half the size of the picture, so this leaves out those of
// neighbors at another distance. Neighbors there looked at different places, see shafts.comp. This
// is as wide as two of them wherever it is, so odd and even ones always count the same. Between the
// nearest four, they would not, which shows as fine lines around lamps.
vec3 shafts_before(float away) {
    if (frame.fog_shape.w <= 0.0) return vec3(0.0);
    const vec2 place = gl_FragCoord.xy * 0.5;
    const ivec2 middle = ivec2(place);
    const vec2 f = place - vec2(middle) - 0.5;
    const ivec2 last = textureSize(light_shafts, 0) - 1;
    vec4 sum = vec4(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec4 light =
                texelFetch(light_shafts, clamp(middle + ivec2(x, y), ivec2(0), last), 0);
            const vec2 near = mix(vec2(0.5), 0.25 + 0.5 * f * vec2(x, y),
                                  notEqual(ivec2(x, y), ivec2(0)));
            const float alike = 1.0 / (0.02 + abs(light.a - away) / min(light.a, away));
            sum += vec4(light.rgb, 1.0) * near.x * near.y * alike;
        }
    }
    return sum.rgb / sum.a;
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
#ifdef RICH
    out_skin_light = vec4(0.0);
#endif
    if (depth == 0.0) {
        const vec3 direction = toward_pixel(gl_FragCoord.xy);
        const vec3 sky = frame.air_sun.w > 0.0 ? frame.environment.rgb * sky_seen(direction, gl_FragCoord.xy)
                                               : sky_light(sky_background, direction, 0.0);
        out_radiance = vec4(sky + shafts_before(1e4), 1.0);
        return;
    }
    const vec4 albedo = texelFetch(albedo_metallic, pixel, 0);
    const vec4 normal = texelFetch(normal_roughness, pixel, 0);
    const Surface surface =
        make_surface(albedo.rgb, albedo.a, unpack_roughness(normal.w), normalize(normal.xyz));
    const vec3 position = world_position(gl_FragCoord.xy, depth);
#ifdef RICH
    finish = decode_finish(texelFetch(finishes, pixel, 0));
#endif
    Lit lit = light_surface(
        surface, decode_direction(texelFetch(surface_normals, pixel, 0).rg), position,
        texelFetch(occlusion, pixel, 0).r, texelFetch(screen_reflections, pixel, 0),
        gl_FragCoord.xy);
    const vec4 fog = fog_toward(position);
#ifdef RICH
    if (finish.kind == kSkin && finish.strength > 0.0) {
        out_skin_light = vec4(lit.diffuse * finish.strength * fog.a, finish.detail);
        lit.diffuse *= albedo.rgb * (1.0 - finish.strength);
    }
#endif
    // Alpha also dims the light that the surface gives off, which is already in the target.
    out_radiance = vec4((lit.diffuse + lit.specular) * fog.a + fog.rgb +
                            shafts_before(distance(position, frame.camera_position.xyz)),
                        fog.a);
    if (is_below_clouds(position)) {
        const float clear = behind_clouds(vec3(1.0), gl_FragCoord.xy).r -
                            behind_clouds(vec3(0.0), gl_FragCoord.xy).r;
        out_radiance = vec4(behind_clouds(out_radiance.rgb, gl_FragCoord.xy), fog.a * clear);
    }
}
