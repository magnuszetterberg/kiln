#version 460

struct Vertex {
    vec4 position_u;
    vec4 normal_v;
    vec4 tangent;
};
struct Instance {
    mat4 world;
    uvec4 material;
};
struct ShadowView {
    mat4 view_projection;
    vec4 scale;
};
layout(set = 0, binding = 0, std430) readonly buffer Vertices { Vertex vertices[]; };
layout(set = 0, binding = 1, std430) readonly buffer Instances { Instance instances[]; };
layout(set = 0, binding = 2, std430) readonly buffer ShadowViews { ShadowView shadow_views[]; };
layout(push_constant) uniform Push { uint view; } push;

void main() {
    const vec4 position = vec4(vertices[gl_VertexIndex].position_u.xyz, 1.0);
    gl_Position =
        shadow_views[push.view].view_projection * (instances[gl_InstanceIndex].world * position);
}
