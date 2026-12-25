// Surface reflection model. Sources are listed in docs/rendering-research.md.

struct Surface {
    vec3 normal;
    vec3 diffuse_color;
    vec3 f0;
    float roughness;
};

// Fraction of light the specular layer reflects toward the viewer from all directions
// (Karis 2014): x scales f0, y is added.
vec2 specular_albedo_terms(float roughness, float n_dot_v) {
    const vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    const float a = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    return vec2(-1.04, 1.04) * a + r.zw;
}

// Restores the energy that single-scattering GGX loses on rough surfaces (Turquin 2019).
vec3 multiscatter_scale(vec3 f0, vec2 terms) {
    const float single = clamp(terms.x + terms.y, 0.01, 1.0);
    return 1.0 + f0 * (1.0 - single) / single;
}

vec3 specular_albedo(Surface surface, float n_dot_v) {
    const vec2 terms = specular_albedo_terms(surface.roughness, n_dot_v);
    return clamp((surface.f0 * terms.x + terms.y) * multiscatter_scale(surface.f0, terms), 0.0, 1.0);
}

vec3 ggx_specular(Surface surface, float n_dot_l, float n_dot_v, float n_dot_h, float l_dot_h) {
    const float alpha = max(surface.roughness * surface.roughness, 0.002);
    const float a2 = alpha * alpha;
    const float d = (n_dot_h * a2 - n_dot_h) * n_dot_h + 1.0;
    const float distribution = a2 / (kPi * d * d);
    const float visibility = 0.5 / (n_dot_l * sqrt((n_dot_v - a2 * n_dot_v) * n_dot_v + a2) +
                                    n_dot_v * sqrt((n_dot_l - a2 * n_dot_l) * n_dot_l + a2));
    const vec3 fresnel = surface.f0 + (1.0 - surface.f0) * pow(1.0 - l_dot_h, 5.0);
    return distribution * visibility * fresnel;
}

// EON, an energy-preserving rough diffuse model (Portsmouth, Kutz, and Hill 2025).
const float kFon1 = 0.5 - 2.0 / (3.0 * kPi);
const float kFon2 = 2.0 / 3.0 - 28.0 / (15.0 * kPi);

float fon_albedo(float mu, float roughness) {
    const float c = 1.0 - mu;
    const float g = c * (0.0571085289 + c * (0.491881867 + c * (-0.332181442 + c * 0.0714429953)));
    return (1.0 + roughness * g) / (1.0 + kFon1 * roughness);
}

float fon_average_albedo(float roughness) {
    return (1.0 + kFon2 * roughness) / (1.0 + kFon1 * roughness);
}

vec3 eon_multiscatter_color(vec3 color, float average) {
    return color * color * average / (1.0 - color * (1.0 - average));
}

vec3 eon_diffuse(vec3 color, float roughness, float n_dot_l, float n_dot_v, float l_dot_v) {
    const float s = l_dot_v - n_dot_l * n_dot_v;
    const float s_over_t = s > 0.0 ? s / max(n_dot_l, n_dot_v) : s;
    const vec3 single = color / kPi * (1.0 + roughness * s_over_t) / (1.0 + kFon1 * roughness);
    const float average = fon_average_albedo(roughness);
    const vec3 multiple = eon_multiscatter_color(color, average) / kPi *
                          max(1e-7, 1.0 - fon_albedo(n_dot_v, roughness)) *
                          max(1e-7, 1.0 - fon_albedo(n_dot_l, roughness)) / max(1e-7, 1.0 - average);
    return single + multiple;
}

// Fraction of light the diffuse layer reflects when lit equally from all directions.
vec3 eon_albedo(vec3 color, float roughness, float n_dot_v) {
    const float single = fon_albedo(n_dot_v, roughness);
    return color * single +
           eon_multiscatter_color(color, fon_average_albedo(roughness)) * (1.0 - single);
}
