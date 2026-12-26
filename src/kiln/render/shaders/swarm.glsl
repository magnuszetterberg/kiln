// Where the particles of swarms are. Nothing is stored: the place of each one only depends on its
// number and the time. Include after frame.glsl. Must match swarms.cpp.
struct Swarm {
    mat4 place;     // turned, but not scaled
    vec4 box;       // w: seconds that one lives
    vec4 start;     // speed, cosine of the spread, drag, and stretch
    vec4 pull;      // speeds up along this. w: height of the ground
    vec4 drift;     // how far the wind went, for those that fill a box. w: bounce
    vec4 falling;   // speed of those that fill a box. w: turns around the middle, in radians per second
    vec4 color;     // w: size
    vec4 end_color; // w: size
    vec4 waves;     // phases of the turbulence. w: one divided by its size
    vec4 clock;     // share of a life since the last whole one, seconds since the last picture,
                    // seconds since the start, and meters of turbulence
    uvec4 what;     // whole lives until now, flags, and a number of its own
};
layout(set = 0, binding = 0, std430) readonly buffer Swarms { Swarm swarms[]; };
layout(push_constant) uniform Job { uint swarm; } job;

const uint kFills = 1;
const uint kAroundCamera = 2;
const uint kOnce = 4;
const uint kLands = 8;
const uint kRound = 16;
const uint kStreaks = 32;

// pcg3d by Jarzynski and Olano 2020.
uvec3 mixed(uvec3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}
vec3 random3(uint index, uint life, uint number) {
    return vec3(mixed(uvec3(index, life, number)) >> 8u) / 16777216.0;
}

// A smooth flow that neither gathers nor thins out what drifts in it.
vec3 turbulence(vec3 place, vec3 phase) {
    const vec3 a = sin(place.zxy + phase) + cos(place.yzx + phase.yzx);
    const vec3 finer = place * 2.17 + 1.3;
    const vec3 b = sin(finer.zxy + phase.zxy) + cos(finer.yzx + phase);
    return 0.4 * a + 0.2 * b;
}

struct Particle {
    vec3 random;
    uint life;      // which one of this number
    float age;      // in seconds. Negative if there is none now
    float share;    // of its life that is over
};

Particle particle(Swarm swarm, uint index) {
    Particle p;
    const vec3 random = random3(index, 0u, swarm.what.z);
    if ((swarm.what.y & kFills) != 0u) return Particle(random, 0u, 0.0, 0.0);
    float lifetime = swarm.box.w * (0.6 + 0.4 * random.y);
    if ((swarm.what.y & kOnce) != 0u) {
        p.life = 0u;
        p.age = swarm.clock.z - 0.02 * swarm.box.w * random.x;
    } else {
        const float share = swarm.clock.x + random.x;
        p.life = swarm.what.x + (share >= 1.0 ? 1u : 0u);
        p.age = fract(share) * swarm.box.w;
    }
    p.random = random3(index, p.life, swarm.what.z + 1u);
    p.share = p.age / lifetime;
    if (p.share >= 1.0) p.age = -1.0;
    return p;
}

// Moves for some time with drag and a constant pull. Both have an exact answer.
void move(inout vec3 position, inout vec3 speed, vec3 pull, float drag, float time) {
    if (drag < 1e-3) {
        position += (speed + 0.5 * pull * time) * time;
        speed += pull * time;
        return;
    }
    const vec3 final_speed = pull / drag;
    const float left = exp(-drag * time);
    position += final_speed * time + (speed - final_speed) * (1.0 - left) / drag;
    speed = final_speed + (speed - final_speed) * left;
}

