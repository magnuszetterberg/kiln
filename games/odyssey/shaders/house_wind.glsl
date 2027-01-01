// Bends weeds and curtains in a light wind. What is at local height 0 stays where it is.
uniform float strength = 0.05;  // meters that a point 1 m from the fixed end moves
uniform float speed = 1.0;

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    float far = abs(at.local.y);
    float t = at.time * speed;
    float gust = 0.45 + 0.55 * noise(vec2(at.position.x * 0.13 - t * 0.35, at.position.z * 0.13));
    float sway = sin(t * 1.7 + at.position.x * 1.9 + at.position.z * 1.3) + 0.4 * sin(t * 4.1 + at.position.x * 5.0);
    float bend = strength * far * far * gust;
    position.x += bend * (0.7 + 0.5 * sway);
    position.z += bend * (0.4 + 0.35 * sway);
}
