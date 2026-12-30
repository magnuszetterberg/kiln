#include "kiln/audio/effects.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "kiln/assets/clip.h"

namespace kiln {
namespace {

constexpr float kRate = static_cast<float>(kSampleRate);
// Settings move this often, counted in frames, and by this share of what is left. That takes them
// most of the way in 50 milliseconds.
constexpr int kStepFrames = 32;
constexpr float kStepShare = 0.03f;
// How much of a filter comes or goes in a step.
constexpr float kShareStep = 1.0f / 15.0f;
// Limits of hearing. A filter there does next to nothing, so it can be left out.
constexpr float kLowest = 20.0f;
constexpr float kHighest = 20000.0f;
// Distortion is as loud as before for a sound with this peak, which is what most have.
constexpr float kUsualPeak = 0.5f;
constexpr float kMostDrive = 20.0f;

// Frames that each line of the reverb takes for a round. No two of them have a common divisor, so
// that their reflections do not fall together, and each is longer than the one before by the same
// ratio. Together they are 0.52 seconds long, which is dense enough for a decay of several seconds.
constexpr std::array<size_t, 16> kLineFrames = {701,  773,  853,  937,  1031, 1129, 1237, 1361,
                                                1499, 1657, 1811, 1987, 2203, 2399, 2647, 2903};
constexpr std::array<size_t, 4> kSpreaderFrames = {127, 211, 347, 571};
constexpr float kSpread = 0.6f;
// High notes are measured here.
constexpr float kHighNote = 5000.0f;
// 100 decibels below the loudest sound.
constexpr float kInaudible = 1e-5f;

float approach(float value, float target) {
    const float next = value + (target - value) * kStepShare;
    return std::abs(target - next) < 1e-4f * std::max(1.0f, std::abs(target)) ? target : next;
}

}  // namespace

void Filter::set_frequency(float hertz) {
    slope_ = std::tan(glm::pi<float>() * std::min(hertz, kHighest) / kRate);
    scale_ = 1.0f / (1.0f + slope_ * (slope_ + kDamping));
}

void Filter::drop_traces() {
    for (glm::vec2* state : {&band_, &low_}) {
        if (std::abs(state->x) + std::abs(state->y) < 1e-12f) *state = glm::vec2(0.0f);
    }
}

void Tone::set(Pass& pass, float hertz, float neutral, bool at_once) {
    pass.wanted = hertz != neutral;
    pass.target = std::log2(std::clamp(hertz, kLowest, kHighest));
    // One that is off begins where it changes the least.
    if (pass.share == 0.0f) pass.pitch = std::log2(std::max(neutral, kLowest));
    if (!at_once) return;
    pass.pitch = pass.target;
    pass.share = pass.wanted ? 1.0f : 0.0f;
}

void Tone::set(const AudioEffect& effect, bool at_once) {
    set(low_pass_, effect.low_pass, kHighest, at_once);
    set(high_pass_, effect.high_pass, 0.0f, at_once);
    wanted_distortion_ = effect.distortion;
    if (at_once) distortion_ = wanted_distortion_;
    const bool needed = low_pass_.wanted || high_pass_.wanted || wanted_distortion_ > 0.0f;
    if (off_ && needed) {
        off_ = false;
        until_step_ = 0;
    }
}

// Returns whether the filter does anything.
bool Tone::follow(Pass& pass) {
    if (!pass.wanted && pass.share == 0.0f) return false;
    pass.pitch = approach(pass.pitch, pass.target);
    pass.filter.set_frequency(std::exp2(pass.pitch));
    pass.filter.drop_traces();
    // It only goes when it has reached the limit of hearing.
    const bool stays = pass.wanted || pass.pitch != pass.target;
    pass.share = std::clamp(pass.share + (stays ? kShareStep : -kShareStep), 0.0f, 1.0f);
    if (pass.share == 0.0f) pass.filter.clear();
    return pass.share > 0.0f;
}

void Tone::step() {
    until_step_ = kStepFrames - 1;
    distortion_ = approach(distortion_, wanted_distortion_);
    drive_ = kMostDrive * distortion_;
    level_ = drive_ > 0.0f ? kUsualPeak / std::tanh(drive_ * kUsualPeak) : 1.0f;
    const bool low = follow(low_pass_);
    const bool high = follow(high_pass_);
    off_ = !low && !high && distortion_ == 0.0f;
}

glm::vec2 Tone::apply(glm::vec2 value) {
    // First, so that the filters also take from the notes that this adds, as a small speaker does.
    if (drive_ > 0.0f) {
        value = level_ * glm::vec2(std::tanh(drive_ * value.x), std::tanh(drive_ * value.y));
    }
    if (high_pass_.share > 0.0f) {
        value += (high_pass_.filter.process(value).above - value) * high_pass_.share;
    }
    if (low_pass_.share > 0.0f) {
        value += (low_pass_.filter.process(value).below - value) * low_pass_.share;
    }
    return value;
}

// A feedback delay network: every line hands its sound on to all others after each round, which
// makes the reflections denser, and loses the share that makes the whole room decay in time.
Reverb::Reverb() {
    static_assert(kLineFrames.size() == kLines && kSpreaderFrames.size() == kSpreaders);
    for (size_t i = 0; i < kLines; ++i) lines_[i].assign(kLineFrames[i], 0.0f);
    for (size_t i = 0; i < kSpreaders; ++i) {
        spreaders_[i].buffer.assign(kSpreaderFrames[i], glm::vec2(0.0f));
    }
}

void Reverb::set(float seconds, float damping, bool at_once) {
    // What is left of a note after some frames, if it has to lose 60 decibels in this time.
    const auto left = [](size_t frames, float time) {
        return std::pow(10.0f, -3.0f * static_cast<float>(frames) / (time * kRate));
    };
    const float low_time = std::max(seconds, 0.01f);
    const float high_time = low_time * std::max(1.0f - damping, 0.05f);
    const float turn = std::cos(glm::two_pi<float>() * kHighNote / kRate);
    float lost = 0.0f;
    for (size_t i = 0; i < kLines; ++i) {
        const float low = left(kLineFrames[i], low_time);
        const float high = left(kLineFrames[i], high_time);
        // The filter y += (x - y) * (1 - dull) lets low notes through, and this share of the power
        // of the high note, if dull solves dull^2 - 2 * middle * dull + 1 = 0.
        const float power = (high * high) / std::max(low * low, 1e-30f);
        float dull = 0.0f;
        if (power < 0.9999f) {
            const float middle = (1.0f - power * turn) / (1.0f - power);
            dull = middle - std::sqrt(middle * middle - 1.0f);
        }
        wanted_keep_[i] = low;
        wanted_dull_[i] = dull;
        lost += (1.0f - low * low) / static_cast<float>(kLines);
    }
    // A long decay adds up more reflections, and a short one loses much in the first round. This
    // makes all of them as loud as the sound itself, unless next to nothing is left.
    wanted_level_ = std::sqrt(0.5f * lost / std::max(1.0f - lost, 0.1f));
    if (!at_once) return;
    keep_ = wanted_keep_;
    dull_ = wanted_dull_;
    level_ = wanted_level_;
}

void Reverb::process(const float* in, float* out, size_t frames) {
    // Each side goes into half of the lines, and comes out of all of them.
    const float share = 1.0f / std::sqrt(static_cast<float>(kLines) * 0.5f);
    for (size_t frame = 0; frame < frames; ++frame) {
        glm::vec2 value(in[frame * 2], in[frame * 2 + 1]);
        if (quiet_) {
            if (value == glm::vec2(0.0f)) continue;
            quiet_ = false;
            quiet_frames_ = 0;
        }
        const bool silent = std::max(std::abs(value.x), std::abs(value.y)) < kInaudible;
        if (until_step_-- == 0) {
            until_step_ = kStepFrames - 1;
            level_ = approach(level_, wanted_level_);
            for (size_t i = 0; i < kLines; ++i) {
                keep_[i] = approach(keep_[i], wanted_keep_[i]);
                dull_[i] = approach(dull_[i], wanted_dull_[i]);
            }
        }
        for (Spreader& spreader : spreaders_) {
            glm::vec2& stored = spreader.buffer[spreader.at];
            const glm::vec2 inside = value - kSpread * stored;
            value = stored + kSpread * inside;
            stored = inside;
            if (++spreader.at == spreader.buffer.size()) spreader.at = 0;
        }
        std::array<float, kLines> heard;
        float all = 0.0f;
        for (size_t i = 0; i < kLines; ++i) {
            held_[i] += (lines_[i][at_[i]] * keep_[i] - held_[i]) * (1.0f - dull_[i]);
            heard[i] = held_[i];
            all += heard[i];
        }
        glm::vec2 back(0.0f);
        for (size_t i = 0; i < kLines; ++i) {
            // Signs that differ between the sides, so that the room is heard all around.
            back.x += (i & 2) != 0 ? -heard[i] : heard[i];
            back.y += (i & 4) != 0 ? -heard[i] : heard[i];
            lines_[i][at_[i]] =
                heard[i] - all * (2.0f / static_cast<float>(kLines)) + value[i & 1] * share;
            if (++at_[i] == lines_[i].size()) at_[i] = 0;
        }
        back *= level_;
        out[frame * 2] += back.x;
        out[frame * 2 + 1] += back.y;
        // Whatever is still on its way has come out after the longest line and all spreaders.
        const bool faint = silent && std::max(std::abs(back.x), std::abs(back.y)) < kInaudible;
        quiet_frames_ = faint ? quiet_frames_ + 1 : 0;
        if (quiet_frames_ > 2 * kLineFrames.back()) {
            quiet_ = true;
            for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0f);
            for (Spreader& spreader : spreaders_) {
                std::fill(spreader.buffer.begin(), spreader.buffer.end(), glm::vec2(0.0f));
            }
            held_.fill(0.0f);
        }
    }
}

}  // namespace kiln
