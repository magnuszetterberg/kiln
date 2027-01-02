// The room behind the windows of the cabin. Its lamps are only here: real ones would also shine through the walls.
uniform float glow = 0.0;     // lampshade, flame: gives off light by itself
uniform float through = 0.0;  // cloth: light comes through it from behind
uniform float many = 0.0;     // books: each has its own color

vec3 from(vec3 lamp, vec3 color, vec3 p, vec3 n) {
    vec3 to = lamp - p;
    float away = dot(to, to), facing = dot(n, to) * inversesqrt(away);
    facing = mix(max(facing, 0.0), 0.35 + 0.65 * abs(facing), through);
    return color * facing / (away + 0.02);
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local, color = s.base_color.rgb;
    vec2 number = floor(at.uv / 16.0);
    float own = random(number + 3.0), other = random(number.yx + 11.0);
    color *= 0.75 + 0.5 * own;
    if (many > 0.0) color = mix(vec3(0.20, 0.045, 0.030), mix(vec3(0.040, 0.085, 0.10), vec3(0.28, 0.21, 0.11), step(0.66, other)), step(0.33, other)) * (0.5 + own);
    // The lamp on the table, one below the ceiling in the other half, and a candle that is not quite still
    float still = 0.90 + 0.16 * noise(vec3(at.time * 5.0, 1.0, 2.0));
    vec3 light = from(vec3(3.02, 1.66, 2.34), vec3(1.0, 0.56, 0.23) * 0.60, p, s.normal);
    light += from(vec3(3.02, 1.95, 2.30), vec3(1.0, 0.56, 0.23) * 0.25, p, s.normal);
    light += from(vec3(-2.05, 2.15, 1.75), vec3(1.0, 0.60, 0.27) * 0.95, p, s.normal);
    light += from(vec3(-2.47, 1.56, 2.74), vec3(1.0, 0.45, 0.13) * 0.045 * still, p, s.normal);
    // Each half of the room only sees its own
    light += vec3(1.0, 0.55, 0.25) * 0.10 * (1.0 - 0.6 * smoothstep(0.6, 2.4, abs(abs(p.x) - 2.7)));
    s.emissive = color * light;
    if (glow > 0.0) {
        float high = clamp((p.y - 1.52) / 0.22, 0.0, 1.0);
        s.emissive = vec3(1.0, 0.50, 0.17) * glow * (1.0 - 0.45 * abs(high - 0.35)) * (0.65 + 0.35 * abs(dot(s.normal, at.view)));
    }
    // Light of the torch still falls on it, but it has no sun and no sky
    s.base_color.rgb = color * 0.6;
}
