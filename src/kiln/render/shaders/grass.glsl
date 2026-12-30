// The blades of the grass component. A tuft is a mesh of flat strips that all look the same. Here
// each blade gets its own place on the ground, shape, and color. See assets/grass.h.
//
// The mesh has the place of the root in X and Z, and how far up a point is in Y. U is the side,
// from -1 to 1, and V the number of the blade.
uniform float height;  // in meters, for a tuft with a size of 1
uniform float width;   // half of it, at the root
uniform float bend;    // 0 stands straight, and 1 points to the side
uniform float clumping;
uniform float clump_size;
uniform float wind;    // 1 is a storm
uniform float wind_x;
uniform float wind_z;
uniform float dry;
uniform float low_r;
uniform float low_g;
uniform float low_b;
uniform float tip_r;
uniform float tip_g;
uniform float tip_b;
uniform float blades;  // in each tuft

// The same for all points of a blade.
vec4 blade_numbers(vec3 middle, float number) {
    const vec3 seed = vec3(floor(middle.xz * 97.0), number);
    return vec4(random(seed), random(seed + 71.0), random(seed + 139.0), random(seed + 211.0));
}

#ifdef GRASS_VERTEX
// Nearest of the points that are spread over the ground, one in each square. Blades around the same
// one are alike.
vec3 clump_at(vec2 place) {
    const vec2 cell = floor(place);
    float nearest = 1e9;
    vec2 found = cell;
    for (int i = 0; i < 9; ++i) {
        const vec2 other = cell + vec2(i % 3 - 1, i / 3 - 1);
        const vec2 point = other + vec2(random(other), random(other + 31.7));
        const vec2 offset = point - place;
        const float away = dot(offset, offset);
        if (away < nearest) {
            nearest = away;
            found = other;
        }
    }
    return vec3(random(found + 5.3), random(found + 11.9), random(found + 23.1));
}

float ground_height(uint start, vec2 place) {
    const float last = float(heights[start] - 1);
    const vec2 size = uintBitsToFloat(uvec2(heights[start + 1], heights[start + 3]));
    const vec2 on_grid = clamp(place / size + 0.5, 0.0, 1.0) * last;
    const uvec2 corner = uvec2(min(floor(on_grid), last - 1.0));
    const vec2 part = on_grid - vec2(corner);
    const float low = ground_position(start, corner).y;
    const float high = ground_position(start, corner + 1).y;
    // Along the triangles of the landscape.
    if (part.x > part.y) {
        const float beside = ground_position(start, corner + uvec2(1, 0)).y;
        return low + part.x * (beside - low) + part.y * (high - beside);
    }
    const float beside = ground_position(start, corner + uvec2(0, 1)).y;
    return low + part.y * (beside - low) + part.x * (high - beside);
}

struct Blade {
    vec3 root;
    vec3 aside;  // where it bends to, along the ground
    float tall;
    float half_width;
    float leans;
    float phase;
};
// Each vertex asks twice, for now and for the last frame.
bool knows_blade = false;
Blade blade;

