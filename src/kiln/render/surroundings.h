#pragma once

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include <vector>

#include "kiln/render/copy_store.h"
#include "kiln/render/culling.h"
#include "kiln/render/instance_list.h"

namespace kiln {

// The draws for small pictures in all six directions around points, for light probes and mirrors.
// Each picture only gets what it can see, as simple as it may be.
class SurroundingDraws {
public:
    using Draw = nvrhi::DrawIndexedIndirectArguments;
    // Copies of a mesh near the points. Groups have at most 64 of them.
    struct Copies {
        struct Group {
            uint32_t first = 0;
            uint32_t count = 0;
            Sphere sphere;
            float largest = 0.0f;  // radius of a single one
        };
        std::vector<CopyStore::Shown> all;
        std::vector<Group> groups;
    };
    struct Surface {
        Draw draw;  // of the whole mesh, for all instances
        std::span<const MeshLevel> levels;
        const Copies* copies = nullptr;  // instead of instances
    };
    struct Limits {
        float smallest;  // things that look smaller are left out: radius by distance
        float error;     // of simpler meshes, by distance
        float nearest;   // error that is fine at any distance, in meters
    };
    // Shown can leave out instances, but not copies. All of these must outlive this object.
    SurroundingDraws(const std::vector<Surface>& surfaces, const InstanceList& instances,
                     const std::vector<bool>& shown, Limits limits);

    // Adds six pictures, numbered from first_picture. Returns how many vertices they draw.
    uint64_t add(glm::vec3 place, uint32_t first_picture);
    // Adds the draws, and three numbers for everything that a picture sees to the list of what is
    // visible: what it is, as in CopyStore::Entry, and the picture.
    void write(std::vector<Draw>& draws, std::vector<uint32_t>& visible) const;

private:
    const std::vector<Surface>& surfaces_;
    const InstanceList& instances_;
    const std::vector<bool>& shown_;
    Limits limits_;
    // For each surface, and each of its levels.
    std::vector<std::vector<std::vector<glm::uvec3>>> seen_;
};

}  // namespace kiln
