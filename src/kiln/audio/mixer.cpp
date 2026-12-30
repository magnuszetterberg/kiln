#include "kiln/audio/mixer.h"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "kiln/audio/effects.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

// Beyond this many, only the loudest sounds are heard.
constexpr size_t kMaxVoices = 64;
// Volume changes are spread over this many frames, because sudden ones are heard as clicks.
constexpr int kRampFrames = 800;
constexpr size_t kBlockFrames = 512;
constexpr float kLimiterRecoverySeconds = 0.2f;
// How far a sound may be from where the game has it. Less would be corrected without need, because
// speakers ask for many frames at a time, and a game catches up several ticks at once.
constexpr double kMostSecondsOff = 0.07;
// Share of a new difference that counts, so that one tick alone does not move a sound.
constexpr double kOffsetShare = 0.1;
// How long a sound fades when an extension does not make it fast enough.
constexpr float kDryFrames = 240.0f;
// How fast a new pitch is reached, as the share of what is left per frame. A sudden one in every
// tick would be heard as a rough sound.
constexpr float kPitchShare = 0.005f;
// How fast the way into a room opens and closes, as the share of what is left per frame.
constexpr float kRoomShare = 0.002f;

// Smooth curve through b and c, at t from 0 to 1 between them (Catmull-Rom).
float interpolate(float a, float b, float c, float d, float t) {
    return b +
           0.5f * t *
               (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
}

}  // namespace

// The reverb of an audio_effect, with all sounds that go into it. It goes on for a while after
// them.
struct Mixer::Room {
    explicit Room(EffectId new_effect) : effect(new_effect) {}

    void mix(float* out, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            level =
                std::abs(target - level) < 1e-5f ? target : level + (target - level) * kRoomShare;
            in[i * 2] *= level;
            in[i * 2 + 1] *= level;
        }
        reverb.process(in, out, count);
        std::fill_n(in, count * 2, 0.0f);
    }

    EffectId effect;
    Reverb reverb;
    float in[kBlockFrames * 2] = {};
    float level = 0.0f;
    float target = 0.0f;
};

struct Mixer::Voice {
    using Block = SoundStream::Block;

    Voice(const Sound& sound, bool from_start)
        : id(sound.id), channels(sound.stream ? sound.stream->channels() : sound.clip->channels) {
        if (sound.clip) reader.emplace(sound.clip);
        if (!from_start) {
            position = static_cast<uint64_t>(sound.time * kSampleRate);
            if (reader) reader->seek(position);
        }
        if (sound.stream) {
            open = true;
            next_block_frame = have = position;
            take(*sound.stream);
        }
        const uint64_t first = position;
        loop = sound.settings.loop;
        fill();
        // Puts the first frame in the middle of the window.
        for (int i = 0; i < 3; ++i) advance();
        position = first;
    }

    // Shares what is new in a stream. The blocks that were used go along to be freed elsewhere.
    void take(const SoundStream& stream,
              std::vector<std::shared_ptr<const Block>>* used = nullptr) {
        const auto unused = blocks.begin() + static_cast<std::ptrdiff_t>(block);
        if (used != nullptr) used->insert(used->end(), blocks.begin(), unused);
        blocks.erase(blocks.begin(), unused);
        block = 0;
        const auto& all = stream.blocks();
        auto from = all.end();
        while (from != all.begin() &&
               (*std::prev(from))->first + (*std::prev(from))->frames > have) {
            --from;
        }
        for (; from != all.end() && (*from)->first < stream.playable(); ++from) {
            blocks.push_back(*from);
            have = (*from)->first + (*from)->frames;
        }
        open = !stream.finished();
    }

