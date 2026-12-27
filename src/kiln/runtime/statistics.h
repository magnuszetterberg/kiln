#pragma once

#include <array>
#include <string>
#include <vector>

#include "kiln/render/render_scene.h"
#include "kiln/render/renderer.h"
#include "kiln/scene/project.h"
#include "kiln/scene/world.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Shows in the corner of the picture what it takes to draw it, and says so when the game froze. For
// projects with show_statistics, in windows and in films.
class Statistics {
public:
    explicit Statistics(const ProjectSettings& settings);

    // Adds itself to a picture that is about to be drawn.
    void apply(RenderScene& scene, Ui& ui, Errors& errors);
    // After each picture. The time of the CPU is what came before drawing, in milliseconds, and
    // seconds is how long the picture is shown.
    void add(const GpuDevice& device, const Renderer& renderer, double cpu_ms, float seconds);

private:
    enum Line { kGpu, kCpu, kGpuMemory, kMemory, kLines };

    void write(const GpuDevice& device);

    bool shown_;
    World panel_;
    std::array<Entity, kLines> values_{};
    Entity freeze_{};
    std::vector<double> gpu_ms_;
    std::vector<double> cpu_ms_;
    float elapsed_ = 0.0f;
    float freeze_left_ = 0.0f;  // seconds until the message about it disappears
    bool started_ = false;
};

}  // namespace kiln
