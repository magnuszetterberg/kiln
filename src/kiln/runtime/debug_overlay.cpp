#include "kiln/runtime/debug_overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

#include "kiln/runtime/mouse_path.h"
#include "kiln/scene/view_keys.h"

namespace kiln {
namespace {

constexpr float kUpdateEvery = 0.5f;  // seconds
// Faster passes are not worth a line.
constexpr float kSmallestPass = 0.05f;

std::string format(const char* pattern, double value) {
    char text[64];
    std::snprintf(text, sizeof(text), pattern, value);
    return text;
}

std::string upper(std::string text) {
    for (char& letter : text) {
        if (letter >= 'a' && letter <= 'z') letter = static_cast<char>(letter - 'a' + 'A');
        if (letter == '_') letter = ' ';
    }
    return text;
}

constexpr float kSayFor = 2.0f;  // seconds

}  // namespace

DebugOverlay::Panel::Panel(UiAnchor anchor) {
    const Entity panel = world.create("panel").value();
    UiBox& box = world.add<UiBox>(panel);
    box.anchor = anchor;
    box.x = anchor == UiAnchor::kTopRight ? -12.0f : 12.0f;
    box.y = 12.0f;
    box.stack = UiStack::kRow;
    box.gap = 16.0f;
    box.padding = 10.0f;
    box.opacity = 0.75f;
    box.corner_radius = 6.0f;
    const auto column = [&](const char* name, TextAlign align) {
        const Entity entity = world.create(name).value();
        world.set_parent(entity, panel);
        world.add<UiBox>(entity);
        Text& text = world.add<Text>(entity);
        text.size = 14.0f;
        text.align = align;
        return entity;
    };
    names = column("names", TextAlign::kLeft);
    values = column("values", TextAlign::kRight);
}

void DebugOverlay::Panel::add(const std::string& name, const std::string& value) {
    // Values can be empty, but names cannot.
    const char* const next = new_names.empty() ? "" : "\n";
    new_names += next + name;
    new_values += next + value;
}

void DebugOverlay::Panel::finish() {
    world.get<Text>(names)->value = std::exchange(new_names, {});
    world.get<Text>(values)->value = std::exchange(new_values, {});
}

void DebugOverlay::Panel::draw(RenderScene& scene, Ui& ui, Errors& errors) const {
    std::vector<std::string> no_images;
    const std::vector<UiQuad> quads = ui.draw(world, no_images, errors);
    scene.ui.insert(scene.ui.end(), quads.begin(), quads.end());
    scene.glyphs = &ui.atlas();
}

DebugOverlay::DebugOverlay(const ProjectSettings& settings, bool has_wires)
    : keys_(view_keys(settings)),
      smoothing_(static_cast<double>(settings.mouse_smoothing) / 1000.0) {
    const std::string by_project = "off in project.json";
    if (!settings.ambient_occlusion) gone_["ambient_occlusion"] = by_project;
    if (!settings.bounced_light) gone_["bounced_light"] = by_project;
    if (!settings.screen_reflections || !settings.antialiasing) gone_["reflections"] = by_project;
    if (!has_wires) gone_["wireframe"] = "not on this GPU";
}

// A tap can be shorter than a frame.
bool DebugOverlay::went_down(const Input& input, const std::string& name) {
    const std::vector<std::string>& keys = keys_[name];
    const bool down = std::any_of(keys.begin(), keys.end(), [&](const std::string& key) {
        // Letters and digits are for the text while the player writes one.
        if (input.typing() && key.size() == 1) return false;
        return input.down(key) || input.pressed(key);
    });
    if (!down) {
        held_.erase(name);
        return false;
    }
    return held_.insert(name).second;
}

bool* DebugOverlay::option(const std::string& name) {
    if (name == "help") return &helps_;
    if (name == "statistics") return &shown_;
    if (name == "shadows") return &view_.shadows;
    if (name == "ambient_occlusion") return &view_.ambient_occlusion;
    if (name == "textures") return &view_.textures;
    if (name == "wireframe") return &view_.wireframe;
    if (name == "reflections") return &view_.reflections;
    if (name == "bounced_light") return &view_.bounced_light;
    return nullptr;
}

std::string DebugOverlay::state(const std::string& name) const {
    if (name == "help" || name == "fullscreen") return "";
    if (const auto found = gone_.find(name); found != gone_.end()) return found->second;
    if (name == "free_camera") return flying_ ? "on" : "off";
    return *const_cast<DebugOverlay*>(this)->option(name) ? "on" : "off";
}

void DebugOverlay::update(Input& game, const glm::mat4& camera, float seconds) {
    const Input& keys = input(game);
    say_until_ -= seconds;
    bool turns = false;
    for (const ViewKey& key : standard_view_keys()) {
        const std::string name = key.name;
        if (!went_down(keys, name)) continue;
        turns = turns || name == "free_camera";
        bool* const value = option(name);
        if (value != nullptr && !gone_.contains(name)) *value = !*value;
        // Of the others, everybody can see that they are on.
        if (value == nullptr || value == &helps_ || value == &shown_) continue;
        changed_ = name;
        say_until_ = kSayFor;
    }
    if (turns) {
        flying_ = !flying_;
        held_.clear();  // the other input has not seen these keys
        if (flying_) {
            start_flying(game, camera);
        } else {
            own_input_.release_all();
            own_input_.end_tick();
        }
        return;
    }
    if (flying_) {
        fly(seconds);
        own_input_.end_tick();
    }
}

void DebugOverlay::start_flying(Input& game, const glm::mat4& camera) {
    // The game must not go on with keys that it will not see released.
    game.release_all();
    position_ = camera[3];
    const glm::vec3 forward = -glm::normalize(glm::vec3(camera[2]));
    angles_ = {std::atan2(-forward.x, -forward.z), std::asin(forward.y)};
    own_input_.set_screen_corner(game.screen_corner());
    own_input_.move_mouse(game.mouse());
    last_mouse_ = game.mouse();
    to_turn_ = glm::vec2(0.0f);
}

void DebugOverlay::fly(float seconds) {
    const Input& keys = own_input_;
    if (keys.down("mouse_left") || keys.down("mouse_right")) to_turn_ += keys.mouse() - last_mouse_;
    last_mouse_ = keys.mouse();
    constexpr float kRadiansPerPixel = 0.004f;
    constexpr float kSteepest = 1.55f;
    const glm::vec2 turned =
        to_turn_ * static_cast<float>(smoothed_share(static_cast<double>(seconds), smoothing_));
    to_turn_ -= turned;
    angles_ -= turned * kRadiansPerPixel;
    angles_.y = std::clamp(angles_.y, -kSteepest, kSteepest);
    speed_ = std::clamp(speed_ * std::pow(1.25f, keys.value("wheel")), 0.1f, 1000.0f);
    const auto axis = [&](const char* more, const char* less) {
        return keys.value(more) - keys.value(less);
    };
    const glm::vec3 wish(axis("d", "a"), axis("e", "q"), axis("s", "w"));
    if (wish == glm::vec3(0.0f)) return;
    const glm::mat4 turn = glm::rotate(glm::rotate(glm::mat4(1.0f), angles_.x, glm::vec3(0, 1, 0)),
                                       angles_.y, glm::vec3(1, 0, 0));
    const float speed = speed_ * (keys.down("shift") ? 5.0f : 1.0f);
    position_ += glm::mat3(turn) * glm::normalize(wish) * speed * seconds;
}

void DebugOverlay::apply(RenderScene& scene, Ui& ui, float seconds, const Times& times,
                         const std::function<std::vector<PassTiming>()>& gpu, Errors& errors) {
    if (flying_) {
        scene.camera_world = glm::rotate(
            glm::rotate(glm::translate(glm::mat4(1.0f), position_), angles_.x, glm::vec3(0, 1, 0)),
            angles_.y, glm::vec3(1, 0, 0));
        // The game's menus would be in the way.
        scene.ui.clear();
    }
    ++frames_;
    elapsed_ += seconds;
    sum_.simulate += times.simulate;
    sum_.collect += times.collect;
    sum_.render += times.render;
    if (elapsed_ >= kUpdateEvery) {
        if (shown_) write_statistics(scene, gpu());
        frames_ = 0;
        elapsed_ = 0.0f;
        sum_ = {};
    }
    apply_view(scene, view_);
    if (shown_) statistics_.draw(scene, ui, errors);
    if (helps_ || say_until_ > 0.0f) {
        write_keys();
        list_.draw(scene, ui, errors);
    }
}

void DebugOverlay::write_keys() {
    for (const ViewKey& key : standard_view_keys()) {
        const auto found = keys_.find(key.name);
        if (found == keys_.end() || found->second.empty()) continue;
        if (!helps_ && changed_ != key.name) continue;
        std::string names;
        for (const std::string& name : found->second) {
            names += (names.empty() ? "" : ", ") + upper(name);
        }
        list_.add(names + "  " + key.label, state(key.name));
    }
    list_.finish();
}

void DebugOverlay::write_statistics(const RenderScene& scene,
                                    const std::vector<PassTiming>& passes) {
    const auto line = [&](const std::string& name, const std::string& value) {
        statistics_.add(name, value);
    };
    const double count = std::max(frames_, 1);
    line("Frames per second", format("%.0f", count / static_cast<double>(elapsed_)));
    line("CPU: game", format("%.2f ms", sum_.simulate / count));
    line("CPU: collecting", format("%.2f ms", sum_.collect / count));
    line("CPU: drawing", format("%.2f ms", sum_.render / count));
    float total = 0.0f;
    for (const PassTiming& pass : passes) total += pass.gpu_ms;
    line("GPU", format("%.2f ms", static_cast<double>(total)));
    for (const PassTiming& pass : passes) {
        if (pass.gpu_ms < kSmallestPass) continue;
        line("  " + std::string(pass.pass), format("%.2f ms", static_cast<double>(pass.gpu_ms)));
    }
    size_t meshes = scene.instances.size() + scene.grounds.size();
    for (const RenderScene::CopiedMesh& copies : scene.copies) {
        if (copies.places->cover() == nullptr) meshes += copies.places->count();
    }
    line("Meshes", std::to_string(meshes));
    line("Lights", std::to_string(scene.lights.size()));
    const glm::vec3 eye(scene.camera_world[3]);
    line(flying_ ? "Free camera at" : "Camera at",
         format("%.1f, ", static_cast<double>(eye.x)) +
             format("%.1f, ", static_cast<double>(eye.y)) +
             format("%.1f", static_cast<double>(eye.z)));
    if (flying_) line("Speed", format("%.1f m/s", static_cast<double>(speed_)));
    statistics_.finish();
}

}  // namespace kiln
