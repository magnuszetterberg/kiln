#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/fluids.h"
#include "kiln/render/render_scene.h"

namespace kiln {

// Rings on lakes where flowing water falls into them. Each drop that goes through the surface
// pushes it down, and the waves of that spread in a map that lies on the water. It follows the
// camera if the water is larger.
class Ripples {
public:
    static constexpr uint32_t kMaxWaters = 4;
    static constexpr uint32_t kSize = 256;  // must match ripples.glsl
    static constexpr float kLeastWidth = 6.0f;
    static constexpr float kMostWidth = 16.0f;
    struct Cell {
        float height;  // in meters
        float speed;   // up, in meters per second
    };

    explicit Ripples(nvrhi::IDevice* device);

    // Decides where the maps are. Call it before those that draw the water ask for them.
    void place(const RenderScene& scene);
    // The lowest corner of the map along X and Z, relative to the middle of the water, and 1
    // divided by its width. That is 0 without ripples.
    glm::vec4 map(size_t water) const;
    // Moves the ripples on to the time of the scene. Call it after the step of the fluids.
    void step(nvrhi::ICommandList* commands, const RenderScene& scene, const Fluids& fluids);

    nvrhi::ITexture* slopes() const { return slopes_; }
    nvrhi::IBuffer* cells() const { return cells_; }
    uint32_t turn() const { return turn_; }  // which half of the cells is now
    bool ready() const { return push_.ready() && move_.ready(); }

private:
    struct Map {
        glm::vec2 low{0.0f};
        glm::vec2 past_low{0.0f};
        float width = 0.0f;
        bool on = false;
        bool is_new = true;
    };

    nvrhi::IDevice* device_;
    ComputePass push_;
    ComputePass move_;
    nvrhi::BufferHandle cells_;
    nvrhi::BufferHandle pushes_;
    nvrhi::TextureHandle slopes_;
    nvrhi::BindingSetHandle move_bindings_;
    std::array<Map, kMaxWaters> maps_;
    bool cleared_ = false;
    uint32_t turn_ = 0;
    double done_ = 0.0;  // up to where the ripples have moved
};

}  // namespace kiln
