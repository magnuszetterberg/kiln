// The moon: a map of all of it, and craters and stones that are smaller than the map and the mesh can show
uniform float latitude = 0.0;   // of the place where +Y is, in degrees. North is toward -Z
uniform float longitude = 0.0;
uniform float globe = 0.0;      // 1 for the ball, 0 for ground around the base
uniform float lit = 0.0;        // the ball: 1 gives it the light of the sun as it is at the base. The sky of the Earth has the sun elsewhere
uniform float clean = 0.0;      // no small craters this close to the middle, in meters

uniform float photo = 0.0;

// Bends the ground as a crater does in some of the squares of a grid. The sum of their light and dark goes to `dust`
void craters(vec2 p, float size, float pixel, float share, inout vec2 bend, inout float dust) {
    float seen_ = 1.0 - smoothstep(0.05, 0.22, pixel / size);
    if (seen_ <= 0.0) return;
    vec2 cell = floor(p / size);
    float one = random(cell + size);
    if (one > share) return;
    float wide = 0.14 + 0.30 * random(cell + size * 3.1);
    vec2 middle = 0.5 + (0.5 - wide * 1.12) * (2.0 * vec2(random(cell + 11.3), random(cell + 47.9)) - 1.0);
    vec2 to = fract(p / size) - middle;
    float r = length(to) / (wide * 0.72);
    if (r > 1.55) return;
    float old = 0.35 + 0.65 * random(cell + 5.7);  // the older, the softer
    float slope = r < 1.0 ? r * 0.95 * smoothstep(1.02, 0.80, r) - 0.55 * smoothstep(0.84, 1.0, r) : -0.55 * smoothstep(1.55, 1.0, r);
    bend += normalize(to + 1e-5) * slope * old * seen_;
    dust += (0.10 * smoothstep(0.6, 1.0, r) * smoothstep(1.5, 1.0, r) - 0.07 * smoothstep(1.0, 0.0, r)) * old * seen_;
}

void surface(inout Surface s, Place at) {
    // Close to the base, there is a photo of dust: its bumps are in the normal, and how light it is in the roughness
    float light = photo > 0.5 ? 2.0 * s.roughness : 1.0;
    vec3 way = globe > 0.5 ? normalize(at.local) : normalize(vec3(at.local.x, 1737400.0, at.local.z));
    float tilt = radians(latitude);
    float pole = -way.z * cos(tilt) + way.y * sin(tilt), outward = way.y * cos(tilt) + way.z * sin(tilt);
    vec2 uv = vec2(fract(0.5 + (radians(longitude) + atan(way.x, outward)) / 6.2831853), acos(clamp(pole, -1.0, 1.0)) / 3.1415927);
    vec3 color = vec3(dot(image(uv).rgb, vec3(0.3, 0.6, 0.1))) * vec3(1.03, 1.0, 0.95);
    if (globe > 0.5) {
        s.normal = normalize(at.normal);
        s.base_color.rgb = color * 0.62;
        s.roughness = 1.0;
        if (lit > 0.5) {
            s.emissive = s.base_color.rgb * 3.5 * max(0.0, dot(way, vec3(0.791, 0.407, 0.457)));
            s.base_color.rgb = vec3(0.0);
        }
        return;
    }
    vec2 p = at.local.xz;
    float pixel = length(fwidth(p)) * 0.7, dust = 0.0;
    vec2 bend = vec2(0.0);
    float there = clean > 0.0 ? smoothstep(clean, clean * 1.8, length(p - vec2(-10.0, 0.0))) : 1.0;
    craters(p * mat2(0.5, 0.866, -0.866, 0.5) + 5000.0, 19000.0, pixel, 0.55, bend, dust);
    craters(p + 1700.0, 8100.0, pixel, 0.60, bend, dust);
    craters(p * mat2(0.9, 0.436, -0.436, 0.9), 4300.0, pixel, 0.55, bend, dust);
    craters(p + 311.0, 2300.0, pixel, 0.55, bend, dust);
    craters(p * mat2(0.8, 0.6, -0.6, 0.8), 830.0, pixel, 0.50, bend, dust);
    craters(p + 97.0, 260.0, pixel, 0.55, bend, dust);
    vec2 small = vec2(0.0);
    craters(p * mat2(0.6, 0.8, -0.8, 0.6), 74.0, pixel, 0.50, small, dust);
    craters(p + 31.0, 23.0, pixel, 0.50, small, dust);
    craters(p * mat2(0.28, 0.96, -0.96, 0.28), 7.1, pixel, 0.55, small, dust);
    craters(p, 2.3, pixel, 0.50, small, dust);
    bend = (bend * 0.8 + small) * mix(0.15, 1.0, there);
    // Soft lumps, and grains close to the eye
    vec3 s1, s2;
    float lumps = noise(vec3(p.x, 0.0, p.y) * 0.9, s1);
    vec2 rough = s1.xz * 0.10 * (1.0 - smoothstep(0.1, 0.6, pixel));
    if (pixel < 0.05) {
        // Turned, because in line with its grid, noise looks woven
        const mat3 turn = mat3(0.36, 0.48, -0.80, -0.80, 0.60, 0.0, 0.48, 0.64, 0.60);
        float grains = noise(turn * vec3(p.x, 0.0, p.y) * 14.0, s2);
        s2 = s2 * turn;
        rough += s2.xz * 0.16 * (1.0 - smoothstep(0.006, 0.05, pixel));
        dust += 0.18 * (grains - 0.5) * (1.0 - smoothstep(0.006, 0.05, pixel));
    }
    if (photo > 0.5) {
        // In some places more than in others, so that nobody sees it repeat
        float more = 0.45 + 0.95 * smoothstep(0.30, 0.72, noise(vec3(p.x, 2.0, p.y) * 0.37)) * (0.6 + 0.4 * noise(vec3(p.x, 5.0, p.y) * 0.071));
        s.normal = normalize(mix(at.normal, s.normal, more));
        dust += 0.55 * (light - 1.0) * more;
    }
    s.normal = normalize(s.normal + vec3(bend.x * 0.42 + rough.x * -1.0, 0.0, bend.y * 0.42 + rough.y * -1.0) * -1.0);
    float wide = clouds(vec3(p.x, 0.0, p.y) / 900.0 + 7.0, 4), patches = clouds(vec3(p.x, 0.0, p.y) / 21.0, 3);
    s.base_color.rgb = color * 0.62 * (0.80 + 0.28 * wide + 0.14 * patches + dust + 0.06 * (lumps - 0.5));
    s.roughness = 1.0;
}