    void fill() {
        next = 0;
        if (!reader) {
            buffered = 0;
            while (block < blocks.size() && buffered < kBlockFrames) {
                const Block& from = *blocks[block];
                next_block_frame = std::max(next_block_frame, from.first);
                const size_t skipped = static_cast<size_t>(next_block_frame - from.first);
                const size_t count =
                    std::min(kBlockFrames - buffered, static_cast<size_t>(from.frames) - skipped);
                std::copy_n(from.samples.data() + skipped * channels, count * channels,
                            buffer + buffered * channels);
                buffered += count;
                next_block_frame += count;
                if (skipped + count == from.frames) ++block;
            }
            return;
        }
        buffered = reader->read(buffer, kBlockFrames);
        if (buffered > 0 || !loop) return;
        reader->seek(0);
        buffered = reader->read(buffer, kBlockFrames);
    }

    // Moves the volume down before a stream runs dry, and up when it goes on. Returns false while
    // there is nothing to play.
    bool stays_wet() {
        const uint64_t left = have - next_block_frame + (buffered - next);
        const bool enough =
            !open || static_cast<float>(left) > kDryFrames * std::max(pitch, 1.0f) + 4.0f;
        wet = std::clamp(wet + (enough ? 1.0f : -1.0f) / kDryFrames, 0.0f, 1.0f);
        return wet > 0.0f;
    }

    // Whether this has been away from where the game has the sound for more than a moment. That
    // happens when a picture takes so long that the game leaves out ticks, but speakers go on.
    bool lost(const Sound& sound) {
        double off = static_cast<double>(position) / kSampleRate - sound.time;
        if (loop) off = std::remainder(off, sound.clip->seconds());
        offset += (off - offset) * kOffsetShare;
        return std::abs(offset) > kMostSecondsOff;
    }

    // Moves the window of four frames one frame ahead.
    void advance() {
        ++position;
        for (int i = 0; i < 3; ++i) window[i] = window[i + 1];
        if (next == buffered) fill();
        if (buffered == 0) {
            window[3] = glm::vec2(0.0f);
            // The last real frame has to leave the middle of the window first.
            if (!open && ++frames_after_end > 2) finished = true;
            return;
        }
        const float left = buffer[next * channels];
        window[3] = {left, channels == 2 ? buffer[next * channels + 1] : left};
        ++next;
    }

    void set_volume(glm::vec3 volume) {
        if (volume == target) return;
        target = volume;
        ramp = kRampFrames;
    }

    void stop() {
        stopping = true;
        target = glm::vec3(0.0f);
        ramp = kRampFrames;
    }

    void mix(float* out, size_t count) {
        const bool silent = paused && ramp == 0;
        for (size_t i = 0; i < count && !finished && !silent; ++i) {
            if (!reader && !stays_wet()) {
                finished = stopping;
                return;
            }
            if (ramp > 0) {
                gain += (target - gain) / static_cast<float>(ramp);
                if (--ramp == 0 && (stopping || paused)) {
                    finished = stopping;
                    return;
                }
            }
            glm::vec2 value;
            for (int side = 0; side < 2; ++side) {
                value[side] = interpolate(window[0][side], window[1][side], window[2][side],
                                          window[3][side], fraction);
            }
            // A sound with a place in the world comes from one point.
            if (spatial) value = glm::vec2((value.x + value.y) * 0.5f);
            // Before the volume, so that a distant radio is as distorted as a near one.
            for (Tone& tone : tones) value = tone.process(value);
            const glm::vec2 heard(value.x * gain.x * wet, value.y * gain.y * wet);
            out[i * 2] += heard.x;
            out[i * 2 + 1] += heard.y;
            for (size_t r = 0; r < rooms.size(); ++r) {
                if (rooms[r] == nullptr) continue;
                // The place around the listener gets a sound from all sides.
                const glm::vec2 in = r == kPlace ? value * (gain.z * wet) : heard;
                rooms[r]->in[i * 2] += in.x;
                rooms[r]->in[i * 2 + 1] += in.y;
            }
            if (pitch != wanted_pitch) {
                pitch += (wanted_pitch - pitch) * kPitchShare;
                if (std::abs(wanted_pitch - pitch) < 1e-6f) pitch = wanted_pitch;
            }
            for (fraction += pitch; fraction >= 1.0f; fraction -= 1.0f) advance();
        }
    }

