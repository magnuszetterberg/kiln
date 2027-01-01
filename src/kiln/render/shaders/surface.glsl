// What a mesh looks like at one pixel, from the outputs of gbuffer.vert.
#include "material.glsl"

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;
layout(location = 2) in vec4 in_tangent;
layout(location = 3) in vec2 in_uv;
layout(location = 4) flat in float in_side;
// 1 if decals leave the mesh out, plus 2 times the number of its first error, see roughness.glsl.
// The side is 1 more than that, and negative if the mesh is mirrored. It is 0 if it is scaled flat.
uint about_mesh() {
    return max(uint(abs(in_side)), 1u) - 1u;
}

#ifdef CUSTOM_SURFACE
#include "custom_surface.glsl"
#else
#include "mesh_surface.glsl"
#endif

#ifdef SURFACE_POSITION
#define kSurfacePosition SURFACE_POSITION
#else
#define kSurfacePosition world_position(gl_FragCoord.xy, gl_FragCoord.z)
#endif

// Seen from afar, bumps that are too small to see make a surface look rougher. Agreement is the
// length of the average of the directions within the pixel (Toksvig 2004).
float widen_roughness(float roughness, float agreement) {
    const float alpha = max(roughness * roughness, 0.002);
    const float power = 2.0 / (alpha * alpha) - 2.0;
    const float reduced = power * agreement / (agreement + power * (1.0 - agreement));
    return sqrt(sqrt(2.0 / (reduced + 2.0)));
}

vec4 sample_layer(uint index, vec2 uv, vec2 dx, vec2 dy) {
    if (index == kNoTexture) return vec4(1.0);
    return textureGrad(sampler2D(textures[nonuniformEXT(index)], material_sampler), uv, dx, dy);
}

// Blends materials such as grass and gravel. The bumps are returned like a normal map.
void blend_layers(Material material, inout MeshSurface surface, out vec4 bump) {
    const vec4 weights = layer_weights(material, in_uv);
    const vec2 dx = dFdx(in_uv);
    const vec2 dy = dFdy(in_uv);
    vec4 colors[4];
    float shares[4];
    float sum = 0.0;
    for (uint i = 0; i < material.layering.y; ++i) {
        shares[i] = 0.0;
        if (weights[i] < 0.02) continue;
        const Material layer = materials[material.layers[i]];
        const float tiling = layer.scale.y;
        colors[i] = sample_layer(layer.textures.x, in_uv * tiling, dx * tiling, dy * tiling);
        // Far away, a larger copy of the image hides that it repeats.
        const float repeats = max(length(dx), length(dy)) * tiling;
        const float far = 0.75 * smoothstep(0.002, 0.02, repeats);
        if (far > 0.0) {
            const float large = tiling * 0.137;
            const vec2 turned = vec2(in_uv.y, -in_uv.x) * large;
            colors[i] = mix(colors[i],
                            sample_layer(layer.textures.x, turned, vec2(dx.y, -dx.x) * large,
                                         vec2(dy.y, -dy.x) * large),
                            far);
        }
        // Where two layers meet, the brighter parts of one stick out of the other.
        const float height = dot(colors[i].rgb, vec3(0.3, 0.6, 0.1));
        shares[i] = pow(weights[i], 1.5) * (0.15 + height * height * 4.0);
        colors[i].rgb *= layer.base_color_metallic.rgb;
        sum += shares[i];
    }
    vec3 color = vec3(0.0);
    vec2 metallic_roughness = vec2(0.0);
    bump = vec4(0.0);
    for (uint i = 0; i < material.layering.y; ++i) {
        const float share = shares[i] / sum;
        if (share < 0.01) continue;
        const Material layer = materials[material.layers[i]];
        const vec2 uv = in_uv * layer.scale.y;
        const vec2 layer_dx = dx * layer.scale.y;
        const vec2 layer_dy = dy * layer.scale.y;
        color += share * colors[i].rgb;
        metallic_roughness += share *
                              vec2(layer.base_color_metallic.a, layer.emissive_roughness.w) *
                              sample_layer(layer.textures.y, uv, layer_dx, layer_dy).rg;
        vec4 layer_bump = vec4(0.5, 0.5, 1.0, 1.0);
        if (layer.textures.z != kNoTexture) {
            layer_bump = with_z(sample_layer(layer.textures.z, uv, layer_dx, layer_dy));
            if (layer.layering.z != kNoTexture) {
                layer_bump.a = sample_layer(layer.layering.z, uv, layer_dx, layer_dy).r;
            }
            layer_bump.xy = 0.5 + (layer_bump.xy - 0.5) * layer.scale.x;
        }
        bump += share * layer_bump;
    }
    surface.base_color.rgb *= color;
    surface.metallic = metallic_roughness.x;
    surface.roughness = metallic_roughness.y;
}

