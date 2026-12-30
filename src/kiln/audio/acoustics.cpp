#include "kiln/audio/acoustics.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace kiln {
namespace {

constexpr int kBounces = 8;
constexpr float kSoundSpeed = 343.0f;
// What is farther away does not answer in time to be reverb.
constexpr float kFarthest = 100.0f;
// Keeps rays from hitting the surface that they start from.
constexpr float kOffSurface = 0.01f;
// After a jump this far, nothing that was known counts any more.
constexpr float kJump = 3.0f;
// Checks whether bounces see sounds, for all of them together in a tick.
constexpr int kChecks = 128;
constexpr int kFewestChecks = 1;
constexpr int kMostChecks = 6;
// The first moment of a sound needs all ticks of a round at once, so each gets fewer.
constexpr int kFirstChecks = 3;
// The straight way is tried from all over the head, because a single line would switch sounds on
// and off.
constexpr float kHeadRadius = 0.35f;
// Reflections this close to a sound would be much too loud for the few that there are.
constexpr float kNearest = 0.5f;
constexpr int kEarlyBounces = 2;
// A sound through one wall, and how much of that is left after each further one. Walls are often
// built from several layers, so that only the first few count.
constexpr float kWallVolume = 0.3f;
constexpr float kWallLowPass = 600.0f;
constexpr float kNextWall = 0.75f;
constexpr float kMostNextWalls = 3.0f;
constexpr float kAllNotes = 20000.0f;
// Sound that only comes around a corner has lost some of its high notes.
constexpr float kMostAround = 0.8f;

// The entity, and what moves together with it, such as the body of a player around a camera.
void add_with_body(const World& world, Entity entity, std::vector<Entity>& list) {
    if (!world.alive(entity)) return;
    list.push_back(entity);
    for (Entity above = world.parent(entity); world.alive(above); above = world.parent(above)) {
        if (world.get<RigidBody>(above) != nullptr) list.push_back(above);
    }
}

// Even points of a square, from 0 to 1, make even directions.
glm::vec3 direction_at(float x, float y) {
    const float height = 2.0f * x - 1.0f;
    const float turn = glm::two_pi<float>() * y;
    const float side = std::sqrt(std::max(1.0f - height * height, 0.0f));
    return {side * std::cos(turn), height, side * std::sin(turn)};
}

}  // namespace

float Acoustics::random() {
    random_ = random_ * 1664525u + 1013904223u;
    return static_cast<float>(random_ >> 8) / static_cast<float>(1u << 24);
}

glm::vec3 Acoustics::random_direction() {
    const float height = random();
    return direction_at(height, random());
}

void Acoustics::send_rays(size_t index) {
    Batch& batch = batches_[index];
    batch.early.clear();
    batch.late.clear();
    batch.rays = settings_.rays;
    batch.lost = 0;
    batch.length = 0.0f;
    // The same for the same batch, whenever it comes.
    random_ = static_cast<uint32_t>(index + 1) * 2654435761u;

    const glm::vec3 aside = random_direction();
    const float reach = kHeadRadius * std::cbrt(random());
    const bool blocked = walls_.hit(listener_, aside, reach + kOffSurface, ignored_).has_value();
    batch.ear = blocked ? listener_ : listener_ + aside * reach;

    for (int ray = 0; ray < batch.rays; ++ray) {
        glm::vec3 from = listener_;
        // Multiples of these two numbers, without what is before the point, fill a square evenly.
        // So all batches together look into all directions.
        const double number = static_cast<double>(index * static_cast<size_t>(batch.rays)) + ray;
        glm::vec3 direction = direction_at(static_cast<float>(std::fmod(number * 0.75487766, 1.0)),
                                           static_cast<float>(std::fmod(number * 0.56984029, 1.0)));
        float left = 1.0f;
        for (int i = 0; i < kBounces; ++i) {
            const auto hit = walls_.hit(from, direction, kFarthest, ignored_);
            if (!hit) {
                ++batch.lost;
                break;
            }
            left *= 1.0f - settings_.absorption;
            batch.length += hit->distance;
            from = hit->point + hit->normal * kOffSurface;
            (i < kEarlyBounces ? batch.early : batch.late).push_back({from, hit->normal, left});
            // Rough surfaces send most sound straight away from them, whatever way it came.
            const glm::vec3 next = hit->normal + random_direction();
            const float length = glm::length(next);
            direction = length > 1e-3f ? next / length : hit->normal;
        }
    }
}

