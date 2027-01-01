// What a mesh looks like at one place. The shaders of games know this as Surface.
struct MeshSurface {
    vec4 base_color;  // a is the opacity
    float metallic;
    float roughness;
    vec3 emissive;
    vec3 normal;
    vec3 surface_normal;  // without the bumps of a normal map
    float shine;  // leaves: how much of its reflections is left, for those behind other leaves
};