// Earlier is how many seconds before now.
vec3 place_of(Swarm swarm, Particle p, float earlier) {
    const vec3 middle = swarm.place[3].xyz;
    vec3 position;
    float calm = 1.0;
    float turning = swarm.falling.w * (swarm.clock.z - earlier);
    if ((swarm.what.y & kFills) != 0u) {
        const vec3 around =
            (swarm.what.y & kAroundCamera) != 0u ? frame.camera_position.xyz : middle;
        // Those that leave on one side come back on the other.
        const vec3 within = fract(p.random + (swarm.drift.xyz - around) / swarm.box.xyz);
        position = around + (within - 0.5) * swarm.box.xyz - swarm.falling.xyz * earlier;
        if ((swarm.what.y & kRound) != 0u) {
            const vec3 way = (within - 0.5) * 2.0;
            const float far = max(abs(way.x), max(abs(way.y), abs(way.z)));
            position = around + way * far / max(length(way), 1e-5) * 0.5 * swarm.box.xyz;
        }
    } else {
        const float age = max(p.age - earlier, 0.0);
        const vec3 more = random3(floatBitsToUint(p.random.x), p.life, floatBitsToUint(p.random.y));
        vec3 from = (p.random - 0.5) * swarm.box.xyz;
        if ((swarm.what.y & kRound) != 0u) {
            const float height = p.random.x * 2.0 - 1.0;
            const float turn = p.random.y * 2.0 * kPi;
            from = vec3(vec2(cos(turn), sin(turn)) * sqrt(1.0 - height * height), height).xzy *
                   pow(p.random.z, 1.0 / 3.0) * 0.5 * swarm.box.xyz;
        }
        const float up = mix(1.0, swarm.start.y, more.x);
        const float turn = more.y * 2.0 * kPi;
        const vec3 direction = vec3(vec2(cos(turn), sin(turn)) * sqrt(max(1.0 - up * up, 0.0)), -up);
        position = middle + mat3(swarm.place) * from;
        vec3 speed = mat3(swarm.place) * direction * swarm.start.x * (0.55 + 0.45 * more.z);
        float left = age;
        if ((swarm.what.y & kLands) != 0u) {
            const float ground = swarm.pull.w;
            for (int bounce = 0; bounce < 4 && left > 0.0; ++bounce) {
                vec3 next = position, next_speed = speed;
                move(next, next_speed, swarm.pull.xyz, swarm.start.z, left);
                if (next.y >= ground || position.y < ground - 0.01) break;
                // When it hits the ground, between the highest point and now.
                float before = 0.0, after = left;
                for (int i = 0; i < 12; ++i) {
                    const float middle_time = 0.5 * (before + after);
                    next = position;
                    next_speed = speed;
                    move(next, next_speed, swarm.pull.xyz, swarm.start.z, middle_time);
                    const bool above = next.y > ground || next_speed.y > 0.0;
                    before = above ? middle_time : before;
                    after = above ? after : middle_time;
                }
                position = vec3(next.x, ground, next.z);
                left -= after;
                calm = 0.0;
                const float back = -next_speed.y * swarm.drift.w * (0.6 + 0.4 * more.z);
                speed = vec3(next_speed.x, back, next_speed.z) * vec3(0.6, 1.0, 0.6);
                // What hardly bounces lies still.
                if (back < 0.4) {
                    left = 0.0;
                    break;
                }
            }
        }
        move(position, speed, swarm.pull.xyz, swarm.start.z, left);
        calm *= 1.0 - exp(-1.5 * age);
        turning = swarm.falling.w * age;
    }
    if (turning != 0.0) {
        // Farther out it takes longer, as with the arms of a galaxy.
        const vec2 out_there = position.xz - middle.xz;
        const float angle = turning / (0.5 + length(out_there));
        const float c = cos(angle), s = sin(angle);
        position.xz = middle.xz + vec2(c * out_there.x + s * out_there.y,
                                       c * out_there.y - s * out_there.x);
    }
    const float strength = swarm.clock.w * calm;
    if (strength > 0.0) {
        position += strength * turbulence(position * swarm.waves.w,
                                          swarm.waves.xyz - vec3(0.9, 1.1, 0.7) * earlier);
    }
    return position;
}
