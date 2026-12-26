#include "kiln/ui/ui.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

#include "kiln/scene/project.h"

namespace {

struct Screen {
    kiln::Entity add(const std::string& name, const kiln::UiBox& box, kiln::Entity parent = {}) {
        const kiln::Entity entity = world.create(name).value();
        world.add<kiln::UiBox>(entity) = box;
        world.set_parent(entity, parent);
        return entity;
    }
    void write(kiln::Entity entity, const std::string& value, float size = 20.0f) {
        kiln::Text& text = world.add<kiln::Text>(entity);
        text.value = value;
        text.size = size;
    }
    kiln::UiRect rect(kiln::Entity entity) {
        for (const kiln::UiElement& element : ui.layout(world)) {
            if (element.entity == entity) return element.rect;
        }
        FAIL("not visible: " << world.name(entity));
        return {};
    }
    std::vector<kiln::Entity> update() {
        kiln::Errors problems;
        const auto clicked = ui.update(world, input, problems);
        input.end_tick();
        failed = !problems.empty();
        return clicked;
    }

    std::vector<kiln::UiQuad> draw() { return ui.draw(world, images, errors); }

    kiln::World world;
    std::vector<std::string> images;
    kiln::Errors errors;
    kiln::Ui ui{800, 600};
    kiln::Input input;
    bool failed = false;
};

}  // namespace

TEST_CASE("anchors place elements, and the screen size scales them") {
    Screen screen;
    const auto corner = screen.add(
        "a",
        {.anchor = kiln::UiAnchor::kBottomRight, .x = -10, .y = -20, .width = 100, .height = 50});
    CHECK(screen.rect(corner).position == glm::vec2(690, 530));
    const auto child =
        screen.add("b", {.anchor = kiln::UiAnchor::kCenter, .width = 20, .height = 10}, corner);
    CHECK(screen.rect(child).position == glm::vec2(730, 550));
    screen.ui.set_screen({1600, 1200});
    CHECK(screen.rect(corner).position == glm::vec2(1380, 1060));
    CHECK(screen.rect(corner).size == glm::vec2(200, 100));
}

TEST_CASE("a column stacks its children and fits around them") {
    Screen screen;
    const auto column = screen.add("c", {.stack = kiln::UiStack::kColumn, .gap = 5, .padding = 10});
    const auto first = screen.add("1", {.width = 80, .height = 20}, column);
    const auto hidden = screen.add("h", {.width = 500, .height = 500, .visible = false}, column);
    const auto second = screen.add("2", {.height = 30, .fill_x = true}, column);
    CHECK(screen.rect(column).size == glm::vec2(100, 75));
    CHECK(screen.rect(first).position == glm::vec2(10, 10));
    CHECK(screen.rect(second).position == glm::vec2(10, 35));
    CHECK(screen.rect(second).size == glm::vec2(80, 30));
    CHECK(screen.ui.layout(screen.world).size() == 3);
    CHECK(screen.world.alive(hidden));
}

TEST_CASE("text decides its size and wraps at a fixed width") {
    Screen screen;
    const auto label = screen.add("t", {});
    screen.write(label, "one two three");
    const glm::vec2 line = screen.rect(label).size;
    CHECK(line.x > 60);
    screen.write(label, "one\ntwo");
    CHECK(screen.rect(label).size.y == doctest::Approx(2 * line.y).epsilon(0.05));
    screen.write(label, "one two three");
    screen.world.get<kiln::UiBox>(label)->width = line.x * 0.7f;
    CHECK(screen.rect(label).size.y == doctest::Approx(2 * line.y).epsilon(0.05));
    screen.write(label, "");
    CHECK(screen.rect(label).size.y == line.y);
}

TEST_CASE("text draws one quad per visible letter, on whole pixels") {
    Screen screen;
    const auto label = screen.add("t", {.x = 3, .y = 3});
    screen.write(label, "a \xC3\xA5\xE2\x82\xAC!");
    const auto quads = screen.draw();
    REQUIRE(quads.size() == 4);
    for (const kiln::UiQuad& quad : quads) {
        CHECK(quad.rect.x == std::floor(quad.rect.x));
        CHECK(quad.rect.y == std::floor(quad.rect.y));
    }
    CHECK(quads[0].rect.x < quads[1].rect.x);
}

TEST_CASE("UTF-8 decoding replaces invalid bytes and always moves on") {
    const std::string text = "\xC3\xA5\xFFz\xE2\x82";
    std::u32string decoded;
    for (size_t offset = 0; offset < text.size();) decoded += kiln::next_character(text, offset);
    CHECK(decoded == U"\u00E5\uFFFDz\uFFFD");
}

TEST_CASE("a button is clicked when the mouse goes down and up on it") {
    Screen screen;
    const auto button = screen.add("b", {.x = 10, .y = 10, .width = 50, .height = 20});
    screen.world.add<kiln::Button>(button);
    screen.input.move_mouse({20, 15});
    screen.input.press("mouse_left");
    CHECK(screen.update().empty());
    screen.input.release("mouse_left");
    CHECK(screen.update() == std::vector{button});

    screen.input.press("mouse_left");
    screen.update();
    screen.input.move_mouse({200, 200});
    screen.input.release("mouse_left");
    CHECK(screen.update().empty());

    // A panel in front blocks the button behind it.
    screen.add("cover", {.width = 100, .height = 100, .opacity = 1});
    screen.input.move_mouse({20, 15});
    screen.input.press("mouse_left");
    screen.update();
    screen.input.release("mouse_left");
    CHECK(screen.update().empty());
}

