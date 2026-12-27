#include "kiln/runtime/debug_overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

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

// Whether a key went down since the last frame. A tap can be shorter than a frame.
bool went_down(const Input& input, const char* key, bool& was_down) {
    const bool down = input.down(key) || input.pressed(key);
    const bool result = down && !was_down;
    was_down = down;
    return result;
}

}  // namespace

DebugOverlay::DebugOverlay() {
    const Entity panel = panel_.create("panel").value();
    UiBox& box = panel_.add<UiBox>(panel);
    box.anchor = UiAnchor::kTopRight;
    box.x = -12.0f;
    box.y = 12.0f;
    box.stack = UiStack::kRow;
    box.gap = 16.0f;
    box.padding = 10.0f;
    box.opacity = 0.75f;
    box.corner_radius = 6.0f;
    const auto column = [&](const char* name, TextAlign align) {
        const Entity entity = panel_.create(name).value();
        panel_.set_parent(entity, panel);
        panel_.add<UiBox>(entity);
        Text& text = panel_.add<Text>(entity);
        text.size = 14.0f;
        text.align = align;
        return entity;
    };
    names_ = column("names", TextAlign::kLeft);
    values_ = column("values", TextAlign::kRight);
}

void DebugOverlay::update(Input& game, const glm::mat4& camera, float seconds) {
    Input& keys = input(game);
    if (went_down(keys, "f3", show_was_down_)) shown_ = !shown_;
    if (went_down(keys, "f4", fly_was_down_)) {
        flying_ = !flying_;
        fly_was_down_ = false;  // The other input has not seen this key.
        show_was_down_ = false;
        if (flying_) {
            // The game must not go on with keys that it will not see released.
            game.release_all();
            position_ = camera[3];
            const glm::vec3 forward = -glm::normalize(glm::vec3(camera[2]));
            angles_ = {std::atan2(-forward.x, -forward.z), std::asin(forward.y)};
            last_mouse_ = game.mouse();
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

void DebugOverlay::fly(float seconds) {
    const Input& keys = own_input_;
    const glm::vec2 moved = keys.mouse() - last_mouse_;
    last_mouse_ = keys.mouse();
    if (keys.down("mouse_left") || keys.down("mouse_right")) {
        constexpr float kRadiansPerPixel = 0.004f;
        constexpr float kSteepest = 1.55f;
        angles_ -= moved * kRadiansPerPixel;
        angles_.y = std::clamp(angles_.y, -kSteepest, kSteepest);
    }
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
        if (shown_) write(scene, gpu());
        frames_ = 0;
        elapsed_ = 0.0f;
        sum_ = {};
    }
    if (!shown_) return;
    std::vector<std::string> no_images;
    const std::vector<UiQuad> panel = ui.draw(panel_, no_images, errors);
    scene.ui.insert(scene.ui.end(), panel.begin(), panel.end());
    scene.glyphs = &ui.atlas();
}

void DebugOverlay::write(const RenderScene& scene, const std::vector<PassTiming>& passes) {
    std::string names;
    std::string values;
    const auto line = [&](const std::string& name, const std::string& value) {
        names += (names.empty() ? "" : "\n") + name;
        values += (values.empty() ? "" : "\n") + value;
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
    panel_.get<Text>(names_)->value = names;
    panel_.get<Text>(values_)->value = values;
}

}  // namespace kiln
