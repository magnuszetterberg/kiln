#pragma once

#include <nvrhi/nvrhi.h>
#include <array>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <map>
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
        // Finds the parts of a level, for a mesh that does not change its shape.
        std::function<std::span<const MeshPart>(size_t level)> parts = nullptr;
        float reach = 0.0f;  // how far the material moves vertices
        // Around the only instance. Fits flat things such as land better than a sphere.
        const Bounds* box = nullptr;
    };
    struct Limits {
        float smallest;  // things that look smaller are left out: radius by distance
        float error;     // of simpler meshes, by distance
        float nearest;   // error that is fine at any distance, in meters
    };
    // Shown can leave out instances, but not copies. All of these must outlive this object.
    SurroundingDraws(const std::vector<Surface>& surfaces, const InstanceList& instances,
                     const std::vector<bool>& shown, Limits limits);

    // Finds everything that can be seen from somewhere in a box.
    struct Seen {
        size_t surface;
        CopyStore::Entry entry;
        Sphere sphere;
        float scale;
    };
    std::vector<Seen> seen_from(const Bounds& box) const;
    // Adds six pictures, numbered from first_picture, of what can be seen from around this place.
    // Returns how many vertices they draw.
    uint64_t add(glm::vec3 place, const std::vector<Seen>& around, uint32_t first_picture);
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
    // What is drawn in parts: a surface, a level, and an instance.
    struct InParts {
        std::span<const MeshPart> parts;
        std::vector<Bounds> boxes;                  // around each part, in the world
        std::vector<std::vector<glm::uvec3>> seen;  // for each part
    };
    std::map<std::array<size_t, 3>, InParts> in_parts_;
};

}  // namespace kiln