TEST_CASE("buttons can be clicked by name, but only if a player could") {
    Screen screen;
    const auto button = screen.add("play", {.width = 50, .height = 20});
    screen.world.add<kiln::Button>(button);
    screen.input.click("play");
    CHECK(screen.update() == std::vector{button});
    screen.input.click("ply");
    screen.update();
    CHECK(screen.failed);
    screen.world.get<kiln::UiBox>(button)->visible = false;
    screen.input.click("play");
    CHECK(screen.update().empty());
    CHECK(screen.failed);
}

TEST_CASE("many text sizes fill the atlas without failing") {
    Screen screen;
    const auto label = screen.add("t", {});
    for (int size = 100; size < 512; size += 6) {
        screen.write(label, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", static_cast<float>(size));
        CHECK_FALSE(screen.draw().empty());
        CHECK(screen.ui.atlas().height() <= 8192);
    }
}

TEST_CASE("input files can move the mouse and click by name") {
    kiln::Errors errors;
    const auto script =
        kiln::InputScript::parse("1 mouse 40 50\n2 click Play again\r\n", "in", errors);
    CHECK(errors.empty());
    kiln::Input input;
    script.apply(1, input);
    CHECK(input.mouse() == glm::vec2(40, 50));
    CHECK(input.clicks().empty());
    script.apply(2, input);
    CHECK(input.clicks() == std::vector<std::string>{"Play again"});

    for (const char* line : {"1 mouse 40", "1 mouse 1 2 3", "1 click", "1 tap", "1 clik play"}) {
        CAPTURE(line);
        errors.clear();
        kiln::InputScript::parse(line, "in", errors);
        REQUIRE(errors.size() == 1);
        CHECK(errors[0].line == 1);
    }
}

TEST_CASE("arrow keys and gamepads select buttons, and enter or A clicks them") {
    Screen screen;
    const auto button = [&](const std::string& name, float x, float y) {
        const auto entity = screen.add(name, {.x = x, .y = y, .width = 50, .height = 20});
        screen.world.add<kiln::Button>(entity);
        return entity;
    };
    const auto play = button("play", 100, 100);
    const auto options = button("options", 110, 200);
    const auto quit = button("quit", 400, 190);
    const auto tap = [&](const std::string& key) {
        screen.input.press(key);
        const auto clicked = screen.update();
        screen.input.release(key);
        screen.input.end_tick();
        return clicked;
    };
    const auto selected = [&]() {
        const kiln::Json elements = screen.ui.describe(screen.world);
        for (const auto& item : elements.items()) {
            if (item.value().value("button", "") == "selected") return item.key();
        }
        return std::string("none");
    };
    screen.update();
    CHECK(selected() == "none");
    CHECK(tap("enter").empty());
    tap("down");
    CHECK(selected() == "play");
    tap("down");
    CHECK(selected() == "options");
    tap("pad3_right");
    CHECK(selected() == "quit");
    CHECK(tap("pad3_a") == std::vector<kiln::Entity>{quit});
    // Nothing is further that way.
    tap("right");
    CHECK(selected() == "quit");

    // Holding a stick moves one step.
    screen.input.set_axis("pad1_left_x", -0.9f);
    screen.update();
    CHECK(selected() == "options");
    screen.input.set_axis("pad1_left_x", 0.0f);
    screen.input.set_axis("pad1_left_y", 1.0f);
    screen.update();
    screen.update();
    CHECK(selected() == "play");
    CHECK(tap("enter") == std::vector<kiln::Entity>{play});

    // A button that is gone cannot stay selected, and a scene can choose the first one.
    screen.world.get<kiln::Button>(play)->enabled = false;
    screen.world.get<kiln::Button>(quit)->selected = true;
    screen.update();
    CHECK(selected() == "quit");
    // The mouse takes over when it moves.
    screen.input.move_mouse({115, 205});
    screen.update();
    CHECK(selected() == "options");
    CHECK(tap("enter") == std::vector<kiln::Entity>{options});
}

TEST_CASE("an element follows its parent through the world") {
    Screen screen;
    const auto camera = screen.world.create("camera").value();
    screen.world.add<kiln::Camera>(camera).fov = 90.0f;
    screen.world.add<kiln::Transform>(camera);
    const auto enemy = screen.world.create("enemy").value();
    screen.world.add<kiln::Transform>(enemy).position = glm::vec3(5, 5, -10);
    const auto bar = screen.add(
        "bar",
        {.anchor = kiln::UiAnchor::kBottom, .y = -10, .width = 40, .height = 6, .follow = true},
        enemy);
    // Half way to the top edge, and the same distance to the right.
    CHECK(screen.rect(bar).position == glm::vec2(400 + 150 - 20, 300 - 150 - 6 - 10));
    screen.world.get<kiln::Transform>(enemy)->position.z = 10.0f;
    CHECK(screen.ui.layout(screen.world).empty());
}

TEST_CASE("shadows, faded text, and wrong fonts") {
    Screen screen;
    const auto label = screen.add("a", {});
    screen.write(label, "ab");
    CHECK(screen.draw().size() == 2);
    kiln::Text& text = *screen.world.get<kiln::Text>(label);
    text.shadow = 0.5f;
    text.opacity = 0.5f;
    const auto quads = screen.draw();
    REQUIRE(quads.size() == 4);
    CHECK(quads[0].color == glm::vec4(0, 0, 0, 0.25f));
    CHECK(quads[2].color == glm::vec4(1, 1, 1, 0.5f));
    CHECK(quads[0].rect.x > quads[2].rect.x);
    text.opacity = 0.0f;
    CHECK(screen.draw().empty());

    text.opacity = 1.0f;
    text.font = "missing.ttf";
    CHECK(screen.errors.empty());
    CHECK(screen.draw().size() == 4);
    CHECK(screen.errors.size() == 1);
    screen.draw();
    CHECK(screen.errors.size() == 1);
}
