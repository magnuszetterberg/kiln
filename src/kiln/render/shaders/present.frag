#version 460

layout(set = 0, binding = 0) uniform texture2D image;
layout(set = 0, binding = 128) uniform sampler image_sampler;
layout(location = 0) in vec2 in_uv;
layout(location = 0) out vec4 out_color;

void main() {
    out_color = vec4(textureLod(sampler2D(image, image_sampler), in_uv, 0.0).rgb, 1.0);
}
