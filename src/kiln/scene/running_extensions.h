#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/extension.h"
#include "kiln/scene/extension_values.h"
#include "kiln/scene/extensions.h"
#include "kiln/scene/world.h"

namespace kiln {

// Something that extensions have for scripts.
struct ExtensionEvent {
    std::string function;
    bool everyone = false;
    Entity entity;
    kiln_value value{};
};
struct ExtensionEvents {
    std::vector<ExtensionEvent> events;
    ValueStore values;  // what the events point to
};

// What a kiln_surface points to.
struct MeshSurface {
    std::string name;
    std::vector<glm::vec3> points;
    std::vector<uint32_t> corners;
    std::vector<uint32_t> bones;
    std::vector<float> weights;
};

// The bones and blend shapes of the entities in a game. The simulation has them.
class Poses {
public:
    virtual ~Poses() = default;

    // Valid for as long as the game runs. Null if nothing in the mesh of the entity can move.
    virtual const kiln_model* model(Entity entity) = 0;
    // Only for an entity with a model, and with space for all that it has, or null.
    virtual void read(Entity entity, kiln_transform* bones, float* shapes) = 0;
    virtual void write(Entity entity, const kiln_transform* bones, const float* shapes) = 0;

    // Animations by the names that an animator uses. For an entity with a model too.
    virtual Result<kiln_clip> clip(Entity entity, const std::string& animation) = 0;
    // Only for an animation that clip() has found.
    virtual void read_at(Entity entity, const std::string& animation, double seconds,
                         kiln_transform* bones, float* shapes) = 0;

    // What its animator plays. Returns false without one.
    virtual bool playing(Entity entity, kiln_playing& playing) = 0;

    // Any mesh.
    virtual Result<std::vector<MeshSurface>> surfaces(Entity entity) = 0;
};

// The sounds of a game. Audio has them.
class Sounds {
public:
    // Samples per second that a stream can be fed with.
    static constexpr uint32_t kMinRate = 8000;
    static constexpr uint32_t kMaxRate = 192000;

    virtual ~Sounds() = default;

    // Returns false if the entity plays nothing. The clip is valid until the sounds change.
    virtual bool playing(Entity entity, kiln_sound& sound) = 0;
    // These return false if the sound is over.
    virtual bool samples(uint64_t id, int64_t first, float* samples, size_t frames) = 0;
    virtual bool feed(uint64_t id, const float* samples, size_t frames) = 0;
    virtual bool finish(uint64_t id) = 0;
    // 0 if the entity cannot play anything.
    virtual Result<uint64_t> stream(const World& world, Entity entity, uint32_t rate,
                                    uint32_t channels) = 0;
};

// The bodies and joints of a game. Physics has them. Bodies and joints are known by their numbers.
// False, 0, and nothing mean that something is gone. All numbers must be finite.
class Bodies {
public:
    virtual ~Bodies() = default;

    // Without this, there are no contacts, which saves time.
    virtual void watch_contacts() = 0;

    virtual uint64_t body(Entity entity) = 0;
    virtual Result<uint64_t> add_body(const kiln_body& body) = 0;
    virtual bool remove_body(uint64_t body) = 0;
    virtual bool handle(uint64_t body, const kiln_handling& handling) = 0;
    virtual bool facts(uint64_t body, kiln_body_facts& facts) = 0;
    virtual bool read(uint64_t body, kiln_motion& motion) = 0;
    virtual bool write(uint64_t body, const kiln_motion& motion) = 0;
    virtual bool push(uint64_t body, const kiln_push& push) = 0;

    virtual Result<uint64_t> add_joint(const kiln_joint& joint) = 0;
    virtual bool remove_joint(uint64_t joint) = 0;
    virtual bool drive(uint64_t joint, const kiln_drive& drive) = 0;

    virtual bool ignore(uint64_t a, uint64_t b, bool ignored) = 0;
    // Valid until the next step.
    virtual const std::vector<kiln_contact>& contacts(uint64_t body) = 0;
    virtual bool ray(glm::vec3 from, glm::vec3 to, const kiln_filter* filter, kiln_hit& hit) = 0;
    virtual Result<bool> sweep(const kiln_solid& solid, glm::vec3 position, glm::quat rotation,
                               glm::vec3 motion, const kiln_filter* filter, kiln_hit& hit) = 0;
    virtual kiln_walked walk(const kiln_walk& walk, float dt, const kiln_filter* filter) = 0;
    virtual Result<std::vector<kiln_hit>> overlap(const kiln_solid& solid, glm::vec3 position,
                                                  glm::quat rotation,
                                                  const kiln_filter* filter) = 0;
};

// The extensions of a game that runs. Each has its own state, which begins at the first tick and
// ends with this object.
class RunningExtensions {
public:
    // Without extensions, it does nothing. The world must outlive this object.
    RunningExtensions(std::shared_ptr<const Extensions> extensions, World& world, uint32_t seed);
    // Must be called before the first tick.
    void connect(Poses& poses, Sounds& sounds, Bodies& bodies);
    ~RunningExtensions();

    RunningExtensions(const RunningExtensions&) = delete;
    RunningExtensions& operator=(const RunningExtensions&) = delete;

    // Starts extensions that are new, tells them about a new scene, and gives them what their
    // threads have sent. Then runs the steps for the start of a tick.
    void begin_tick(uint64_t tick, double seconds, double dt, Errors& errors);
    void run_steps(int32_t place, Errors& errors);
    void scene_changed() { new_scene_ = true; }

    // Calls a Lua function of an extension, by its place in the list. Without an error, the answer
    // is valid until the same extension is called again.
    Result<kiln_value> call(size_t extension, size_t function,
                            const std::vector<kiln_value>& given);

    // What was sent to scripts since the last call.
    ExtensionEvents take_events();
    std::vector<std::string> take_log();
    const Extensions* extensions() const { return extensions_.get(); }

private:
    template <typename Call>
    void enter(kiln_context& context, Errors& errors, Call&& call);

    std::shared_ptr<const Extensions> extensions_;
    // Before the contexts, which use them.
    ExtensionEvents events_;
    std::vector<std::string> log_;
    std::vector<std::unique_ptr<kiln_context>> contexts_;
    bool started_ = false;
    bool new_scene_ = true;
};

// The part of the interface that works while a game runs.
void add_running_calls(kiln_core& core);
const kiln_pose& pose_calls();
const kiln_animation& animation_calls();
const kiln_mesh& mesh_calls();
const kiln_audio& audio_calls();
const kiln_physics& physics_calls();

}  // namespace kiln
