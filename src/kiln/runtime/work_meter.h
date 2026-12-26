#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "kiln/render/renderer.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Tells the UI how much work the pictures are, for texts with numbers such as {right_ms}. Numbers
// change twice a second, so that people can read them.
class WorkMeter {
public:
    // After each picture, which the given time in seconds has passed for.
    void add(Ui& ui, const Renderer& renderer, float seconds);

private:
    std::array<double, 2> gpu_ms_{};
    std::array<uint64_t, 2> triangles_{};
    int pictures_ = 0;
    float seconds_ = 0.0f;
};

// With a comma after each three digits.
std::string with_commas(uint64_t number);

}  // namespace kiln
