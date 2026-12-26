#include "kiln/sim/particles.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kiln {
namespace {

// Beyond this, one emitter adds no more. It keeps a mistake in a script from stopping the game.
constexpr size_t kMaxParticles = 4000;

uint64_t key_of(Entity entity) {
    return uint64_t{entity.index} << 32 | entity.generation;
}

}  // namespace

// From 0 to 1. Separate from the numbers of scripts, so that a new effect does not change a game.
float ParticleSystem::random() {
    state_ = state_ * 747796405u + 2891336453u;
    uint32_t word = ((state_ >> ((state_ >> 28) + 4)) ^ state_) * 277803737u;
    word = (word >> 22) ^ word;
    return static_cast<float>(word >> 8) / 16777216.0f;
}

void ParticleSystem::emit(Entity entity, int count) {
    if (world_.get<Particles>(entity) == nullptr) return;
    emitters_[key_of(entity)].burst += std::max(count, 0);
}

// Along is where between the last tick and this one it starts, from 0 to 1.
void ParticleSystem::add(Emitter& emitter, const glm::mat4& matrix, glm::vec3 velocity, float along,
                         float dt) {
    if (emitter.particles.size() >= kMaxParticles) return;
    const Particles& settings = emitter.settings;
    // Even over the part of a sphere that the spread covers, around -Z.
    const float widest = std::cos(glm::radians(settings.spread));
    const float z = glm::mix(widest, 1.0f, random());
    const float turn = 2.0f * std::numbers::pi_v<float> * random();
    const float side = std::sqrt(std::max(1.0f - z * z, 0.0f));
    const glm::vec3 local(side * std::cos(turn), side * std::sin(turn), -z);
    glm::mat3 axes(matrix);
    for (int i = 0; i < 3; ++i) axes[i] = glm::normalize(axes[i]);

    glm::vec3 offset(0.0f);
    if (settings.radius > 0.0f) {
        const float height = 2.0f * random() - 1.0f;
        const float angle = 2.0f * std::numbers::pi_v<float> * random();
        const float wide = std::sqrt(1.0f - height * height);
        offset = settings.radius * std::cbrt(random()) *
                 glm::vec3(wide * std::cos(angle), height, wide * std::sin(angle));
    }
    Particle particle;
    particle.velocity =
        axes * local * settings.speed * (0.6f + 0.8f * random()) + velocity * settings.inherit;
    particle.position = glm::mix(emitter.position, glm::vec3(matrix[3]), along) + offset;
    particle.age = (1.0f - along) * dt;
    particle.life = std::max(settings.life * (0.7f + 0.6f * random()), 0.01f);
    particle.seed = static_cast<uint32_t>(random() * 65536.0f);
    emitter.particles.push_back(particle);
}

void ParticleSystem::show(const Emitter& emitter, float dt) {
    if (emitter.particles.empty()) return;
    const Particles& settings = emitter.settings;
    SpriteBatch batch;
    batch.emitter = emitter.entity;
    batch.look = settings.look;
    batch.image = settings.image;
    batch.glow = settings.glow;
    for (const Particle& particle : emitter.particles) {
        const float t = std::min(particle.age / particle.life, 1.0f);
        Sprite sprite;
        sprite.position = particle.position;
        sprite.motion = particle.velocity * settings.stretch;
        sprite.size = glm::mix(settings.size, settings.end_size, std::sqrt(t));
        sprite.color = glm::mix(settings.color, settings.end_color, t);
        // Appears quickly, and leaves slowly.
        sprite.opacity = settings.opacity * std::min(t * 12.0f, 1.0f) * (1.0f - t) * (1.0f - t * t);
        sprite.seed = particle.seed;
        sprite.step = particle.velocity * std::min(dt, particle.age);
        batch.sprites.push_back(sprite);
    }
    world_.add_sprites(std::move(batch));
}

void ParticleSystem::update(float dt) {
    for (const Entity entity : world_.with<Particles>()) {
        Emitter& emitter = emitters_[key_of(entity)];
        emitter.entity = entity;
        emitter.settings = *world_.get<Particles>(entity);
        const glm::mat4 matrix = world_.world_matrix(entity);
        const glm::vec3 position(matrix[3]);
        if (!emitter.placed) emitter.position = position;
        emitter.placed = true;
        // While the game stands still, so do particles.
        glm::vec3 velocity = dt > 0.0f ? (position - emitter.position) / dt : glm::vec3(0.0f);
        // Something this fast was put elsewhere, and did not move there.
        constexpr float kFastest = 200.0f;
        if (glm::length(velocity) > kFastest) {
            velocity = glm::vec3(0.0f);
            emitter.position = position;
        }
        if (emitter.settings.emitting) emitter.waiting += emitter.settings.rate * dt;
        const int steady = static_cast<int>(emitter.waiting);
        emitter.waiting -= static_cast<float>(steady);
        for (int i = 0; i < steady; ++i) {
            add(emitter, matrix, velocity,
                (static_cast<float>(i) + 1.0f) / static_cast<float>(steady), dt);
        }
        for (int i = 0; i < std::min<int>(emitter.burst, kMaxParticles); ++i) {
            add(emitter, matrix, velocity, 1.0f, dt);
        }
        emitter.burst = 0;
        emitter.position = position;
    }
    world_.clear_sprites();
    for (auto it = emitters_.begin(); it != emitters_.end();) {
        Emitter& emitter = it->second;
        const float keep = std::exp(-emitter.settings.drag * dt);
        for (Particle& particle : emitter.particles) {
            particle.velocity.y -= 9.81f * emitter.settings.gravity * dt;
            particle.velocity *= keep;
            particle.position += particle.velocity * dt;
            particle.age += dt;
        }
        std::erase_if(emitter.particles,
                      [](const Particle& particle) { return particle.age >= particle.life; });
        show(emitter, dt);
        const Entity entity{static_cast<uint32_t>(it->first >> 32),
                            static_cast<uint32_t>(it->first)};
        const bool gone = emitter.particles.empty() && world_.get<Particles>(entity) == nullptr;
        it = gone ? emitters_.erase(it) : std::next(it);
    }
}

}  // namespace kiln
