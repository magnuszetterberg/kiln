#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <vector>

#include "kiln/scene/world.h"

namespace kiln {

// Moves the particles of all entities that have the component. They live in the world, so they
// stay behind when their entity moves, and also when it is destroyed.
class ParticleSystem {
public:
    explicit ParticleSystem(World& world) : world_(world) {}

    // Adds this many particles at once with the next update.
    void emit(Entity entity, int count);
    void update(float dt);

private:
    struct Particle {
        glm::vec3 position;
        glm::vec3 velocity;
        float age;
        float life;
        uint32_t seed;
    };
    struct Emitter {
        Entity entity;
        Particles settings;
        std::vector<Particle> particles;
        glm::vec3 position{0.0f};  // in the last tick
        bool placed = false;
        float waiting = 0.0f;  // part of a particle that is still to come
        int burst = 0;
    };

    float random();
    void add(Emitter& emitter, const glm::mat4& matrix, glm::vec3 velocity, float along, float dt);
    void show(const Emitter& emitter, float dt);

    World& world_;
    std::map<uint64_t, Emitter> emitters_;
    uint32_t state_ = 0x9E3779B9;
};

}  // namespace kiln
