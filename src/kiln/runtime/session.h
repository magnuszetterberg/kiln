#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kiln/platform/local_socket.h"
#include "kiln/runtime/capturer.h"
#include "kiln/sim/live_reload.h"
#include "kiln/sim/simulation.h"

namespace kiln {

// A running game that takes commands from `kiln send`. Changed files are loaded again before each
// command. A mistake in a script pauses the game instead of ending it.
class Session {
public:
    // Fails if the project is already running with --listen.
    static Result<std::unique_ptr<Session>> open(std::filesystem::path root,
                                                 const ProjectSettings& settings, std::string gpu,
                                                 Simulation& simulation);

    // Answers what others ask, for at most this long if nobody does.
    void serve(std::chrono::milliseconds wait);

    // Runs commands, one per line, and returns a JSON object for each. Stops at the first that
    // fails.
    std::string answer(const std::string& commands);

    // Loads changed files, and adds what happened to the log.
    void reload();
    void add_log(std::vector<std::string> lines);
    // Takes over the problems of a tick, and pauses the game.
    void stop_for(Errors& errors);

    bool paused() const { return paused_; }
    bool quit() const { return quit_; }

    // One line for each command, for the documentation.
    static std::vector<std::pair<std::string, std::string>> commands();
    // The arguments of `kiln send` as lines for answer(). Each is a command, but a single command
    // may also come without quotes, such as step 60.
    static std::string to_lines(const std::vector<std::string>& arguments);

private:
    using Arguments = std::vector<std::string>;
    using Handler = Json (Session::*)(const Arguments&, const std::string& rest, Errors&);
    struct Command {
        const char* name;
        const char* usage;
        const char* doc;
        size_t min_arguments;
        size_t max_arguments;
        Handler run;
    };
    static const std::vector<Command>& command_list();

    Session(std::filesystem::path root, const ProjectSettings& settings, std::string gpu,
            Simulation& simulation);
    Json run(const std::string& line, Errors& errors);
    bool tick(Errors& errors);
    Entity find(const std::string& name, Errors& errors);

    Json step(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json until(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json input(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json list(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json show(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json lua(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json ui(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json sounds(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json visible(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json pick(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json capture(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json pause(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json resume(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json reset(const Arguments& arguments, const std::string& rest, Errors& errors);
    Json stop(const Arguments& arguments, const std::string& rest, Errors& errors);

    std::filesystem::path root_;
    ProjectSettings settings_;
    Simulation& simulation_;
    Capturer capturer_;
    std::unique_ptr<LiveReload> live_;
    std::unique_ptr<LocalServer> server_;
    std::string first_scene_;
    std::vector<std::string> log_;
    std::vector<std::string> taps_;  // keys to release after the next tick
    bool paused_ = false;
    bool mistake_ = false;  // the reason for the pause
    bool quit_ = false;
};

// Where a running project listens.
std::filesystem::path session_address(const std::filesystem::path& root);

}  // namespace kiln
