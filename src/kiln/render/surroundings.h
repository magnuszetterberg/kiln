#pragma once

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include <vector>

#include "kiln/render/culling.h"

namespace kiln {

// The draws for small pictures in all six directions around points, for light probes and mirrors.
// Each picture only gets what it can see, as simple as it may be.
class SurroundingDraws {
public:
    using Draw = nvrhi::DrawIndexedIndirectArguments;
    struct Surface {
        Draw draw;  // of the whole mesh, for all instances
        std::span<const MeshLevel> levels;
    };
    struct Limits {
        float smallest;  // things that look smaller are left out: radius by distance
        float error;     // of simpler meshes, by distance
        float nearest;   // error that is fine at any distance, in meters
    };
    // For every instance, a sphere around it and how much its mesh is enlarged. All of these must
    // outlive this object.
    SurroundingDraws(const std::vector<Surface>& surfaces, const std::vector<Sphere>& spheres,
                     const std::vector<float>& scales, Limits limits);

    // Adds six pictures, numbered from first_picture. Returns how many vertices they draw. Shown
    // may leave out instances.
    uint64_t add(glm::vec3 place, uint32_t first_picture, const std::vector<bool>* shown = nullptr);
    // Adds the draws, and pairs of an instance and a picture to the list of visible instances.
    void write(std::vector<Draw>& draws, std::vector<uint32_t>& visible) const;

private:
    const std::vector<Surface>& surfaces_;
    const std::vector<Sphere>& spheres_;
    const std::vector<float>& scales_;
    Limits limits_;
    // For each surface, and each of its levels.
    std::vector<std::vector<std::vector<glm::uvec2>>> pairs_;
};

}  // namespace kiln
