#include "kiln/runtime/capturer.h"

#include <charconv>
#include <utility>

#include "kiln/render/image_io.h"

namespace kiln {

bool parse_size(const std::string& text, uint32_t& width, uint32_t& height) {
    const char* end = text.data() + text.size();
    uint32_t across = 0;
    uint32_t down = 0;
    const auto first = std::from_chars(text.data(), end, across);
    if (first.ec != std::errc() || first.ptr == end || *first.ptr != 'x') return false;
    const auto second = std::from_chars(first.ptr + 1, end, down);
    if (second.ec != std::errc() || second.ptr != end || across == 0 || down == 0) return false;
    width = across;
    height = down;
    return true;
}

bool parse_crop(const std::string& text, std::array<uint32_t, 4>& crop) {
    std::array<uint32_t, 4> numbers{};
    const char* next = text.data();
    const char* end = next + text.size();
    for (size_t i = 0; i < crop.size(); ++i) {
        if (i > 0 && (next == end || *next++ != ',')) return false;
        const auto result = std::from_chars(next, end, numbers[i]);
        if (result.ec != std::errc()) return false;
        next = result.ptr;
    }
    if (next != end || numbers[2] == 0 || numbers[3] == 0) return false;
    crop = numbers;
    return true;
}

Capturer::Capturer(std::filesystem::path root, const ProjectSettings& settings, std::string gpu)
    : settings_(settings), gpu_(std::move(gpu)), assets_(std::move(root)) {}

PictureArea Capturer::default_area() const {
    return picture_area(static_cast<uint32_t>(settings_.width),
                        static_cast<uint32_t>(settings_.height), settings_.picture_aspect);
}

RenderScene Capturer::scene(const World& world, Ui& ui, glm::vec2 screen, Errors& errors) {
    return extract_render_scene(world, assets_, ui, screen, errors);
}

Json Capturer::capture(const World& world, Ui& ui, const Request& request, Errors& errors) {
    const uint32_t width =
        request.width > 0 ? request.width : static_cast<uint32_t>(settings_.width);
    const uint32_t height =
        request.height > 0 ? request.height : static_cast<uint32_t>(settings_.height);
    const RenderScene shown =
        scene(world, ui, picture_area(width, height, settings_.picture_aspect).size, errors);
    if (!errors.empty()) return {};
    const auto fail = [&](const Error& error) {
        errors.push_back(error);
        return Json();
    };
    if (device_ == nullptr) {
        auto device = GpuDevice::create({gpu_, false});
        if (!device.ok()) return fail(device.error());
        device_ = std::move(device.value());
    }
    if (renderer_ == nullptr || width != width_ || height != height_) {
        renderer_.reset();
        auto renderer = Renderer::create(*device_, width, height, renderer_options(settings_));
        if (!renderer.ok()) return fail(renderer.error());
        renderer_ = std::move(renderer.value());
        width_ = width;
        height_ = height;
    }
    renderer_->render_still(shown);
    Result<Image> image = renderer_->capture(request.target);
    if (image.ok() && request.crop[2] > 0) {
        const auto [x, y, crop_width, crop_height] = request.crop;
        image = crop(image.value(), x, y, crop_width, crop_height);
    }
    if (!image.ok()) return fail(image.error());
    if (const auto error = write_image(request.file, image.value())) return fail(*error);

    Json passes = Json::object();
    for (const PassTiming& timing : renderer_->timings()) {
        passes[timing.pass] = {{"gpu_ms", number_to_json(timing.gpu_ms)},
                               {"cpu_ms", number_to_json(timing.cpu_ms)}};
    }
    return {{"file", request.file}, {"gpu", device_->info().name}, {"passes", std::move(passes)}};
}

}  // namespace kiln
