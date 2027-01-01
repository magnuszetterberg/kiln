// The instruments of the car: how fast it is, how fast its engine turns, and the fuel between them
uniform float speed = 0.0;  // km/h
uniform float rpm = 0.0;
uniform float night = 1.0;  // 1 lights them up

float line(vec2 p, vec2 a, vec2 b, float wide) {
    vec2 to = b - a;
    return 1.0 - smoothstep(wide, wide + max(fwidth(p.x), 0.002) * 1.5, length(p - a - to * clamp(dot(p - a, to) / dot(to, to), 0.0, 1.0)));
}

// A dial around 0 with a radius of 1. The scale goes from the lower left over the top to the lower right
vec2 dial(vec2 p, float value, float steps, float red) {
    const float FROM = 2.3;
    float r = length(p), soft = max(fwidth(p.x), 0.002) * 1.5;
    float share = (atan(p.x, p.y) + FROM) / (2.0 * FROM);
    float here = step(0.0, share) * step(share, 1.0);
    float near = abs(fract(share * steps + 0.5) - 0.5) / steps * 2.0 * FROM * r, fine = abs(fract(share * steps * 2.0 + 0.5) - 0.5) / steps * FROM * r;
    float marks = (1.0 - smoothstep(0.022, 0.022 + soft, near)) * step(0.72, r) * step(r, 0.92);
    marks = max(marks, (1.0 - smoothstep(0.010, 0.010 + soft, fine)) * step(0.82, r) * step(r, 0.92)) * here;
    float a = (value * 2.0 - 1.0) * FROM;
    vec2 way = vec2(sin(a), cos(a));
    float needle = line(p, -0.14 * way, 0.80 * way, 0.022);
    needle = max(needle, 1.0 - smoothstep(0.09, 0.09 + soft, r));
    float band = here * step(red, share) * step(0.93, r) * step(r, 0.99);
    return vec2(marks, max(needle, band));
}

void surface(inout Surface s, Place at) {
    vec2 p = vec2(at.uv.x - 0.5, 0.5 - at.uv.y) * vec2(3.7, 1.0) * 2.0;  // the plate is 3.7 times as wide as high
    vec2 left = dial((p - vec2(-1.85, 0.0)) / 0.92, clamp(speed / 200.0, 0.0, 1.0), 10.0, 2.0);
    vec2 right = dial((p - vec2(1.85, 0.0)) / 0.92, clamp(rpm / 7000.0, 0.0, 1.0), 7.0, 0.87);
    vec2 middle = dial((p - vec2(0.0, -0.15)) / 0.55, 0.62, 4.0, 2.0);
    vec2 both = max(max(left, right), middle);
    s.base_color.rgb = mix(mix(vec3(0.006), vec3(0.75), both.x), vec3(0.8, 0.06, 0.01), both.y);
    s.emissive = (vec3(0.50, 0.85, 0.62) * both.x + vec3(1.0, 0.12, 0.02) * both.y + vec3(0.004, 0.007, 0.005)) * 0.10 * night;
    s.roughness = 0.5;
}
