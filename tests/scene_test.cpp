#include <doctest/doctest.h>

#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "temp_folder.h"

namespace {

std::unique_ptr<kiln::World> load(const std::string& text, kiln::Errors& errors) {
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", text).has_value());
    return kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
}

kiln::Error single_error(const std::string& text) {
    kiln::Errors errors;
    load(text, errors);
    REQUIRE(errors.size() == 1);
    return errors[0];
}

}  // namespace

TEST_CASE("decimals are read in the same way on every platform") {
    const auto read = [](const std::string& text, float& value) {
        const auto result = kiln::decimal_from_chars(text.data(), text.data() + text.size(), value);
        return result.ec == std::errc() ? result.ptr - text.data() : std::ptrdiff_t{-1};
    };
    float value = 7.0f;
    CHECK(read("-1.25e2,3", value) == 7);
    CHECK(value == -125.0f);
    CHECK(read("0.1]", value) == 3);
    CHECK(value == 0.1f);
    CHECK(read("1e-40", value) == 5);
    CHECK(value > 0.0f);
    value = 7.0f;
    for (const char* wrong : {"", " 1", "+1", "x", "-", "1e99", "1e-99"}) {
        CHECK_MESSAGE(read(wrong, value) == -1, wrong);
        CHECK(value == 7.0f);
    }
}

TEST_CASE("a scene survives saving and loading, with defaults omitted") {
    const std::string text = R"({
  "entities": {
    "arm": {
      "parent": "body",
      "transform": {"position": [0.1, 2, -3.5]}
    },
    "body": {"transform": {}, "light": {"type": "spot", "intensity": 5}}
  }
}
)";
    kiln::Errors errors;
    const auto world = load(text, errors);
    CHECK(errors.empty());
    CHECK(kiln::format_json(kiln::scene_to_json(*world)) == text);
}

TEST_CASE("scene errors give the line and a suggestion") {
    const kiln::Error field =
        single_error("{\"entities\": {\"a\": {\n\"transform\": {\n\"postion\": [0, 0, 0]}}}}");
    CHECK(field.line == 3);
    CHECK(field.hint == "did you mean \"position\"?");

    const kiln::Error component = single_error("{\"entities\": {\"a\": {\n\"camra\": {}}}}");
    CHECK(component.line == 2);
    CHECK(component.hint == "did you mean \"camera\"?");

    CHECK(single_error("{\"entities\": {\n\"a\": {},\n\"a\": {}}}").line == 3);
    CHECK(single_error("{\"entities\": {\n\"a\": {},,\n}}").line == 2);
    CHECK(single_error(R"({"entities": {"a": {"camera": {"fov": 500}}}})").message ==
          "camera.fov must be at most 179, got 500");
    CHECK(single_error(R"({"entities": {"a": {"mesh": {"source": "cub"}}}})").hint ==
          "did you mean \"cube\"?");
    CHECK(single_error(R"({"entities": {"a": {"mesh": {}}}})").message == "mesh.source is missing");
}

TEST_CASE("every problem in a scene is reported at once") {
    kiln::Errors errors;
    load(R"({"entities": {"a": {"parent": "x", "camera": {"fov": "wide"}, "nope": 1}}})", errors);
    CHECK(errors.size() == 3);
}

TEST_CASE("a parent loop is an error") {
    CHECK(single_error(R"({"entities": {"a": {"parent": "b"}, "b": {"parent": "a"}}})")
              .message.find("below itself") != std::string::npos);
}

TEST_CASE("world transforms combine parent and child") {
    kiln::World world;
    const kiln::Entity parent = world.create("parent").value();
    const kiln::Entity child = world.create("child").value();
    world.add<kiln::Transform>(parent) = {{1, 0, 0}, {0, 90, 0}, {2, 2, 2}};
    world.add<kiln::Transform>(child).position = {0, 0, -1};
    REQUIRE(world.set_parent(child, parent));
    const glm::vec4 origin = world.world_matrix(child) * glm::vec4(0, 0, 0, 1);
    CHECK(origin.x == doctest::Approx(-1.0));
    CHECK(origin.y == doctest::Approx(0.0));
    CHECK(origin.z == doctest::Approx(0.0).epsilon(0.001));
}

TEST_CASE("destroying an entity removes its children and invalidates old references") {
    kiln::World world;
    const kiln::Entity parent = world.create("parent").value();
    const kiln::Entity child = world.create("child").value();
    const kiln::Entity other = world.create("other").value();
    world.add<kiln::Camera>(parent);
    world.add<kiln::Camera>(child);
    world.add<kiln::Camera>(other).fov = 42.0f;
    world.set_parent(child, parent);
    world.destroy(parent);
    CHECK_FALSE(world.alive(child));
    REQUIRE(world.with<kiln::Camera>().size() == 1);
    CHECK(world.get<kiln::Camera>(other)->fov == 42.0f);

    const kiln::Entity reused = world.create("parent").value();
    CHECK_FALSE(world.alive(parent));
    CHECK(world.get<kiln::Camera>(reused) == nullptr);
    CHECK_FALSE(world.create("parent").ok());
}

TEST_CASE("angles survive the way to a rotation and back, also straight sideways") {
    for (const float x : {-170.0f, -45.0f, 0.0f, 0.01f, 90.0f}) {
        for (const float y : {-90.0f, -89.999f, -30.0f, 0.0f, 60.0f, 89.98f, 90.0f}) {
            for (const float z : {-120.0f, 0.0f, 90.0f, 180.0f}) {
                const glm::quat before(glm::radians(glm::vec3(x, y, z)));
                const glm::quat after(glm::radians(kiln::to_degrees(before)));
                const glm::mat3 difference = glm::mat3_cast(before) - glm::mat3_cast(after);
                for (int i = 0; i < 3; ++i) CHECK(glm::length(difference[i]) < 2e-6f);
            }
        }
    }
}

TEST_CASE("a picture between two ticks shows things between their places") {
    kiln::World world;
    const kiln::Entity car = world.create("car").value();
    const kiln::Entity wheel = world.create("wheel").value();
    world.add<kiln::Transform>(car);
    world.add<kiln::Transform>(wheel).position = glm::vec3(0, 0, -1);
    world.set_parent(wheel, car);
    world.keep_transforms();
    world.get<kiln::Transform>(car)->position.x = 2.0f;
    world.get<kiln::Transform>(car)->rotation.y = 90.0f;
    CHECK(glm::distance(glm::vec3(world.world_matrix(wheel)[3]), glm::vec3(1, 0, 0)) < 1e-5f);
    world.set_blend(0.5f);
    const glm::vec3 middle(1.0f - std::sqrt(0.5f), 0, -std::sqrt(0.5f));
    CHECK(glm::distance(glm::vec3(world.world_matrix(wheel)[3]), middle) < 1e-5f);
    // New things have no other place, and those that are put elsewhere do not fly there.
    const kiln::Entity fresh = world.create("fresh").value();
    world.add<kiln::Transform>(fresh).position.x = 5.0f;
    CHECK(world.world_matrix(fresh)[3].x == 5.0f);
    world.get<kiln::Transform>(car)->position.x = 100.0f;
    CHECK(world.world_matrix(car)[3].x == 100.0f);
}
