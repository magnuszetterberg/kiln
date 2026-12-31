// What is known of flowing water for each pixel, at half the size of the picture.
layout(set = 0, binding = 32) uniform texture2D fluid_shape;  // normal and distance
layout(set = 0, binding = 33) uniform texture2D fluid_sums;   // see fluid_drop.frag

// White as soon as there are a few centimeters of foam, whatever is behind it. Spray is thinner,
// but
// white too.
float foam_of(vec4 sums) {
    return max(1.0 - exp(-sums.y / 0.04),
               0.9 * smoothstep(0.6, 1.0, sums.y / max(sums.x, 1e-5)));
}

vec3 water_normal(vec3 stored, vec3 view, float foam) {
    vec3 normal = normalize(stored);
    const float facing = dot(normal, view);
    if (facing < 0.05) normal = normalize(normal + view * (0.05 - facing));
    // The slopes of drops that are only a few pixels wide are noise.
    return normalize(mix(normal, view, 0.6 * foam));
}
