#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

#include "kiln/assets/model.h"
#include "kiln/assets/texture.h"
#include "kiln/cli/cli.h"
#include "kiln/core/json.h"
#include "kiln/core/text.h"
#include "kiln/platform/process.h"
#include "temp_folder.h"

namespace fs = std::filesystem;

namespace {

// The Blender to test with, such as "blender". Without it, only errors are tested.
std::string test_blender() {
    const char* value = std::getenv("KILN_TEST_BLENDER");
    return value != nullptr ? value : "";
}

struct Import {
    int code;
    std::string text;
};

Import import_file(const fs::path& project, const fs::path& file, const std::string& target,
                   std::vector<std::string> more) {
    std::vector<std::string> arguments = {"import", file.string(), target, "--project",
                                          project.string()};
    arguments.insert(arguments.end(), more.begin(), more.end());
    std::istringstream in;
    std::ostringstream out;
    const int code = kiln::run_cli(arguments, in, out, out);
    return {code, out.str()};
}

fs::path new_project(const TempFolder& folder) {
    std::istringstream in;
    std::ostringstream out;
    const fs::path project = folder.path / "game";
    REQUIRE(kiln::run_cli({"new", project.string()}, in, out, out) == 0);
    return project;
}

void check_vector(const kiln::Json& found, std::vector<double> wanted) {
    CAPTURE(found.dump());
    REQUIRE(found.size() == wanted.size());
    for (size_t i = 0; i < wanted.size(); ++i) {
        CHECK(found[i].get<double>() == doctest::Approx(wanted[i]).epsilon(0.001));
    }
}

void make_blender_files(const TempFolder& folder) {
    const auto made = kiln::run_program(
        test_blender(),
        {"--background", "--factory-startup", "--python-exit-code", "1", "--python",
         (fs::path(KILN_TEST_DATA) / "../blender/scene.py").string(), "--", folder.path.string()},
        folder.path / "output.txt");
    REQUIRE(made.ok());
    REQUIRE(made.value() == 0);
}

}  // namespace

TEST_CASE("import says what is wrong with a Blender file or without Blender") {
    const TempFolder folder;
    const fs::path project = new_project(folder);
    const fs::path file = folder.path / "room.blend";
    CHECK(import_file(project, file, "scenes/room.scene.json", {}).text.find("no such file") !=
          std::string::npos);
    REQUIRE_FALSE(kiln::write_file(file, "not from Blender"));
    CHECK(import_file(project, file, "room.prefab.json", {}).text.find("must be a scene") !=
          std::string::npos);
    CHECK(import_file(project, file, "scenes/room.scene.json", {"--images", "many"})
              .text.find("must be a number") != std::string::npos);
    const Import missing = import_file(project, file, "scenes/room.scene.json",
                                       {"--blender", (folder.path / "no_blender").string()});
    CHECK(missing.code == 1);
    CHECK(missing.text.find("name the program with --blender") != std::string::npos);
    CHECK_FALSE(fs::exists(project / "scenes/room.scene.json"));
}

