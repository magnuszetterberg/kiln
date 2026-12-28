#pragma once

#include <cstddef>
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

// One frame of 1 or 2 channels as a single one.
float middle_of(const float* samples, uint32_t channels, size_t frame);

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

// Reads any part of a clip as one channel. Remembers what was read last, so parts that follow or
// overlap each other are quick, also for several readers that are close to each other.
class ClipWindow {
public:
    explicit ClipWindow(std::shared_ptr<const Clip> clip);

    // All frames must be within the clip.
    void read(uint64_t first, float* samples, size_t frames);

private:
    struct Block {
        uint64_t first = 0;
        uint64_t used = 0;  // when it was last read
        std::vector<float> samples;
    };
    const Block& block_at(uint64_t first);

    std::shared_ptr<const Clip> clip_;
    ClipReader reader_;
    uint64_t next_ = 0;  // what the reader reads next
    uint64_t reads_ = 0;
    std::vector<Block> blocks_;  // only for clips that are not decoded yet
};

}  // namespace kiln