void Acoustics::trace(const World& world, const AudioRays& settings, Entity listener,
                      glm::vec3 position, size_t sounds) {
    const bool jumped = !known_ || glm::distance(position, listener_) > kJump;
    if (jumped) clear();
    known_ = true;
    settings_ = settings;
    listener_ = position;
    ignored_.clear();
    add_with_body(world, listener, ignored_);
    ++tick_;
    if (jumped) {
        for (size_t i = 0; i < kRound; ++i) send_rays(i);
    } else {
        send_rays(tick_ % kRound);
    }

    float hits = 0.0f;
    float lost = 0.0f;
    float length = 0.0f;
    for (const Batch& batch : batches_) {
        hits += static_cast<float>(batch.early.size() + batch.late.size());
        lost += static_cast<float>(batch.lost);
        length += batch.length;
    }
    seconds_ = 0.0f;
    if (hits > 0.0f) {
        // Sound loses the same share at every bounce, and all of it where there is no wall. The
        // time between two bounces then tells when only a millionth of it is left.
        const float kept = (1.0f - settings.absorption) * hits / (hits + lost);
        const float loss = -std::log(std::clamp(kept, 1e-4f, 0.9999f));
        seconds_ = std::log(1e6f) * (length / hits) / (kSoundSpeed * loss);
        tail_ = 1.0f / (1.0f - std::pow(std::min(kept, 0.99f), static_cast<float>(kBounces)));
    }
    const int shared = static_cast<int>(std::clamp<size_t>(sounds, 1, kChecks)) * 2;
    checks_ = std::clamp(kChecks / shared, kFewestChecks, kMostChecks);
}

bool Acoustics::sees(glm::vec3 from, glm::vec3 position) {
    const glm::vec3 way = position - from;
    const float distance = glm::length(way);
    if (distance < 2.0f * kOffSurface) return true;
    return !walls_.hit(from, way / distance, distance - kOffSurface, ignored_);
}

Acoustics::Look Acoustics::look(const Batch& batch, glm::vec3 position, int checks) {
    // Every bounce that sees the sound passes on some of it: what falls on the surface there, and
    // is left after the way to the listener. A few that are picked at random stand for all.
    const auto power = [&](const std::vector<Bounce>& bounces) {
        float sum = 0.0f;
        for (int i = 0; i < checks && !bounces.empty(); ++i) {
            const size_t pick = static_cast<size_t>(random() * static_cast<float>(bounces.size()));
            const Bounce& bounce = bounces[std::min(pick, bounces.size() - 1)];
            const glm::vec3 way = position - bounce.point;
            const float distance = std::max(glm::length(way), kNearest);
            const float facing = glm::dot(way, bounce.normal) / distance;
            if (facing <= 0.0f || !sees(bounce.point, position)) continue;
            sum += 4.0f * bounce.left * facing / (distance * distance);
        }
        return sum * static_cast<float>(bounces.size()) / static_cast<float>(batch.rays * checks);
    };
    Look result;
    result.clear = sees(batch.ear, position) ? 1.0f : 0.0f;
    result.early = power(batch.early);
    result.late = power(batch.late);
    return result;
}

Place Acoustics::place(const World& world, uint64_t sound, Entity source, glm::vec3 position,
                       float min_distance) {
    const size_t own = ignored_.size();
    add_with_body(world, source, ignored_);
    const auto [entry, first] = heard_.try_emplace(sound);
    Heard& heard = entry->second;
    heard.tick = tick_;
    // The first moment of a sound cannot wait for the average.
    for (size_t i = 0; i < kRound; ++i) {
        if (!first && i != tick_ % kRound) continue;
        random_ = static_cast<uint32_t>(i + 1) * 2246822519u;
        heard.looks[i] =
            look(batches_[i], position, first ? std::min(checks_, kFirstChecks) : checks_);
    }
    const float near = std::max(min_distance, 0.001f);
    const float distance = std::max(glm::distance(position, listener_), near);
    Look all;
    float around = 0.0f;
    for (const Look& look : heard.looks) {
        // How loud the first reflections are, compared with the straight way. No tick can change
        // more than its share, also when a bounce happened to be right beside the sound.
        around += std::min(std::sqrt(look.early) * distance, 1.0f) / static_cast<float>(kRound);
        all.clear += look.clear / static_cast<float>(kRound);
        all.early += look.early / static_cast<float>(kRound);
        all.late += look.late / static_cast<float>(kRound);
    }
    if (all.clear < 0.999f && (first || tick_ % 4 == sound % 4)) {
        const float more = static_cast<float>(walls_.count(listener_, position, ignored_) - 1);
        const float walls = std::clamp(more, 0.0f, kMostNextWalls);
        heard.walls += (walls - heard.walls) * (first ? 1.0f : 0.2f);
    }
    ignored_.resize(own);

    const float open = all.clear + (1.0f - all.clear) * around * kMostAround;
    const float shown = 1.0f - (1.0f - open) * settings_.muffling;
    const float through = std::pow(kNextWall, heard.walls);
    Place result;
    result.volume = glm::mix(kWallVolume * through, 1.0f, shown);
    result.low_pass = kAllNotes * std::pow(kWallLowPass * through / kAllNotes, 1.0f - shown);
    // Nobody hears the rest, and without a filter the mixer has less to do.
    if (result.low_pass > 0.9f * kAllNotes) result.low_pass = kAllNotes;
    // In a small room, the answer would be louder than the sound. This keeps it below.
    const float answer = near * std::sqrt((all.early + all.late) * tail_);
    result.room = settings_.reverb * answer / (1.0f + answer);
    return result;
}

void Acoustics::finish() {
    std::erase_if(heard_, [&](const auto& entry) { return entry.second.tick != tick_; });
}

void Acoustics::clear() {
    batches_ = {};
    heard_.clear();
    known_ = false;
}

}  // namespace kiln
