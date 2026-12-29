#include "kiln/runtime/session.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <sstream>
#include <type_traits>
#include <utility>

#include "kiln/core/text.h"
#include "kiln/platform/folders.h"
#include "kiln/render/scene_queries.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kDefaultLimit = 3600;
constexpr size_t kMaxLog = 200;

template <typename Number>
bool parse(const std::string& text, Number& value) {
    const char* end = text.data() + text.size();
    std::from_chars_result result{};
    if constexpr (std::is_floating_point_v<Number>) {
        result = decimal_from_chars(text.data(), end, value);
    } else {
        result = std::from_chars(text.data(), end, value);
    }
    return result.ec == std::errc() && result.ptr == end;
}

Json whole(glm::vec2 low, glm::vec2 high) {
    const auto round = [](float value) { return static_cast<int>(std::lround(value)); };
    return Json::array({round(low.x), round(low.y), round(high.x - low.x), round(high.y - low.y)});
}

}  // namespace

fs::path session_address(const fs::path& root) {
    // Socket paths must be short, so the project is a number (FNV-1a).
    std::error_code error;
    const std::string path = fs::weakly_canonical(root, error).generic_string();
    uint64_t hash = 14695981039346656037ull;
    for (const char letter : path) {
        hash = (hash ^ static_cast<unsigned char>(letter)) * 1099511628211ull;
    }
    char name[40];
    std::snprintf(name, sizeof(name), "kiln-%016llx.sock", static_cast<unsigned long long>(hash));
    return runtime_folder() / name;
}

const std::vector<Session::Command>& Session::command_list() {
    static const std::vector<Command> list = {
        {"step", "step [ticks]", "Advance the game, by 1 tick if there is no number", 0, 1,
         &Session::step},
        {"until", "until <Lua expression>",
         "Advance until this is true, for example until shared.score > 10. Gives up after 3600 "
         "ticks",
         1, SIZE_MAX, &Session::until},
        {"press", "press <key>", "Hold a key or button. release <key> lets go", 1, 1,
         &Session::input},
        {"release", "release <key>", "Let go of a key or button", 1, 1, &Session::input},
        {"tap", "tap <key>", "Press a key for one tick, which starts with the next step", 1, 1,
         &Session::input},
        {"axis", "axis <name> <value>", "Move a stick or trigger, from -1 to 1", 2, 2,
         &Session::input},
        {"mouse", "mouse <x> <y>", "Move the mouse", 2, 2, &Session::input},
        {"type", "type <text>", "Type into the text_input that was clicked", 1, SIZE_MAX,
         &Session::input},
        {"click", "click <button entity>", "Click a button of the UI in the next step", 1, SIZE_MAX,
         &Session::input},
        {"list", "list", "All entities with the names of their components", 0, 0, &Session::list},
        {"show", "show <entity> [component]", "Current values of an entity", 1, 2, &Session::show},
        {"lua", "lua <code>",
         "Run Lua that can use everything scripts can, and print the result. For example lua "
         "world.find(\"car\").transform.position",
         1, SIZE_MAX, &Session::lua},
        {"ui", "ui", "Visible UI with text and bounds", 0, 0, &Session::ui},
        {"sounds", "sounds", "Sounds with their state and volume", 0, 0, &Session::sounds},
        {"visible", "visible",
         "Entities in front of the camera, nearest first, with their distance and their bounds on "
         "the screen as [x, y, width, height]",
         0, 0, &Session::visible},
        {"pick", "pick <x> <y>", "The entity at a pixel, and where in the world that is", 2, 2,
         &Session::pick},
        {"capture", "capture <file> [target] [WxH] [x,y,width,height]",
         "Save a picture, or only the given part of it", 1, 4, &Session::capture},
        {"pause", "pause", "Let a game in a window stand still, so that step works", 0, 0,
         &Session::pause},
        {"resume", "resume",
         "Go on after pause. After a mistake in a script, correcting the file is enough", 0, 0,
         &Session::resume},
        {"reset", "reset [scene]", "Start again from tick 0, with this scene or the first one", 0,
         1, &Session::reset},
        {"quit", "quit", "End the game", 0, 0, &Session::stop},
    };
    return list;
}

std::vector<std::pair<std::string, std::string>> Session::commands() {
    std::vector<std::pair<std::string, std::string>> result;
    for (const Command& command : command_list()) result.emplace_back(command.usage, command.doc);
    return result;
}

std::string Session::to_lines(const std::vector<std::string>& arguments) {
    const auto command = [](const std::string& name) {
        const std::vector<Command>& list = command_list();
        return std::find_if(list.begin(), list.end(),
                            [&](const Command& each) { return each.name == name; });
    };
    const auto none = command_list().end();
    const bool words = std::none_of(arguments.begin(), arguments.end(), [](const auto& argument) {
        return argument.find(' ') != std::string::npos;
    });
    bool single = false;
    if (words && arguments.size() > 1) {
        const auto first = command(arguments[0]);
        single = first != none && (first->min_arguments > 0 || command(arguments[1]) == none);
    }
    std::string lines;
    for (const std::string& argument : arguments) lines += argument + (single ? ' ' : '\n');
    return lines;
}

