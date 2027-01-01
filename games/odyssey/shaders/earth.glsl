// A satellite picture of land. Its sea has seams, and is flat and dull, so the sea gets its own color and shines
uniform float globe = 0.0;       // 1 wraps a map of the whole planet around a ball with a diameter of 1
uniform float latitude = 0.0;    // where its +Y is, in degrees. North is toward -Z
uniform float longitude = 0.0;
uniform float clouds_ = 0.0;     // share of the globe with clouds

void surface(inout Surface s, Place at) {
    vec3 color = s.base_color.rgb, way = normalize(at.local);
    if (globe > 0.5) {
        float tilt = radians(latitude);
        float pole = -way.z * cos(tilt) + way.y * sin(tilt), outward = way.y * cos(tilt) + way.z * sin(tilt);
        color = image(vec2(fract(0.5 + (radians(longitude) + atan(way.x, outward)) / 6.2831853), acos(clamp(pole, -1.0, 1.0)) / 3.1415927)).rgb;
        s.normal = normalize(at.normal);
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
        color = mix(color, vec3(0.72), white * 0.9);
        s.roughness = mix(s.roughness, 1.0, white);
        // At its edge, one looks through much more air
        float rim = pow(1.0 - clamp(dot(s.normal, at.view), 0.0, 1.0), 2.5);
        color = mix(color * 0.92 + vec3(0.002, 0.008, 0.022), vec3(0.16, 0.34, 0.70), 0.75 * rim);
        s.roughness = mix(s.roughness, 1.0, rim);
    }
    s.base_color.rgb = color;
}
