// What the eye sees at the telescope: a round picture with black around it, and air that is never still
uniform float on = 0.0;      // 1 is the view through the telescope. 0 is that beside it, where only the hole matters
uniform float hole = 3.0;    // the radius of what one sees, in heights of the picture
uniform float soft = 0.012;  // how wide its edge is
uniform float shake = 0.0;   // how far the air moves things, in heights of the picture
uniform float glass = 0.0;   // how much the colors split at the edge
uniform float blur = 0.0;    // how far out of focus it is, in the same way
uniform float veil = 0.0;   // light of the moon in the air of the night
uniform float moment = 0.0;  // in seconds

// Warm air goes up in slow waves, with small, quick ones in them
vec2 air(vec2 p) {
    vec2 slow = vec2(noise(vec3(p * 3.1, moment * 0.9)), noise(vec3(p * 3.1 + 31.0, moment * 1.0)));
    vec2 quick = vec2(noise(vec3(p * 10.0 + vec2(0.0, moment * 1.6), moment * 3.1)), noise(vec3(p * 10.0 + vec2(57.0, moment * 1.6), moment * 3.4)));
    vec2 tiny = vec2(noise(vec3(p * 27.0, moment * 6.0)), noise(vec3(p * 27.0 + 83.0, moment * 6.5)));
    return (slow - 0.5) * 1.1 + (quick - 0.5) * 0.75 + (tiny - 0.5) * 0.28;
}

vec3 picture(vec2 uv) {
    if (on < 0.5 && hole > 2.0) return seen(uv);
    float wide = abs(dFdy(uv.y)) / max(abs(dFdx(uv.x)), 1e-9);
    vec2 p = (uv - 0.5) * vec2(wide, 1.0), to_uv = vec2(1.0 / wide, 1.0);
    float r = length(p), inside = 1.0 - smoothstep(hole, hole + soft, r);
    if (inside <= 0.0) return vec3(0.0);
    if (on < 0.5) return seen(uv) * inside;
    // Old glass bends the edge, and not the same for every color
    vec2 from = p * (1.0 + 0.16 * r * r) + air(p) * shake;
    vec2 split = p * r * 0.012 * glass + (air(p + 9.0)) * shake * 0.12;
    vec3 color = vec3(seen(0.5 + (from + split) * to_uv).r, seen(0.5 + from * to_uv).g, seen(0.5 + (from - split) * to_uv).b);
    if (blur > 0.0008) {
        int many = blur > 0.04 ? 40 : 16;
        float turn = random(gl_FragCoord.xy) * 6.283;
        for (int i = 0; i < many; i++) {
            float a = turn + float(i) * 2.39996;
            color += seen(0.5 + (from + blur * sqrt((float(i) + 0.5) / float(many)) * vec2(cos(a), sin(a))) * to_uv);
        }
        color /= float(many + 1);
    }
    color += veil * vec3(0.41, 0.57, 1.15);
    return color * (1.0 - 0.55 * smoothstep(0.55, 1.0, r / hole)) * inside;
}