// Smooth noise from 0 to 1, and how fast it changes along X and Y.
vec3 noise_slope(vec2 p) {
    const vec2 cell = floor(p);
    const vec2 f = p - cell;
    const vec2 t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const vec2 dt = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    vec4 corner;
    for (int i = 0; i < 4; ++i) {
        const uvec2 q = uvec2(ivec2(cell) + ivec2(i & 1, i >> 1)) * uvec2(1597334673u, 3812015801u);
        corner[i] = float(((q.x ^ q.y) * 1597334673u) >> 8) / 16777216.0;
    }
    const float a = corner.x;
    const float b = corner.y - a;
    const float c = corner.z - a;
    const float d = a - corner.y - corner.z + corner.w;
    return vec3(a + b * t.x + c * t.y + d * t.x * t.y, dt * vec2(b + d * t.y, c + d * t.x));
}

// Tilts a surface like water. Each size of wave moves at its own speed, as in deep water. Those too
// small to see at a distance make the surface rougher instead.
void add_waves(Material material, inout MeshSurface surface) {
    const vec3 position = kSurfacePosition;
    const float pixel = max(length(dFdx(position.xz)), length(dFdy(position.xz)));
    vec2 slope = vec2(0.0);
    float hidden = 0.0;
    float size = material.scale.w;
    for (int i = 0; i < 7; ++i) {
        // Turned a little for every size, and against each other.
        const float turn = 0.6 + float(i) * 2.1;
        const mat2 axes = mat2(cos(turn), sin(turn), -sin(turn), cos(turn));
        const float speed = sqrt(9.81 * size / (2.0 * kPi)) / size;
        const vec2 place = axes * position.xz / size * vec2(1.0, 0.55);
        const float amount = i < 2 ? 0.7 : 1.0;
        const float visible = 1.0 - smoothstep(0.15, 0.6, pixel / size);
        if (visible > 0.0) {
            const vec3 wave = noise_slope(place + vec2(frame.fog_shape.z * speed, float(i) * 17.3));
            slope += transpose(axes) * (wave.yz * vec2(1.0, 0.55)) * amount * visible;
        }
        hidden += amount * amount * (1.0 - visible * visible);
        size *= 0.52;
    }
    const float strength = material.scale.z * 0.35;
    surface.normal = normalize(surface.normal - vec3(slope.x, 0.0, slope.y) * strength);
    const float alpha = surface.roughness * surface.roughness;
    surface.roughness = sqrt(sqrt(alpha * alpha + min(hidden * strength * strength * 0.5, 0.25)));
}

MeshSurface read_surface() {
    const Material material = materials[in_material];
    const vec2 uv = in_uv * material.scale.y;
    const vec4 metallic_roughness = sample_texture(material.textures.y, uv);
    MeshSurface surface;
    surface.base_color = sample_base_color(material, in_uv);
    surface.metallic = material.base_color_metallic.a * metallic_roughness.r;
    surface.roughness = material.emissive_roughness.w * metallic_roughness.g;
    surface.emissive =
        material.emissive_roughness.rgb * sample_texture(material.textures.w, uv).rgb;
    surface.surface_normal = normalize(in_normal);
    surface.normal = surface.surface_normal;
    surface.shine = 1.0;
    vec4 bump = vec4(0.5, 0.5, 1.0, 1.0);
    if (material.textures.z != kNoTexture) bump = sample_bump(material, uv);
    if (material.layering.y > 0) blend_layers(material, surface, bump);
    if ((material.textures.z != kNoTexture || material.layering.y > 0) && in_tangent.w != 0.0) {
        const vec3 direction = normalize((bump.xyz * 2.0 - 1.0) * vec3(material.scale.xx, 1.0));
        // The tangent and normal stay as interpolated, which is how normal maps are baked.
        const vec3 bitangent = cross(in_normal, in_tangent.xyz) * sign(in_tangent.w);
        surface.normal = normalize(in_tangent.xyz * direction.x + bitangent * direction.y +
                                   in_normal * direction.z);
        if (bump.a < 1.0) {
            surface.roughness = max(surface.roughness, widen_roughness(surface.roughness, bump.a));
        }
    }
    if (material.scale.z > 0.0) add_waves(material, surface);
    // The back of a surface that is visible from both sides faces the other way.
    if (material.transparency.w > 0.0 && gl_FrontFacing != (in_side > 0.0)) {
        surface.normal = -surface.normal;
        surface.surface_normal = -surface.surface_normal;
    }
#ifdef CUSTOM_SURFACE
    change_surface(surface, kSurfacePosition, in_uv);
#endif
    return surface;
}
