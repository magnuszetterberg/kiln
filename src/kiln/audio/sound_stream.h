#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "kiln/assets/clip.h"

namespace kiln {

// A sound that is made while it plays, such as a voice from a network. It belongs to the thread of
// the game. A mixer shares its blocks, which never change.
class SoundStream {
public:
    // What must be there before it is heard, or goes on after a gap.
    static constexpr uint64_t kReserve = kSampleRate / 10;
    // With less than this, it waits. Speakers can be so far ahead of the game, and must not reach
    // the end of what is there before the game knows it.
    static constexpr uint64_t kLowReserve = kReserve / 2;
    static constexpr uint64_t kMostWaiting = uint64_t{kSampleRate} * 60 * 5;
    // What can still be read after it was heard.
    static constexpr uint64_t kKept = kSampleRate;

    // Of kSampleRate, with the channels of the stream.
    struct Block {
        uint64_t first = 0;
        uint64_t frames = 0;
        std::vector<float> samples;
    };

    // The rate and 1 or 2 channels of what it is fed with.
    SoundStream(uint32_t rate, uint32_t channels);
    ~SoundStream();

    // Returns false if too much would be waiting.
    bool feed(const float* samples, size_t frames);
    void finish();
    // Goes on from one place to a later one, as far as it can, and returns where it is now.
    double advance(double seconds, double step);
    // Silence where it has nothing.
    void read(int64_t first, float* samples, size_t frames) const;

    uint32_t channels() const { return channels_; }
    uint64_t frames() const { return frames_; }
    bool finished() const { return finished_; }
    bool waiting() const { return waiting_; }
    // How far it can be heard now. Always the end of a block.
    uint64_t playable() const { return playable_; }
    const std::deque<std::shared_ptr<const Block>>& blocks() const { return blocks_; }

private:
    struct Converter;

    void add(std::vector<float> samples);
    void look();  // for whether enough is there

    uint32_t channels_;
    std::unique_ptr<Converter> converter_;  // null if the rate is right
    std::deque<std::shared_ptr<const Block>> blocks_;
    uint64_t frames_ = 0;
    uint64_t playable_ = 0;
    uint64_t heard_ = 0;
    bool waiting_ = true;
    bool finished_ = false;
};

}  // namespace kiln