    uint64_t id;
    uint32_t channels;
    std::optional<ClipReader> reader;  // none for a stream
    std::vector<std::shared_ptr<const Block>> blocks;
    size_t block = 0;               // that is read now
    uint64_t next_block_frame = 0;  // to read from it, counted from the start of the stream
    uint64_t have = 0;              // where the last block ends
    bool open = false;              // there will be more blocks
    float wet = 1.0f;
    float buffer[kBlockFrames * 2] = {};
    size_t buffered = 0;
    size_t next = 0;
    glm::vec2 window[4] = {};
    uint64_t position = 0;  // of the frame that is heard, counted on through loops
    double offset = 0.0;    // seconds ahead of the game, evened out
    int frames_after_end = 0;
    float fraction = 0.0f;
    float pitch = 1.0f;
    float wanted_pitch = 1.0f;
    // Left, right, and into the reverb that the audio_rays found.
    glm::vec3 gain{0.0f};
    glm::vec3 target{0.0f};
    int ramp = 0;
    bool loop = false;
    bool spatial = false;
    bool paused = false;
    bool stopping = false;
    bool finished = false;
    // Of the sound itself, of its group, of everything, and of the audio_rays.
    static constexpr size_t kPlace = 3;
    std::array<Tone, 4> tones;
    std::array<Room*, 4> rooms{};
};

namespace {

// One of the effects of a sound, or one that does nothing.
AudioEffect effect_on(const Audio& audio, const Sound& sound, size_t index) {
    const auto found = audio.effects().find(sound.effects[index]);
    AudioEffect effect = found != audio.effects().end() ? found->second : AudioEffect{};
    if (sound.effects[index].rays) effect.low_pass = sound.place.low_pass;
    return effect;
}

}  // namespace

Mixer::Mixer() = default;
Mixer::~Mixer() = default;

