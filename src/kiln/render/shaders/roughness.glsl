#ifndef ROUGHNESS_GLSL
#define ROUGHNESS_GLSL
// The roughness in the G-buffer shares its 15 bits with the error from which on simpler levels of
// the mesh show, so that lamps know whether their shadow maps can have one: 11 bits for the
// roughness, and 4 above them for the error, in steps of a factor of 2. Must match renderer.cpp.

// The number for an error in meters, rounded down. 0 is for meshes without levels.
uint pack_first_error(float error) {
    return uint(clamp(floor(log2(max(error, 1e-10))) + 15.0, 1.0, 15.0));
}
float unpack_first_error(uint number) {
    return number == 0 ? 1e10 : exp2(float(number) - 15.0);
}

float pack_roughness(float roughness, uint first_error) {
    return (float(first_error << 11) + round(clamp(roughness, 0.0, 1.0) * 2047.0)) / 32767.0;
}
// How many steps of the error it is, and the roughness after the point. A little more than that, so
// that rounding cannot end in the step before.
const float kStoredSteps = 32767.0 / 2048.0 * 1.00001;
float unpack_roughness(float stored) {
    return floor(fract(stored * kStoredSteps) * 2048.0) / 2047.0;
}
float stored_first_error(float stored) {
    const float steps = stored * kStoredSteps;
    return steps < 1.0 ? 1e10 : exp2(floor(steps) - 15.0);
}
#endif
