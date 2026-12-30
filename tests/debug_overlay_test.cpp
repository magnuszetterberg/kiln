#include "kiln/runtime/debug_overlay.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <memory>

#include "kiln/scene/view_keys.h"

namespace {

struct Viewer {
    explicit Viewer(const kiln::ProjectSettings& settings = {}, bool has_wires = true)
        : overlay(settings, has_wires) {
        camera = glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3));
    }

    // One frame. Returns what would be drawn.
    kiln::RenderScene frame(float seconds = 0.1f) {
        overlay.update(game, camera, seconds);
        kiln::RenderScene scene;
        scene.camera_world = camera;
        scene.ui.resize(1);  // of the game
        overlay.apply(
            scene, ui, seconds, {1.0, 2.0, 3.0},
            [&] {
                ++asked;
                return std::vector<kiln::PassTiming>{{"lighting", 4.0f, 0.1f}};
            },
            errors);
        CHECK(errors.empty());
        return scene;
    }
    kiln::Input& input() { return overlay.input(game); }
    void tap(const char* key) {
        input().press(key);
        input().release(key);
        frame();
        game.end_tick();
    }

    kiln::DebugOverlay overlay;
    kiln::Input game;
    kiln::Ui ui{1280, 720};
    glm::mat4 camera;
    kiln::Errors errors;
    int asked = 0;  // for the timings of the GPU
};

}  // namespace

TEST_CASE("statistics only cost something while they are shown") {
    Viewer viewer;
    for (int i = 0; i < 20; ++i) CHECK(viewer.frame().ui.size() == 1);
    CHECK(viewer.asked == 0);
    viewer.tap("f3");
    size_t letters = 0;
    for (int i = 0; i < 20; ++i) letters = viewer.frame().ui.size();
    CHECK(letters > 100);
    CHECK(viewer.asked >= 3);
    CHECK(viewer.asked <= 5);
    viewer.tap("f3");
    CHECK(viewer.frame().ui.size() == 1);
}

TEST_CASE("the free camera starts where the game's camera is, and keeps keys from the game") {
    Viewer viewer;
    viewer.camera = glm::rotate(viewer.camera, glm::radians(90.0f), glm::vec3(0, 1, 0));
    viewer.game.press("w");
    viewer.tap("f4");
    REQUIRE(viewer.overlay.flying());
    CHECK_FALSE(viewer.game.down("w"));
    kiln::RenderScene scene = viewer.frame();
    CHECK(scene.ui.empty());
    for (int i = 0; i < 4; ++i) {
        CHECK(glm::length(scene.camera_world[i] - viewer.camera[i]) < 1e-5f);
    }

    // Looks toward -X, so forward goes there, at 5 meters per second.
    viewer.input().press("w");
    CHECK_FALSE(viewer.game.down("w"));
    scene = viewer.frame(0.2f);
    CHECK(glm::length(glm::vec3(scene.camera_world[3]) - glm::vec3(0, 2, 3)) < 1e-5f);

    // Dragging to the right by 90 degrees at 0.004 radians per pixel looks toward -Z.
    viewer.input().release("w");
    viewer.input().press("mouse_left");
    viewer.input().move_mouse({391.7f, -1.0f});  // from -1, -1
    // Over a few milliseconds, so not all of it at once.
    scene = viewer.frame(0.01f);
    CHECK(scene.camera_world[2].x > 0.3f);
    CHECK(scene.camera_world[2].x < 0.9f);
    scene = viewer.frame();
    CHECK(glm::length(glm::vec3(scene.camera_world[2]) - glm::vec3(0, 0, 1)) < 0.001f);

    viewer.tap("f4");
    CHECK_FALSE(viewer.overlay.flying());
    CHECK(viewer.frame().camera_world == viewer.camera);
    CHECK_FALSE(viewer.game.down("mouse_left"));
}

TEST_CASE("view keys turn parts of the picture off and on again, and say so for a moment") {
    Viewer viewer;
    const auto shows = [&] { return viewer.frame(0.1f).ui.size() > 1; };
    CHECK_FALSE(shows());
    viewer.tap("f5");
    CHECK_FALSE(viewer.overlay.view().shadows);
    CHECK(shows());
    for (int i = 0; i < 25; ++i) viewer.frame(0.1f);
    CHECK_FALSE(shows());
    viewer.tap("f5");
    CHECK(viewer.overlay.view() == kiln::ViewOptions{});

    for (const char* key : {"f6", "f7", "f8", "f9", "f10"}) viewer.tap(key);
    const kiln::ViewOptions all_changed{true, false, false, true, false, false};
    CHECK(viewer.overlay.view() == all_changed);
    // A key that is held only counts once.
    viewer.input().press("f8");
    for (int i = 0; i < 5; ++i) viewer.frame();
    CHECK_FALSE(viewer.overlay.view().wireframe);
    viewer.input().release("f8");
    // They also work while flying.
    viewer.tap("f4");
    viewer.tap("f8");
    CHECK(viewer.overlay.view().wireframe);
    // The list stays until it is closed.
    viewer.tap("f1");
    for (int i = 0; i < 40; ++i) viewer.frame();
    CHECK(shows());
    viewer.tap("f1");
    CHECK_FALSE(shows());
}

