#include "kiln/runtime/debug_overlay.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

namespace {

struct Viewer {
    Viewer() { camera = glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3)); }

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
    scene = viewer.frame();
    CHECK(glm::length(glm::vec3(scene.camera_world[2]) - glm::vec3(0, 0, 1)) < 0.001f);

    viewer.tap("f4");
    CHECK_FALSE(viewer.overlay.flying());
    CHECK(viewer.frame().camera_world == viewer.camera);
    CHECK_FALSE(viewer.game.down("mouse_left"));
}