TEST_CASE("import turns a Blender file into a scene" * doctest::skip(test_blender().empty())) {
    const TempFolder folder;
    const fs::path project = new_project(folder);
    make_blender_files(folder);
    const Import imported = import_file(project, folder.path / "room.blend",
                                        "scenes/room.scene.json", {"--blender", test_blender()});
    CAPTURE(imported.text);
    REQUIRE(imported.code == 0);
    CHECK(imported.text == "wrote scenes/room.scene.json\n");
    const auto read = [&](const std::string& path) {
        return kiln::Json::parse(kiln::read_file(project / path).value());
    };
    const kiln::Json entities = read("scenes/room.scene.json")["entities"];

    // From an engine where Z is up to one where Y is.
    const kiln::Json crate = entities["crate"];
    check_vector(crate["transform"]["position"], {1, 3, -2});
    check_vector(crate["transform"]["rotation"], {0, 30, 0});
    check_vector(crate["transform"]["scale"], {1, 3, 2});
    check_vector(entities["camera"]["transform"]["position"], {0, 2, 10});
    CHECK(entities["lamp"]["light"]["intensity"].get<double>() == doctest::Approx(100));

    // What was seen when looking along Blender's X is seen along Kiln's X.
    CHECK(entities["world"]["environment"]["rotation"].get<double>() == doctest::Approx(-120));

    // An image that Kiln can read is the same file, and the mesh repeats it.
    const kiln::Json wood = read(crate["mesh"]["material"]);
    CHECK(wood["roughness"].get<double>() == doctest::Approx(0.7));
    CHECK(kiln::read_file(project / wood["base_color_texture"].get<std::string>()).value() ==
          kiln::read_file(folder.path / "planks.png").value());
    const auto box = kiln::load_model(project / crate["mesh"]["source"].get<std::string>());
    REQUIRE(box.ok());
    const kiln::Geometry& mesh = *box.value().parts.at(0).geometry;
    CHECK(mesh.indices.size() == 5 * 6);  // the sixth side has another material
    glm::vec2 low(100.0f);
    glm::vec2 high(-100.0f);
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        const kiln::Vertex& a = mesh.vertices[mesh.indices[i]];
        const kiln::Vertex& b = mesh.vertices[mesh.indices[i + 1]];
        const kiln::Vertex& c = mesh.vertices[mesh.indices[i + 2]];
        CHECK(glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal) >
              0.0f);
        for (const kiln::Vertex* vertex : {&a, &b, &c}) {
            low = glm::min(low, glm::vec2(vertex->u, vertex->v));
            high = glm::max(high, glm::vec2(vertex->u, vertex->v));
        }
    }
    // Without its sixth side, Blender's cube covers three quarters of an image each way.
    CHECK(high.x - low.x == doctest::Approx(1.5f));
    CHECK(high.y - low.y == doctest::Approx(1.5f));

    // The other way around, which Blender has to calculate: 1 - 0.5 and so on, but in linear color.
    const kiln::Json paint = read(entities["crate_2"]["mesh"]["material"]);
    CHECK(paint["metallic"].get<double>() == doctest::Approx(1));
    const auto colors = kiln::load_texture(project / paint["base_color_texture"].get<std::string>(),
                                           kiln::TextureUse::kPicture);
    REQUIRE(colors.ok());
    const auto pixel = [&](uint32_t x, uint32_t y) {
        const uint8_t* start = &colors.value()->levels[0][4 * (y * colors.value()->width + x)];
        return std::vector<int>(start, start + 3);
    };
    REQUIRE(colors.value()->width == 8);
    const std::vector<int> middle = pixel(4, 4);
    CHECK(std::abs(middle[0] - 229) <= 1);
    CHECK(std::abs(middle[1] - 249) <= 1);
    CHECK(std::abs(middle[2] - 253) <= 1);
    CHECK(pixel(0, 7) == std::vector<int>{255, 255, 255});  // the dark corner, at the bottom left

    // The same thing at many places is one entity, and what they are made from is not shown.
    CHECK_FALSE(entities.contains("pebble_2"));
    CHECK_FALSE(entities.contains("ring"));
    CHECK(read(entities["pebble"]["mesh"]["copies"])["copies"].size() == 4);

    // A sign at one place of a wall lies on top of it.
    const kiln::Json sign = entities["wall_decal"];
    check_vector(sign["transform"]["position"], {1.5, 2.5, -4});
    check_vector(sign["decal"]["size"], {1, 1, 0.04});
}

TEST_CASE("detailed import bakes paint on every surface" * doctest::skip(test_blender().empty())) {
    const TempFolder folder;
    const fs::path project = new_project(folder);
    make_blender_files(folder);
    const Import imported =
        import_file(project, folder.path / "panels.blend", "scenes/panels.scene.json",
                    {"--detailed", "--blender", test_blender()});
    CAPTURE(imported.text);
    REQUIRE(imported.code == 0);
    CHECK(imported.text == "wrote scenes/panels.scene.json\n");
    const auto read = [&](const std::string& path) {
        return kiln::Json::parse(kiln::read_file(project / path).value());
    };
    const kiln::Json entities = read("scenes/panels.scene.json")["entities"];
    check_vector(entities["left"]["transform"]["scale"], {2, 1, 1});

    for (const auto& [name, red] : {std::pair("left", 1.0f), std::pair("right", 0.25f)}) {
        CAPTURE(name);
        const kiln::Json shown = entities[name]["mesh"];
        const kiln::Json material = read(shown["material"]);
        const auto image =
            kiln::load_texture(project / material["base_color_texture"].get<std::string>(),
                               kiln::TextureUse::kPicture);
        REQUIRE(image.ok());
        const auto model = kiln::load_model(project / shown["source"].get<std::string>());
        REQUIRE(model.ok());
        const kiln::Geometry& mesh = *model.value().parts.at(0).geometry;
        REQUIRE(mesh.indices.size() == 4 * 6);  // cut in four, as in pictures
        for (size_t i = 0; i < mesh.indices.size(); i += 3) {
            const kiln::Vertex& a = mesh.vertices[mesh.indices[i]];
            const kiln::Vertex& b = mesh.vertices[mesh.indices[i + 1]];
            const kiln::Vertex& c = mesh.vertices[mesh.indices[i + 2]];
            CHECK(glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal) >
                  0.0f);
            const glm::vec2 place = glm::vec2(a.u + b.u + c.u, a.v + b.v + c.v) / 3.0f;
            const auto x = static_cast<size_t>(place.x * static_cast<float>(image.value()->width));
            const auto y = static_cast<size_t>(place.y * static_cast<float>(image.value()->height));
            const uint8_t* pixel = &image.value()->levels[0][4 * (y * image.value()->width + x)];
            const auto linear = [](uint8_t value) {
                return std::pow((static_cast<float>(value) / 255.0f + 0.055f) / 1.055f, 2.4f);
            };
            CHECK(linear(pixel[0]) == doctest::Approx(red).epsilon(0.02));
            const float middle = (a.position.x + b.position.x + c.position.x) / 3.0f;
            CHECK(linear(pixel[1]) == doctest::Approx(middle + 0.5f).epsilon(0.02));
        }
    }
}
