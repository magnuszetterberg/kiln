#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "kiln/core/json.h"
#include "kiln/render/renderer.h"

namespace kiln {

// Saves pictures of a world without a window. Keeps everything it has loaded, so the next picture
// takes much less time than the first.
class Capturer {
public:
    // Gpu is part of the name of a graphics card, or empty for the best one.
    Capturer(std::filesystem::path root, const ProjectSettings& settings, std::string gpu);

    struct Request {
        std::string file;
        std::string target = "final";
        uint32_t width = 0;  // 0 stands for the size in the project settings
        uint32_t height = 0;
        // The part to save, as x, y, width, and height in pixels. No width stands for everything.
        std::array<uint32_t, 4> crop{};
    };
    // Returns the file, the GPU, and how long each pass took.
    Json capture(const World& world, Ui& ui, const Request& request, Errors& errors);

    // What a picture of this size would show.
    RenderScene scene(const World& world, Ui& ui, glm::vec2 screen, Errors& errors);
    PictureArea default_area() const;
    // Problems with files that have changed.
    std::vector<std::string> take_messages() { return assets_.take_messages(); }

private:
    ProjectSettings settings_;
    std::string gpu_;
    AssetCache assets_;
    std::unique_ptr<GpuDevice> device_;
    std::unique_ptr<Renderer> renderer_;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
};

// These return false and change nothing if the text is something else. This reads "640x360".
bool parse_size(const std::string& text, uint32_t& width, uint32_t& height);
// Reads "x,y,width,height" in pixels.
bool parse_crop(const std::string& text, std::array<uint32_t, 4>& crop);

}  // namespace kiln
