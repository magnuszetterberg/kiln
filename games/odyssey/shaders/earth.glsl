// A satellite picture of land. Its sea has seams, and is flat and dull, so the sea gets its own color and shines
uniform float globe = 0.0;       // 1 wraps a map of the whole planet around a ball with a diameter of 1
uniform float latitude = 0.0;    // where its +Y is, in degrees. North is toward -Z
uniform float longitude = 0.0;
uniform float clouds_ = 0.0;     // share of the globe with clouds
uniform float towns = 0.0;       // the last look from the moon: how bright the lights of towns are. The sky has no sun then, so the day comes from here

// Lights of towns in a grid, seen from far above. p: meters from where the film is, pixel: the size of one. The same in far_land.glsl
float lights_of(vec2 p, float size, float share, float pixel) {
    float there = 1.0 - smoothstep(0.03, 0.12, pixel / size);
    if (there <= 0.0) return 0.0;
    vec2 cell = floor(p / size);
    float sum = 0.0;
    for (int i = -1; i <= 1; i++) for (int k = -1; k <= 1; k++) {
        vec2 c = cell + vec2(i, k);
        if (random(c + size) > share) continue;
        vec2 to = p - (c + 0.15 + 0.7 * vec2(random(c + 3.7), random(c + 91.3))) * size;
        float wide = size * (0.014 + 0.040 * pow(random(c + 17.1), 3.0)), seen_ = max(wide, pixel);
        // No town is round: it grows along its roads
        float off = length(to) / seen_ * (0.55 + 1.1 * noise(vec3(to / wide * 0.7, cell.x)));
        sum += exp(-off) * (wide * wide) / (seen_ * seen_);
    }
    return sum * there;
}

// Streets, and dark parks between them. 1 on average, and where a pixel is larger than them
float streets(vec2 p, float pixel) {
    float all = 1.0, size = 5200.0;
    for (int i = 0; i < 4; i++) {
        float line = 1.0 - abs(2.0 * noise(vec3(p / size, 3.0)) - 1.0);
        all *= mix(1.0, 0.12 + 2.9 * pow(line, 7.0), 0.9 * (1.0 - smoothstep(0.10, 0.45, pixel / size)));
        p = p * mat2(0.8, 0.6, -0.6, 0.8) + 977.0;
        size *= 0.31;
    }
    return all;
}

float towns_at(vec2 p, float pixel) {
    const mat2 turn = mat2(0.8, 0.6, -0.6, 0.8);
    float all = 1.6 * lights_of(p, 330e3, 0.55, pixel) + lights_of(p * turn, 90e3, 0.60, pixel) + 0.6 * lights_of(p, 27e3, 0.65, pixel) + 0.8 * lights_of(p, 11e3, 0.50, pixel) + 0.5 * lights_of(p * turn, 3.1e3, 0.30, pixel);
    all *= smoothstep(3.2e3, 9e3, length(p));
    // Single farms, and lamps along the roads
    float farms = 0.7 * lights_of(p * turn, 640.0, 0.16, pixel) * smoothstep(1.7e3, 2.4e3, length(p));
    return all > 0.0005 ? all * streets(p, pixel) + farms : farms;
}

void surface(inout Surface s, Place at) {
    vec3 color = s.base_color.rgb, way = normalize(at.local);
    if (globe > 0.5) {
        float tilt = radians(latitude);
        float pole = -way.z * cos(tilt) + way.y * sin(tilt), outward = way.y * cos(tilt) + way.z * sin(tilt);
        color = image(vec2(fract(0.5 + (radians(longitude) + atan(way.x, outward)) / 6.2831853), acos(clamp(pole, -1.0, 1.0)) / 3.1415927)).rgb;
        s.normal = normalize(at.normal);
    } else if (towns > 0.0) {
        // The flat maps take over from the ball, so they have the same clouds and the same night as that
        way = normalize(vec3(at.local.x, 6371000.0, at.local.z));
        s.normal = way;
    }
    vec3 stored = 255.0 * pow(color, vec3(1.0 / 2.2));
    float wet = smoothstep(4.0, 14.0, stored.b - max(stored.r, stored.g)) * (1.0 - smoothstep(110.0, 150.0, stored.g));
    color = mix(color * 1.25, vec3(0.008, 0.026, 0.062), wet);
    s.roughness = mix(0.95, 0.30, wet);
    if (clouds_ > 0.0) {
        // Fields of clouds, torn by the wind, and thin ones between them
        vec3 turn = vec3(noise(way * 4.0), noise(way * 4.0 + 9.0), noise(way * 4.0 + 17.0)) - 0.5;
        float fields = clouds(way * 2.6 + turn * 0.5 + 4.0, 3), fine = clouds(way * vec3(9.0) + turn * 3.0, 6);
        float white = smoothstep(0.50, 0.78, fine * 0.62 + fields * 0.62 - 0.12 + 0.12 * (clouds_ - 0.5));
        white *= min(1.0, clouds_ * 2.0);
        color = mix(color, vec3(0.72), white * 0.9);
        s.roughness = mix(s.roughness, 1.0, white);
        // At its edge, one looks through much more air
        float rim = pow(1.0 - clamp(dot(s.normal, at.view), 0.0, 1.0), 2.5);
        color = mix(color * 0.92 + vec3(0.002, 0.008, 0.022), vec3(0.16, 0.34, 0.70), 0.75 * rim);
        s.roughness = mix(s.roughness, 1.0, rim);
    }
    s.base_color.rgb = color;
    if (towns > 0.0) {
        // The sun is about to rise in the east of the film, and elsewhere there is a little light from the moon
        float high = dot(way, vec3(0.981, -0.20, -0.009));
        s.emissive += s.base_color.rgb * (4.0 * max(high, 0.0) * mix(vec3(1.0, 0.45, 0.2), vec3(1.0), smoothstep(0.0, 0.3, high)) + vec3(0.030, 0.045, 0.075));
        s.base_color.rgb = vec3(0.0);
        if (globe < 0.5) s.emissive += vec3(0.00035, 0.00075, 0.00150), s.metallic = 1.0;  // as in far_land.glsl
    }
    if (towns > 0.0 && wet < 0.9 && way.y > 0.0) {
        vec2 p = globe > 0.5 ? way.xz * 6371000.0 : at.local.xz;
        float pixel = length(fwidth(p)) * 0.6;
        // Where the day begins, nobody sees them
        s.emissive += vec3(1.0, 0.58, 0.24) * towns * towns_at(p, pixel) * (1.0 - wet) * (1.0 - smoothstep(-0.05, 0.06, dot(way, vec3(0.981, -0.20, -0.009))));
    }
}
