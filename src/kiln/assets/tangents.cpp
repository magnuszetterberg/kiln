#include "kiln/assets/tangents.h"

#include <mikktspace.h>
#include <ufbx.h>

#include <algorithm>

namespace kiln {
namespace {

Vertex& corner(const SMikkTSpaceContext* context, int face, int index) {
    auto& geometry = *static_cast<Geometry*>(context->m_pUserData);
    return geometry.vertices[static_cast<size_t>(face) * 3 + static_cast<size_t>(index)];
}

}  // namespace

void merge_vertices(Geometry& geometry, std::vector<uint32_t>* numbers) {
    geometry.indices.resize(geometry.vertices.size());
    const bool skinned = !geometry.skin.empty();
    std::vector<ufbx_vertex_stream> streams = {
        {geometry.vertices.data(), geometry.vertices.size(), sizeof(Vertex)}};
    if (skinned) {
        streams.push_back({geometry.skin.data(), geometry.skin.size(), sizeof(VertexSkin)});
    }
    if (numbers != nullptr) {
        streams.push_back({numbers->data(), numbers->size(), sizeof(uint32_t)});
    }
    const size_t count =
        ufbx_generate_indices(streams.data(), streams.size(), geometry.indices.data(),
                              geometry.indices.size(), nullptr, nullptr);
    geometry.vertices.resize(count);
    if (skinned) geometry.skin.resize(count);
    if (numbers != nullptr) numbers->resize(count);
}

void make_tangents(Geometry& geometry, std::vector<uint32_t>* numbers) {
    const bool has_uvs =
        std::any_of(geometry.vertices.begin(), geometry.vertices.end(),
                    [](const Vertex& vertex) { return vertex.u != 0.0f || vertex.v != 0.0f; });
    if (!has_uvs) return;

    // Tangents belong to triangle corners, so every corner gets its own vertex at first.
    Geometry corners;
    std::vector<uint32_t> corner_numbers;
    corners.vertices.reserve(geometry.indices.size());
    for (const uint32_t index : geometry.indices) {
        corners.vertices.push_back(geometry.vertices[index]);
        if (!geometry.skin.empty()) corners.skin.push_back(geometry.skin[index]);
        if (numbers != nullptr) corner_numbers.push_back((*numbers)[index]);
    }
    SMikkTSpaceInterface functions{};
    functions.m_getNumFaces = [](const SMikkTSpaceContext* context) {
        return static_cast<int>(static_cast<Geometry*>(context->m_pUserData)->vertices.size() / 3);
    };
    functions.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) { return 3; };
    functions.m_getPosition = [](const SMikkTSpaceContext* context, float out[], int face, int i) {
        const glm::vec3 position = corner(context, face, i).position;
        std::copy_n(&position.x, 3, out);
    };
    functions.m_getNormal = [](const SMikkTSpaceContext* context, float out[], int face, int i) {
        const glm::vec3 normal = corner(context, face, i).normal;
        std::copy_n(&normal.x, 3, out);
    };
    functions.m_getTexCoord = [](const SMikkTSpaceContext* context, float out[], int face, int i) {
        const Vertex& vertex = corner(context, face, i);
        // Green in a normal map means up in the image, and V counts down.
        out[0] = vertex.u;
        out[1] = 1.0f - vertex.v;
    };
    functions.m_setTSpaceBasic = [](const SMikkTSpaceContext* context, const float tangent[],
                                    float sign, int face, int i) {
        corner(context, face, i).tangent = {tangent[0], tangent[1], tangent[2], sign};
    };
    SMikkTSpaceContext context{&functions, &corners};
    // Only fails when it runs out of memory. The mesh then draws without normal maps.
    if (genTangSpaceDefault(&context) == 0) return;
    merge_vertices(corners, numbers != nullptr ? &corner_numbers : nullptr);
    geometry = std::move(corners);
    if (numbers != nullptr) *numbers = std::move(corner_numbers);
}

}  // namespace kiln
