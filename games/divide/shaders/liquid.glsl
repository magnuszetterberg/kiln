// Liquid metal: the surface runs in waves, and its normal follows.

uniform float strength = 0.03;  // in meters

float push(vec3 place, float time) {
    return sin(place.x * 9.0 + time * 3.1) * sin(place.y * 11.0 - time * 4.3) * sin(place.z * 8.0 + time * 2.3) +
           0.5 * sin(place.y * 23.0 - time * 7.0 + place.x * 13.0);
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    const float here = push(at.position, at.time);
    const float kStep = 0.004;
    const vec3 slope = vec3(push(at.position + vec3(kStep, 0, 0), at.time), push(at.position + vec3(0, kStep, 0), at.time),
                            push(at.position + vec3(0, 0, kStep), at.time)) - here;
    position += normal * here * strength;
    const vec3 bend = slope / kStep * strength;
    normal = normalize(normal - (bend - normal * dot(bend, normal)));
}
