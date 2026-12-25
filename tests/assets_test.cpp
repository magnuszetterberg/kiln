#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <string>

#include "kiln/assets/asset_cache.h"
#include "kiln/assets/model.h"
#include "kiln/core/text.h"
#include "temp_folder.h"

namespace {

namespace fs = std::filesystem;
const fs::path kData = KILN_TEST_DATA;

struct Size {
    glm::vec3 low{1e9f};
    glm::vec3 high{-1e9f};
};

// Checks that every triangle faces the way its normals point, and returns the bounds.
Size check_parts(const kiln::Model& model) {
    Size size;
    int wrong = 0;
    for (const kiln::Model::Part& part : model.parts) {
        REQUIRE(part.material < model.materials.size());
        const kiln::Geometry& mesh = *part.geometry;
        REQUIRE_FALSE(mesh.indices.empty());
        for (size_t i = 0; i < mesh.indices.size(); i += 3) {
            const kiln::Vertex& a = mesh.vertices.at(mesh.indices[i]);
            const kiln::Vertex& b = mesh.vertices.at(mesh.indices[i + 1]);
            const kiln::Vertex& c = mesh.vertices.at(mesh.indices[i + 2]);
            const glm::vec3 out = glm::cross(b.position - a.position, c.position - a.position);
            if (glm::dot(out, a.normal + b.normal + c.normal) < 0.0f) ++wrong;
        }
        for (const kiln::Vertex& vertex : mesh.vertices) {
            CHECK(glm::length(vertex.normal) == doctest::Approx(1.0f).epsilon(0.001));
            size.low = glm::min(size.low, vertex.position);
            size.high = glm::max(size.high, vertex.position);
        }
    }
    CHECK(wrong == 0);
    return size;
}

void check_near(glm::vec3 value, glm::vec3 expected) {
    CAPTURE(value.x);
    CAPTURE(value.y);
    CAPTURE(value.z);
    CHECK(glm::distance(value, expected) < 0.001f);
}

}  // namespace

TEST_CASE("a .glb file keeps its size, placement, and materials") {
    const auto model = kiln::load_model(kData / "lamp.glb");
    REQUIRE(model.ok());
    CHECK(model.value().parts.size() == 2);
    const Size size = check_parts(model.value());
    check_near(size.low, {-0.16f, 0.0f, -0.16f});
    check_near(size.high, {0.16f, 0.6f, 0.16f});
    const kiln::Material& shade = model.value().materials[model.value().parts[0].material];
    CHECK(shade.metallic == 0.0f);
    CHECK(shade.roughness == doctest::Approx(0.9));
    const kiln::Material& stand = model.value().materials[model.value().parts[1].material];
    CHECK(stand.metallic == 1.0f);
    CHECK(stand.base_color.r == doctest::Approx(0.6038).epsilon(0.001));
}

TEST_CASE(".obj and .fbx files load in meters") {
    const auto obj = kiln::load_model(kData / "lamp.obj");
    REQUIRE(obj.ok());
    const Size lamp = check_parts(obj.value());
    // The .obj format does not say which way is up, and Sculta writes it with Z up.
    check_near(lamp.high - lamp.low, {0.32f, 0.32f, 0.6f});

    const auto fbx = kiln::load_model(kData / "maya_cube.fbx");
    REQUIRE(fbx.ok());
    const Size cube = check_parts(fbx.value());
    check_near(cube.high - cube.low, glm::vec3(0.01f));
    CHECK(fbx.value().parts[0].geometry->vertices.size() == 24);
}

TEST_CASE("damaged and unknown mesh files give errors") {
    const TempFolder folder;
    const std::string good = kiln::read_file(kData / "lamp.glb").value();
    const auto load = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
        const auto model = kiln::load_model(folder.path / name);
        CAPTURE(name);
        REQUIRE_FALSE(model.ok());
        CHECK(model.error().file.find(name) != std::string::npos);
        CHECK_FALSE(model.error().hint.empty());
        return model.error().message;
    };
    load("empty.glb", "");
    load("text.glb", "hello");
    load("text.fbx", "hello");
    load("lamp.blend", good);
    for (const size_t length : {size_t{10}, size_t{40}, size_t{5000}, good.size() - 100}) {
        load("cut" + std::to_string(length) + ".glb", good.substr(0, length));
    }
    CHECK(load("draco.gltf", R"({"asset": {"version": "2.0"}, "extensionsRequired":
        ["KHR_draco_mesh_compression"]})")
              .find("KHR_draco") != std::string::npos);
    CHECK_FALSE(kiln::load_model(folder.path / "missing.glb").ok());
}

TEST_CASE("the asset cache reloads changed files and survives broken ones") {
    const TempFolder folder;
    const fs::path material = folder.path / "a.material.json";
    // Gives every write its own time, however fast the test runs.
    auto time = fs::file_time_type::clock::now();
    const auto write = [&](const fs::path& path, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(path, content));
        fs::last_write_time(path, time += std::chrono::seconds(2));
    };
    kiln::AssetCache assets(folder.path);
    kiln::Errors errors;
    write(material, R"({"roughness": 0.25})");
    CHECK(assets.material("a.material.json", errors).roughness == 0.25f);
    write(material, R"({"roughness": 0.75})");
    CHECK(assets.material("a.material.json", errors).roughness == 0.75f);
    write(material, R"({"roughness": )");
    CHECK(assets.material("a.material.json", errors).roughness == 0.75f);
    CHECK(errors.empty());
    CHECK(assets.take_messages().size() == 1);
    CHECK(assets.material("a.material.json", errors).roughness == 0.75f);
    CHECK(assets.take_messages().empty());

    write(folder.path / "a.glb", kiln::read_file(kData / "lamp.glb").value());
    write(folder.path / "b.fbx", kiln::read_file(kData / "maya_cube.fbx").value());
    REQUIRE(assets.model("b.fbx", errors) != nullptr);
    CHECK(assets.meshes().size() == 1);
    REQUIRE(assets.model("a.glb", errors) != nullptr);
    const auto before = assets.meshes();
    CHECK(before.size() == 3);
    const auto* cube = assets.model("b.fbx", errors);
    CHECK(assets.meshes() == before);
    CHECK(assets.meshes()[cube->first_mesh] == cube->model.parts[0].geometry);

    CHECK(errors.empty());
    CHECK(assets.model("missing.glb", errors) == nullptr);
    CHECK(errors.size() == 1);
}

TEST_CASE("validation finds unusable mesh files and wrong mesh names") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    const auto validate = [&](const std::string& source) {
        write("a.scene.json", R"({"entities": {"a": {"mesh": {"source": ")" + source + R"("}}}})");
        return kiln::validate_project(folder.path);
    };
    write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    write("lamp.glb", kiln::read_file(kData / "lamp.glb").value());
    write("notes.txt", "hello");
    CHECK(validate("lamp.glb").empty());
    const kiln::Errors typo = validate("lmp.glb");
    REQUIRE(typo.size() == 1);
    CHECK(typo[0].hint == "did you mean \"lamp.glb\"?");
    CHECK(validate("notes.txt").size() == 1);
    write("lamp.glb", "hello");
    CHECK(validate("cube").size() == 1);
}
