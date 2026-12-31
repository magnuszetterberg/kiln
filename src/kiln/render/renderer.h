#pragma once

#include <array>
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

// What one side of the picture took a few frames ago.
struct SideWork {
    float gpu_ms = 0.0f;
    uint32_t triangles = 0;
    float cpu_ms = 0.0f;  // of the last frame, without waiting for the GPU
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
    // What is hidden behind other things is left out if the camera could see this many triangles.
    // Below, looking for it takes longer than drawing it.
    uint32_t hidden_culling_from = 300'000;
    // How many pixels a mesh may be off when it is drawn with fewer triangles. 0 always draws all.
    float level_error = 0.7f;
    // The most that copies of meshes, such as the trees of a forest, take of the GPU's memory, in
    // bytes. If all of them need more, only those that matter to the camera are there.
    uint64_t copies_limit = uint64_t{128} << 20;
    // The most that meshes take, in bytes. 0 is almost half of what the GPU has. If all of them
    // need more, only the simpler versions of those that are far away are there, and if that is not
    // enough, also of others.
    uint64_t meshes_limit = 0;
    // The most that images of materials take, in bytes. 0 is what the GPU has left. If all of them
    // need more, the largest ones are shown with less detail.
    uint64_t images_limit = 0;
};

RendererOptions renderer_options(const ProjectSettings& settings);

class Fluids;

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

    // Of the left side and the right one. Only the right one has work if the scene is not compared
    // with another one. Does not wait for the GPU.
    std::array<SideWork, 2> work() const;

    // How many triangles the camera was given, without those that are known to be hidden. If they
    // are left out, this is the number of a few frames ago.
    uint32_t shown_triangles() const;
    // How many shadow maps the last frame had to draw. The others were kept.
    uint32_t drawn_shadow_maps() const;
    // Null as long as no scene had any.
    const Fluids* fluids() const;
    // The finished picture of the last rendered frame.
    nvrhi::ITexture* final_image() const;

    // Names that capture() accepts.
    static std::vector<std::string> target_names();
    // Reads back a target of the last rendered frame. Depth is in meters from the camera plane, and
    // 0 where there is no surface. The shadow maps are shadow_0, shadow_1, and so on, in the order
    // of ShadowPlan, with meters from the plane of the light.
    Result<Image> capture(const std::string& target);

    // GPU time of each pass in the last rendered frame, of both sides together. Waits for the GPU.
    std::vector<PassTiming> timings();

private:
    struct Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);
    // Draws the left side of a scene that is compared, and returns which part of the width the
    // rest has to draw.
    glm::vec2 render_left(const RenderScene& scene);
    // Only what is seen has to be right: from and to, as shares of the width.
    void render_part(const RenderScene& scene, glm::vec2 seen);
    void draw(const RenderScene& scene);

    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
