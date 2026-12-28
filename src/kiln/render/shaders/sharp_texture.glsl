// A sharp filter from 5 smooth samples (Catmull-Rom, Jimenez 2016).
vec4 sharp_texture(texture2D image, sampler smooth_sampler, vec2 uv) {
    const vec2 size = vec2(textureSize(image, 0));
    const vec2 place = uv * size;
    const vec2 center = floor(place - 0.5) + 0.5;
    const vec2 f = place - center;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const vec2 w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w12 = w1 + w2;
    const vec2 p0 = (center - 1.0) / size;
    const vec2 p3 = (center + 2.0) / size;
    const vec2 p12 = (center + w2 / w12) / size;
    vec4 sum = textureLod(sampler2D(image, smooth_sampler), p12, 0.0) * w12.x * w12.y;
    sum += textureLod(sampler2D(image, smooth_sampler), vec2(p0.x, p12.y), 0.0) * w0.x * w12.y;
    sum += textureLod(sampler2D(image, smooth_sampler), vec2(p3.x, p12.y), 0.0) * w3.x * w12.y;
    sum += textureLod(sampler2D(image, smooth_sampler), vec2(p12.x, p0.y), 0.0) * w12.x * w0.y;
    sum += textureLod(sampler2D(image, smooth_sampler), vec2(p12.x, p3.y), 0.0) * w12.x * w3.y;
    const float total = w12.x * w12.y + (w0.x + w3.x) * w12.y + w12.x * (w0.y + w3.y);
    return max(sum / total, vec4(0.0));
}