void Mixer::sync(const Audio& audio) {
    std::vector<const Sound*> wanted;
    for (const Sound& sound : audio.sounds()) wanted.push_back(&sound);
    std::stable_sort(wanted.begin(), wanted.end(), [](const Sound* a, const Sound* b) {
        return (a->paused ? 0.0f : a->volume) > (b->paused ? 0.0f : b->volume);
    });
    std::vector<uint64_t> stopped = audio.stopped();
    for (size_t i = kMaxVoices; i < wanted.size(); ++i) stopped.push_back(wanted[i]->id);
    wanted.resize(std::min(wanted.size(), kMaxVoices));

    // Opening and closing files is slow, so it happens before and after holding the lock. Only this
    // function changes the list, so it can be read without it.
    std::vector<std::unique_ptr<Voice>> added;
    for (const Sound* sound : wanted) {
        const bool exists = std::any_of(voices_.begin(), voices_.end(), [&](const auto& voice) {
            return voice->id == sound->id && !voice->stopping;
        });
        if (exists || sound->paused) continue;
        if (sound->stream && sound->stream->playable() == 0) continue;
        const bool from_start = sound->time == 0.0;
        added.push_back(std::make_unique<Voice>(*sound, from_start));
        // The first moment of a sound should not be softened.
        if (from_start) added.back()->gain = {sound->left, sound->right, sound->room};
        added.back()->target = added.back()->gain;
        added.back()->pitch = added.back()->wanted_pitch = sound->pitch();
        for (size_t i = 0; i < sound->effects.size(); ++i) {
            added.back()->tones[i].set(effect_on(audio, *sound, i), true);
        }
    }
    std::vector<std::unique_ptr<Room>> new_rooms;
    for (const auto& [entity, effect] : audio.effects()) {
        const bool exists = std::any_of(rooms_.begin(), rooms_.end(),
                                        [&](const auto& room) { return room->effect == entity; });
        if (exists || effect.reverb == 0.0f) continue;
        new_rooms.push_back(std::make_unique<Room>(entity));
        // Sounds that are already heard should not jump into it.
        new_rooms.back()->level = voices_.empty() ? effect.reverb : 0.0f;
        new_rooms.back()->target = effect.reverb;
        new_rooms.back()->reverb.set(effect.reverb_seconds, effect.reverb_damping, true);
    }
    std::vector<std::unique_ptr<Room>> old_rooms;
    std::vector<std::unique_ptr<Voice>> removed;
    std::vector<std::shared_ptr<const SoundStream::Block>> used;
    {
        const std::lock_guard lock(mutex_);
        for (auto& voice : voices_) {
            if (voice->finished) removed.push_back(std::move(voice));
        }
        std::erase(voices_, nullptr);
        for (auto& voice : added) voices_.push_back(std::move(voice));
        for (auto& room : rooms_) {
            const auto effect = audio.effects().find(room->effect);
            const bool wanted_still = effect != audio.effects().end();
            room->target = wanted_still ? effect->second.reverb : 0.0f;
            if (wanted_still) {
                room->reverb.set(effect->second.reverb_seconds, effect->second.reverb_damping,
                                 room->reverb.quiet());
            }
            if (room->target > 0.0f || room->level > 0.0f || !room->reverb.quiet()) continue;
            for (const auto& voice : voices_) {
                std::replace(voice->rooms.begin(), voice->rooms.end(), room.get(),
                             static_cast<Room*>(nullptr));
            }
            old_rooms.push_back(std::move(room));
        }
        std::erase(rooms_, nullptr);
        for (auto& room : new_rooms) rooms_.push_back(std::move(room));
        for (const auto& voice : voices_) {
            if (voice->stopping) continue;
            // Sounds that reached their end are in neither list, and play their last moments.
            if (std::find(stopped.begin(), stopped.end(), voice->id) != stopped.end()) {
                voice->stop();
                continue;
            }
            const auto sound = std::find_if(wanted.begin(), wanted.end(), [&](const Sound* other) {
                return other->id == voice->id;
            });
            if (sound == wanted.end()) {
                // Only happens when the game has begun again.
                if (voice->open) voice->stop();
                continue;
            }
            if ((*sound)->stream) voice->take(*(*sound)->stream, &used);
            for (size_t i = 0; i < voice->tones.size(); ++i) {
                const auto effect = audio.effects().find((*sound)->effects[i]);
                const bool changed = effect != audio.effects().end();
                voice->tones[i].set(effect_on(audio, **sound, i), false);
                const auto room = std::find_if(rooms_.begin(), rooms_.end(), [&](const auto& one) {
                    return changed && one->effect == effect->first;
                });
                Room*& way = voice->rooms[i];
                // A room whose effect is gone closes slowly, so the sound stays in it until then.
                const bool closing = way != nullptr && !audio.effects().contains(way->effect);
                if (room != rooms_.end())
                    way = room->get();
                else if (changed || !closing)
                    way = nullptr;
            }
            const AudioSource& settings = (*sound)->settings;
            voice->wanted_pitch = (*sound)->pitch();
            voice->loop = settings.loop;
            voice->spatial = settings.spatial;
            voice->paused = (*sound)->paused;
            // Fades out here, and the next call lets it go on from the right place.
            if (!voice->paused && voice->lost(**sound)) {
                voice->stop();
                continue;
            }
            voice->set_volume(voice->paused
                                  ? glm::vec3(0.0f)
                                  : glm::vec3((*sound)->left, (*sound)->right, (*sound)->room));
        }
    }
}

