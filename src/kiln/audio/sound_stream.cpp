#include "kiln/audio/sound_stream.h"

#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kiln {

struct SoundStream::Converter {
    Converter(uint32_t rate, uint32_t channels) : ratio(static_cast<double>(kSampleRate) / rate) {
        const ma_resampler_config config = ma_resampler_config_init(
            ma_format_f32, channels, rate, kSampleRate, ma_resample_algorithm_linear);
        open = ma_resampler_init(&config, nullptr, &state) == MA_SUCCESS;
    }
    ~Converter() {
        if (open) ma_resampler_uninit(&state, nullptr);
    }
    Converter(const Converter&) = delete;
    Converter& operator=(const Converter&) = delete;

    std::vector<float> convert(const float* samples, size_t frames, uint32_t channels) {
        std::vector<float> result;
        std::vector<float> part(static_cast<size_t>(static_cast<double>(frames) * ratio + 16.0) *
                                channels);
        while (open && frames > 0) {
            ma_uint64 used = frames;
            ma_uint64 made = part.size() / channels;
            const ma_result done =
                ma_resampler_process_pcm_frames(&state, samples, &used, part.data(), &made);
            if (done != MA_SUCCESS || (used == 0 && made == 0)) break;
            result.insert(result.end(), part.begin(),
                          part.begin() + static_cast<std::ptrdiff_t>(made * channels));
            samples += used * channels;
            frames -= static_cast<size_t>(used);
        }
        return result;
    }

    ma_resampler state{};
    double ratio;
    bool open = false;
};

SoundStream::SoundStream(uint32_t rate, uint32_t channels) : channels_(channels) {
    if (rate != kSampleRate) converter_ = std::make_unique<Converter>(rate, channels);
}
SoundStream::~SoundStream() = default;

bool SoundStream::feed(const float* samples, size_t frames) {
    const double ratio = converter_ ? converter_->ratio : 1.0;
    const double more = static_cast<double>(frames) * ratio;
    if (static_cast<double>(frames_ - heard_) + more > static_cast<double>(kMostWaiting)) {
        return false;
    }
    std::vector<float> clean(samples, samples + frames * channels_);
    // One that is not finite would silence the whole mix.
    for (float& sample : clean) {
        if (!(std::abs(sample) <= 16.0f)) sample = 0.0f;
    }
    add(converter_ ? converter_->convert(clean.data(), frames, channels_) : std::move(clean));
    look();
    return true;
}

void SoundStream::add(std::vector<float> samples) {
    const uint64_t count = samples.size() / channels_;
    if (count == 0) return;
    blocks_.push_back(std::make_shared<const Block>(Block{frames_, count, std::move(samples)}));
    frames_ += count;
}

void SoundStream::finish() {
    if (std::exchange(finished_, true)) return;
    if (converter_ && converter_->open) {
        // The last samples are still in the filter.
        const size_t rest = static_cast<size_t>(ma_resampler_get_input_latency(&converter_->state));
        const std::vector<float> silence(rest * channels_);
        add(converter_->convert(silence.data(), rest, channels_));
    }
    look();
}

void SoundStream::look() {
    if (waiting_ && !finished_ && frames_ - playable_ < kReserve) return;
    waiting_ = false;
    playable_ = frames_;
}

double SoundStream::advance(double seconds, double step) {
    const double end = static_cast<double>(playable_) / kSampleRate;
    seconds = std::min(seconds + step, end);
    heard_ = static_cast<uint64_t>(seconds * kSampleRate);
    // At a high pitch, speakers get ahead faster.
    const double low = std::max(static_cast<double>(kLowReserve) / kSampleRate, step * 3.0);
    if (!finished_ && end - seconds < low) waiting_ = true;
    while (!blocks_.empty() && blocks_.front()->first + blocks_.front()->frames + kKept < heard_) {
        blocks_.pop_front();
    }
    return seconds;
}

void SoundStream::read(int64_t first, float* samples, size_t frames) const {
    std::fill_n(samples, frames, 0.0f);
    const int64_t end = first + static_cast<int64_t>(frames);
    for (auto block = blocks_.rbegin(); block != blocks_.rend(); ++block) {
        const int64_t begins = static_cast<int64_t>((*block)->first);
        const int64_t ends = begins + static_cast<int64_t>((*block)->frames);
        if (ends <= first) break;
        for (int64_t i = std::max(first, begins); i < std::min(end, ends); ++i) {
            samples[i - first] =
                middle_of((*block)->samples.data(), channels_, static_cast<size_t>(i - begins));
        }
    }
}

}  // namespace kiln
