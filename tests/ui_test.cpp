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
        kiln::Errors errors;
        const auto clicked = ui.update(world, input, errors);
        input.end_tick();
        failed = !errors.empty();
        return clicked;
    }

    kiln::World world;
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
    const auto quads = screen.ui.draw(screen.world);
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
        CHECK_FALSE(screen.ui.draw(screen.world).empty());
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