TEST_CASE("projects choose their own view keys, and what they turned off stays off") {
    kiln::ProjectSettings settings;
    settings.view_keys = {{"shadows", {"b", "pad1_back"}}, {"textures", {}}};
    settings.actions = {{"jump", {"f6"}}, {"steer", {"-f9"}}};
    settings.bounced_light = false;
    const kiln::NamesByName keys = kiln::view_keys(settings);
    CHECK(keys.at("shadows") == std::vector<std::string>{"b", "pad1_back"});
    CHECK(keys.at("textures").empty());
    CHECK_FALSE(keys.contains("ambient_occlusion"));  // the game jumps with it
    CHECK_FALSE(keys.contains("reflections"));
    CHECK(keys.at("fullscreen") == std::vector<std::string>{"f11"});

    Viewer viewer(settings, false);
    for (const char* key : {"f5", "f6", "f7", "f8", "f9", "f10"}) viewer.tap(key);
    CHECK(viewer.overlay.view() == kiln::ViewOptions{});
    viewer.tap("pad1_back");
    CHECK_FALSE(viewer.overlay.view().shadows);
    // Letters are for the text while the player writes.
    viewer.game.set_typing(true);
    viewer.tap("b");
    CHECK_FALSE(viewer.overlay.view().shadows);
    viewer.game.set_typing(false);
    viewer.tap("b");
    CHECK(viewer.overlay.view().shadows);
}

TEST_CASE("mistakes in view_keys are reported") {
    kiln::ProjectSettings settings;
    settings.actions = {{"jump", {"space"}}};
    settings.view_keys = {{"shadow", {"f5"}},
                          {"textures", {"space"}},
                          {"statistics", {"f33"}},
                          {"wireframe", {"g"}},
                          {"reflections", {"g"}}};
    kiln::Errors errors;
    kiln::check_view_keys(settings, "project.json", errors);
    REQUIRE(errors.size() == 4);
    CHECK(errors[0].message == "view_keys: there is no \"shadow\"");
    CHECK(errors[0].hint.find("shadows") != std::string::npos);
    CHECK(errors[1].message == "view_keys: \"statistics\" uses \"f33\", which does not exist");
    CHECK(errors[2].message ==
          "view_keys: \"textures\" uses \"space\", which is also for \"jump\"");
    CHECK(errors[3].message ==
          "view_keys: \"wireframe\" uses \"g\", which is also for \"reflections\"");
}

TEST_CASE("plain materials keep glass and glow, but not images, and leave the UI alone") {
    kiln::RenderScene scene;
    scene.materials.resize(5);
    const auto image = std::make_shared<kiln::Texture>();
    using Slot = kiln::TexturedMaterial;
    for (kiln::TexturedMaterial& material : scene.materials) {
        material.base_color = glm::vec3(1, 0, 0);
        material.textures[Slot::kBaseColor] = image;
    }
    scene.materials[0].emissive = glm::vec3(3.0f);
    scene.materials[1].transparency = kiln::Transparency::kGlass;
    scene.materials[1].opacity = 0.2f;
    scene.materials[1].layers = {"a.material.json"};
    scene.materials[1].layer_materials[0] = 2;
    scene.materials[3].transparency = kiln::Transparency::kCutout;
    scene.instances.push_back({glm::mat4(1.0f), 0, 0});
    scene.instances.push_back({glm::mat4(1.0f), 0, 1});
    scene.instances.push_back({glm::mat4(1.0f), 0, 3});
    kiln::ViewOptions options;
    options.textures = false;
    kiln::apply_view(scene, options);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(scene.materials[i].textures[Slot::kBaseColor] == nullptr);
        CHECK(scene.materials[i].base_color == glm::vec3(0.8f));
    }
    CHECK(scene.materials[0].emissive == glm::vec3(3.0f));
    CHECK(scene.materials[1].transparency == kiln::Transparency::kGlass);
    CHECK(scene.materials[1].opacity == 0.2f);
    CHECK(scene.materials[3].transparency == kiln::Transparency::kNone);
    CHECK(scene.materials[4].textures[Slot::kBaseColor] == image);  // not of a mesh
}
