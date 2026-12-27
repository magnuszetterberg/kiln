// Wraps a map of the whole planet around a ball. Up is the place with this latitude and longitude, in
// degrees, and north is toward -Z.

uniform float latitude = 0.0;
uniform float longitude = 0.0;
uniform float brightness = 1.0;
uniform float radius = 1.0;  // in meters
uniform float water = 0.0;  // 1 if what is blue shines

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    // At this size, even small dents of the mesh are hundreds of meters deep.
    normal = normalize(position - at.middle);
    position += normal * radius * (1.0 - length(at.local));
}

void surface(inout Surface surface, Place at) {
    const vec3 way = normalize(at.local);
    const float tilt = radians(latitude);
    const float pole = -way.z * cos(tilt) + way.y * sin(tilt);
    const float outward = way.y * cos(tilt) + way.z * sin(tilt);
    const float around = radians(longitude) + atan(way.x, outward);
    const vec2 uv = vec2(0.5 + around / 6.2831853, acos(clamp(pole, -1.0, 1.0)) / 3.1415927);
    surface.base_color = vec4(image(uv).rgb * brightness, 1.0);
    // As make.py does for the land around the start.
    const vec3 stored = 255.0 * pow(surface.base_color.rgb, vec3(1.0 / 2.2));
    const float wet = smoothstep(4.0, 14.0, stored.b - max(stored.r, stored.g)) *
                      (1.0 - smoothstep(110.0, 150.0, stored.g));
    surface.roughness = 0.95 - 0.7 * wet * water;
    surface.normal = normalize(at.normal);
}
