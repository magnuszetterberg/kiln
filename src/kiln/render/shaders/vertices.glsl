#ifndef VERTICES_GLSL
#define VERTICES_GLSL
// How the vertices of meshes are stored. Must match PackedVertex in mesh_store.h.
struct PackedVertex {
    vec3 position;
    uint normal;  // see unpack_direction, with 16 bits for each number
    vec2 uv;
    // From the lowest bit: 11 and 11 for the direction, 1 for the side, 1 for whether there is any,
    // and 8 for the error of the slide.
    uint tangent;
    int slide;  // how much further on the vertex is that this one slides to
};
struct Vertex {
    vec4 position_u;
    vec4 normal_v;
    vec4 tangent;
};

// Directions are folded onto a square, as in Meyer et al. 2010, On Floating-Point Normal Vectors.
vec3 unpack_direction(vec2 flat_place) {
    vec3 direction = vec3(flat_place, 1.0 - abs(flat_place.x) - abs(flat_place.y));
    const float below = max(-direction.z, 0.0);
    direction.x += direction.x >= 0.0 ? -below : below;
    direction.y += direction.y >= 0.0 ? -below : below;
    return normalize(direction);
}
vec2 pack_direction(vec3 direction) {
    const vec3 n = direction / max(abs(direction.x) + abs(direction.y) + abs(direction.z), 1e-20);
    if (n.z >= 0.0) return n.xy;
    return (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
}

Vertex unpack_vertex(PackedVertex packed) {
    Vertex vertex;
    vertex.position_u = vec4(packed.position, packed.uv.x);
    vertex.normal_v = vec4(unpack_direction(unpackSnorm2x16(packed.normal)), packed.uv.y);
    vertex.tangent = vec4(0.0);
    if ((packed.tangent >> 23 & 1u) != 0) {
        const vec2 place =
            vec2(packed.tangent & 0x7FFu, packed.tangent >> 11 & 0x7FFu) / 1023.0 - 1.0;
        vertex.tangent =
            vec4(unpack_direction(place), (packed.tangent >> 22 & 1u) != 0 ? 1.0 : -1.0);
    }
    return vertex;
}
// Keeps the slide of the old one.
PackedVertex pack_vertex(Vertex vertex, PackedVertex old) {
    old.position = vertex.position_u.xyz;
    old.normal = packSnorm2x16(pack_direction(vertex.normal_v.xyz));
    if (vertex.tangent.w != 0.0) {
        const uvec2 place = uvec2(round((pack_direction(vertex.tangent.xyz) + 1.0) * 1023.0));
        old.tangent = (old.tangent & 0xFFC00000u) | place.x | place.y << 11;
    }
    return old;
}

// See geometry.h.
const float kSlideStart = 0.8;
float slide_error(uint code) {
    return exp2((float(code) - 128.0) / 8.0);
}
float slide_error(PackedVertex packed) {
    return slide_error(packed.tangent >> 24);
}
bool slides(PackedVertex packed) {
    return packed.tangent >> 24 != 0;
}
#endif
