#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/scene/components.h"

namespace kiln {

// Splits stereo sound at a frequency: the parts below and above it get weaker by 12 decibels per
// octave. The frequency can change at any time.
class Filter {
public:
    void set_frequency(float hertz);
    void clear() { band_ = low_ = glm::vec2(0.0f); }

    struct Parts {
        glm::vec2 below;
        glm::vec2 above;
    };
    Parts process(glm::vec2 value) {
        const glm::vec2 above = (value - (kDamping + slope_) * band_ - low_) * scale_;
        const glm::vec2 band = band_ + slope_ * above;
        const glm::vec2 below = low_ + slope_ * band;
        band_ = band + slope_ * above;
        low_ = below + slope_ * band;
        return {below, above};
    }
    // Numbers that get smaller and smaller would become very slow to calculate with.
    void drop_traces();

private:
    static constexpr float kDamping = 1.41421356f;  // no bump at the frequency

    float slope_ = 0.0f;
    float scale_ = 1.0f;
    glm::vec2 band_{0.0f};
    glm::vec2 low_{0.0f};
};

// The distortion and the filters of an audio_effect, for one sound. Follows changes smoothly.
class Tone {
public:
    // At once is for a sound that is not heard yet.
    void set(const AudioEffect& effect, bool at_once);
    // Without any effect, this returns exactly what it gets.
    glm::vec2 process(glm::vec2 value) {
        if (off_) return value;
        if (until_step_-- == 0) step();
        return apply(value);
    }

private:
    struct Pass {
        Filter filter;
        float pitch = 0.0f;  // the frequency in octaves, because that is how changes are heard
        float target = 0.0f;
        float share = 0.0f;  // of the filtered sound, so that it can come and go without a click
        bool wanted = false;
    };

    void step();
    glm::vec2 apply(glm::vec2 value);
    static void set(Pass& pass, float hertz, float neutral, bool at_once);
    static bool follow(Pass& pass);

    Pass low_pass_;
    Pass high_pass_;
    float distortion_ = 0.0f;
    float wanted_distortion_ = 0.0f;
    float drive_ = 0.0f;
    float level_ = 1.0f;
    int until_step_ = 0;
    bool off_ = true;
};

// The sound that a room gives back: many reflections that get denser and quieter.
class Reverb {
public:
    Reverb();

    // Seconds is how long it takes to lose 60 decibels.
    void set(float seconds, float damping, bool at_once);
    // Adds what the room gives back for these stereo frames.
    void process(const float* in, float* out, size_t frames);
    // Whether nothing can be heard any more.
    bool quiet() const { return quiet_; }

private:
    static constexpr size_t kLines = 16;
    static constexpr size_t kSpreaders = 4;

    // Delays what goes through it, and puts out what is left of earlier rounds too.
    struct Spreader {
        std::vector<glm::vec2> buffer;
        size_t at = 0;
    };

    std::array<std::vector<float>, kLines> lines_;
    std::array<size_t, kLines> at_{};
    std::array<float, kLines> held_{};  // of the low-pass in every line
    std::array<float, kLines> keep_{};  // what is left after a round
    std::array<float, kLines> dull_{};  // how much of the high notes a round takes
    std::array<float, kLines> wanted_keep_{};
    std::array<float, kLines> wanted_dull_{};
    std::array<Spreader, kSpreaders> spreaders_;
    float level_ = 0.0f;
    float wanted_level_ = 0.0f;
    int until_step_ = 0;
    size_t quiet_frames_ = 0;
    bool quiet_ = true;
};

}  // namespace kiln
