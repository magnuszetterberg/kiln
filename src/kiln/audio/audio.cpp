#include "kiln/audio/audio.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <utility>

#include "kiln/core/text.h"
#include "kiln/scene/project.h"

namespace kiln {
namespace {

// How far a sound moves toward one ear. Below 1, because complete silence in the other ear is
// unpleasant with headphones.
constexpr float kPanWidth = 0.8f;
static_assert(kSampleRate == KILN_SAMPLE_RATE);

constexpr float kSoundSpeed = 343.0f;
// Whatever is faster has not moved, but was put somewhere else.
constexpr float kFastest = 150.0f;
// Speeds are evened out over this time, because the steps of a walk should not be heard.
constexpr float kSpeedSeconds = 0.05f;

// Follows the speed of something from where it is in each tick.
void follow(glm::vec3& velocity, std::optional<glm::vec3>& last, glm::vec3 now, float dt,
            bool cut) {
    glm::vec3 speed(0.0f);
    if (last && !cut && dt > 0.0f) speed = (now - *last) / dt;
    if (glm::length(speed) > kFastest) speed = glm::vec3(0.0f);
    last = now;
    velocity = cut ? speed : glm::mix(speed, velocity, std::exp(-dt / kSpeedSeconds));
}

struct Listener {
    Entity entity;
    glm::vec3 position{0.0f};
    glm::vec3 right{1.0f, 0.0f, 0.0f};
    float volume = 1.0f;
};

Listener find_listener(const World& world) {
    Listener listener;
    const std::vector<Entity> listeners = world.with<AudioListener>();
    const Entity camera = main_camera(world);
    if (listeners.empty() && !world.alive(camera)) return listener;
    const Entity entity = listeners.empty() ? camera : listeners.front();
    if (!listeners.empty()) listener.volume = world.get<AudioListener>(entity)->volume;
    listener.entity = entity;
    const glm::mat4 matrix = world.world_matrix(entity);
    listener.position = glm::vec3(matrix[3]);
    const glm::vec3 right(matrix[0]);
    if (glm::length(right) > 0.0f) listener.right = glm::normalize(right);
    return listener;
}

// Reaches zero at max_distance.
float fade_out(const AudioSource& source, float distance) {
    const float ratio = std::min(distance / std::max(source.max_distance, 0.001f), 1.0f);
    const float window = 1.0f - ratio * ratio * ratio * ratio;
    return window * window;
}

// Loses half its volume for every doubling of the distance.
float attenuation(const AudioSource& source, float distance) {
    const float near = std::max(source.min_distance, 0.001f);
    return near / std::max(distance, near) * fade_out(source, distance);
}

void set_loudness(Sound& sound, const Listener& listener, float group) {
    const AudioSource& source = sound.settings;
    sound.volume = source.volume * sound.fade * group * listener.volume;
    sound.left = sound.right = sound.volume;
    sound.room = 0.0f;
    if (!source.spatial) return;
    const glm::vec3 offset = sound.position - listener.position;
    const float distance = glm::length(offset);
    const float loudest = sound.volume;
    sound.volume *= attenuation(source, distance) * sound.place.volume;
    // Sounds closer than min_distance move to the middle, so that they do not jump between the
    // ears.
    const float side =
        glm::dot(offset, listener.right) / std::max({distance, source.min_distance, 0.001f});
    const float angle = (side * kPanWidth + 1.0f) * glm::quarter_pi<float>();
    sound.left = sound.volume * std::cos(angle);
    sound.right = sound.volume * std::sin(angle);
    // A room is equally loud everywhere, but max_distance still ends everything.
    sound.room = loudest * sound.place.room * fade_out(source, distance);
    // The mixer leaves out the quietest sounds. One that only its room lets hear is not quiet.
    sound.volume = std::max(sound.volume, sound.room);
}

}  // namespace

Audio::Audio(std::filesystem::path root, std::map<std::string, float> groups, Walls& walls)
    : root_(std::move(root)), assets_(root_), groups_(std::move(groups)), acoustics_(walls) {}

Sound* Audio::find(Entity entity) {
    return const_cast<Sound*>(std::as_const(*this).find(entity));
}

const Sound* Audio::find(Entity entity) const {
    if (entity == Entity{}) return nullptr;
    const auto found = std::find_if(sounds_.begin(), sounds_.end(),
                                    [&](const Sound& sound) { return sound.source == entity; });
    return found != sounds_.end() ? &*found : nullptr;
}

Sound* Audio::find(uint64_t id) {
    const auto found = std::find_if(sounds_.begin(), sounds_.end(),
                                    [&](const Sound& sound) { return sound.id == id; });
    return found != sounds_.end() ? &*found : nullptr;
}

std::optional<Error> Audio::start(Sound sound) {
    const std::string& group = sound.settings.group;
    if (!group.empty() && !groups_.contains(group)) {
        std::vector<std::string> names;
        for (const auto& [name, volume] : groups_) names.push_back(name);
        return Error{
            "there is no audio group \"" + group + "\"",
            names.empty() ? "add it to audio_groups in project.json" : suggest(group, names)};
    }
    if (sound.stream == nullptr) {
        const std::string& path = sound.settings.clip;
        if (path.empty()) return Error{"no sound file was given", "set clip in audio_source"};
        if (!is_clip_file(path) || !std::filesystem::is_regular_file(root_ / path)) {
            return Error{"there is no sound file \"" + path + "\"",
                         suggest(path, files_with_suffix(root_, clip_suffixes()))};
        }
        Errors errors;
        sound.clip = assets_.clip(path, errors);
        if (!errors.empty()) return errors.front();
    }
    sound.id = next_id_++;
    sounds_.push_back(std::move(sound));
    return std::nullopt;
}

std::optional<Error> Audio::play(const World& world, Entity entity, float fade_seconds) {
    const AudioSource* source = world.get<AudioSource>(entity);
    if (source == nullptr) return Error{"this entity has no audio_source", "add the component"};
    known_.insert(entity);
    stop(entity, 0.0f);
    Sound sound;
    sound.settings = *source;
    sound.source = entity;
    if (fade_seconds > 0.0f) {
        sound.fade = 0.0f;
        sound.fade_per_second = 1.0f / fade_seconds;
    }
    return start(std::move(sound));
}

std::optional<Error> Audio::play_once(const AudioSource& settings,
                                      std::optional<glm::vec3> position) {
    Sound sound;
    sound.settings = settings;
    sound.settings.loop = false;
    sound.settings.spatial = position.has_value();
    sound.position = position.value_or(glm::vec3(0.0f));
    return start(std::move(sound));
}

void Audio::stop(Entity entity, float fade_seconds) {
    Sound* sound = find(entity);
    if (sound == nullptr) return;
    if (fade_seconds > 0.0f && !sound->paused) {
        // It fades out by itself, so the entity can already play something else.
        sound->source = {};
        sound->fade_per_second = -std::max(sound->fade, 0.001f) / fade_seconds;
        return;
    }
    stopped_.push_back(sound->id);
    sounds_.erase(sounds_.begin() + (sound - sounds_.data()));
}

void Audio::set_paused(Entity entity, bool paused) {
    if (Sound* sound = find(entity)) sound->paused = paused;
}

void Audio::fade(Entity entity, float volume, float seconds) {
    std::erase_if(fades_, [&](const Fade& fade) { return fade.entity == entity; });
    fades_.push_back({entity, volume, seconds > 0.0f ? 1.0f / seconds : 0.0f, -1.0f});
}

bool Audio::playing(Entity entity) const {
    const Sound* sound = find(entity);
    return sound != nullptr && !sound->paused;
}

bool Audio::playing(const std::string& clip) const {
    return std::any_of(sounds_.begin(), sounds_.end(), [&](const Sound& sound) {
        return !sound.paused && sound.settings.clip == clip;
    });
}

bool Audio::playing(Entity entity, kiln_sound& sound) {
    const Sound* found = find(entity);
    if (found == nullptr) return false;
    const uint64_t length = found->frames();
    sound.id = found->id;
    sound.clip = found->settings.clip.c_str();
    sound.position = static_cast<int64_t>(found->rounds * length) +
                     std::llround(found->time * static_cast<double>(kSampleRate));
    sound.length = static_cast<int64_t>(length);
    sound.pitch = static_cast<double>(found->pitch());
    sound.paused = found->paused ? 1 : 0;
    return true;
}

bool Audio::samples(uint64_t id, int64_t first, float* samples, size_t frames) {
    Sound* sound = find(id);
    if (sound == nullptr) return false;
    if (sound->stream) {
        sound->stream->read(first, samples, frames);
        return true;
    }
    if (!sound->window) sound->window = std::make_shared<ClipWindow>(sound->clip);
    std::fill_n(samples, frames, 0.0f);
    const int64_t length = static_cast<int64_t>(sound->clip->frames);
    // A loop has no end, unless it was just told not to go on after this round.
    const int64_t rounds = static_cast<int64_t>(sound->rounds) + 1;
    const int64_t end = first + static_cast<int64_t>(frames);
    const int64_t last = sound->settings.loop ? end : std::min(end, rounds * length);
    for (int64_t at = std::max<int64_t>(first, 0); at < last;) {
        const int64_t place = at % length;
        const int64_t count = std::min(last - at, length - place);
        sound->window->read(static_cast<uint64_t>(place), samples + (at - first),
                            static_cast<size_t>(count));
        at += count;
    }
    return true;
}

Result<uint64_t> Audio::stream(const World& world, Entity entity, uint32_t rate,
                               uint32_t channels) {
    const AudioSource* source = world.get<AudioSource>(entity);
    if (source == nullptr) return uint64_t{0};
    known_.insert(entity);
    stop(entity, 0.0f);
    Sound sound;
    sound.settings = *source;
    sound.settings.clip.clear();
    sound.settings.loop = false;
    sound.source = entity;
    sound.stream = std::make_shared<SoundStream>(rate, channels);
    if (auto error = start(std::move(sound))) return *error;
    return sounds_.back().id;
}

bool Audio::feed(uint64_t id, const float* samples, size_t frames) {
    Sound* sound = find(id);
    if (sound == nullptr || !sound->stream || sound->stream->finished()) return false;
    return sound->stream->feed(samples, frames);
}

bool Audio::finish(uint64_t id) {
    Sound* sound = find(id);
    if (sound == nullptr || !sound->stream) return false;
    sound->stream->finish();
    return true;
}

void Audio::advance(World& world, float dt) {
    stopped_.clear();
    dt_ = dt;
    for (Fade& fade : fades_) {
        AudioSource* source = world.get<AudioSource>(fade.entity);
        const bool first = fade.last < 0.0f;
        // Assigning the volume in a script ends the fade.
        if (source == nullptr || (!first && source->volume != fade.last)) {
            fade.entity = {};
            continue;
        }
        const float left = fade.target - source->volume;
        if (first) fade.per_second *= std::abs(left);
        const float step = fade.per_second * dt;
        const bool done = fade.per_second == 0.0f || std::abs(left) <= step * 1.001f;
        source->volume = done ? fade.target : source->volume + std::copysign(step, left);
        fade.last = source->volume;
        if (done) fade.entity = {};
    }
    std::erase_if(fades_, [](const Fade& fade) { return fade.entity == Entity{}; });

    std::erase_if(sounds_, [&](Sound& sound) {
        if (sound.paused) return false;
        const double step = static_cast<double>(dt * sound.pitch());
        if (!sound.stream) sound.time += step;
        sound.fade = std::min(sound.fade + sound.fade_per_second * dt, 1.0f);
        if (sound.fade <= 0.0f && sound.fade_per_second < 0.0f) {
            stopped_.push_back(sound.id);
            return true;
        }
        if (sound.stream) {
            sound.time = sound.stream->advance(sound.time, step);
            return sound.stream->finished() &&
                   sound.time >= static_cast<double>(sound.stream->frames()) / kSampleRate;
        }
        const double length = sound.clip->seconds();
        if (sound.settings.loop) {
            sound.rounds += static_cast<uint64_t>(sound.time / length);
            sound.time = std::fmod(sound.time, length);
        }
        return sound.time >= length;
    });
}

void Audio::update(const World& world, Errors& errors) {
    std::erase_if(known_, [&](Entity entity) { return world.get<AudioSource>(entity) == nullptr; });
    for (const Entity entity : world.with<AudioSource>()) {
        const AudioSource& source = *world.get<AudioSource>(entity);
        // Without a clip, it is there for an extension.
        if (!known_.insert(entity).second || !source.play_on_start || source.clip.empty()) continue;
        if (auto error = play(world, entity, 0.0f)) {
            error->message = "\"" + world.name(entity) + "\" cannot play: " + error->message;
            errors.push_back(std::move(*error));
        }
    }

    effects_.clear();
    Entity for_everything;
    std::map<std::string, Entity> for_groups;
    for (const Entity entity : world.with<AudioEffect>()) {
        const AudioEffect& effect = *world.get<AudioEffect>(entity);
        if (effect.applies_to == AudioEffectTarget::kEverything) {
            if (!(for_everything == Entity{})) continue;
            for_everything = entity;
        } else if (effect.applies_to == AudioEffectTarget::kGroup) {
            if (!for_groups.emplace(effect.group, entity).second) continue;
        }
        effects_.emplace(EffectId{entity}, effect);
    }

    std::erase_if(sounds_, [&](Sound& sound) {
        if (!(sound.source == Entity{})) {
            const AudioSource* source = world.get<AudioSource>(sound.source);
            if (source == nullptr) {
                stopped_.push_back(sound.id);
                return true;
            }
            // The clip and group only change when the sound is played again.
            const std::string clip = std::move(sound.settings.clip);
            const std::string group = std::move(sound.settings.group);
            sound.settings = *source;
            sound.settings.clip = clip;
            sound.settings.group = group;
            if (sound.stream) sound.settings.loop = false;
            sound.position = glm::vec3(world.world_matrix(sound.source)[3]);
            const AudioEffect* effect = world.get<AudioEffect>(sound.source);
            const bool changed =
                effect != nullptr && effect->applies_to == AudioEffectTarget::kSource;
            sound.effects[0] = {changed ? sound.source : Entity{}};
        }
        const auto shared =
            sound.settings.group.empty() ? for_groups.end() : for_groups.find(sound.settings.group);
        sound.effects[1] = {shared != for_groups.end() ? shared->second : Entity{}};
        sound.effects[2] = {for_everything};
        return false;
    });
    shift(world);
    trace(world);
    const Listener listener = find_listener(world);
    for (Sound& sound : sounds_) {
        const auto group = groups_.find(sound.settings.group);
        set_loudness(sound, listener, group != groups_.end() ? group->second : 1.0f);
    }
}

void Audio::shift(const World& world) {
    const Listener listener = find_listener(world);
    const bool cut = world.cuts() != cuts_;
    cuts_ = world.cuts();
    follow(listener_velocity_, last_listener_, listener.position, dt_, cut);
    for (Sound& sound : sounds_) {
        follow(sound.velocity, sound.last_position, sound.position, dt_, cut);
        sound.shift = 1.0f;
        const glm::vec3 way = listener.position - sound.position;
        const float distance = glm::length(way);
        if (!sound.settings.spatial || distance < 0.001f) continue;
        // Waves are closer together in front of a source, and a listener who goes toward them
        // meets more of them.
        const float strength = sound.settings.doppler / distance;
        const float source = glm::dot(sound.velocity, way) * strength;
        const float ear = -glm::dot(listener_velocity_, way) * strength;
        const float limit = 0.5f * kSoundSpeed;
        sound.shift = (kSoundSpeed + std::clamp(ear, -limit, limit)) /
                      (kSoundSpeed - std::clamp(source, -limit, limit));
    }
}

void Audio::trace(const World& world) {
    const std::vector<Entity> found = world.with<AudioRays>();
    const Listener listener = find_listener(world);
    if (found.empty() || !world.alive(listener.entity)) {
        acoustics_.clear();
        for (Sound& sound : sounds_) {
            sound.effects[3] = {};
            sound.place = {};
        }
        return;
    }
    const Entity entity = found.front();
    const AudioRays& settings = *world.get<AudioRays>(entity);
    const auto comes_from_somewhere = [](const Sound& sound) {
        return sound.settings.spatial && !sound.paused;
    };
    const auto count = std::count_if(sounds_.begin(), sounds_.end(), comes_from_somewhere);
    acoustics_.trace(world, settings, listener.entity, listener.position,
                     static_cast<size_t>(count));
    for (Sound& sound : sounds_) {
        sound.effects[3] = {sound.settings.spatial ? entity : Entity{}, true};
        if (!sound.settings.spatial) sound.place = {};
        if (!comes_from_somewhere(sound)) continue;
        sound.place = acoustics_.place(world, sound.id, sound.source, sound.position,
                                       sound.settings.min_distance);
    }
    acoustics_.finish();
    AudioEffect room;
    room.reverb = settings.reverb > 0.0f ? 1.0f : 0.0f;
    room.reverb_seconds = std::clamp(acoustics_.seconds(), 0.05f, 30.0f);
    room.reverb_damping = settings.damping;
    effects_.emplace(EffectId{entity, true}, room);
}

Json Audio::describe(const World& world) const {
    Json list = Json::array();
    for (const Sound& sound : sounds_) {
        Json entry = {{"clip", sound.settings.clip}};
        if (world.alive(sound.source)) entry["entity"] = world.name(sound.source);
        entry["state"] = sound.paused                              ? "paused"
                         : sound.fade_per_second < 0.0f            ? "stopping"
                         : sound.stream && sound.stream->waiting() ? "waiting"
                                                                   : "playing";
        entry["volume"] = number_to_json(sound.volume);
        entry["pitch"] = number_to_json(sound.pitch());
        entry["left"] = number_to_json(sound.left);
        entry["right"] = number_to_json(sound.right);
        for (const EffectId& effect : sound.effects) {
            if (world.alive(effect.entity)) entry["effects"].push_back(world.name(effect.entity));
        }
        if (world.alive(sound.effects[3].entity)) {
            entry["low_pass"] = number_to_json(sound.place.low_pass);
            entry["reverb"] = number_to_json(sound.room);
            entry["reverb_seconds"] = number_to_json(acoustics_.seconds());
        }
        entry["seconds"] = number_to_json(static_cast<float>(sound.time));
        entry["length"] = number_to_json(static_cast<float>(sound.frames()) / kSampleRate);
        list.push_back(std::move(entry));
    }
    return list;
}

}  // namespace kiln
