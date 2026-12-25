// Fine, even noise from 0 to 1 that does not visibly repeat (interleaved gradient noise, Jimenez
// 2014). Changes with every frame if frames are added up. Include after frame.glsl.
float gradient_noise(vec2 pixel) {
    pixel += 5.588238 * mod(frame.jitter.z, 64.0);
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}
