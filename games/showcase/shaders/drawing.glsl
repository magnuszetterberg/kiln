// Turns the picture into a drawing on paper: lines where the distance changes, and hatching where
// it is dark.

uniform float strength = 1.0;

vec3 picture(vec2 uv) {
    const vec3 color = seen(uv);
    const vec2 pixel = 1.5 * abs(vec2(dFdx(uv.x), dFdy(uv.y)));
    const float middle = distance_at(uv);
    const float around = distance_at(uv + vec2(pixel.x, 0.0)) + distance_at(uv - vec2(pixel.x, 0.0)) +
                         distance_at(uv + vec2(0.0, pixel.y)) + distance_at(uv - vec2(0.0, pixel.y));
    float ink = smoothstep(0.03, 0.12, abs(around - 4.0 * middle) / middle);
    const float light = sqrt(dot(color, vec3(0.3, 0.6, 0.1)));
    const vec2 place = uv / pixel;
    const float hatching = 0.5 + 0.5 * sin((place.x + place.y) * 0.9);
    const float crossing = 0.5 + 0.5 * sin((place.x - place.y) * 0.9);
    ink = max(ink, smoothstep(0.42, 0.2, light) * hatching * 0.75);
    ink = max(ink, smoothstep(0.24, 0.08, light) * crossing * 0.75);
    const vec3 paper = vec3(0.85, 0.8, 0.68) * (0.92 + 0.08 * noise(place * 0.4));
    return mix(color, mix(paper * mix(vec3(1.0), color + 0.35, 0.45), vec3(0.03, 0.03, 0.06), ink), strength);
}
