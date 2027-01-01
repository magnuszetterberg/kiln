// The figure in the house. In the mesh, the whole part of V is 0 for cloth, 1 for skin, and 2 for hair.
void surface(inout Surface f, Place at) {
    float part = floor(at.uv.y);
    vec3 p = at.local;
    if (part < 0.5) {  // a dress that was white, and wet earth on its hem
        float dirt = clouds(p * vec3(7.0, 3.0, 7.0), 4);
        vec3 c = mix(vec3(0.34, 0.32, 0.27), vec3(0.16, 0.14, 0.10), smoothstep(0.35, 0.75, dirt));
        c = mix(c, vec3(0.030, 0.024, 0.017), smoothstep(0.55, 0.0, p.y + 0.35 * (dirt - 0.5)));
        f.base_color.rgb = c * (0.85 + 0.3 * noise(p * 240.0));
        f.roughness = 0.95;
    } else if (part < 1.5) {
        f.base_color.rgb = mix(vec3(0.30, 0.29, 0.27), vec3(0.11, 0.10, 0.12), clouds(p * 26.0, 3));
        f.roughness = 0.55;
    } else {
        f.base_color.rgb = vec3(0.006, 0.005, 0.005);
        f.roughness = 0.38;
    }
}