void find_blade(Place at) {
    knows_blade = true;
    const vec4 numbers = blade_numbers(at.middle, at.uv.y);
    const uvec2 entry = visible[gl_InstanceIndex];
    const PackedCopy copy = packed_copies[entry.x & ~kSlides];
    const CopyField field = copy_fields[(entry.y & 0xFFFF) - 1];
    // In the distance there are fewer and larger tufts. Those have wider blades, but not higher
    // ones, or hills would grow.
    const float enlarged = unpackHalf2x16(entry.y).y;
    const float size = packed_copy_size(copy) * field.scale;
    vec3 root = (packed_copy_matrix(copy, packed_copy_size(copy) * enlarged) *
                 vec4(at.local.x, 0.0, at.local.z, 1.0)).xyz;
    if (field.ground > 0) root.y = ground_height(field.ground - 1, root.xz);
    blade.root = (field.world * vec4(root, 1.0)).xyz;
    const vec3 clump = clump_at(blade.root.xz / clump_size);
    const float own = 0.65 + 0.7 * numbers.x;
    blade.tall = height * size * min(enlarged, 1.0) * own * mix(1.0, 0.6 + 0.8 * clump.x, clumping);
    const float turn = 6.2831853 * mix(numbers.y, clump.y + 0.35 * (numbers.y - 0.5), clumping);
    blade.aside = vec3(cos(turn), 0.0, sin(turn));
    blade.leans = bend * (0.4 + 1.2 * mix(numbers.z, clump.z, 0.5 * clumping));
    blade.phase = 6.2831853 * numbers.w;

    // Where a blade would be thinner than a pixel, fewer are left, and they are wider, so that they
    // cover as much. Those that go get thinner first. Must match
    // make_grass_tuft.
    const float allowed = distance(blade.root, frame.camera_position.xyz) * frame.levels.x;
    const float wide = width * size * enlarged;
    const float share = clamp(1.4 * wide / max(allowed, 1e-6), 1.0 / blades, 1.0);
    const float rank = at.uv.y / blades;
    const float left = clamp((1.25 * share - rank) / (0.25 * share), 0.0, 1.0);
    blade.half_width = wide * (0.75 + 0.5 * numbers.w) * left * max(1.0 / (1.125 * share), 1.0);
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    if (!knows_blade) find_blade(at);
    const float t = at.local.y / height;
    const vec3 up = vec3(0.0, 1.0, 0.0);
    const vec3 downwind = vec3(wind_x, 0.0, wind_z);
    // Gusts are waves that go over the field, and every blade also trembles by itself.
    const vec2 place = blade.root.xz * 0.16 - downwind.xz * at.time * (0.35 + 0.35 * wind);
    const float gust = smoothstep(0.25, 0.85, noise(place) * 0.75 + 0.25 * noise(place * 3.1 + 7.0));
    const float tremble = sin(at.time * 4.3 + blade.phase) * 0.6 +
                          sin(at.time * 7.1 + blade.phase * 2.3) * 0.4;
    const vec3 push = downwind * wind * (0.12 + 0.75 * gust) +
                      (0.03 + 0.07 * gust) * wind * tremble * blade.aside;
    // A blade keeps its length, however far it bends.
    vec3 tip = up * (1.0 - 0.6 * min(blade.leans, 1.0)) + blade.aside * blade.leans * 1.4 + push * 1.3;
    tip = normalize(tip);
    const vec3 middle = 0.55 * normalize(up + 0.35 * (blade.aside * blade.leans + push));
    const vec3 along = 2.0 * t * (1.0 - t) * middle + t * t * tip;
    const vec3 direction = normalize(2.0 * (1.0 - 2.0 * t) * middle + 2.0 * t * tip);

    vec3 side = normalize(cross(blade.aside, up));
    vec3 face = normalize(cross(side, direction));
    // Seen from the edge, a flat strip would vanish, so it turns a bit toward the camera.
    const vec3 view = normalize(frame.camera_position.xyz - blade.root);
    const float edge = 1.0 - abs(dot(face, view));
    vec3 across = cross(direction, view);
    if (dot(across, across) > 1e-4) {
        across = normalize(across) * (dot(across, side) < 0.0 ? -1.0 : 1.0);
        side = normalize(mix(side, across, 0.75 * edge * edge));
    }
    const float narrow = blade.half_width * (1.0 - pow(t, 2.5));
    position = blade.root + along * blade.tall + side * at.uv.x * narrow;
    // As if the strip were round.
    normal = normalize(face + 0.55 * at.uv.x * side);
}
#else
void surface(inout Surface surface, Place at) {
    const float t = clamp(at.local.y / height, 0.0, 1.0);
    const vec4 numbers = blade_numbers(at.middle, round(at.uv.y));
    // Of its surroundings: some places are greener than others.
    const float patch_ = noise(at.middle.xz / (clump_size * 3.0));
    vec3 color = mix(vec3(low_r, low_g, low_b), vec3(tip_r, tip_g, tip_b), t * (0.4 + 0.6 * t));
    const float is_dry = smoothstep(0.0, 0.05, dry * (0.5 + patch_) - fract(numbers.z * 13.7));
    color = mix(color, surface.base_color.rgb * (0.45 + 0.55 * t), is_dry);
    surface.base_color.rgb = color * (0.8 + 0.25 * numbers.y + 0.2 * patch_);
    surface.metallic = 0.0;
    surface.emissive = vec3(0.0);
    // Light also gets through a blade, and comes from the blades around it. With the normal of the
    // strip alone, every other blade would be black. In the distance, all of them are one surface.
    vec3 face = normalize(in_normal);
    if (dot(face, at.view) < 0.0) face = -face;
    const float away = distance(at.position, frame.camera_position.xyz);
    const float soft = mix(0.5, 0.85, smoothstep(5.0, 40.0, away));
    surface.normal = normalize(mix(face, vec3(0.0, 1.0, 0.0), soft));
    surface.surface_normal = surface.normal;
}
#endif
