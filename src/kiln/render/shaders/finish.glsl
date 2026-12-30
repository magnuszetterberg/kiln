// Surfaces that are more than plain plastic or metal. They have a target of their own in the G-buffer,
// which only exists while something in the scene needs it.

const uint kPlain = 0;  // must match Finish in project.h
const uint kClearCoat = 1;
const uint kSkin = 2;
const uint kCloth = 3;
const uint kBrushed = 4;
const uint kLeaf = 5;

const float kMaxSpread = 0.1;  // meters

struct Finish {
    uint kind;
    float strength;
    float detail;  // clear coat: roughness of what is below. Skin: how far light spreads in meters.
                   // Cloth: roughness of its fuzz. Brushed: direction of the scratches.
                   // Leaf: how much of its reflections is left
    float tint;    // cloth: how much of its color the fuzz has
};

vec4 encode_finish(Finish finish) {
    float detail = finish.detail;
    if (finish.kind == kSkin) detail = sqrt(clamp(detail / kMaxSpread, 0.0, 1.0));
    return vec4(float(finish.kind) / 8.0, finish.strength, detail, finish.tint);
}

Finish decode_finish(vec4 stored) {
    Finish finish = Finish(uint(stored.r * 8.0 + 0.5), stored.g, stored.b, stored.a);
    if (finish.kind == kSkin) finish.detail = finish.detail * finish.detail * kMaxSpread;
    return finish;
}

// A direction along a surface, always the same for the same normal.
vec3 any_tangent(vec3 normal) {
    const vec3 helper = abs(normal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    return normalize(cross(helper, normal));
}

// The direction of scratches as a number from 0 to 1. The normal is rounded as in the G-buffer, so
// that reading gives the same any_tangent.
float encode_scratches(vec3 direction, vec3 normal) {
    const vec3 rounded = normalize(round(normal * 32767.0) / 32767.0);
    const vec3 across = any_tangent(rounded);
    const float angle = atan(dot(direction, cross(rounded, across)), dot(direction, across));
    return fract(angle / kPi + 1.0);
}
vec3 decode_scratches(float stored, vec3 normal) {
    const vec3 across = any_tangent(normal);
    return cos(stored * kPi) * across + sin(stored * kPi) * cross(normal, across);
}

// The share of the light on the back of a leaf that leaves it on the side of the viewer. Most of it
// goes on in about the same direction, so leaves glow when they are in front of the sun.
float leaf_light(vec3 normal, vec3 to_light, vec3 view) {
    const float behind = max(-dot(normal, to_light), 0.0);
    const float ahead = max(-dot(view, to_light), 0.0);
    return (behind + 0.7 * ahead * ahead * ahead) / kPi;
}

// The soft light on the edges of cloth (Estevez and Kulla 2017), with the shadowing of Neubelt and
// Pettineo 2013.
float sheen(float roughness, float n_dot_l, float n_dot_v, float n_dot_h) {
    const float power = 1.0 / roughness;
    const float sine = sqrt(max(1.0 - n_dot_h * n_dot_h, 0.0));
    return (2.0 + power) * pow(sine, power) / (2.0 * kPi) /
           (4.0 * (n_dot_l + n_dot_v - n_dot_l * n_dot_v));
}

// Share of the light from all directions that it reflects: a fit to a numeric integral, off by at
// most 0.013 for a roughness from 0.15 to 1.
float sheen_albedo(float roughness, float n_dot_v) {
    const float power = 1.0 / roughness;
    const float root = sqrt(n_dot_v);
    return clamp(exp(-0.25565 - 0.46325 * n_dot_v - 0.25669 * n_dot_v * n_dot_v +
                     power * (0.07869 - 0.04085 * n_dot_v - 0.27601 * n_dot_v * n_dot_v) -
                     0.22433 * roughness + 0.4652 * n_dot_v * roughness - 0.87838 * root -
                     0.09535 * root * power),
                 0.0, 1.0);
}

// Highlights that are stretched across the scratches (Burley 2012, Kulla and Conty 2017).
float stretched_ggx(float alpha, float stretch, vec3 along, vec3 normal, vec3 to_light, vec3 view,
                    vec3 half_vector, float n_dot_l, float n_dot_v, float n_dot_h) {
    const vec3 across = cross(normal, along);
    const float a = max(alpha * (1.0 - stretch), 0.002);  // along the scratches
    const float b = max(alpha * (1.0 + stretch), 0.002);
    const vec3 h = vec3(b * dot(along, half_vector), a * dot(across, half_vector), a * b * n_dot_h);
    const float share = a * b / dot(h, h);
    const float distribution = a * b * share * share / kPi;
    const vec2 l = vec2(a * dot(along, to_light), b * dot(across, to_light));
    const vec2 v = vec2(a * dot(along, view), b * dot(across, view));
    return distribution * 0.5 /
           (n_dot_l * length(vec3(v, n_dot_v)) + n_dot_v * length(vec3(l, n_dot_l)));
}
