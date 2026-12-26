#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/render/gpu_device.h"
#include "kiln/render/render_scene.h"
#include "kiln/scene/project.h"

namespace kiln {

struct PassTiming {
    std::string pass;
    float gpu_ms = 0.0f;
    float cpu_ms = 0.0f;  // to record the commands
};

struct RendererOptions {
    // Smooths edges and noise over several frames.
    bool antialiasing = false;
    // Smooth surfaces reflect what is on the screen. Needs antialiasing, because it uses the
    // picture of the frame before.
    bool reflections = false;
    // Shape of the picture, with black bars around it. 0 fills the whole target.
    float picture_aspect = 0.0f;
    // Scenes are drawn at this share of the width and height, and then enlarged.
    float render_scale = 1.0f;
    int shadow_resolution = 2048;
    bool occlusion = true;
    // Whether to use the light probes of scenes.
    bool probes = true;
};

RendererOptions renderer_options(const ProjectSettings& settings);

// Draws scenes into offscreen targets. The device must outlive the renderer.
class Renderer {
public:
    static Result<std::unique_ptr<Renderer>> create(GpuDevice& device, uint32_t width,
                                                    uint32_t height,
                                                    const RendererOptions& options = {});
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void render(const RenderScene& scene);

    // Whether rendering the same scene again would give the same picture. Bounced light and
    // antialiasing need several frames.
    bool settled() const;

    // Draws a picture that does not follow the ones before, until it is settled. Does more work in
    // each frame, so this is faster than waiting for it with render().
    void render_still(const RenderScene& scene);

    // The finished picture of the last rendered frame.
    nvrhi::ITexture* final_image() const;

    // Names that capture() accepts.
    static std::vector<std::string> target_names();
    // Reads back a target of the last rendered frame. Depth is in meters from the camera plane, and
    // 0 where there is no surface. The shadow maps are shadow_0, shadow_1, and so on, in the order
    // of ShadowPlan, with meters from the plane of the light.
    Result<Image> capture(const std::string& target);

    // GPU time of each pass in the last rendered frame. Waits for the GPU.
    std::vector<PassTiming> timings();

private:
    struct Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
