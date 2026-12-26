// Materials and their images. Must match GpuMaterial in renderer.cpp.
// Needs GL_EXT_nonuniform_qualifier.

const uint kNoTexture = 0xFFFFFFFFu;
const uint kCutout = 1;
const uint kFade = 2;
const uint kGlass = 3;

struct Material {
    vec4 base_color_metallic;
    vec4 emissive_roughness;
    uvec4 textures;     // base color, metallic and roughness, normal, emissive
    vec4 scale;         // strength of the normal map, tiling, strength and length of waves
    vec4 transparency;  // opacity, cutoff, kind, whether both sides are visible
    uvec4 layers;       // materials to blend
    uvec4 layering;     // image of the weights, number of layers, image of how much normals agree
    vec4 finish;        // see finish.glsl: kind, strength, detail, tint. For glass: refractive index
                        // and thickness
    vec4 parameters[2];  // for the shader of a game
};
layout(set = 0, binding = 2, std430) readonly buffer Materials { Material materials[]; };
layout(set = 0, binding = 128) uniform sampler material_sampler;
layout(set = 1, binding = 0) uniform texture2D textures[];

vec4 sample_texture(uint index, vec2 uv) {
    if (index == kNoTexture) return vec4(1.0);
    return texture(sampler2D(textures[nonuniformEXT(index)], material_sampler), uv);
}

// Completes a pixel of an image of normals, where compressed ones only have X and Y.
vec4 with_z(vec4 bump) {
    const vec2 slope = bump.xy * 2.0 - 1.0;
    bump.z = 0.5 + 0.5 * sqrt(max(1.0 - dot(slope, slope), 0.0));
    return bump;
}

// The direction of small bumps. Alpha is how much the directions in this pixel agree.
vec4 sample_bump(Material material, vec2 uv) {
    vec4 bump = sample_texture(material.textures.z, uv);
    if (material.layering.z != kNoTexture) bump.a = sample_texture(material.layering.z, uv).r;
    return with_z(bump);
}

vec4 sample_base_color(Material material, vec2 uv) {
    return sample_texture(material.textures.x, uv * material.scale.y) *
           vec4(material.base_color_metallic.rgb, material.transparency.x);
}

// How much of each layer to show. Adds up to 1.
vec4 layer_weights(Material material, vec2 uv) {
    vec4 weights = sample_texture(material.layering.x, uv);
    for (int i = int(material.layering.y); i < 4; ++i) weights[i] = 0.0;
    const float sum = dot(weights, vec4(1.0));
    return sum > 0.01 ? weights / sum : vec4(1, 0, 0, 0);
}

// The average color of the layers, for when details do not matter.
vec3 blurry_layers(Material material, vec2 uv) {
    if (material.layering.y == 0) return vec3(1.0);
    const vec4 weights = layer_weights(material, uv);
    vec3 color = vec3(0.0);
    for (uint i = 0; i < material.layering.y; ++i) {
        const Material layer = materials[material.layers[i]];
        vec3 average = layer.base_color_metallic.rgb;
        if (layer.textures.x != kNoTexture) {
            average *= textureLod(sampler2D(textures[nonuniformEXT(layer.textures.x)],
                                            material_sampler), uv, 20.0).rgb;
        }
        color += weights[i] * average;
    }
    return color;
}
