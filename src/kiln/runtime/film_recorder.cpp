#include "kiln/runtime/film_recorder.h"

#include <algorithm>
#include <cmath>

namespace kiln {

FilmRecorder::FilmRecorder(const std::filesystem::path& root, const ProjectSettings& settings,
                           const std::filesystem::path& file)
    : assets_(root), file_(file, std::ios::binary), statistics_(settings) {}

Result<std::unique_ptr<FilmRecorder>> FilmRecorder::create(const std::filesystem::path& root,
                                                           const ProjectSettings& settings,
                                                           const std::filesystem::path& file,
                                                           uint32_t width, uint32_t height,
                                                           const std::string& gpu) {
    if (width % 2 != 0 || height % 2 != 0) {
        return Error{"a video needs an even width and height", "for example --size 1920x1080"};
    }
    std::unique_ptr<FilmRecorder> film(new FilmRecorder(root, settings, file));
    if (!film->file_) return Error{"cannot write " + file.string(), "check that its folder exists"};
    auto device = GpuDevice::create({gpu, false});
    if (!device.ok()) return device.error();
    film->device_ = std::move(device.value());
    auto renderer = Renderer::create(*film->device_, width, height, renderer_options(settings));
    if (!renderer.ok()) return renderer.error();
    film->renderer_ = std::move(renderer.value());
    film->screen_ = picture_area(width, height, settings.picture_aspect).size;
    film->frame_seconds_ = 1.0f / static_cast<float>(settings.tick_rate);
    film->file_ << "YUV4MPEG2 W" << width << " H" << height << " F" << settings.tick_rate
                << ":1 Ip A1:1 C420jpeg\n";
    return film;
}

void FilmRecorder::add(const World& world, Ui& ui, Errors& errors) {
    RenderScene scene = extract_render_scene(world, assets_, ui, screen_, errors);
    if (!errors.empty()) return;
    scene.frame_seconds = frame_seconds_;
    const std::chrono::duration<double, std::milli> passed =
        std::chrono::steady_clock::now() - last_;
    statistics_.apply(scene, ui, errors);
    renderer_->render(scene);
    meter_.add(ui, *renderer_, frame_seconds_);
    statistics_.add(*device_, *renderer_, passed.count(), frame_seconds_);
    const Result<Image> image = renderer_->capture("final");
    if (!image.ok()) return errors.push_back(image.error());
    file_ << "FRAME\n" << to_yuv420(image.value());
    if (!file_) errors.push_back({"cannot write the video", "check that there is enough space"});
    last_ = std::chrono::steady_clock::now();
}

std::string to_yuv420(const Image& image) {
    const size_t width = image.width;
    const size_t height = image.height;
    std::string planes(width * height * 3 / 2, '\0');
    const auto* pixels = reinterpret_cast<const uint8_t*>(image.pixels.data());
    const auto to_byte = [](float value) {
        return static_cast<char>(
            static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f))));
    };
    char* const luma = planes.data();
    char* const blue = luma + width * height;
    char* const red = blue + width * height / 4;
    for (size_t y = 0; y < height; y += 2) {
        for (size_t x = 0; x < width; x += 2) {
            glm::vec3 sum(0.0f);
            for (size_t i = 0; i < 4; ++i) {
                const size_t place = (y + i / 2) * width + x + i % 2;
                const uint8_t* const p = pixels + place * 4;
                const glm::vec3 color(p[0], p[1], p[2]);
                sum += color;
                luma[place] =
                    to_byte(16.0f + 219.0f / 255.0f *
                                        glm::dot(color, glm::vec3(0.2126f, 0.7152f, 0.0722f)));
            }
            sum /= 4.0f;
            const float light = glm::dot(sum, glm::vec3(0.2126f, 0.7152f, 0.0722f));
            const size_t place = y / 2 * (width / 2) + x / 2;
            blue[place] = to_byte(128.0f + 224.0f / 255.0f * (sum.b - light) / 1.8556f);
            red[place] = to_byte(128.0f + 224.0f / 255.0f * (sum.r - light) / 1.5748f);
        }
    }
    return planes;
}

}  // namespace kiln
