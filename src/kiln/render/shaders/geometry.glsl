// Meshes and where they are, for vertex shaders. Must match the structs in renderer.cpp.
struct Vertex {
    vec4 position_u;
    vec4 normal_v;
    vec4 tangent;
};
struct Instance {
    mat4 world;
    mat4 previous_world;  // in the last frame
    uvec4 material;
};
layout(set = 0, binding = 0, std430) readonly buffer Vertices { Vertex vertices[]; };
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };
