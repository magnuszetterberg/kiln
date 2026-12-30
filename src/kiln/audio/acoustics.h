#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <vector>

#include "kiln/scene/components.h"
#include "kiln/scene/world.h"

namespace kiln {

// What stops sound. Physics has it.
class Walls {
public:
    struct Hit {
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f};  // toward where the ray came from
        float distance = 0.0f;
    };

    virtual ~Walls() = default;
    // The nearest surface along a ray, whose direction has length 1.
    virtual std::optional<Hit> hit(glm::vec3 from, glm::vec3 direction, float distance,
                                   const std::vector<Entity>& ignored) = 0;
    // How many solid things are on the straight way from one point to another.
    virtual int count(glm::vec3 from, glm::vec3 to, const std::vector<Entity>& ignored) = 0;
};

// What the surroundings do to one sound.
struct Place {
    float low_pass = 20000.0f;
    float volume = 1.0f;  // of what comes on a straight way or around corners
    float room = 0.0f;    // of the reverb, for a sound that is as loud as at its min_distance
};

// Finds out with rays how the place around the listener sounds. Rays go from the listener into all
// directions and bounce off walls. A sound that many of the points where they do can see gets its
// reverb from them, and one that is not straight ahead is heard around the corner through them.
//
// A tick only sends a few rays, and the result is the average of many ticks. After those, the same
// rays come again. So nothing wavers while nothing moves, although a few rays are never exact.
class Acoustics {
public:
    explicit Acoustics(Walls& walls) : walls_(walls) {}

    // Sends the rays of a tick. The listener is an entity whose own collider does not count.
    void trace(const World& world, const AudioRays& settings, Entity listener, glm::vec3 position,
               size_t sounds);
    // After trace, for every sound that comes from somewhere.
    Place place(const World& world, uint64_t sound, Entity source, glm::vec3 position,
                float min_distance);
    // After the last place of a tick. Forgets sounds that are over.
    void finish();
    // Forgets everything.
    void clear();

    // How long the place takes to become silent.
    float seconds() const { return seconds_; }

private:
    static constexpr size_t kRound = 32;  // ticks until the same rays come again

    // Where a ray hit something, and how much of its sound is left after that.
    struct Bounce {
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f};
        float left = 0.0f;
    };
    // The rays of one tick.
    struct Batch {
        std::vector<Bounce> early;  // the first bounces of each ray
        std::vector<Bounce> late;
        int rays = 0;
        int lost = 0;  // that went into the open
        float length = 0.0f;
        glm::vec3 ear{0.0f};  // a point near the listener
    };
    // What a tick found out about a sound.
    struct Look {
        float clear = 0.0f;  // 1 if the straight way is free
        float early = 0.0f;  // power of the first reflections, compared with that at min_distance
        float late = 0.0f;   // and of the others
    };
    struct Heard {
        std::array<Look, kRound> looks;
        float walls = 0.0f;
        uint64_t tick = 0;
    };

    void send_rays(size_t index);
    Look look(const Batch& batch, glm::vec3 position, int checks);
    bool sees(glm::vec3 from, glm::vec3 position);
    float random();
    glm::vec3 random_direction();

    Walls& walls_;
    AudioRays settings_;
    std::array<Batch, kRound> batches_;
    std::vector<Entity> ignored_;
    std::map<uint64_t, Heard> heard_;
    glm::vec3 listener_{0.0f};
    float tail_ = 1.0f;  // makes up for bounces that were not followed
    float seconds_ = 0.0f;
    int checks_ = 0;  // of each kind for each sound in this tick
    uint64_t tick_ = 0;
    uint32_t random_ = 1;
    bool known_ = false;
};

}  // namespace kiln
