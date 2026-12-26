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
        events = ui.update(world, input, problems);
        std::vector<kiln::Entity> clicked;
        for (const kiln::UiEvent& event : events) {
            if (event.kind == kiln::UiEvent::Kind::kClick) clicked.push_back(event.element);
        }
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
    std::vector<kiln::UiEvent> events;  // of the last update
    bool failed = false;
};

}  // namespace

TEST_CASE("texts show numbers about the picture") {
    Screen screen;
    const auto text = screen.add("text", {});
    screen.write(text, "{fps} of {fps}, {x}");
    screen.ui.set_number("fps", "60");
    const auto same = screen.add("same", {});
    screen.write(same, "60 of 60, {x}");
    CHECK(screen.rect(text).size == screen.rect(same).size);
    // Ten letters each, because spaces are not drawn.
    CHECK(screen.draw().size() == 2 * 10);
}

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
    // The shadow reaches further to all sides.
    CHECK(quads[0].rect.x < quads[2].rect.x);
    CHECK(quads[0].rect.y < quads[2].rect.y);
    CHECK(quads[0].rect.x + quads[0].rect.z > quads[2].rect.x + quads[2].rect.z);
    CHECK(quads[0].rect.y + quads[0].rect.w > quads[2].rect.y + quads[2].rect.w);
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

TEST_CASE("a slider follows the mouse and the arrow keys") {
    Screen screen;
    const auto volume = screen.add("volume", {.x = 100, .y = 100, .width = 120, .height = 20});
    kiln::Slider& slider = screen.world.add<kiln::Slider>(volume);
    slider.max = 10;
    const std::vector<kiln::UiEvent> changed = {{kiln::UiEvent::Kind::kChange, volume}};
    screen.input.move_mouse({160, 110});
    screen.input.press("mouse_left");
    screen.update();
    CHECK(slider.value == doctest::Approx(5));
    // It keeps following outside of the element.
    screen.input.move_mouse({500, 400});
    screen.update();
    CHECK(slider.value == 10);
    CHECK(screen.events == changed);
    screen.update();
    CHECK(screen.events.empty());
    screen.input.release("mouse_left");
    CHECK(screen.update().empty());

    slider.step = 4;
    screen.input.click("volume");
    screen.update();
    screen.input.press("left");
    screen.update();
    CHECK(slider.value == 8);  // the nearest step to 6, counting up
    for (int i = 0; i < 24; ++i) screen.update();
    CHECK(slider.value == 4);  // a held key repeats
}

TEST_CASE("a toggle changes on every click") {
    Screen screen;
    const auto entity = screen.add("music", {.x = 10, .y = 10});
    screen.world.add<kiln::Toggle>(entity);
    CHECK(screen.rect(entity).size == glm::vec2(44, 24));
    screen.input.click("music");
    CHECK(screen.update().empty());
    CHECK(screen.world.get<kiln::Toggle>(entity)->on);
    CHECK(screen.events == std::vector<kiln::UiEvent>{{kiln::UiEvent::Kind::kSelect, entity},
                                                      {kiln::UiEvent::Kind::kChange, entity}});
    screen.input.press("enter");
    screen.update();
    CHECK_FALSE(screen.world.get<kiln::Toggle>(entity)->on);
    CHECK(screen.ui.describe(screen.world)["music"]["toggle"] == false);
}

TEST_CASE("a text input takes characters, moves the caret, and submits") {
    Screen screen;
    const auto name = screen.add("name", {.x = 10, .y = 10, .padding = 5});
    screen.write(name, "");
    screen.world.add<kiln::TextInput>(name).max_length = 6;
    const auto next = screen.add("next", {.x = 10, .y = 100, .width = 50, .height = 20});
    screen.world.add<kiln::Button>(next);
    const std::string& value = screen.world.get<kiln::Text>(name)->value;
    const auto tap = [&](const std::string& key) {
        screen.input.press(key);
        screen.update();
        const auto events = screen.events;
        screen.input.release(key);
        screen.update();
        return events;
    };
    screen.input.type("lost");
    screen.update();
    CHECK(value.empty());

    screen.input.click("name");
    screen.input.type("Åsa€");
    screen.update();
    CHECK(screen.ui.typing());
    CHECK(value == "Åsa€");
    tap("left");
    tap("backspace");
    CHECK(value == "Ås€");
    tap("home");
    tap("delete");
    CHECK(value == "s€");
    tap("right");
    screen.input.type("123456");
    screen.update();
    CHECK(value == "s1234€");
    // The arrows stay in the text, and enter does not click anything.
    tap("down");
    CHECK(tap("enter") == std::vector<kiln::UiEvent>{{kiln::UiEvent::Kind::kSubmit, name}});
    CHECK_FALSE(screen.ui.typing());
    tap("down");
    CHECK(tap("enter") == std::vector<kiln::UiEvent>{{kiln::UiEvent::Kind::kClick, next}});

    // A click elsewhere ends it, and a script may shorten the text meanwhile.
    screen.input.click("name");
    screen.update();
    screen.world.get<kiln::Text>(name)->value = "€";
    tap("backspace");
    CHECK(value.empty());
    screen.input.move_mouse({400, 400});
    tap("mouse_left");
    CHECK_FALSE(screen.ui.typing());
}

TEST_CASE("a scroll list cuts off its children and moves to the selected one") {
    Screen screen;
    const auto list = screen.add(
        "list", {.width = 110, .height = 100, .stack = kiln::UiStack::kColumn, .opacity = 1});
    kiln::Scroll& scroll = screen.world.add<kiln::Scroll>(list);
    std::vector<kiln::Entity> rows;
    for (int i = 0; i < 10; ++i) {
        rows.push_back(screen.add("row" + std::to_string(i),
                                  {.height = 30, .fill_x = true, .opacity = 1}, list));
        screen.world.add<kiln::Button>(rows.back());
    }
    CHECK(screen.rect(rows[0]).size == glm::vec2(100, 30));  // leaves room for the bar
    const std::vector<kiln::UiQuad> quads = screen.draw();
    REQUIRE(quads.size() == 12);  // the list, its bar, and the rows
    CHECK(quads[1].clip == glm::vec4(0, 0, 800, 600));
    CHECK(quads[2].clip == glm::vec4(0, 0, 110, 100));

    screen.input.move_mouse({20, 50});
    screen.input.scroll(-1.0f);
    screen.update();
    CHECK(scroll.offset == 60);
    CHECK(screen.rect(rows[2]).position == glm::vec2(0, 0));
    screen.input.scroll(-100.0f);
    screen.update();
    CHECK(scroll.offset == 200);
    screen.update();
    CHECK(scroll.offset == 200);  // the wheel only counts for one tick

    // A row outside the list is not under the mouse.
    scroll.offset = 0;
    screen.input.move_mouse({20, 130});
    screen.input.press("mouse_left");
    screen.update();
    screen.input.release("mouse_left");
    CHECK(screen.update().empty());

    screen.input.click("row5");
    CHECK(screen.update() == std::vector{rows[5]});
    CHECK(scroll.offset == 80);
    screen.input.press("up");
    for (int i = 0; i < 40; ++i) screen.update();
    CHECK(scroll.offset == 0);
    CHECK(screen.ui.describe(screen.world)["row0"]["button"] == "selected");
    CHECK(screen.ui.describe(screen.world)["row9"]["out_of_sight"] == true);
}
