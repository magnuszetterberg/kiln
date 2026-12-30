#include "kiln/runtime/mouse_path.h"

#include <cmath>

namespace kiln {

double smoothed_share(double seconds, double smoothing) {
    return smoothing > 0.0 ? 1.0 - std::exp(-seconds / smoothing) : 1.0;
}

void MousePath::add(double time, glm::dvec2 place, bool for_game) {
    if (!last_) last_ = {time, place};
    if (!for_game) left_out_ = place - last_->place;
    before_ = *last_;
    last_ = {time, place - left_out_};
}

glm::vec2 MousePath::at(double time, double tick) {
    if (!last_) return glm::vec2(0.0f);
    const double between = last_->time - before_.time;
    const double share =
        between > 0.0 ? glm::clamp((time - before_.time) / between, 0.0, 1.0) : 1.0;
    const glm::dvec2 place = glm::mix(before_.place, last_->place, share);
    if (!smooth_) smooth_ = place;
    *smooth_ += (place - *smooth_) * smoothed_share(tick, smoothing_);
    return glm::vec2(*smooth_);
}

}  // namespace kiln
