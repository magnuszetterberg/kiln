#pragma once

#include <cstdint>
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

// The bones and blend shapes of the entities in a game. The simulation has them.
class Poses {
public:
    virtual ~Poses() = default;

    // Valid for as long as the game runs. Null if nothing in the mesh of the entity can move.
    virtual const kiln_model* model(Entity entity) = 0;
    // Only for an entity with a model, and with space for all that it has, or null.
    virtual void read(Entity entity, kiln_transform* bones, float* shapes) = 0;
    virtual void write(Entity entity, const kiln_transform* bones, const float* shapes) = 0;
};

// The extensions of a game that runs. Each has its own state, which begins at the first tick and
// ends with this object.
class RunningExtensions {
public:
    // Without extensions, it does nothing. The world must outlive this object.
    RunningExtensions(std::shared_ptr<const Extensions> extensions, World& world, uint32_t seed);
    // Must be called before the first tick.
    void set_poses(Poses* poses);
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

}  // namespace kiln
