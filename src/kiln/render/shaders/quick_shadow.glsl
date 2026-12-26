// Include after light.glsl.

// One look at the shadow map, which is enough for smoke, fog, and small reflections.
float quick_visibility(Light light, vec3 position) {
    if (light.shadow.z <= 0.0) return 1.0;
    const uint first = uint(light.shadow.y);
    const uint count = uint(light.shadow.z);
    uint view = first;
    if (uint(light.direction_type.w) == kDirectional) {
        for (; view < first + count; ++view) {
            const vec2 center = abs(shadow_position(view, position).xy * 2.0 - 1.0);
            if (max(center.x, center.y) < 0.98) break;
        }
        if (view == first + count) return 1.0;
    } else if (count > 1) {
        view += cube_face(position - light.position_range.xyz);
    }
    const vec3 point = shadow_position(view, position);
    return 1.0 - textureGrad(sampler2DArrayShadow(shadow_maps, shadow_sampler),
                             vec4(point.xy, float(view), point.z), vec2(0.0), vec2(0.0));
}