Session::Session(fs::path root, const ProjectSettings& settings, std::string gpu,
                 Simulation& simulation)
    : root_(std::move(root)),
      settings_(settings),
      simulation_(simulation),
      capturer_(root_, settings, std::move(gpu)),
      live_(std::make_unique<LiveReload>(root_, simulation)),
      first_scene_(simulation.scene()) {}

Result<std::unique_ptr<Session>> Session::open(fs::path root, const ProjectSettings& settings,
                                               std::string gpu, Simulation& simulation) {
    auto server = LocalServer::open(session_address(root));
    if (!server.ok()) return server.error();
    std::unique_ptr<Session> session(
        new Session(std::move(root), settings, std::move(gpu), simulation));
    session->server_ = std::move(server.value());
    session->reload();
    return session;
}

void Session::serve(std::chrono::milliseconds wait) {
    server_->serve(wait, [this](const std::string& question) { return answer(question); });
}

void Session::add_log(std::vector<std::string> lines) {
    log_.insert(log_.end(), std::make_move_iterator(lines.begin()),
                std::make_move_iterator(lines.end()));
    // Nobody may ask for a long time.
    if (log_.size() > kMaxLog) {
        log_.erase(log_.begin(), log_.end() - static_cast<std::ptrdiff_t>(kMaxLog));
    }
}

void Session::reload() {
    std::vector<std::string> messages = live_->update();
    // If the mistake is still there, the next tick finds it again.
    if (mistake_ && !messages.empty()) paused_ = mistake_ = false;
    add_log(std::move(messages));
}

void Session::stop_for(Errors& errors) {
    for (const Error& error : std::exchange(errors, {})) add_log({to_string(error)});
    paused_ = mistake_ = true;
}

std::string Session::answer(const std::string& commands) {
    std::string reply;
    std::istringstream lines(commands);
    for (std::string line; std::getline(lines, line);) {
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
        reload();
        Errors errors;
        Json result = run(line, errors);
        add_log(simulation_.take_log());
        add_log(capturer_.take_messages());
        Json object = {{"ok", errors.empty()}, {"tick", simulation_.tick()}};
        if (!result.is_null()) object["result"] = std::move(result);
        if (!log_.empty()) object["log"] = std::exchange(log_, {});
        for (const Error& error : errors) object["errors"].push_back(to_string(error));
        reply += object.dump() + "\n";
        if (!errors.empty()) break;
    }
    return reply;
}

Json Session::run(const std::string& line, Errors& errors) {
    std::istringstream words(line);
    std::string name;
    words >> name;
    std::string rest;
    std::getline(words >> std::ws, rest);
    while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back())) != 0) {
        rest.pop_back();
    }
    std::vector<std::string> names;
    for (const Command& command : command_list()) {
        names.emplace_back(command.name);
        if (name != command.name) continue;
        Arguments arguments;
        std::istringstream split(rest);
        for (std::string word; split >> word;) arguments.push_back(word);
        if (arguments.size() < command.min_arguments || arguments.size() > command.max_arguments) {
            errors.push_back(
                {"this command is written differently", "usage: " + std::string(command.usage)});
            return {};
        }
        if (command.run == &Session::input) return input(arguments, line, errors);
        return (this->*command.run)(arguments, rest, errors);
    }
    errors.push_back({"there is no command \"" + name + "\"", suggest(name, names)});
    return {};
}

// Returns false if the game cannot go on.
bool Session::tick(Errors& errors) {
    simulation_.step(errors);
    for (const std::string& key : std::exchange(taps_, {})) simulation_.input().release(key);
    add_log(simulation_.take_log());
    if (simulation_.scripts().quit()) quit_ = true;
    return errors.empty() && !quit_;
}

Entity Session::find(const std::string& name, Errors& errors) {
    World& world = simulation_.world();
    const Entity entity = world.find(name);
    if (!world.alive(entity)) {
        errors.push_back({"there is no entity \"" + name + "\"", suggest(name, world.names())});
    }
    return entity;
}

Json Session::step(const Arguments& arguments, const std::string&, Errors& errors) {
    uint32_t count = 1;
    if (!arguments.empty() && !parse(arguments[0], count)) {
        errors.push_back({"step needs a whole number", "for example step 60"});
        return {};
    }
    for (uint32_t i = 0; i < count && tick(errors); ++i) {
    }
    return {};
}

Json Session::until(const Arguments&, const std::string& rest, Errors& errors) {
    for (uint32_t i = 0; i < kDefaultLimit; ++i) {
        const Json value = simulation_.scripts().evaluate(rest, errors);
        if (!errors.empty()) return {};
        if (!value.is_null() && value != Json(false)) return value;
        if (!tick(errors)) return {};
    }
    errors.push_back({"this was still not true after " + std::to_string(kDefaultLimit) + " ticks",
                      "check the expression with the lua command"});
    return {};
}

