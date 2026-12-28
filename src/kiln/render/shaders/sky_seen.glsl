// The sky of an atmosphere behind everything else. Include after light.glsl.
#include "air.glsl"
#define AIR_SAMPLER sky_sampler
#include "air_view.glsl"
layout(set = 0, binding = 25) uniform texture2D clouds;

vec3 star_light(vec3 direction) {
    // The light of the day hides them.
    const float space = in_space();
    const float dark = max(smoothstep(-0.05, -0.2, frame.air_sun.y), space);
    if (frame.air_moon.w * dark <= 0.0 || (space <= 0.0 && direction.y < -0.05)) return vec3(0.0);
    // They turn around an axis that leans to the north.
    const vec3 axis = normalize(vec3(0.0, 0.75, -0.66));
    const float c = cos(frame.cloud_move.z), s = sin(frame.cloud_move.z);
    const vec3 turned = direction * c + cross(axis, direction) * s +
                        axis * dot(axis, direction) * (1.0 - c);
    const float kCells = 70.0;
    const vec3 cell = floor(turned * kCells);
    vec3 p = fract(cell * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    const vec3 random = fract((p.xxy + p.yxx) * p.zyx);
    const vec3 star = normalize(cell + 0.25 + 0.5 * random);
    // About as large as a pixel, or they would flicker.
    const float away = length(turned - star) * frame.camera_up_pixel_scale.w;
    const float bright = 0.1 * pow(fract(random.x * 57.31), 30.0) + 0.0004;
    const vec3 color = mix(vec3(1.0, 0.85, 0.7), vec3(0.75, 0.87, 1.0), fract(random.y * 17.7));
    return color * bright * exp(-2.5 * away * away) * frame.air_moon.w * dark;
}

float craters(vec2 place) {
    const vec2 cell = floor(place);
    const vec2 f = smoothstep(0.0, 1.0, fract(place));
    const vec4 corners = fract(sin(vec4(dot(cell, vec2(12.99, 78.23)),
                                        dot(cell + vec2(1, 0), vec2(12.99, 78.23)),
                                        dot(cell + vec2(0, 1), vec2(12.99, 78.23)),
                                        dot(cell + vec2(1, 1), vec2(12.99, 78.23)))) * 43758.5);
    return mix(mix(corners.x, corners.y, f.x), mix(corners.z, corners.w, f.x), f.y);
}

// Puts the clouds between the camera and something in front of it.
vec3 behind_clouds(vec3 light, vec2 pixel) {
    // They come from several frames, so they are not moved by the jitter of this one.
    const vec2 uv = (pixel - frame.jitter.xy) / frame.target_size;
    const vec4 found = textureLod(sampler2D(clouds, sky_sampler), uv, 0.0);
    return light * found.a + found.rgb;
}

// Whether clouds can be between the camera and a place. They are only drawn over the land for a
// camera that is above them.
bool is_below_clouds(vec3 position) {
    const float top = frame.clouds.y + frame.clouds.z;
    if (frame.air_sun.w <= 0.0 || frame.clouds.x <= 0.0 || frame.camera_position.y <= top) {
        return false;
    }
    const vec3 offset = (position - frame.camera_position.xyz) * 0.001;
    const float away = length(offset);
    const float enters =
        to_ball(eye_radius(), offset.y / away, kGroundRadius + height_of(top), true);
    return enters > 0.0 && away > enters;
}

vec3 sky_seen(vec3 direction, vec2 pixel) {
    direction = normalize(direction);
    vec3 light = clear_sky(direction);
    const float radius = eye_radius();
    const vec3 through = light_through_air(radius, direction.y);
    // The sun is half a degree wide. It is not as bright as the real one, which no picture can show.
    const float sun = acos(clamp(dot(direction, frame.air_sun.xyz), -1.0, 1.0));
    const float pixel_angle = 1.0 / frame.camera_up_pixel_scale.w;
    light += through * frame.air_sunlight.rgb * 220.0 *
             (1.0 - smoothstep(0.0047 - pixel_angle, 0.0047 + pixel_angle, sun));
    const float moon = acos(clamp(dot(direction, frame.air_moon.xyz), -1.0, 1.0));
    const float kMoon = 0.0085;
    if (moon < kMoon + pixel_angle) {
        const vec3 side = normalize(cross(frame.air_moon.xyz, vec3(0.0, 1.0, 0.01)));
        const vec2 place = vec2(dot(direction, side), dot(direction, cross(side, frame.air_moon.xyz)));
        const float ground = 0.55 + 0.45 * craters(place / kMoon * 2.3 + 7.0) *
                                        (0.6 + 0.4 * craters(place / kMoon * 6.1));
        light += through * frame.air_moonlight.rgb * 14.0 * ground *
                 (1.0 - smoothstep(kMoon - pixel_angle, kMoon + pixel_angle, moon));
    } else {
        light += through * star_light(direction);
    }
    if (frame.clouds.x <= 0.0) return light;
    return behind_clouds(light, pixel);
}
