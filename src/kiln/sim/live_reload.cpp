#include "kiln/sim/live_reload.h"

#include <utility>

#include "kiln/core/text.h"
#include "kiln/platform/file_time.h"

namespace kiln {

namespace fs = std::filesystem;

LiveReload::LiveReload(fs::path root, Simulation& simulation)
    : root_(std::move(root)), simulation_(simulation), scripts_(files(".lua")) {
    // The first update notices that the scene is new, and learns what is in it.
}

LiveReload::Files LiveReload::files(std::string_view suffix) const {
    Files found;
    for (const std::string& path : files_with_suffix(root_, suffix)) {
        std::error_code error;
        const auto time = file_time(root_ / path, error);
        if (!error) found[path] = time;
    }
    return found;
}

LiveReload::Descriptions LiveReload::describe_scene(Errors& errors) const {
    Descriptions found;
    const auto world =
        load_scene(root_, root_ / scene_, errors, simulation_.world().component_types());
    if (!errors.empty()) return found;
    for (const Entity entity : world->entities()) {
        Description& description = found[world->name(entity)];
        description.components = Json::object();
        const Entity parent = world->parent(entity);
        if (world->alive(parent)) description.parent = world->name(parent);
        for (const ComponentType& type : *world->component_types()) {
            const void* component = world->get(type, entity);
            if (component == nullptr) continue;
            description.components[type.layout.name] = write_struct(type.layout, component);
        }
    }
    return found;
}

void LiveReload::change(Entity entity, const Json& before, const Json& after,
                        const std::string& name, Errors& errors) {
    World& world = simulation_.world();
    for (const auto& item : before.items()) {
        if (!after.contains(item.key()))
            world.remove(*world.find_component_type(item.key()), entity);
    }
    for (const auto& item : after.items()) {
        const ComponentType& type = *world.find_component_type(item.key());
        const Json old = before.value(item.key(), Json());
        if (old == item.value()) continue;
        void* component = world.get(type, entity);
        if (component == nullptr) component = world.add(type, entity);
        for (const Field& field : type.layout.fields) {
            const Json value = item.value().value(field.name, field.default_value);
            if (old.is_object() && old.value(field.name, field.default_value) == value) continue;
            const std::string problem = field.read(component, value);
            if (!problem.empty()) {
                errors.push_back({name + ": " + item.key() + "." + field.name + " " + problem});
            }
        }
    }
}

void LiveReload::apply(const Descriptions& wanted, Errors& errors) {
    World& world = simulation_.world();
    for (const auto& [name, description] : known_) {
        if (wanted.contains(name)) continue;
        if (const Entity entity = world.find(name); world.alive(entity)) world.destroy(entity);
    }
    const Json nothing = Json::object();
    std::vector<std::string> moved;
    for (const auto& [name, description] : wanted) {
        const auto old = known_.find(name);
        Entity entity = world.find(name);
        if (old == known_.end() && !world.alive(entity)) {
            entity = world.create(name).value();
            moved.push_back(name);
        } else if (!world.alive(entity)) {
            continue;  // the game has removed it
        } else if (old == known_.end() || old->second.parent != description.parent) {
            moved.push_back(name);
        }
        change(entity, old == known_.end() ? nothing : old->second.components,
               description.components, name, errors);
    }
    // Once all entities exist.
    for (const std::string& name : moved) {
        world.set_parent(world.find(name), world.find(wanted.at(name).parent));
    }
}

std::vector<std::string> LiveReload::update() {
    std::vector<std::string> messages;
    Errors errors;
    if (scene_ != simulation_.scene()) {
        scene_ = simulation_.scene();
        scenes_ = files(".json");
        known_ = describe_scene(errors);
        errors.clear();  // loading the scene has already reported them
    }

    Files scripts = files(".lua");
    for (const auto& [path, time] : scripts) {
        const auto old = scripts_.find(path);
        if (old != scripts_.end() && old->second == time) continue;
        const size_t problems = errors.size();
        if (simulation_.scripts().reload(path, errors) && errors.size() == problems) {
            messages.push_back("reloaded " + path);
        }
    }
    scripts_ = std::move(scripts);

    Files scenes = files(".json");
    bool changed = false;
    for (const auto& [path, time] : scenes) {
        const auto old = scenes_.find(path);
        const bool relevant = path == scene_ || path.ends_with(kPrefabSuffix);
        if (relevant && (old == scenes_.end() || old->second != time)) changed = true;
    }
    scenes_ = std::move(scenes);
    if (changed) {
        const size_t problems = errors.size();
        Descriptions wanted = describe_scene(errors);
        if (errors.size() == problems) {
            apply(wanted, errors);
            known_ = std::move(wanted);
            messages.push_back("reloaded " + scene_);
        }
    }
    for (const Error& error : errors) messages.push_back(to_string(error));
    return messages;
}

}  // namespace kiln