Json Session::input(const Arguments& arguments, const std::string& line, Errors& errors) {
    // Same words as in an input file, which start with the tick.
    const InputScript script = InputScript::parse("0 " + line, "", errors);
    if (!errors.empty()) {
        for (Error& error : errors) error.line = 0;
        return {};
    }
    script.apply(0, simulation_.input());
    if (line.find("tap") == line.find_first_not_of(" \t")) taps_.push_back(arguments[0]);
    return {};
}

Json Session::list(const Arguments&, const std::string&, Errors&) {
    const World& world = simulation_.world();
    Json result = Json::object();
    for (const Entity entity : world.entities()) {
        Json names = Json::array();
        for (const ComponentType& type : *world.component_types()) {
            if (world.get(type, entity) != nullptr) names.push_back(type.layout.name);
        }
        result[world.name(entity)] = std::move(names);
    }
    return result;
}

Json Session::show(const Arguments& arguments, const std::string&, Errors& errors) {
    const World& world = simulation_.world();
    const Entity entity = find(arguments[0], errors);
    if (!errors.empty()) return {};
    Json result = Json::object();
    for (const ComponentType& type : *world.component_types()) {
        const void* component = world.get(type, entity);
        if (component == nullptr) continue;
        if (arguments.size() == 1) {
            result[type.layout.name] = write_struct(type.layout, component);
        } else if (type.layout.name == arguments[1]) {
            // Shows defaults too, so the answer is complete.
            for (const Field& field : type.layout.fields) {
                result[field.name] = field.write(component);
            }
            return result;
        }
    }
    if (arguments.size() == 2) {
        errors.push_back({"\"" + arguments[0] + "\" has no component \"" + arguments[1] + "\"",
                          "use show without a component to see all"});
        return {};
    }
    if (const Entity parent = world.parent(entity); world.alive(parent)) {
        result["parent"] = world.name(parent);
    }
    return result;
}

Json Session::lua(const Arguments&, const std::string& rest, Errors& errors) {
    return simulation_.scripts().evaluate(rest, errors);
}

Json Session::ui(const Arguments&, const std::string&, Errors&) {
    return simulation_.ui().describe(simulation_.world());
}

Json Session::sounds(const Arguments&, const std::string&, Errors&) {
    return simulation_.audio().describe(simulation_.world());
}

Json Session::visible(const Arguments&, const std::string&, Errors& errors) {
    World& world = simulation_.world();
    const PictureArea area = capturer_.default_area();
    const glm::vec2 screen(area.size);
    const glm::vec2 corner(area.corner);
    const RenderScene scene = capturer_.scene(world, simulation_.ui(), screen, errors);
    if (!errors.empty()) return {};
    Json result = Json::object();
    for (const VisibleEntity& found : visible_entities(scene, screen)) {
        result[world.name(found.entity)] = {
            {"distance", number_to_json(found.distance)},
            {"bounds", whole(found.low + corner, found.high + corner)}};
    }
    return result;
}

Json Session::pick(const Arguments& arguments, const std::string&, Errors& errors) {
    World& world = simulation_.world();
    glm::vec2 pixel(0.0f);
    if (!parse(arguments[0], pixel.x) || !parse(arguments[1], pixel.y)) {
        errors.push_back({"pick needs two numbers", "for example pick 640 360"});
        return {};
    }
    const PictureArea area = capturer_.default_area();
    const glm::vec2 screen(area.size);
    const glm::vec2 corner(area.corner);
    const RenderScene scene = capturer_.scene(world, simulation_.ui(), screen, errors);
    if (!errors.empty()) return {};
    const auto found = pick_entity(scene, screen, pixel - corner);
    if (!found) return "nothing";
    return {{"entity", world.name(found->entity)},
            {"point", ValueTraits<glm::vec3>::write(found->point)},
            {"distance", number_to_json(found->distance)}};
}

Json Session::capture(const Arguments& arguments, const std::string&, Errors& errors) {
    Capturer::Request request;
    // The reply says where it is, because `kiln send` may run in another folder.
    request.file = fs::absolute(arguments[0]).generic_string();
    for (size_t i = 1; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (parse_size(argument, request.width, request.height)) continue;
        if (!parse_crop(argument, request.crop)) request.target = argument;
    }
    return capturer_.capture(simulation_.world(), simulation_.ui(), request, errors);
}

Json Session::pause(const Arguments&, const std::string&, Errors&) {
    paused_ = true;
    return {};
}

Json Session::resume(const Arguments&, const std::string&, Errors&) {
    paused_ = mistake_ = false;
    return {};
}

Json Session::reset(const Arguments& arguments, const std::string&, Errors& errors) {
    const std::string scene = arguments.empty() ? first_scene_ : arguments[0];
    auto world = load_scene(root_, root_ / scene, errors, simulation_.world().component_types());
    if (!errors.empty()) return {};
    simulation_.restart(std::move(world), scene);
    live_ = std::make_unique<LiveReload>(root_, simulation_);
    reload();
    taps_.clear();
    return {};
}

Json Session::stop(const Arguments&, const std::string&, Errors&) {
    quit_ = true;
    return {};
}

}  // namespace kiln
