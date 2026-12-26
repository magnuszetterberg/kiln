#include "kiln/runtime/work_meter.h"

#include <cmath>
#include <cstdio>

namespace kiln {

void WorkMeter::add(Ui& ui, const Renderer& renderer, float seconds) {
    const std::array<SideWork, 2> work = renderer.work();
    for (size_t side = 0; side < work.size(); ++side) {
        gpu_ms_[side] += static_cast<double>(work[side].gpu_ms);
        triangles_[side] += work[side].triangles;
    }
    ++pictures_;
    seconds_ += seconds;
    if (seconds_ < 0.5f) return;
    const auto show = [&](const std::string& side, size_t index) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f", gpu_ms_[index] / pictures_);
        ui.set_number(side + "_ms", text);
        ui.set_number(side + "_triangles",
                      with_commas(triangles_[index] / static_cast<uint64_t>(pictures_)));
    };
    show("left", 0);
    show("right", 1);
    ui.set_number("fps", std::to_string(std::lround(static_cast<float>(pictures_) / seconds_)));
    *this = {};
}

std::string with_commas(uint64_t number) {
    std::string text = std::to_string(number);
    for (size_t place = text.size(); place > 3;) {
        place -= 3;
        text.insert(place, ",");
    }
    return text;
}

}  // namespace kiln
