// Lamps and keys that glow
uniform float red = 1.0;
uniform float green = 0.93;
uniform float blue = 0.82;
uniform float bright = 1.0;

void surface(inout Surface s, Place at) { s.emissive = vec3(red, green, blue) * bright; }