void Mixer::mix(float* samples, size_t frames) {
    std::fill_n(samples, frames * 2, 0.0f);
    const std::lock_guard lock(mutex_);
    for (size_t done = 0; done < frames;) {
        const size_t count = std::min(frames - done, kBlockFrames);
        for (const auto& voice : voices_) voice->mix(samples + done * 2, count);
        for (const auto& room : rooms_) room->mix(samples + done * 2, count);
        done += count;
    }

    // When many sounds add up to more than the output can hold, everything gets quieter for a
    // moment instead of being distorted.
    const float recovery = 1.0f / (kLimiterRecoverySeconds * static_cast<float>(kSampleRate));
    for (size_t i = 0; i < frames; ++i) {
        const float peak = std::max(std::abs(samples[i * 2]), std::abs(samples[i * 2 + 1]));
        limiter_ = std::min(limiter_ + recovery, 1.0f);
        if (peak * limiter_ > 1.0f) limiter_ = 1.0f / peak;
        samples[i * 2] *= limiter_;
        samples[i * 2 + 1] *= limiter_;
    }
}

struct Speakers::Device {
    ma_context context{};
    ma_device device{};
    bool has_context = false;
    bool has_device = false;

    ~Device() {
        if (has_device) {
            // ma_device_uninit alone waits until the output asks for more sound. One that sleeps
            // never does, and the game would hang when it is closed.
            ma_device_stop(&device);
            ma_device_uninit(&device);
        }
        if (has_context) ma_context_uninit(&context);
    }
};

Speakers::Speakers(std::unique_ptr<Device> device) : device_(std::move(device)) {}
Speakers::~Speakers() = default;

Result<std::unique_ptr<Speakers>> Speakers::open(Mixer& mixer) {
    const Error failure{"there is no working sound output, so the game is silent",
                        "connect or enable one"};
    // Leaves out the null backend, which would hide that nothing can be heard.
    std::vector<ma_backend> backends(MA_BACKEND_COUNT);
    size_t count = 0;
    ma_get_enabled_backends(backends.data(), backends.size(), &count);
    backends.resize(count);
    std::erase(backends, ma_backend_null);

    auto device = std::make_unique<Device>();
    device->has_context = ma_context_init(backends.data(), static_cast<ma_uint32>(backends.size()),
                                          nullptr, &device->context) == MA_SUCCESS;
    if (!device->has_context) return failure;
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = kSampleRate;
    // The sound server hands out a quarter of this at a time. With less than 512 frames, some USB
    // speakers fail again and again, and the game is silent. The delay is about 32 milliseconds.
    if (device->context.backend == ma_backend_pulseaudio) config.periodSizeInFrames = 2048;
    config.pUserData = &mixer;
    config.dataCallback = [](ma_device* output, void* samples, const void*, ma_uint32 frames) {
        static_cast<Mixer*>(output->pUserData)->mix(static_cast<float*>(samples), frames);
    };
    device->has_device = ma_device_init(&device->context, &config, &device->device) == MA_SUCCESS;
    if (!device->has_device || ma_device_start(&device->device) != MA_SUCCESS) return failure;
    return std::unique_ptr<Speakers>(new Speakers(std::move(device)));
}

std::optional<Error> write_wav(const std::filesystem::path& path,
                               const std::vector<float>& samples) {
    std::string file;
    const auto number = [&](uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) file += static_cast<char>(value >> (8 * i) & 0xFF);
    };
    constexpr uint32_t kFrameBytes = 4;
    const uint32_t size = static_cast<uint32_t>(samples.size() * 2);
    file += "RIFF";
    number(36 + size, 4);
    file += "WAVEfmt ";
    number(16, 4);
    number(1, 2);  // plain samples
    number(2, 2);  // channels
    number(kSampleRate, 4);
    number(kSampleRate * kFrameBytes, 4);
    number(kFrameBytes, 2);
    number(16, 2);  // bits per sample
    file += "data";
    number(size, 4);
    for (const float sample : samples) {
        const float scaled = std::round(std::clamp(sample, -1.0f, 1.0f) * 32767.0f);
        number(static_cast<uint32_t>(static_cast<int32_t>(scaled)), 2);
    }
    return write_file(path, file);
}

}  // namespace kiln
