// How water changes the light of what is in it. Include after frame.glsl.
#ifndef UNDER_WATER
#define UNDER_WATER

// Of what is lost straight ahead, this share is lost on the way down. The rest only changes its
// direction, and still arrives.
const float kLostOnTheWayDown = 0.5;
// Less than this share cannot be seen. Must match water.cpp.
const float kHidden = 0.004;

// The share of light that is lost per meter. Water keeps the light of its own color longest.
vec3 extinction_of(vec4 color_clarity) {
    const vec3 color = color_clarity.rgb;
    const float most = max(max(color.r, color.g), max(color.b, 1e-3));
    return 3.0 / color_clarity.w * mix(vec3(1.6), vec3(0.6), color / most);
}

// Of the light of the sun and the sky, the share that arrives at a place in the water around the
// camera. Lamps are down there already, so they keep all of their colors.
vec3 light_through_water(vec3 position) {
    const float deep = frame.water_light.w - position.y;
    if (frame.water_color.w <= 0.0 || deep <= 0.0) return vec3(1.0);
    return exp(-kLostOnTheWayDown * deep * extinction_of(frame.water_color));
}

// What is drawn after the water has to do by itself what water_inside.frag does for all others.
struct UnderWater {
    vec3 left;    // the share of light from there that arrives at the camera
    vec3 shines;  // light of the water itself, on what is there
    vec3 before;  // light of the water between the camera and that place
};

UnderWater under_water(vec3 position, vec3 light_of_sky) {
    const float deep = frame.water_light.w - position.y;
    if (frame.water_color.w <= 0.0 || deep <= 0.0) {
        return UnderWater(vec3(1.0), vec3(0.0), vec3(0.0));
    }
    const vec3 lost = extinction_of(frame.water_color);
    const vec3 left = exp(-distance(position, frame.camera_position.xyz) * lost);
    const vec3 glow = frame.water_color.rgb * (frame.water_light.rgb + light_of_sky);
    const float down = max(frame.water_light.w - frame.camera_position.y, 0.0);
    return UnderWater(left, glow * light_through_water(position),
                      glow * exp(-kLostOnTheWayDown * down * lost) * (1.0 - left));
}
#endif
