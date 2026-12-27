#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/culling.h"
#include "kiln/render/probes.h"
#include "kiln/render/render_scene.h"

namespace kiln {

// A cube map of what is around one entity, drawn again in every frame, so that the entity can
// reflect things that are not on the screen.
class LiveMirror {
public:
    LiveMirror(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images);

    // Null if the scene has none. Returns true if the textures were replaced.
    bool update(const std::optional<RenderScene::MirrorPlace>& place);
    using Draw = nvrhi::DrawIndexedIndirectArguments;
    // Whether something is large enough to show in a mirror here. As in ProbeField::sees.
    static bool sees(const RenderScene::MirrorPlace& place, const Sphere& sphere, float largest);
    // Adds the draws of this frame to those of the renderer, and to the instances that they use.
    // Shown has whether mirrors see each instance.
    void plan(const std::vector<SurroundingDraws::Surface>& surfaces, const InstanceList& instances,
              const std::vector<bool>& shown, std::vector<Draw>& draws,
              std::vector<uint32_t>& visible);
    void bind(const ProbeField& probes, const ProbeField::Resources& resources);
    void render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                nvrhi::IBuffer* draws);
    // Alpha is the distance.
    nvrhi::ITexture* result() const { return cube_; }
    bool ready() const { return pipeline_ && finish_.ready(); }

private:
    nvrhi::IDevice* device_;
    nvrhi::BindingLayoutHandle layout_;
    nvrhi::GraphicsPipelineHandle pipeline_;
    ComputePass finish_;
    std::optional<RenderScene::MirrorPlace> place_;
    uint32_t size_ = 0;
    nvrhi::TextureHandle views_;
    nvrhi::TextureHandle depth_;
    nvrhi::FramebufferHandle framebuffer_;
    nvrhi::TextureHandle cube_;
    nvrhi::BindingSetHandle bindings_;
    std::vector<nvrhi::BindingSetHandle> finish_bindings_;  // one for each level
    nvrhi::BufferHandle indices_;
    uint32_t first_draw_ = 0;
    uint32_t draw_count_ = 0;
};

}  // namespace kiln
