#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "kiln/render/renderer.h"
#include "kiln/runtime/statistics.h"
#include "kiln/runtime/work_meter.h"

namespace kiln {

// Saves every tick of a game as a picture of an uncompressed video (.y4m), drawn exactly as in a
// window. Video programs such as ffmpeg can read it, also through a named pipe.
class FilmRecorder {
public:
    static Result<std::unique_ptr<FilmRecorder>> create(const std::filesystem::path& root,
                                                        const ProjectSettings& settings,
                                                        const std::filesystem::path& file,
                                                        uint32_t width, uint32_t height,
                                                        const std::string& gpu);

    void add(const World& world, Ui& ui, Errors& errors);

private:
    FilmRecorder(const std::filesystem::path& root, const ProjectSettings& settings,
                 const std::filesystem::path& file);

    AssetCache assets_;
    std::ofstream file_;
    std::unique_ptr<GpuDevice> device_;
    std::unique_ptr<Renderer> renderer_;
    WorkMeter meter_;
    Statistics statistics_;
    // When the last picture was finished. What happens from then on belongs to the next one.
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
    float frame_seconds_ = 0.0f;
    glm::vec2 screen_{0.0f};
};

// The three planes of a picture as YUV with half the resolution for color, after BT.709 with
// limited range. The size must be even.
std::string to_yuv420(const Image& image);

}  // namespace kiln
