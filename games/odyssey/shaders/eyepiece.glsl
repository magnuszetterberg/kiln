// What one sees in the eyepiece of a telescope while the eye still comes closer. When this picture is as large as the view
// through the telescope, scripts/film.lua goes there, and shaders/lens.glsl shows the real thing. So everything here must look
// exactly as that does: the same place, size, light, and glass.
uniform float bright = 0.0;   // it only lights up when the eye is right behind it
uniform float wide = 0.02;    // half of the view through the telescope, as a tangent, for one height of the picture
uniform float across = 0.0;   // where the middle of the moon or the Earth is, as tangents
uniform float above = 0.0;
uniform float size = 0.005;   // its radius
uniform float blur = 0.0;     // as in lens.glsl
uniform float veil = 0.0;
uniform float kind = 0.0;     // 0 is the moon, 1 the Earth, and 2 only light, for an eye that leaves
uniform float gray = 0.3;
uniform float to_x = 0.0;     // from it to the eye
uniform float to_y = 1.0;
uniform float to_z = 0.0;

vec3 moon(vec3 way) {
    const float tilt = radians(12.0);
    float pole = -way.z * cos(tilt) + way.y * sin(tilt), outward = way.y * cos(tilt) + way.z * sin(tilt);
    vec2 uv = vec2(fract(0.5 + (radians(62.0) + atan(way.x, outward)) / 6.2831853), acos(clamp(pole, -1.0, 1.0)) / 3.1415927);
    return vec3(dot(image(uv).rgb, vec3(0.3, 0.6, 0.1))) * vec3(1.03, 1.0, 0.95) * 0.62 * 2.8 * max(0.0, dot(way, vec3(-0.4495, 0.3746, 0.8109)));
}

// As in earth.glsl, without the lights of towns, which are too small here
vec3 earth(vec3 way, float facing) {
    const float tilt = radians(46.0);
    float pole = -way.z * cos(tilt) + way.y * sin(tilt), outward = way.y * cos(tilt) + way.z * sin(tilt);
    vec3 color = image(vec2(fract(0.5 + (radians(4.0) + atan(way.x, outward)) / 6.2831853), acos(clamp(pole, -1.0, 1.0)) / 3.1415927)).rgb;
    vec3 stored = 255.0 * pow(color, vec3(1.0 / 2.2));
    float wet = smoothstep(4.0, 14.0, stored.b - max(stored.r, stored.g)) * (1.0 - smoothstep(110.0, 150.0, stored.g));
    color = mix(color * 1.25, vec3(0.008, 0.026, 0.062), wet);
    vec3 turn = vec3(noise(way * 4.0), noise(way * 4.0 + 9.0), noise(way * 4.0 + 17.0)) - 0.5;
    float fields = clouds(way * 2.6 + turn * 0.5 + 4.0, 3), fine = clouds(way * vec3(9.0) + turn * 3.0, 3);
    color = mix(color, vec3(0.72), 0.9 * smoothstep(0.50, 0.78, fine * 0.62 + fields * 0.62 - 0.12));
    color = mix(color * 0.92 + vec3(0.002, 0.008, 0.022), vec3(0.16, 0.34, 0.70), 0.75 * pow(1.0 - clamp(facing, 0.0, 1.0), 2.5));
    float high = dot(way, vec3(0.981, -0.20, -0.009));
    return color * (4.0 * max(high, 0.0) * mix(vec3(1.0, 0.45, 0.2), vec3(1.0), smoothstep(0.0, 0.3, high)) + vec3(0.030, 0.045, 0.075));
}

void surface(inout Surface s, Place at) {
    // From -1 to 1, to the right and up
    vec2 q = vec2(at.local.x, -at.local.z) * 2.0;
    float r = length(q);
    vec3 back = normalize(vec3(to_x, to_y, to_z)), right = normalize(cross(vec3(0.0, 1.0, 0.0), back)), up = cross(back, right);
    vec3 sum = vec3(0.0);
    if (kind < 1.5 && bright > 0.0) {
        int many = blur > 0.0008 ? 16 : 1;
        float turn = random(gl_FragCoord.xy) * 6.283;
        for (int i = 0; i < many; i++) {
            float a = turn + float(i) * 2.39996;
            vec2 p = q * 0.467 * (1.0 + 0.16 * r * r * 0.207) + (many > 1 ? blur * sqrt((float(i) + 0.5) / float(many)) * vec2(cos(a), sin(a)) : vec2(0.0));
            vec2 to = (p * 2.0 * wide - vec2(across, above)) / size;
            float off = dot(to, to);
            if (off >= 1.0) continue;
            float facing = sqrt(1.0 - off);
            vec3 way = right * to.x + up * to.y + back * facing;
            vec3 light = kind < 0.5 ? moon(way) : earth(way, facing);
            sum += light / (1.0 + light);  // the lens blurs the finished picture, in which bright things are not so bright
        }
        sum = sum / float(many) + veil * vec3(1.25, 1.5, 2.1);  // the same as in lens.glsl, after the picture is finished
        sum /= max(1.0 - sum, vec3(0.02));
    } else {
        sum = gray * vec3(0.92, 1.0, 0.91);
    }
    s.base_color = vec4(vec3(0.0), r < 1.0 ? 1.0 : 0.0);  // round, so that one sees the brass around it
    s.metallic = 1.0;
    s.roughness = 1.0;
    // Less than in lens.glsl, because dark things get even darker when the picture is finished
    s.emissive = bright * sum * pow(1.0 - 0.55 * smoothstep(0.55, 1.0, r), 0.7) * (1.0 - smoothstep(0.975, 1.0, r));
}
