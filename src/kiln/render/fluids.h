#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/render_scene.h"

namespace kiln {

// Water that flows around things, calculated by the GPU. Particles carry it, and a grid keeps it
// from being squeezed. It moves on by the time that passed since the last picture, so it depends on
// which pictures were drawn, unlike everything that scripts and physics see.
class Fluids {
public:
    static constexpr int kStepsPerSecond = 60;
    // Must match fluid.glsl.
    struct Particle {
        glm::vec3 place;  // in cells
        uint32_t state;
        uint32_t moves[6];  // pairs of small numbers. The first three are the speed
    };
    struct Body {
        glm::mat4 to_local;  // from the grid, in meters
        glm::mat4 past;      // from local to where that was before
        glm::vec4 size;      // half of a box, and how much rounder and larger it is
        glm::vec4 shape;     // whether it is a cylinder, whether it moves, and its radius
    };
    // What is known of a body from the picture before.
    struct Known {
        uint32_t number;  // of its Body
        glm::mat4 place;  // in the grid
        glm::vec4 size;
        bool cylinder;
        glm::uvec3 low, high;  // the tiles that it can reach
    };
    struct Volume {
        uint64_t id = 0;
        Fluid settings;
        glm::vec3 corner{0.0f};  // of the grid in the world
        float cell = 0.05f;
        glm::uvec3 tiles{0};
        std::array<nvrhi::BufferHandle, 2> particles;  // take turns
        uint32_t turn = 0;                             // which of them is now
        nvrhi::BufferHandle counts;                    // the first number is how many there are
        nvrhi::BufferHandle particle_groups;
        nvrhi::BufferHandle tile_groups;
        nvrhi::BufferHandle draws;  // three corners for each particle
        nvrhi::BufferHandle marks;
        std::vector<nvrhi::BufferHandle> grid;
        nvrhi::BufferHandle changed;  // tiles where that has to be found again
        nvrhi::BufferHandle bodies;
        nvrhi::BufferHandle sources;
        std::array<nvrhi::BindingSetHandle, 2> bindings;
        std::array<nvrhi::BindingSetHandle, 3> count_bindings;
        std::unordered_map<uint64_t, Known> known;
        std::vector<Body> all_bodies;
        glm::vec3 solids_corner{0.0f};  // where the grid was when the solids were found
        std::vector<float> owed;  // of each source, the part of a particle that is still to come
        bool is_new = true;
    };

    explicit Fluids(nvrhi::IDevice* device);

    // Moves the water on to the time of the scene. Without a frame before this one, it only gets
    // ready.
    void step(nvrhi::ICommandList* commands, const RenderScene& scene);
    const std::vector<Volume>& volumes() const { return volumes_; }
    // Seconds since the last step, for which drops have to be drawn ahead of where they are.
    float ahead() const { return static_cast<float>(time_ - done_); }
    bool ready() const;

private:
    enum Pass {
        kPour,
        kMark,
        kList,
        kSolids,
        kGather,
        kPull,
        kBalance,
        kPress,
        kPush,
        kMove,
        kPasses
    };
    void make(Volume& volume);
    // Returns how many tiles have changed.
    uint32_t upload(nvrhi::ICommandList* commands, Volume& volume, const RenderScene& scene);

    nvrhi::IDevice* device_;
    std::array<ComputePass, kPasses> passes_;
    ComputePass count_;
    std::vector<Volume> volumes_;
    double time_ = 0.0;
    double done_ = 0.0;      // up to where the water has moved
    double uploaded_ = 0.0;  // when the bodies were where they were last
    uint32_t step_number_ = 0;
};

}  // namespace kiln
