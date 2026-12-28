#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/audio/audio.h"
#include "kiln/core/json.h"
#include "kiln/scene/running_extensions.h"
#include "kiln/scene/world.h"
#include "kiln/sim/animations.h"
#include "kiln/sim/input.h"
#include "kiln/sim/messenger.h"
#include "kiln/sim/particles.h"
#include "kiln/sim/physics.h"

namespace kiln {

// Runs the Lua script of every entity that has one. Each entity gets its own global variables.
class Scripts {
public:
    // Everything passed in must outlive this object.
    Scripts(World& world, Physics& physics, Animations& animations, ParticleSystem& particles,
            Audio& audio, const Input& input, RunningExtensions& extensions,
            std::filesystem::path root, uint32_t seed);
    ~Scripts();

    Scripts(const Scripts&) = delete;
    Scripts& operator=(const Scripts&) = delete;

    struct Moment {
        uint64_t tick = 0;
        float tick_length = 0.0f;
        float dt = 0.0f;  // the same, unless the game runs in slow motion
        double seconds = 0.0;
    };
    // Starts scripts that are new, then calls update(dt) on all of them.
    void update(const Moment& moment, Errors& errors);
    // How fast the game should run, from time.scale. 1 is normal.
    float time_scale() const;
    // Calls on_collision(other, point, speed) on both entities.
    void collide(const Contact& contact, Errors& errors);

    // Calls on_animation_event(name), or on_animation_end(animation).
    void animate(const Animations::Event& event, Errors& errors);

    // Calls functions such as on_face_smile(value) for what extensions have sent.
    void send(const ExtensionEvents& events, Errors& errors);

    // The scene that a script asked for since the last call, or an empty string.
    std::string take_scene_request();
    // What earlier runs of the game have saved, as an object.
    void set_saved(Json saved);
    // Everything that is saved, if a script has changed it since the last call.
    std::optional<Json> take_saved();
    // Whether a script has ended the game.
    bool quit() const;

    // Calls a function such as on_click(element) in the script of a UI element, or of its nearest
    // parent that has one.
    void notify(Entity element, const char* function, Errors& errors);

    // Runs a changed file again in every entity that uses it. Their global variables keep their
    // values, unless the file sets them outside of functions, and start() is not called again.
    // With a mistake in the file, the old version stays. Returns whether any entity uses it.
    bool reload(const std::string& path, Errors& errors);

    // Runs a line of Lua that comes from outside the game, and returns its result. Global variables
    // that it sets are there for the next line. Entities are returned as their names.
    Json evaluate(const std::string& code, Errors& errors);

    // Calls one function of a test file. Tests can use everything scripts can, plus step, press,
    // release, tap, and expect. step advances the game by one tick.
    void run_test(const std::string& path, const std::string& function,
                  const std::function<void(Errors&)>& step, Input& keys, Errors& errors);

    // Connects the ros functions to another program. Without one, they do nothing. Pass
    // null before it is destroyed.
    void set_messenger(Messenger* messenger);
    // Passes a message on to the function that waits for this number.
    void receive(int number, const Json& message, Errors& errors);
    // Drops the functions that wait for messages, because their scripts are gone.
    void forget_messages();

    // Returns what scripts passed to log() since the last call.
    std::vector<std::string> take_log();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Finds syntax errors without running the script.
void check_script(const std::filesystem::path& root, const std::string& path, Errors& errors);

// The functions of a test file whose names start with test_, in alphabetical order.
std::vector<std::string> find_tests(const std::filesystem::path& root, const std::string& path,
                                    Errors& errors,
                                    const std::shared_ptr<const Extensions>& extensions = nullptr);

// Describes every function and value available to scripts.
Json scripting_schema();

}  // namespace kiln
