#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// Every clip is converted to this many samples per second.
inline constexpr uint32_t kSampleRate = 48000;

// A sound file. Short ones are decoded, and long ones are kept as they are and decoded while they
// play.
struct Clip {
    uint32_t channels = 1;  // 1 or 2
    uint64_t frames = 0;    // one sample for every channel
    std::vector<float> samples;
    std::string encoded;

    double seconds() const { return static_cast<double>(frames) / kSampleRate; }
};

// File name endings that load_clip reads.
const std::vector<std::string>& clip_suffixes();
bool is_clip_file(const std::string& path);

Result<std::shared_ptr<const Clip>> load_clip(const std::filesystem::path& path);

// Reads through a clip from start to end.
class ClipReader {
public:
    explicit ClipReader(std::shared_ptr<const Clip> clip);
    ~ClipReader();
    ClipReader(ClipReader&&) noexcept;
    ClipReader& operator=(ClipReader&&) noexcept;

    // Returns how many frames were read. Less than asked for means the clip has ended.
    size_t read(float* samples, size_t frames);
    void seek(uint64_t frame);

private:
    friend Result<std::shared_ptr<const Clip>> load_clip(const std::filesystem::path& path);

    struct Decoder;
    std::shared_ptr<const Clip> clip_;
    std::unique_ptr<Decoder> decoder_;  // only for clips that are not decoded yet
    uint64_t position_ = 0;
};

}  // namespace kiln
