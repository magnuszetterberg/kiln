#include "kiln/runtime/statistics.h"

#include <algorithm>
#include <cstdio>

#include "kiln/platform/memory.h"

namespace kiln {
namespace {

constexpr float kUpdateEvery = 0.5f;  // seconds, so that people can read the numbers
constexpr double kFreeze = 500.0;     // milliseconds
constexpr float kShowFreeze = 2.5f;   // seconds
constexpr const char* kNames[] = {"GPU", "CPU", "VRAM", "RAM"};

std::string format(const char* pattern, double value) {
    char text[64];
    std::snprintf(text, sizeof(text), pattern, value);
    return text;
}

// Green for 60 pictures per second, yellow for 30, and red below.
glm::vec3 color_of(double ms) {
    if (ms <= 1000.0 / 60.0) return {0.19f, 0.79f, 0.19f};
    if (ms <= 1000.0 / 30.0) return {1.0f, 0.58f, 0.08f};
    return {1.0f, 0.1f, 0.1f};
}

// One slow picture does not change it, because that is reported on its own.
double median(std::vector<double>& values) {
    if (values.empty()) return 0.0;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

std::string gigabytes(uint64_t bytes) {
    if (bytes == 0) return "-";
    return format("%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
}

}  // namespace

Statistics::Statistics(const ProjectSettings& settings) : shown_(settings.show_statistics) {
    // Looks the same in every project, whatever size its UI is made for.
    const float scale = static_cast<float>(settings.height) / 1080.0f;
    const auto add_text = [&](const std::string& name, Entity parent, float size) {
        const Entity entity = panel_.create(name).value();
        if (panel_.alive(parent)) panel_.set_parent(entity, parent);
        panel_.add<UiBox>(entity);
        Text& text = panel_.add<Text>(entity);
        text.size = size * scale;
        text.bold = true;
        text.shadow = 1.0f;
        return entity;
    };
    const Entity rows = panel_.create("statistics").value();
    UiBox& box = panel_.add<UiBox>(rows);
    box.x = 40.0f * scale;
    box.y = 34.0f * scale;
    box.stack = UiStack::kColumn;
    box.gap = 4.0f * scale;
    for (size_t i = 0; i < kLines; ++i) {
        const std::string name = kNames[i];
        const Entity row = panel_.create(name + " row").value();
        panel_.set_parent(row, rows);
        panel_.add<UiBox>(row).stack = UiStack::kRow;
        const Entity label = add_text(name, row, 30.0f);
        panel_.get<Text>(label)->value = name;
        panel_.get<UiBox>(label)->width = 100.0f * scale;
        values_[i] = add_text(name + " value", row, 30.0f);
        panel_.get<Text>(values_[i])->value = "-";
        panel_.get<Text>(values_[i])->align = TextAlign::kRight;
        panel_.get<UiBox>(values_[i])->width = 150.0f * scale;
    }
    freeze_ = add_text("freeze", {}, 56.0f);
    UiBox& message = *panel_.get<UiBox>(freeze_);
    message.anchor = UiAnchor::kBottom;
    message.y = -70.0f * scale;
    message.visible = false;
    panel_.get<Text>(freeze_)->color = {1.0f, 0.05f, 0.05f};
}

void Statistics::apply(RenderScene& scene, Ui& ui, Errors& errors) {
    if (!shown_) return;
    std::vector<std::string> no_images;
    const std::vector<UiQuad> quads = ui.draw(panel_, no_images, errors);
    scene.ui.insert(scene.ui.end(), quads.begin(), quads.end());
    scene.glyphs = &ui.atlas();
}

void Statistics::add(const GpuDevice& device, const Renderer& renderer, double cpu_ms,
                     float seconds) {
    if (!shown_) return;
    double gpu = 0.0;
    for (const SideWork& side : renderer.work()) {
        gpu += static_cast<double>(side.gpu_ms);
        cpu_ms += static_cast<double>(side.cpu_ms);
    }
    gpu_ms_.push_back(gpu);
    cpu_ms_.push_back(cpu_ms);
    // The picture after a freeze comes late, which must not use up the time of the message.
    seconds = std::min(seconds, 0.1f);
    elapsed_ += seconds;
    freeze_left_ -= seconds;
    if (cpu_ms > kFreeze) {
        panel_.get<Text>(freeze_)->value =
            format(started_ ? "Frozen for %.1f s" : "Loaded in %.1f s", cpu_ms / 1000.0);
        freeze_left_ = kShowFreeze;
    }
    started_ = true;
    panel_.get<UiBox>(freeze_)->visible = freeze_left_ > 0.0f;
    if (elapsed_ >= kUpdateEvery) write(device);
}

void Statistics::write(const GpuDevice& device) {
    const auto show = [&](Line line, const std::string& value, glm::vec3 color) {
        Text& text = *panel_.get<Text>(values_[line]);
        text.value = value;
        text.color = color;
    };
    const double gpu = median(gpu_ms_);
    const double cpu = median(cpu_ms_);
    show(kGpu, format("%.1f ms", gpu), color_of(gpu));
    show(kCpu, format("%.1f ms", cpu), color_of(cpu));
    show(kGpuMemory, gigabytes(device.used_memory()), glm::vec3(1.0f));
    show(kMemory, gigabytes(used_memory()), glm::vec3(1.0f));
    gpu_ms_.clear();
    cpu_ms_.clear();
    elapsed_ = 0.0f;
}

}  // namespace kiln
