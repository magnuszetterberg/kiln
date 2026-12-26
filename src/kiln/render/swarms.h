#pragma once

#include <vector>

#include "kiln/render/gpu_device.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/shaders.h"

namespace kiln {

// Must match swarm.glsl.
struct GpuSwarm {
    glm::mat4 place;
    glm::vec4 box;
    glm::vec4 start;
    glm::vec4 pull;
    glm::vec4 drift;
    glm::vec4 falling;
    glm::vec4 color;
    glm::vec4 end_color;
    glm::vec4 waves;
    glm::vec4 clock;
    glm::uvec4 what;
};

// What the GPU needs to place the particles of a swarm at a time. Passed is the time since the last
// picture.
GpuSwarm gpu_swarm(const RenderScene::SwarmPlace& swarm, double time, double passed);

// Draws particles that the GPU places by itself. Only a few numbers for each swarm are uploaded.
class Swarms {
public:
    struct Targets {
        nvrhi::IFramebuffer* gbuffer;  // without finishes
        nvrhi::ITexture* picture;
        nvrhi::ITexture* depth;
    };
    Swarms(nvrhi::IDevice* device, const Targets& targets);

    // Without a frame before this one, nothing moved.
    void update(nvrhi::ICommandList* commands, const RenderScene& scene, bool has_past);
    void bind(nvrhi::IBuffer* frame) {
        frame_ = frame;
        bindings_ = nullptr;
    }
    void draw_solid(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* gbuffer, bool rich);
    void draw_glow(nvrhi::ICommandList* commands);
    bool ready() const { return solid_ && glow_; }

private:
    struct Draw {
        uint32_t index;
        uint32_t vertices;
        SwarmLook look;
    };
    void draw(nvrhi::ICommandList* commands, nvrhi::IGraphicsPipeline* pipeline,
              nvrhi::IFramebuffer* target, SwarmLook look);

    nvrhi::IDevice* device_;
    nvrhi::BindingLayoutHandle layout_;
    nvrhi::GraphicsPipelineHandle solid_;
    nvrhi::GraphicsPipelineHandle solid_rich_;  // made when it is first needed
    nvrhi::GraphicsPipelineHandle glow_;
    nvrhi::FramebufferHandle picture_;
    nvrhi::GraphicsPipelineDesc solid_desc_;
    nvrhi::BufferHandle buffer_;
    nvrhi::IBuffer* frame_ = nullptr;
    nvrhi::BindingSetHandle bindings_;
    std::vector<Draw> draws_;
    double last_time_ = 0.0;
};

}  // namespace kiln
