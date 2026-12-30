#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kiln/assets/asset_cache.h"
#include "kiln/assets/clip.h"
#include "kiln/audio/acoustics.h"
#include "kiln/audio/sound_stream.h"
#include "kiln/core/json.h"
#include "kiln/scene/running_extensions.h"
#include "kiln/scene/world.h"

namespace kiln {

// An audio_effect, or what the audio_rays found. One entity can have both.
struct EffectId {
    Entity entity;
    bool rays = false;

    bool operator==(const EffectId&) const = default;
    bool operator<(const EffectId& other) const {
        return entity == other.entity ? rays < other.rays : entity < other.entity;
    }
};

// A sound that is playing or paused.
struct Sound {
    uint64_t id = 0;
    // One of these two.
    std::shared_ptr<const Clip> clip;
    std::shared_ptr<SoundStream> stream;
    // The component it plays, or a copy that is no longer tied to an entity.
    AudioSource settings;
    Entity source;  // not alive if it plays by itself
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};  // evened out
    std::optional<glm::vec3> last_position;
    float shift = 1.0f;   // of the pitch, because it or the listener moves
    double time = 0.0;    // seconds into the clip
    uint64_t rounds = 0;  // that a loop has finished
    bool paused = false;
    // Fades in when it starts, and out when it is stopped slowly.
    float fade = 1.0f;
    float fade_per_second = 0.0f;
    // How loud it is for the listener.
    float volume = 0.0f;
    float left = 0.0f;
    float right = 0.0f;
    // What changes it: its own effect, that of its group, that of everything, and the audio_rays.
    // The entity is not alive where there is none.
    std::array<EffectId, 4> effects{};
    Place place;
    float room = 0.0f;                   // how loud it goes into the reverb of the audio_rays
    std::shared_ptr<ClipWindow> window;  // once an extension has listened

    float pitch() const { return settings.pitch * shift; }
    uint64_t frames() const { return stream ? stream->frames() : clip->frames; }
};

// Keeps track of every sound in the game. It moves with the game's ticks and makes no sound itself,
// so that a game behaves the same with and without speakers. Mixer makes the samples.
class Audio : public Sounds {
public:
    Audio(std::filesystem::path root, std::map<std::string, float> groups, Walls& walls);

    // Moves all sounds forward. Runs before scripts, so sounds they start begin at the beginning.
    void advance(World& world, float dt);
    // Starts new audio sources, and follows changes to the world.
    void update(const World& world, Errors& errors);

    // Plays the entity's audio source from the start.
    std::optional<Error> play(const World& world, Entity entity, float fade_seconds);
    // Plays a clip once. Without a position it is equally loud everywhere.
    std::optional<Error> play_once(const AudioSource& settings, std::optional<glm::vec3> position);
    void stop(Entity entity, float fade_seconds);
    void set_paused(Entity entity, bool paused);
    // Moves the volume of an audio source to a new value.
    void fade(Entity entity, float volume, float seconds);
    bool playing(Entity entity) const;
    bool playing(const std::string& clip) const;

    bool playing(Entity entity, kiln_sound& sound) override;
    bool samples(uint64_t id, int64_t first, float* samples, size_t frames) override;
    Result<uint64_t> stream(const World& world, Entity entity, uint32_t rate,
                            uint32_t channels) override;
    bool feed(uint64_t id, const float* samples, size_t frames) override;
    bool finish(uint64_t id) override;

    std::map<std::string, float>& groups() { return groups_; }
    const std::vector<Sound>& sounds() const { return sounds_; }
    // All that count now. That of the audio_rays has the reverb of the place.
    const std::map<EffectId, AudioEffect>& effects() const { return effects_; }
    // Sounds that were cut off since the last advance, and did not reach their end.
    const std::vector<uint64_t>& stopped() const { return stopped_; }

    // Clip, entity, state, volume, effects, and time of every sound.
    Json describe(const World& world) const;
    std::vector<std::string> take_messages() { return assets_.take_messages(); }

private:
    struct Fade {
        Entity entity;
        float target = 0.0f;
        float per_second = 0.0f;
        float last = 0.0f;
    };

    std::optional<Error> start(Sound sound);
    // Changes the pitch of sounds that come closer or go away.
    void shift(const World& world);
    // Finds the places of all sounds, if there are audio_rays.
    void trace(const World& world);
    Sound* find(Entity entity);
    const Sound* find(Entity entity) const;
    Sound* find(uint64_t id);

    std::filesystem::path root_;
    AssetCache assets_;
    std::map<std::string, float> groups_;
    std::vector<Sound> sounds_;
    std::vector<Fade> fades_;
    std::map<EffectId, AudioEffect> effects_;
    Acoustics acoustics_;
    glm::vec3 listener_velocity_{0.0f};
    std::optional<glm::vec3> last_listener_;
    uint64_t cuts_ = 0;
    float dt_ = 0.0f;
    std::vector<uint64_t> stopped_;
    std::set<Entity> known_;  // audio sources that had their chance to play on start
    uint64_t next_id_ = 1;
};

}  // namespace kiln
