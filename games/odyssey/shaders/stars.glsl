// Stars on the inside of a ball around everything, sharp at every zoom, and the faint band of the Milky Way
uniform float bright = 1.0;
uniform float turned = 0.0;  // 1 on the way from the Earth, where up is the other way around, so that the same stars stay in front of the ship

void surface(inout Surface s, Place at) {
    vec3 way = -normalize(at.view);
    if (turned > 0.5) way.yz = -way.yz;
    float pixel = length(fwidth(way)) * 0.7;
    vec3 light = vec3(0.0);
    for (int i = 0; i < 3; i++) {
        float many = i == 0 ? 17.0 : i == 1 ? 41.0 : 83.0;
        vec3 cell = floor(way * many), r = random3(cell + float(i) * 57.0);
        if (random(cell.yz * 1.7 + cell.x * 13.0 + float(i)) > (i == 0 ? 0.16 : i == 1 ? 0.13 : 0.10)) continue;
        // Where the star is in its cell, moved onto the ball
        vec3 star = normalize((cell + 0.25 + 0.5 * r) / many);
        float far = length(way - star) / (pixel * (i == 0 ? 0.95 : 0.75));
        float strong = (i == 0 ? 1.5 : i == 1 ? 0.55 : 0.20) * (0.25 + 1.5 * pow(random(cell.xy + cell.z * 7.0), 4.0));
        light += strong * exp(-far * far) * mix(vec3(1.0, 0.80, 0.62), vec3(0.72, 0.84, 1.0), r.y);
    }
    float band = exp(-pow(dot(way, normalize(vec3(0.35, 0.62, 0.70))) / 0.17, 2.0));
    light += vec3(0.0085, 0.0080, 0.0088) * band * smoothstep(0.30, 0.75, clouds(way * 5.0, 5));
    s.base_color = vec4(vec3(0.0), clamp(max(light.r, max(light.g, light.b)) * bright * 4.0, 0.0, 1.0));
    s.roughness = 1.0;
    s.metallic = 1.0;  // black metal reflects nothing, not even the sun
    s.emissive = light * bright / max(s.base_color.a, 0.001);
}
