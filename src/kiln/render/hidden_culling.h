#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/copy_store.h"
#include "kiln/render/culling.h"

namespace kiln {

// Leaves out draws of what is hidden behind other things, on the GPU.
class HiddenCulling {
public:
    // Something that may be seen. Must match cull.comp.
    struct Candidate {
        glm::vec4 sphere{0.0f};
        uint32_t instance = 0;
        uint32_t draw = 0;  // index of its indirect draw for the first time
        uint32_t see_through = 0;
        uint32_t unused = 0;
    };
    struct View {
        glm::mat4 to_view{1.0f};
        glm::vec4 projection{0.0f};
        glm::vec4 depth{0.0f};
        glm::vec4 size{0.0f};
    };
    // Something that draws copies: at first the camera, and then shadow maps. Must match
    // cull_copies.comp.
    struct Seer {
        std::array<glm::vec4, 5> planes{};
        float smallest = 0.0f;
        float smallest_by_distance = 0.0f;
        float unused[2] = {};
        glm::vec4 eye{0.0f};
        Seer() = default;
        explicit Seer(const CullView& view)
            : planes(view.planes),
              smallest(view.smallest),
              smallest_by_distance(view.smallest_by_distance),
              eye(view.eye, view.eye_error) {}
    };
    // What the shader does with copies. Those that the camera may see come first.
    struct CopyWork {
        std::vector<CopyStore::Work> works;
        size_t of_camera = 0;
        std::vector<Seer> seers;
        glm::vec3 eye{0.0f};
        const CopyStore* store = nullptr;
    };
    struct Shown {
        uint32_t instances = 0;
        uint32_t triangles = 0;
    };

    HiddenCulling(nvrhi::IDevice* device, nvrhi::ITexture* depth);
    bool ready() const { return shrink_.ready() && cull_.ready() && cull_copies_.ready(); }

    // Starts a frame. The draws have no instances yet. Those for the second time come this many
    // places after those for the first time, and write to their own places in visible.
    // For copies, the shader also decides which are in the view, and how many triangles they get.
    // It does so for shadow maps too.
    void begin(nvrhi::ICommandList* commands, const std::vector<Candidate>& candidates,
               CopyWork copies, uint32_t second_draws, nvrhi::IBuffer* draws,
               nvrhi::IBuffer* visible);
    // Adds instances to the draws for the first time: those that were not hidden in the last frame.
    void find_first(nvrhi::ICommandList* commands);
    // Call when they are drawn. Adds the others that can be seen.
    void find_rest(nvrhi::ICommandList* commands, const View& view);
    // The next frame has nothing to do with the last one.
    void forget() { last_view_.reset(); }
    // What was drawn a few frames ago.
    Shown shown() const { return shown_; }

private:
    void cull(nvrhi::ICommandList* commands, const View& view, bool second_time, bool has_pyramid);

    nvrhi::IDevice* device_;
    nvrhi::ITexture* depth_;
    ComputePass shrink_;
    ComputePass cull_;
    ComputePass cull_copies_;
    nvrhi::TextureHandle pyramid_;
    std::vector<nvrhi::BindingSetHandle> levels_;
    nvrhi::BufferHandle view_buffer_;
    nvrhi::BufferHandle candidates_;
    nvrhi::BufferHandle waiting_;
    nvrhi::BufferHandle works_;
    nvrhi::BufferHandle waiting_copies_;
    nvrhi::BufferHandle seers_;
    CopyWork copies_;
    nvrhi::BufferHandle counts_;
    std::array<nvrhi::BufferHandle, 3> read_counts_;
    nvrhi::BufferHandle draws_;
    nvrhi::BufferHandle visible_;
    uint32_t count_ = 0;
    uint32_t second_draws_ = 0;
    uint64_t frame_ = 0;
    std::optional<View> last_view_;
    Shown shown_;
};

}  // namespace kiln
