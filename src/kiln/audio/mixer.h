#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "kiln/audio/audio.h"
#include "kiln/core/result.h"

namespace kiln {

// Turns the sounds of a game into samples: stereo, kSampleRate per second.
class Mixer {
public:
    Mixer();
    ~Mixer();

    // Takes over the sounds as they are now. Must run after every tick.
    void sync(const Audio& audio);
    // Writes the next frames. May run on another thread than sync.
    void mix(float* samples, size_t frames);

private:
    struct Voice;
    struct Room;

    std::mutex mutex_;  // guards the voices and rooms. Only held briefly by sync, because speakers
                        // cannot wait
    std::vector<std::unique_ptr<Voice>> voices_;
    std::vector<std::unique_ptr<Room>> rooms_;
    float limiter_ = 1.0f;
};

// Plays a mixer on the computer's default sound output.
class Speakers {
public:
    // The mixer must outlive the speakers.
    static Result<std::unique_ptr<Speakers>> open(Mixer& mixer);
    ~Speakers();
    Speakers(const Speakers&) = delete;
    Speakers& operator=(const Speakers&) = delete;

private:
    struct Device;
    explicit Speakers(std::unique_ptr<Device> device);
    std::unique_ptr<Device> device_;
};

// Stereo samples as a 16-bit .wav file.
std::optional<Error> write_wav(const std::filesystem::path& path,
                               const std::vector<float>& samples);

}  // namespace kiln
