#include <doctest/doctest.h>
#include "kiln/assets/air.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <numbers>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>

#include "kiln/assets/asset_cache.h"
#include "kiln/assets/copies.h"
#include "kiln/assets/geometry_cache.h"
#include "kiln/assets/levels.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/assets/tangents.h"
#include "kiln/assets/texture.h"
#include "kiln/assets/texture_cache.h"
#include "kiln/assets/texture_compression.h"
#include "kiln/core/text.h"
#include "kiln/platform/file_time.h"
#include "kiln/render/image_io.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/scene_queries.h"
#include "kiln/scene/project.h"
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

TEST_CASE(".stl files load as binary and as text, with smooth and hard edges") {
    const auto binary = kiln::load_model(kData / "lamp.stl");
    REQUIRE(binary.ok());
    const Size lamp = check_parts(binary.value());
    // As in .obj files, nothing says which way is up.
    check_near(lamp.high - lamp.low, {0.32f, 0.32f, 0.6f});

    const TempFolder folder;
    // Two triangles that are bent at a right angle, and one that has no area.
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.stl", R"(solid bent
        facet normal 0 0 0 outer loop vertex 0 0 0 vertex 1 0 0 vertex 0 1e0 0 endloop endfacet
        facet normal 0 0 0 outer loop vertex 0 0 0 vertex 0 1 0 vertex 0 0 1 endloop endfacet
        facet normal 0 0 0 outer loop vertex 0 0 0 vertex 1 0 0 vertex 1 0 0 endloop endfacet
        endsolid)"));
    const auto text = kiln::load_model(folder.path / "a.stl");
    REQUIRE(text.ok());
    const kiln::Geometry& bent = *text.value().parts.at(0).geometry;
    CHECK(bent.indices.size() == 6);
    CHECK(bent.vertices.size() == 6);
    check_near(bent.vertices[bent.indices[0]].normal, {0, 0, 1});
    check_near(bent.vertices[bent.indices[3]].normal, {1, 0, 0});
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
    load("text.stl", "hello");
    load("cut.stl", kiln::read_file(kData / "lamp.stl").value().substr(0, 500));
    for (const size_t length : {size_t{10}, size_t{40}, size_t{5000}, good.size() - 100}) {
        load("cut" + std::to_string(length) + ".glb", good.substr(0, length));
    }
    CHECK(load("draco.gltf", R"({"asset": {"version": "2.0"}, "extensionsRequired":
        ["KHR_draco_mesh_compression"]})")
              .find("KHR_draco") != std::string::npos);
    CHECK_FALSE(kiln::load_model(folder.path / "missing.glb").ok());
}

TEST_CASE("two quick changes of a file have different times") {
    const TempFolder folder;
    const fs::path file = folder.path / "a.txt";
    REQUIRE_FALSE(kiln::write_file(file, "a"));
    std::error_code error;
    const auto first = kiln::file_time(file, error);
    REQUIRE(!error);
    CHECK(std::chrono::abs(first - fs::file_time_type::clock::now()) < std::chrono::minutes(1));
    kiln::set_file_time(file, first + std::chrono::milliseconds(20), error);
    REQUIRE(!error);
    const auto moved = kiln::file_time(file, error) - first;
    CHECK(std::chrono::abs(moved - std::chrono::milliseconds(20)) < std::chrono::milliseconds(1));
    kiln::file_time(folder.path / "missing.txt", error);
    CHECK(error);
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
    REQUIRE(assets.model("b.fbx", "", errors) != nullptr);
    CHECK(assets.meshes().size() == 1);
    REQUIRE(assets.model("a.glb", "", errors) != nullptr);
    const auto before = assets.meshes();
    CHECK(before.size() == 3);
    const auto* cube = assets.model("b.fbx", "", errors);
    CHECK(assets.meshes() == before);
    CHECK(assets.meshes()[cube->first_mesh] == cube->model.parts[0].geometry);

    CHECK(errors.empty());
    CHECK(assets.model("missing.glb", "", errors) == nullptr);
    CHECK(errors.size() == 1);
}

TEST_CASE("files load in the background, and what is not used anymore goes") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& data_name) {
        REQUIRE_FALSE(
            kiln::write_file(folder.path / name, kiln::read_file(kData / data_name).value()));
    };
    write("a.glb", "lamp.glb");
    write("b.fbx", "maya_cube.fbx");
    kiln::AssetCache assets(folder.path);
    kiln::Errors errors;

    // Those who wait get everything in the second round.
    assets.start();
    CHECK(assets.model("a.glb", "", errors) == nullptr);
    CHECK(assets.finish());
    assets.start();
    CHECK(assets.model("a.glb", "", errors) != nullptr);
    CHECK_FALSE(assets.finish());

    // A file can be there when it is asked for again in the same round.
    write("c.glb", "lamp.glb");
    assets.start();
    CHECK(assets.model("c.glb", "", errors) == nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(assets.model("c.glb", "", errors) != nullptr);
    CHECK(assets.finish());

    // Those who do not wait get it in one of the next frames.
    assets.set_waits(false);
    const auto frame = [&](const std::string& path) {
        assets.start();
        const bool found = assets.model(path, "", errors) != nullptr;
        CHECK_FALSE(assets.finish());
        return found;
    };
    CHECK_FALSE(frame("b.fbx"));
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!frame("b.fbx") && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(errors.empty());
    CHECK(assets.meshes().size() == 5);

    // Only what is in use stays when there is no room for more.
    assets.set_kept({0, std::chrono::milliseconds(50)});
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(frame("b.fbx"));
    CHECK(assets.meshes().size() == 1);
    assets.set_waits(true);
    CHECK(assets.model("a.glb", "", errors) != nullptr);
    CHECK(assets.meshes().size() == 3);

    // A file that is missing is reported in every frame, and not only once.
    assets.set_waits(false);
    for (int i = 0; i < 50; ++i) {
        frame("missing.glb");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    errors.clear();
    frame("missing.glb");
    CHECK(errors.size() == 1);
}

TEST_CASE("changed files can be looked for less often") {
    const TempFolder folder;
    const fs::path material = folder.path / "a.material.json";
    CHECK(!kiln::write_file(material, R"({"roughness": 0.25})"));
    kiln::AssetCache patient(folder.path, std::chrono::hours(1));
    kiln::AssetCache assets(folder.path);
    kiln::Errors errors;
    CHECK(patient.material("a.material.json", errors).roughness == 0.25f);
    CHECK(assets.material("a.material.json", errors).roughness == 0.25f);
    CHECK(!kiln::write_file(material, R"({"roughness": 0.75})"));
    fs::last_write_time(material, fs::file_time_type::clock::now() + std::chrono::seconds(5));
    CHECK(patient.material("a.material.json", errors).roughness == 0.25f);
    CHECK(assets.material("a.material.json", errors).roughness == 0.75f);
    // What could not be loaded is tried again at once.
    CHECK(patient.material("b.material.json", errors).roughness != 0.125f);
    CHECK(!errors.empty());
    CHECK(!kiln::write_file(folder.path / "b.material.json", R"({"roughness": 0.125})"));
    CHECK(patient.material("b.material.json", errors).roughness == 0.125f);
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

TEST_CASE("smaller versions of an image average light, numbers, and directions") {
    // Half black and half white: the light is half as bright, which is 188 in sRGB.
    const std::vector<uint8_t> stripes = {0, 0, 0, 255, 255, 255, 255, 255};
    const auto color = kiln::make_texture(2, 1, stripes, kiln::TextureUse::kColor);
    REQUIRE(color->levels.size() == 2);
    CHECK(color->levels[1][0] == 188);
    CHECK(kiln::make_texture(2, 1, stripes, kiln::TextureUse::kWeights)->levels[1][0] == 128);

    // Two directions 90 degrees apart: the average points between them and is 0.707 long.
    const std::vector<uint8_t> bumps = {218, 128, 218, 0, 37, 128, 218, 0};
    const auto normal = kiln::make_texture(2, 1, bumps, kiln::TextureUse::kNormal);
    CHECK(normal->levels[0][3] == 255);
    CHECK(std::abs(normal->levels[1][0] - 128) <= 1);
    CHECK(normal->levels[1][2] == 255);
    CHECK(std::abs(normal->levels[1][3] - 180) <= 1);

    const auto uneven =
        kiln::make_texture(5, 3, std::vector<uint8_t>(60, 200), kiln::TextureUse::kColor);
    REQUIRE(uneven->levels.size() == 3);
    CHECK(uneven->levels[1].size() == 2 * 1 * 4);
    CHECK(uneven->levels[2] == std::vector<uint8_t>(4, 200));
}

TEST_CASE("images are compressed, except where every pixel matters") {
    using Use = kiln::TextureUse;
    CHECK(kiln::should_compress(256, 256, Use::kColor));
    CHECK(kiln::should_compress(256, 256, Use::kNormal));
    CHECK(!kiln::should_compress(64, 64, Use::kColor));
    CHECK(!kiln::should_compress(256, 256, Use::kPicture));
    CHECK(!kiln::should_compress(256, 256, Use::kWeights));

    // A size that does not fill the last blocks.
    const std::vector<uint8_t> pixels(130 * 127 * 4, 128);
    const auto sizes = [&](Use use) {
        const kiln::Texture small = kiln::compress(*kiln::make_texture(130, 127, pixels, use));
        REQUIRE(small.levels.size() == 8);
        return std::array{small.levels[0].size(), small.levels[7].size(),
                          small.agreement.empty() ? 0 : small.agreement[0].size()};
    };
    CHECK(sizes(Use::kColor) == std::array<size_t, 3>{33 * 32 * 16, 16, 0});
    CHECK(sizes(Use::kSurface) == std::array<size_t, 3>{33 * 32 * 16, 16, 0});
    CHECK(sizes(Use::kNormal) == std::array<size_t, 3>{33 * 32 * 16, 16, 33 * 32 * 8});
}

TEST_CASE("compressed images are kept on disk until others need the room") {
    const TempFolder folder;
    const auto image = [](uint8_t value) {
        return kiln::compress(*kiln::make_texture(128, 128, std::vector<uint8_t>(65536, value),
                                                  kiln::TextureUse::kNormal));
    };
    const kiln::Texture first = image(10);
    const kiln::TextureCache cache(folder.path / "cache");
    const auto key = [](const char* file) {
        return kiln::TextureCache::key(file, kiln::TextureUse::kNormal);
    };
    CHECK(!cache.load(key("first")));
    cache.store(key("first"), first);
    const std::optional<kiln::Texture> loaded = cache.load(key("first"));
    REQUIRE(loaded.has_value());
    CHECK(loaded->width == 128);
    CHECK(loaded->format == kiln::PixelFormat::kBc5);
    CHECK(loaded->levels == first.levels);
    CHECK(loaded->agreement == first.agreement);
    CHECK(!cache.load(key("other")));
    CHECK(!cache.load(kiln::TextureCache::key("first", kiln::TextureUse::kColor)));

    // Damaged files are not used.
    const auto files = [&] {
        std::vector<fs::path> found;
        for (const auto& entry : fs::directory_iterator(folder.path / "cache")) {
            found.push_back(entry.path());
        }
        return found;
    };
    REQUIRE(files().size() == 1);
    const std::string whole = kiln::read_file(files()[0]).value();
    std::string changed = whole;
    changed[whole.size() / 2] ^= 1;
    for (const std::string& bad : {whole.substr(0, 10), whole.substr(0, 9000), changed}) {
        CHECK(!kiln::write_file(files()[0], bad));
        CHECK(!cache.load(key("first")));
    }

    // There is room for two, and the first has just been used.
    const kiln::TextureCache small(folder.path / "cache", whole.size() * 5 / 2);
    small.store(key("first"), first);
    small.store(key("second"), image(20));
    using namespace std::chrono_literals;
    for (const fs::path& file : files()) {
        fs::last_write_time(file, fs::file_time_type::clock::now() - 1h);
    }
    CHECK(small.load(key("first")).has_value());
    small.store(key("third"), image(30));
    CHECK(files().size() == 2);
    CHECK(small.load(key("first")).has_value());
    CHECK(!small.load(key("second")));
    CHECK(small.load(key("third")).has_value());

    // What this program has used stays, even if it is more than there is room for.
    small.store(key("fourth"), image(40));
    small.store(key("fifth"), image(50));
    CHECK(files().size() == 4);
    CHECK(small.load(key("first")).has_value());

    // Without a folder, nothing happens.
    const kiln::TextureCache none{fs::path()};
    none.store(key("first"), first);
    CHECK(!none.load(key("first")));
}

TEST_CASE("simpler versions of large meshes are kept on disk") {
    // A field of bumps.
    constexpr uint32_t kSide = 100;
    kiln::Geometry bumps;
    for (uint32_t i = 0; i < kSide * kSide; ++i) {
        const float x = static_cast<float>(i % kSide) / kSide;
        const float z = static_cast<float>(i / kSide) / kSide;
        bumps.vertices.push_back(
            {{x, 0.02f * std::sin(x * 30.0f) * std::sin(z * 20.0f), z}, x, {0, 1, 0}, z});
        if (i % kSide + 1 == kSide || i / kSide + 1 == kSide) continue;
        for (const uint32_t corner : {i, i + kSide, i + 1, i + 1, i + kSide, i + kSide + 1}) {
            bumps.indices.push_back(corner);
        }
    }
    const TempFolder folder;
    const kiln::DiskCache cache(folder.path / "cache", ".kilnmesh");
    kiln::Geometry made = bumps;
    kiln::add_levels(made, cache);
    REQUIRE(made.levels.size() > 1);
    const auto files = [&] {
        std::vector<fs::path> found;
        for (const auto& entry : fs::directory_iterator(folder.path / "cache")) {
            found.push_back(entry.path());
        }
        return found;
    };
    REQUIRE(files().size() == 1);

    const auto check_same = [&](const kiln::Geometry& other) {
        REQUIRE(other.levels.size() == made.levels.size());
        for (size_t i = 0; i < made.levels.size(); ++i) {
            CHECK(other.levels[i].indices == made.levels[i].indices);
            CHECK(other.levels[i].error == made.levels[i].error);
        }
        CHECK(other.level_vertices.size() == made.level_vertices.size());
        REQUIRE(other.slides.size() == made.slides.size());
        for (size_t i = 0; i < made.slides.size(); ++i) {
            CHECK(other.slides[i].target == made.slides[i].target);
            CHECK(other.slides[i].code == made.slides[i].code);
        }
        REQUIRE(other.regions.size() == made.regions.size());
        REQUIRE(other.region_levels.size() == made.region_levels.size());
        for (size_t i = 0; i < made.regions.size(); ++i) {
            CHECK(other.regions[i].end == made.regions[i].end);
        }
        for (size_t i = 0; i < made.region_levels.size(); ++i) {
            CHECK(other.region_levels[i].first == made.region_levels[i].first);
            CHECK(other.region_levels[i].count == made.region_levels[i].count);
            CHECK(other.region_levels[i].low == made.region_levels[i].low);
            CHECK(other.region_levels[i].high == made.region_levels[i].high);
        }
    };
    CHECK(!made.slides.empty());
    CHECK(!made.regions.empty());
    // It does read the file: this one says that there are no levels.
    const std::string whole = kiln::read_file(files()[0]).value();
    kiln::DiskCache::Key key;
    const uint64_t version = 9;
    key.add(&version, sizeof(version));
    key.add(bumps.vertices.data(), bumps.vertices.size() * sizeof(kiln::Vertex));
    key.add(bumps.indices.data(), bumps.indices.size() * sizeof(uint32_t));
    key.add(nullptr, 0);
    cache.store(key, kiln::pack_geometry({std::make_shared<kiln::Geometry>(bumps)}));
    kiln::Geometry none = bumps;
    kiln::add_levels(none, cache);
    CHECK(none.levels.empty());
    CHECK(!kiln::write_file(files()[0], whole));
    kiln::Geometry found = bumps;
    kiln::add_levels(found, cache);
    check_same(found);
    // Neither a damaged file nor one that ends too early is used.
    for (const std::string& bad : {whole.substr(0, 100), std::string()}) {
        CHECK(!kiln::write_file(files()[0], bad));
        kiln::Geometry again = bumps;
        kiln::add_levels(again, cache);
        check_same(again);
    }
    cache.store(key, whole.substr(0, whole.size() / 2));
    kiln::Geometry again = bumps;
    kiln::add_levels(again, cache);
    check_same(again);
    // Another mesh gets its own.
    kiln::Geometry other = bumps;
    other.vertices[0].position.y += 0.1f;
    kiln::add_levels(other, cache);
    CHECK(files().size() == 2);
}

TEST_CASE("blend shapes stay with their vertices in levels and in the cache") {
    constexpr uint32_t kSide = 100;
    kiln::Geometry bumps;
    kiln::BlendShapes& shapes = bumps.shapes;
    shapes.names = {"left", "right"};
    shapes.rest = {0.0f, 0.5f};
    shapes.first = {0};
    for (uint32_t i = 0; i < kSide * kSide; ++i) {
        const float x = static_cast<float>(i % kSide) / kSide;
        const float z = static_cast<float>(i / kSide) / kSide;
        bumps.vertices.push_back(
            {{x, 0.02f * std::sin(x * 30.0f) * std::sin(z * 20.0f), z}, x, {0, 1, 0}, z});
        // Every second vertex moves by its own place.
        if (i % 2 == 0)
            shapes.moves.emplace_back(x < 0.5f ? 0 : 1, glm::vec3(x, 0, z), glm::vec3(1));
        shapes.first.push_back(static_cast<uint32_t>(shapes.moves.size()));
        if (i % kSide + 1 == kSide || i / kSide + 1 == kSide) continue;
        for (const uint32_t corner : {i, i + kSide, i + 1, i + 1, i + kSide, i + kSide + 1}) {
            bumps.indices.push_back(corner);
        }
    }
    const TempFolder folder;
    const kiln::DiskCache cache(folder.path / "cache", ".kilnmesh");
    for (const char* from : {"made", "cached"}) {
        CAPTURE(from);
        kiln::Geometry mesh = bumps;
        kiln::add_levels(mesh, cache);
        REQUIRE(!mesh.levels.empty());
        CHECK(mesh.vertices[1].position != bumps.vertices[1].position);  // they are sorted
        CHECK(mesh.shapes.names == shapes.names);
        CHECK(mesh.shapes.rest == shapes.rest);
        REQUIRE(mesh.shapes.first.size() == mesh.vertices.size() + 1);
        CHECK(mesh.shapes.moves.size() == shapes.moves.size());
        size_t wrong = 0;
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            const glm::vec3 place = mesh.vertices[i].position;
            for (uint32_t j = mesh.shapes.first[i]; j < mesh.shapes.first[i + 1]; ++j) {
                const kiln::ShapeMove& move = mesh.shapes.moves[j];
                const glm::vec3 expected(place.x, 0, place.z);
                if (glm::distance(move.position(), expected) > 0.001f) ++wrong;
                if (move.shape != (place.x < 0.5f ? 0u : 1u)) ++wrong;
            }
        }
        CHECK(wrong == 0);
    }
    // Other shapes are another mesh.
    kiln::Geometry other = bumps;
    other.shapes.names[0] = "up";
    kiln::add_levels(other, cache);
    CHECK(other.shapes.names[0] == "up");
}

TEST_CASE("the cache knows a file by any way to write its path") {
    const TempFolder folder;
    std::filesystem::create_directories(folder.path / "meshes");
    REQUIRE_FALSE(kiln::write_file(folder.path / "meshes/a.glb", "first"));
    REQUIRE_FALSE(kiln::write_file(folder.path / "meshes/b.glb", "first"));
    const auto key = [&](const char* path) {
        const auto made = kiln::geometry_key(folder.path / path);
        REQUIRE(made.has_value());
        return std::pair(made->parts[0], made->parts[1]);
    };
    CHECK(key("meshes/a.glb") == key("./meshes/../meshes/a.glb"));
    CHECK(key("meshes/a.glb") != key("meshes/b.glb"));
    CHECK_FALSE(kiln::geometry_key(folder.path / "meshes/c.glb").has_value());
}

TEST_CASE("a model from the cache is the same as from its file") {
    const TempFolder folder;
    REQUIRE(!kiln::write_image(folder.path / "colors.png",
                               kiln::Image{4, 4, nvrhi::Format::SRGBA8_UNORM,
                                           std::vector<std::byte>(64, std::byte{200})}));
    std::string data = kiln::read_file(folder.path / "colors.png").value();
    const size_t image_size = data.size();
    data.resize((data.size() + 3) / 4 * 4, '\0');
    const auto add = [&](const auto& list) {
        const size_t at = data.size();
        data.append(reinterpret_cast<const char*>(list.data()), list.size() * sizeof(list[0]));
        return at;
    };
    constexpr uint32_t kSide = 100;
    std::vector<glm::vec3> positions;
    std::vector<glm::vec2> uvs;
    std::vector<uint32_t> indices;
    for (uint32_t i = 0; i < kSide * kSide; ++i) {
        const glm::vec2 at(static_cast<float>(i % kSide) / kSide,
                           static_cast<float>(i / kSide) / kSide);
        positions.push_back({at.x, 0.02f * std::sin(at.x * 30.0f) * std::sin(at.y * 20.0f), at.y});
        uvs.push_back(at);
        if (i % kSide + 1 == kSide || i / kSide + 1 == kSide) continue;
        indices.insert(indices.end(), {i, i + kSide, i + 1, i + 1, i + kSide, i + kSide + 1});
    }
    const std::vector<float> times = {0.0f, 1.0f};
    const std::vector<glm::vec3> moves = {glm::vec3(0.0f), glm::vec3(1.0f)};
    const size_t position_at = add(positions), uv_at = add(uvs), index_at = add(indices);
    const size_t time_at = add(times), move_at = add(moves);
    const auto view = [](size_t at, size_t size) {
        return kiln::Json{{"buffer", 0}, {"byteOffset", at}, {"byteLength", size}};
    };
    const auto accessor = [](int buffer_view, int type, size_t count, const char* shape) {
        return kiln::Json{{"bufferView", buffer_view},
                          {"componentType", type},
                          {"count", count},
                          {"type", shape}};
    };
    constexpr int kFloat = 5126;
    const kiln::Json file = {
        {"asset", {{"version", "2.0"}}},
        {"buffers", {{{"byteLength", data.size()}}}},
        {"bufferViews",
         {view(0, image_size), view(position_at, positions.size() * 12),
          view(uv_at, uvs.size() * 8), view(index_at, indices.size() * 4), view(time_at, 8),
          view(move_at, 24)}},
        {"accessors",
         {accessor(1, kFloat, positions.size(), "VEC3"), accessor(2, kFloat, uvs.size(), "VEC2"),
          accessor(3, 5125, indices.size(), "SCALAR"), accessor(4, kFloat, 2, "SCALAR"),
          accessor(5, kFloat, 2, "VEC3")}},
        {"images", {{{"bufferView", 0}, {"mimeType", "image/png"}}}},
        {"textures", {{{"source", 0}}}},
        {"materials",
         {{{"pbrMetallicRoughness",
            {{"roughnessFactor", 0.3}, {"baseColorTexture", {{"index", 0}}}}}}}},
        {"meshes",
         {{{"primitives",
            {{{"attributes", {{"POSITION", 0}, {"TEXCOORD_0", 1}}},
              {"indices", 2},
              {"material", 0}}}}}}},
        {"nodes", {{{"mesh", 0}, {"translation", {0, 2, 0}}}}},
        {"scenes", {{{"nodes", {0}}}}},
        {"scene", 0}};
    const auto write = [&](const char* name, const kiln::Json& contents) {
        std::string json = contents.dump();
        json.resize((json.size() + 3) / 4 * 4, ' ');
        const auto number = [](size_t value) {
            const uint32_t word = static_cast<uint32_t>(value);
            return std::string(reinterpret_cast<const char*>(&word), sizeof(word));
        };
        REQUIRE(!kiln::write_file(folder.path / name,
                                  "glTF" + number(2) + number(28 + json.size() + data.size()) +
                                      number(json.size()) + "JSON" + json + number(data.size()) +
                                      std::string("BIN\0", 4) + data));
    };
    write("still.glb", file);
    kiln::Json moving = file;
    moving["animations"] = {
        {{"samplers", {{{"input", 3}, {"output", 4}}}},
         {"channels", {{{"sampler", 0}, {"target", {{"node", 0}, {"path", "translation"}}}}}}}};
    write("moving.glb", moving);

    const kiln::DiskCache cache(folder.path / "cache", ".kilnmesh");
    const auto files = [&] {
        const fs::directory_iterator all(folder.path / "cache");
        return std::distance(begin(all), end(all));
    };
    int count = 0;
    for (const std::string name : {"still.glb", "moving.glb"}) {
        CAPTURE(name);
        const auto fresh = kiln::load_ready_model(folder.path, name, cache);
        REQUIRE(fresh.ok());
        CHECK(files() == ++count);
        const auto cached = kiln::load_ready_model(folder.path, name, cache);
        REQUIRE(cached.ok());
        const kiln::Model& a = fresh.value();
        const kiln::Model& b = cached.value();
        REQUIRE(b.parts.size() == 1);
        const kiln::Geometry& x = *a.parts[0].geometry;
        const kiln::Geometry& y = *b.parts[0].geometry;
        REQUIRE(x.levels.size() > 1);
        REQUIRE(y.levels.size() == x.levels.size());
        CHECK(y.indices == x.indices);
        CHECK(y.skin.size() == x.skin.size());
        REQUIRE(y.vertices.size() == x.vertices.size());
        CHECK(std::memcmp(y.vertices.data(), x.vertices.data(),
                          x.vertices.size() * sizeof(kiln::Vertex)) == 0);
        for (size_t i = 0; i < x.levels.size(); ++i) {
            CHECK(y.levels[i].indices == x.levels[i].indices);
            CHECK(y.levels[i].error == x.levels[i].error);
            // Simple levels only need the first vertices.
            const auto& used = y.levels[i].indices;
            CHECK(*std::max_element(used.begin(), used.end()) + 1 == y.levels[i].vertex_count);
        }
        CHECK(y.levels.back().vertex_count < y.levels.front().vertex_count);
        REQUIRE(b.materials.size() == a.materials.size());
        CHECK(b.materials[0].roughness == doctest::Approx(0.3f));
        REQUIRE(b.materials[0].textures[0] != nullptr);
        CHECK(b.materials[0].textures[0]->levels == a.materials[0].textures[0]->levels);
        CHECK((b.skeleton != nullptr) == (name == "moving.glb"));
        CHECK(b.animations.size() == a.animations.size());
    }

    // A newer file is read again.
    kiln::Json higher = file;
    higher["nodes"][0]["translation"] = {0, 3, 0};
    write("still.glb", higher);
    fs::last_write_time(folder.path / "still.glb",
                        fs::file_time_type::clock::now() + std::chrono::seconds(2));
    const auto changed = kiln::load_ready_model(folder.path, "still.glb", cache);
    REQUIRE(changed.ok());
    CHECK(changed.value().parts[0].geometry->vertices[0].position.y > 2.9f);
    CHECK(files() == 3);
}

TEST_CASE("tangents follow the image across a surface") {
    for (const char* name : {"cube", "sphere", "plane"}) {
        CAPTURE(name);
        const kiln::Geometry mesh = kiln::make_builtin_mesh(name);
        for (const kiln::Vertex& vertex : mesh.vertices) {
            CHECK(std::abs(vertex.tangent.w) == 1.0f);
            CHECK(std::abs(glm::dot(glm::vec3(vertex.tangent), vertex.normal)) < 0.01f);
        }
    }
    kiln::Geometry no_uvs = kiln::make_builtin_mesh("cube");
    for (kiln::Vertex& vertex : no_uvs.vertices) {
        vertex.u = vertex.v = 0.0f;
        vertex.tangent = glm::vec4(0.0f);
    }
    kiln::make_tangents(no_uvs);
    CHECK(no_uvs.vertices[0].tangent == glm::vec4(0.0f));
}

TEST_CASE("solid shapes have no cracks") {
    using Point = std::array<float, 3>;
    for (const char* name : {"cube", "sphere", "cylinder"}) {
        CAPTURE(name);
        const kiln::Geometry mesh = kiln::make_builtin_mesh(name);
        // Every edge is shared by two triangles, which go along it in opposite directions.
        std::map<std::pair<Point, Point>, int> edges;
        const auto point = [&](size_t index) {
            const glm::vec3 position = mesh.vertices[mesh.indices[index]].position;
            return Point{position.x, position.y, position.z};
        };
        for (size_t i = 0; i < mesh.indices.size(); ++i) {
            const Point from = point(i);
            const Point to = point(i % 3 == 2 ? i - 2 : i + 1);
            ++edges[{from, to}];
            --edges[{to, from}];
        }
        CHECK(std::ranges::count_if(edges, [](const auto& edge) { return edge.second != 0; }) == 0);
    }
}

TEST_CASE("validation finds missing and damaged images") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    write("a.scene.json", R"({"entities": {}})");
    write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    write("a.material.json", R"({"base_color_texture": "stone.png"})");
    CHECK(kiln::validate_project(folder.path).size() == 1);
    write("stone.png", "hello");
    const kiln::Errors damaged = kiln::validate_project(folder.path);
    REQUIRE(damaged.size() == 1);
    CHECK(damaged[0].file.ends_with("stone.png"));
}

TEST_CASE("normal maps are the right way up on imported meshes") {
    const auto model = kiln::load_model(kData / "crate.glb");
    REQUIRE(model.ok());
    const kiln::Geometry& mesh = *model.value().parts.at(0).geometry;
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        const kiln::Vertex& a = mesh.vertices[mesh.indices[i]];
        const kiln::Vertex& b = mesh.vertices[mesh.indices[i + 1]];
        const kiln::Vertex& c = mesh.vertices[mesh.indices[i + 2]];
        const glm::vec3 ab = b.position - a.position;
        const glm::vec3 ac = c.position - a.position;
        const glm::vec2 ab_uv(b.u - a.u, b.v - a.v);
        const glm::vec2 ac_uv(c.u - a.u, c.v - a.v);
        const float area = ab_uv.x * ac_uv.y - ac_uv.x * ab_uv.y;
        REQUIRE(area != 0.0f);
        const glm::vec3 right = (ab * ac_uv.y - ac * ab_uv.y) / area;
        const glm::vec3 down = (ac * ab_uv.x - ab * ac_uv.x) / area;
        const glm::vec3 tangent(a.tangent);
        CHECK(glm::dot(tangent, right) > 0.0f);
        CHECK(glm::dot(glm::cross(a.normal, tangent) * a.tangent.w, down) < 0.0f);
    }
}

namespace {

// Writes a panorama in the .hdr format.
void write_hdr(const std::filesystem::path& path, uint32_t width,
               const std::function<glm::vec3(glm::vec3 direction)>& color) {
    const uint32_t height = width / 2;
    std::string file = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(height) +
                       " +X " + std::to_string(width) + "\n";
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            const glm::vec3 value = color(
                kiln::sky_direction((static_cast<float>(x) + 0.5f) / static_cast<float>(width),
                                    (static_cast<float>(y) + 0.5f) / static_cast<float>(height)));
            int exponent = 0;
            std::frexp(std::max({value.x, value.y, value.z}), &exponent);
            for (int c = 0; c < 3; ++c) {
                file += static_cast<char>(static_cast<int>(std::ldexp(value[c], 8 - exponent)));
            }
            file += static_cast<char>(exponent + 128);
        }
    }
    REQUIRE_FALSE(kiln::write_file(path, file).has_value());
}

}  // namespace

TEST_CASE("the sun is taken out of a sky, and nothing else is") {
    const TempFolder folder;
    const std::filesystem::path path = folder.path / "sky.hdr";
    const glm::vec3 to_sun = glm::normalize(glm::vec3(1, 1, -1));
    // 3 degrees wide, so that it covers a few pixels.
    const float edge = std::cos(glm::radians(1.5f));
    write_hdr(path, 1024, [&](glm::vec3 direction) {
        return glm::dot(direction, to_sun) > edge ? glm::vec3(2000, 1600, 1000) : glm::vec3(0.5f);
    });
    const auto sky = kiln::load_sky(path, true);
    REQUIRE_MESSAGE(sky.ok(), sky.error().message);
    REQUIRE(sky.value()->sun.has_value());
    const kiln::Sky::Sun& sun = *sky.value()->sun;
    CHECK(glm::dot(sun.direction, to_sun) > std::cos(glm::radians(0.3f)));
    CHECK(sun.angle == doctest::Approx(3.0f).epsilon(0.05));
    const float solid_angle = 2.0f * std::numbers::pi_v<float> * (1.0f - edge);
    CHECK(sun.color.x == doctest::Approx(2000.0f * solid_angle).epsilon(0.05));
    CHECK(sun.color.z == doctest::Approx(1000.0f * solid_angle).epsilon(0.05));
    float brightest = 0.0f;
    for (const glm::vec3& pixel : sky.value()->pixels) brightest = std::max(brightest, pixel.x);
    CHECK(brightest < 10.0f);

    CHECK_FALSE(kiln::load_sky(path, false).value()->sun.has_value());
    // A studio light is too large to be a sun.
    write_hdr(path, 256, [&](glm::vec3 direction) {
        return glm::vec3(glm::dot(direction, to_sun) > 0.9f ? 500.0f : 0.5f);
    });
    CHECK_FALSE(kiln::load_sky(path, true).value()->sun.has_value());
}

TEST_CASE("only panoramas can be used as a sky") {
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.hdr", "nothing").has_value());
    CHECK_FALSE(kiln::load_sky(folder.path / "a.hdr", true).ok());
    REQUIRE_FALSE(kiln::write_file(
                      folder.path / "b.hdr",
                      "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 2\n" + std::string(16, '\x40'))
                      .has_value());
    const auto square = kiln::load_sky(folder.path / "b.hdr", true);
    REQUIRE_FALSE(square.ok());
    CHECK(square.error().hint.find("twice") != std::string::npos);
}

TEST_CASE("smaller versions of cutouts keep their coverage, and hidden colors stay hidden") {
    // Thin white lines on invisible black.
    std::vector<uint8_t> pixels(size_t{64} * 64 * 4, 0);
    for (size_t i = 0; i < pixels.size(); i += 4) {
        if (i / 4 % 8 == 0) std::fill_n(&pixels[i], 4, uint8_t{255});
    }
    const auto texture = kiln::make_texture(64, 64, pixels, kiln::TextureUse::kCutout);
    for (size_t level = 1; level <= 3; ++level) {
        CAPTURE(level);
        const std::vector<uint8_t>& small = texture->levels[level];
        size_t visible = 0;
        for (size_t i = 3; i < small.size(); i += 4) {
            visible += small[i] >= 128 ? 1 : 0;
            if (small[i] > 0) CHECK(small[i - 1] == 255);
        }
        CHECK(visible > 0);
    }
    const auto faded = kiln::make_texture(64, 64, pixels, kiln::TextureUse::kColorAlpha);
    CHECK(faded->levels[1][3] == 128);
}

TEST_CASE("mesh files keep the transparency and finish of their materials") {
    const TempFolder folder;
    // One triangle without indices, for each of two materials.
    const std::string file = R"({"asset": {"version": "2.0"}, "scene": 0,
        "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "buffers": [{"byteLength": 36, "uri":
            "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "materials": [{"alphaMode": "MASK", "alphaCutoff": 0.25, "doubleSided": true},
                      {"alphaMode": "BLEND",
                       "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 0.5]}},
                      {"extensions": {"KHR_materials_clearcoat": {
                          "clearcoatFactor": 0.75, "clearcoatRoughnessFactor": 0.25}}},
                      {"extensions": {"KHR_materials_sheen": {
                          "sheenColorFactor": [0.5, 0.25, 0.5], "sheenRoughnessFactor": 0.25}}},
                      {"extensions": {"KHR_materials_anisotropy": {"anisotropyStrength": 0.5}}}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0},
                                   {"attributes": {"POSITION": 0}, "material": 1}]}]})";
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.gltf", file).has_value());
    const auto model = kiln::load_model(folder.path / "a.gltf");
    REQUIRE_MESSAGE(model.ok(), model.error().message);
    const auto& materials = model.value().materials;
    CHECK(materials.at(0).transparency == kiln::Transparency::kCutout);
    CHECK(materials.at(0).cutoff == 0.25f);
    CHECK(materials.at(0).double_sided);
    CHECK(materials.at(1).transparency == kiln::Transparency::kFade);
    CHECK(materials.at(1).opacity == 0.5f);
    CHECK_FALSE(materials.at(1).double_sided);
    CHECK(materials.at(1).finish == kiln::Finish::kPlain);
    CHECK(materials.at(2).finish == kiln::Finish::kClearCoat);
    CHECK(materials.at(2).finish_strength == 0.75f);
    CHECK(materials.at(2).finish_roughness == 0.25f);
    CHECK(materials.at(3).finish == kiln::Finish::kCloth);
    CHECK(materials.at(3).finish_strength == 0.5f);
    CHECK(materials.at(3).finish_tint == 0.5f);
    CHECK(materials.at(4).finish == kiln::Finish::kBrushed);
    CHECK(materials.at(4).finish_strength == 0.5f);
}

TEST_CASE("validation finds wrong files with copies, and copies that would have to move") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    const auto validate = [&](const std::string& copies, const std::string& more = "") {
        write("trees.copies.json", copies);
        write("a.scene.json",
              R"({"entities": {"a": {)" + more +
                  R"("mesh": {"source": "cube", "copies": "trees.copies.json"}}}})");
        return kiln::validate_project(folder.path);
    };
    write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    CHECK(validate(R"({"copies": [[1, 2, 3], [1, 2, 3, 90], [1, 2, 3, 90, 0.5]]})").empty());
    CHECK(validate(R"({"copies": []})").empty());
    for (const char* wrong :
         {"[]", R"({"copy": []})", R"({"copies": [[1, 2]]})", R"({"copies": [[1, 2, "a"]]})",
          R"({"copies": [[1, 2, 3, 0, 0]]})", R"({"copies": [[1, 2, 3, 0, 1, 2]]})"}) {
        CAPTURE(wrong);
        const kiln::Errors errors = validate(wrong);
        REQUIRE(errors.size() == 1);
        CHECK(errors[0].file.ends_with("trees.copies.json"));
        CHECK_FALSE(errors[0].hint.empty());
    }
    CHECK(validate(R"({"copies": []})", R"("collider": {}, "rigid_body": {}, )").size() == 1);
    write("a.scene.json", R"({"entities": {"a": {"mesh": {"source": "cube",
        "copies": "trees.copies.json", "blend_shapes": {"smile": 1}}}}})");
    CHECK(kiln::validate_project(folder.path).size() == 1);
}

TEST_CASE("grass grows on landscapes, and nowhere else") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    kiln::Image image;
    image.width = image.height = 9;
    image.format = nvrhi::Format::SRGBA8_UNORM;
    image.pixels.resize(size_t{9} * 9 * 4, std::byte{255});
    REQUIRE_FALSE(kiln::write_image(folder.path / "heights.png", image));
    write("hill.terrain.json", R"({"heights": "heights.png", "size": [40, 5, 40]})");
    write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    const auto problems = [&](const std::string& mesh, const std::string& grass) {
        write("a.scene.json",
              R"({"entities": {"eye": {"camera": {}}, "land": {"mesh": {"source": ")" + mesh +
                  R"("}}, "meadow": {"parent": "land", "grass": )" + grass + "}}}");
        return kiln::validate_project(folder.path);
    };
    CHECK(problems("hill.terrain.json", "{}").empty());
    CHECK(problems("hill.terrain.json", R"({"density": 90, "height": 0.8, "wind": 0})").empty());
    CHECK(problems("cube", "{}").size() == 1);
    CHECK(problems("hill.terrain.json", R"({"density": -1})").size() == 1);
    CHECK(problems("hill.terrain.json", R"({"heihgt": 1})").size() == 1);

    // What the renderer gets.
    REQUIRE(
        problems("hill.terrain.json", R"({"distance": 33, "height": 0.8, "layer": 2})").empty());
    kiln::Errors errors;
    kiln::AssetCache assets(folder.path);
    kiln::Ui ui(64, 64);
    auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    REQUIRE(errors.empty());
    CHECK(kiln::extract_render_scene(*world, assets, ui, {64, 64}, errors).copies.empty());
    // The landscape has no layers.
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message.find("layer 2") != std::string::npos);
    errors.clear();
    world->get<kiln::Grass>(world->find("meadow"))->layer = 0;
    const kiln::RenderScene scene =
        kiln::extract_render_scene(*world, assets, ui, {64, 64}, errors);
    CHECK(errors.empty());
    REQUIRE(scene.copies.size() == 1);
    const kiln::RenderScene::CopiedMesh& grass = scene.copies[0];
    CHECK(grass.max_distance == 33.0f);
    REQUIRE(grass.mesh >= kiln::builtin_meshes().size());
    const kiln::Geometry& tuft = *scene.meshes.at(grass.mesh - kiln::builtin_meshes().size());
    float highest = 0.0f;
    for (const kiln::Vertex& vertex : tuft.vertices) {
        highest = std::max(highest, vertex.position.y);
    }
    CHECK(highest == doctest::Approx(0.8f));
    REQUIRE(scene.materials.at(grass.material).custom);
    CHECK(scene.materials[grass.material].custom->is_grass());
}

TEST_CASE("copies are the same however their file is written") {
    const TempFolder folder;
    const auto load = [&](const std::string& text) {
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.copies.json", text));
        kiln::Errors errors;
        const std::vector<kiln::Copy> copies =
            kiln::load_copies(folder.path / "a.copies.json", errors);
        return errors.empty() ? copies : std::vector<kiln::Copy>();
    };
    // The last one has an escaped name, which only the general reader knows.
    for (const char* text :
         {R"({"copies":[[1,-2.5,3e1],[0,0,0.125,45,2]]})",
          "{ \"copies\": [\n [1, -2.5, 30.0],\r\n\t[0, -0, 0.125, 45, 2.0] ] }\n",
          R"({"c\u006fpies": [[1, -2.5, 30], [0, 0, 0.125, 45, 2]]})"}) {
        CAPTURE(text);
        const std::vector<kiln::Copy> copies = load(text);
        REQUIRE(copies.size() == 2);
        CHECK(copies[0].position == glm::vec3(1.0f, -2.5f, 30.0f));
        CHECK(copies[0].size == 1.0f);
        CHECK(copies[1].turn == 45.0f);
        CHECK(copies[1].size == 2.0f);
    }
    for (const char* text : {R"({"copies": [[1, 2, 3],]})", R"({"copies": [[1, 2, 03]]})",
                             R"({"copies": [[1, 2, .5]]})", R"({"copies": [[1, 2, 3.]]})",
                             R"({"copies": [[1, 2, 3]]} x)", R"({"copies": [[1, 2, 3])",
                             R"({"copies": [[1, 2, inf]]})", R"({"copies": [[1 2, 3, 4]]})"}) {
        CAPTURE(text);
        CHECK(load(text).empty());
    }
}

TEST_CASE("copies are packed into 16 bytes, and come out as they were") {
    for (const kiln::Copy& copy : {kiln::Copy{{1.5f, -2.0f, 4000.25f}, 90.0f, 1.0f},
                                   kiln::Copy{{0.0f, 0.0f, 0.0f}, -90.0f, 0.37f},
                                   kiln::Copy{{0.0f, 0.0f, 0.0f}, 719.999f, 25.0f}}) {
        const kiln::Copy found = kiln::PackedCopy(copy).unpack();
        CHECK(found.position == copy.position);
        CHECK(found.size == doctest::Approx(copy.size).epsilon(0.001));
        const float turned = std::remainder(found.turn - copy.turn, 360.0f);
        CHECK(std::abs(turned) < 0.006f);
    }
}

TEST_CASE("copies are split into tiles that are close together, and into even layers") {
    using kiln::CopyTiles;
    std::vector<kiln::Copy> copies;
    for (int i = 0; i < 128 * 128; ++i) {
        // Every place in a square, in an order that jumps around.
        const int at = i * 1571 % (128 * 128);
        copies.push_back({glm::vec3(at % 128, 0, at / 128)});
    }
    const CopyTiles tiles(copies);
    CHECK(tiles.count() == copies.size());
    std::set<std::pair<float, float>> found;
    tiles.for_each(
        [&](const kiln::Copy& copy) { found.insert({copy.position.x, copy.position.z}); });
    CHECK(found.size() == copies.size());

    REQUIRE(tiles.layers().size() == 4);
    float before = 0.0f;
    float spacing = 8.0f;
    for (const CopyTiles::Layer& layer : tiles.layers()) {
        CHECK(layer.from == before);
        CHECK(layer.first_copy % CopyTiles::kPerPage == 0);
        before = layer.to;
        // As many in each quarter of the square.
        int in_quarter = 0;
        uint32_t clusters = 0;
        const auto enter = [](const CopyTiles::Node&, int&) { return true; };
        const auto look_at = [&](uint32_t index, const CopyTiles::Node& node, int) {
            ++clusters;
            CHECK(node.box.high.x - node.box.low.x <= 16.0f * spacing);
            const CopyTiles::Cluster cluster = tiles.cluster(layer, index);
            for (uint32_t i = cluster.first; i < cluster.first + cluster.count; ++i) {
                const glm::vec3 position = tiles.copies()[i].position;
                CHECK(position.x >= node.box.low.x);
                CHECK(position.z <= node.box.high.z);
                in_quarter += position.x < 64 && position.z < 64 ? 1 : 0;
            }
        };
        tiles.visit(layer, CopyTiles::Part::kCluster, 0, enter, look_at);
        CHECK(clusters == layer.cluster_count);
        const float share = (layer.to - layer.from) * static_cast<float>(copies.size());
        CHECK(static_cast<float>(in_quarter) == doctest::Approx(share / 4).epsilon(0.05));
        spacing = std::max(spacing / 2, 1.0f);
    }
    CHECK(before == 1.0f);
    CHECK(CopyTiles({{glm::vec3(1.0f)}}).layers().size() == 1);
    CHECK(CopyTiles({}).count() == 0);
}

TEST_CASE("far away, fewer copies cover as much of the picture") {
    using kiln::Thinning;
    CHECK(Thinning::growth(Thinning::limit(100.0f, 0.0f)) == 1.0f);
    CHECK(Thinning::fade(Thinning::limit(50.0f, 100.0f), 1.0f) == 1.0f);
    float last = 1.0f;
    for (const float distance : {100.0f, 105.0f, 130.0f, 200.0f, 400.0f, 800.0f}) {
        CAPTURE(distance);
        const float limit = Thinning::limit(distance, 100.0f);
        const float growth = Thinning::growth(limit);
        double area = 0.0;
        for (int i = 0; i < 10000; ++i) {
            const float rank = (static_cast<float>(i) + 0.5f) / 10000.0f;
            area += std::pow(growth * Thinning::fade(limit, rank), 2.0f);
        }
        CHECK(area / 10000.0 == doctest::Approx(1.0).epsilon(0.01));
        CHECK(growth >= last);
        // They look as large as at the first distance, or a little smaller.
        CHECK(growth <= distance / 100.0f * 1.01f);
        last = growth;
    }
    CHECK(Thinning::growth(Thinning::limit(1e9f, 100.0f)) == doctest::Approx(last));
}

TEST_CASE("the picture has copies at their places, but nothing hidden, too far, or turned off") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    write("trees.copies.json", R"({"copies": [[0, 0, -5], [0, 0, -15, 90, 2], [0, 0, -50]]})");
    write("a.scene.json", R"({"entities": {
        "camera": {"transform": {"position": [0, 0, 10]}, "camera": {}},
        "trees": {"transform": {"position": [0, 1, 10]},
                  "mesh": {"source": "cube", "copies": "trees.copies.json",
                           "min_distance": 10, "max_distance": 40}},
        "near": {"transform": {"position": [0, 0, 5]},
                 "mesh": {"source": "cube", "min_distance": 6}},
        "hidden": {"mesh": {"source": "cube", "visible": false}},
        "off": {"light": {"type": "point", "intensity": 0}},
        "on": {"light": {"type": "point"}}}})");
    kiln::Errors errors;
    const auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    REQUIRE(errors.empty());
    kiln::AssetCache assets(folder.path);
    kiln::Ui ui(100, 100);
    const kiln::RenderScene scene =
        kiln::extract_render_scene(*world, assets, ui, glm::vec2(100), errors);
    CHECK(errors.empty());
    CHECK(scene.lights.size() == 1);
    CHECK(scene.instances.empty());
    REQUIRE(scene.copies.size() == 1);
    const kiln::RenderScene::CopiedMesh& trees = scene.copies[0];
    std::vector<glm::mat4> shown;
    trees.places->for_each([&](const kiln::Copy& copy) {
        const glm::mat4 tree = trees.world * copy.matrix();
        if (trees.in_range(tree[3], scene.camera_world[3])) shown.push_back(tree);
    });
    REQUIRE(shown.size() == 1);
    CHECK(shown[0][3] == glm::vec4(0, 1, -5, 1));
    CHECK(glm::length(shown[0][0]) == doctest::Approx(2.0f));
    CHECK(shown[0][0].z == doctest::Approx(-2.0f));
    const auto visible = kiln::visible_entities(scene, glm::vec2(100));
    REQUIRE(visible.size() == 1);
    CHECK(visible[0].distance == doctest::Approx(std::hypot(15.0f, 1.0f)));
}

TEST_CASE("a split picture has different things and another camera on the left") {
    const TempFolder folder;
    const auto load = [&](const std::string& compare) {
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", R"({"entities": {
            "camera": {"transform": {"position": [0, 0, 10]}, "camera": {"exposure": 1},
                       "film": {"grain": 0.5})" + compare + R"(},
            "old": {"transform": {"position": [5, 0, 0]}, "camera": {"exposure": 2}},
            "both": {"mesh": {"source": "cube"}},
            "before": {"compare_side": {"side": "left"}, "light": {"type": "point"}},
            "part": {"parent": "before", "mesh": {"source": "sphere"}},
            "sky": {"parent": "before", "environment": {"color": [1, 0, 0]}},
            "after": {"compare_side": {"side": "right"}, "mesh": {"source": "plane"}}}})"));
        kiln::Errors errors;
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
        REQUIRE(errors.empty());
        return world;
    };
    kiln::AssetCache assets(folder.path);
    kiln::Ui ui(100, 100);
    kiln::Errors errors;
    const auto seen = [&](const std::string& compare) {
        return kiln::extract_render_scene(*load(compare), assets, ui, glm::vec2(100), errors);
    };
    for (const char* compare : {"", R"(, "compare": {"split": 0})"}) {
        const kiln::RenderScene plain = seen(compare);
        CHECK_FALSE(plain.comparison);
        CHECK(plain.instances.size() == 2);
        CHECK(plain.lights.empty());
    }
    const kiln::RenderScene right =
        seen(R"(, "compare": {"left_camera": "old", "left_draws_all": true})");
    REQUIRE(errors.empty());
    REQUIRE(right.comparison);
    const kiln::RenderScene& left = *right.comparison->left;
    CHECK(right.instances.size() == 2);
    CHECK(right.environment == glm::vec3(0.0f));
    CHECK(right.camera.exposure == 1.0f);
    CHECK_FALSE(right.draws_all);
    CHECK(left.instances.size() == 2);
    CHECK(left.instances[0].entity != left.instances[1].entity);
    CHECK(left.lights.size() == 1);
    CHECK(left.environment.r > 0.0f);
    CHECK(left.camera.exposure == 2.0f);
    CHECK_FALSE(left.film);
    CHECK(left.draws_all);
    CHECK(left.camera_world == right.camera_world);

    seen(R"(, "compare": {"left_camera": "both"})");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message.find("both") != std::string::npos);
}

TEST_CASE("what grows on a landscape stands on it, only where it should, and in its tile") {
    auto land = std::make_shared<kiln::Terrain>();
    land->points = 129;
    land->size = {256, 40, 256};
    // Flat on the left, and a steep slope on the right.
    for (uint32_t z = 0; z < land->points; ++z) {
        for (uint32_t x = 0; x < land->points; ++x) {
            const uint32_t up = x > 64 ? (x - 64) * 1000 : 0;
            land->heights.push_back(static_cast<uint16_t>(1000 + up + z % 2 * 100));
        }
    }
    kiln::measure_patches(*land);
    // Only the half with a small Z.
    kiln::CoverMask mask{2, 64, {}};
    for (uint32_t i = 0; i < 128; ++i) mask.pixels.push_back(i < 64 ? 255 : 0);

    kiln::CoverSettings settings{2.0f, 0.5f, 1.5f, 90.0f, 3};
    const auto look = [&](const kiln::CopyTiles& tiles) {
        size_t count = 0;
        bool is_good = true;
        float smallest = 9.0f;
        float largest = 0.0f;
        glm::vec3 low(INFINITY);
        glm::vec3 high(-INFINITY);
        for (const kiln::CopyTiles::Layer& layer : tiles.layers()) {
            const auto enter = [](const kiln::CopyTiles::Node&, int&) { return true; };
            tiles.visit(
                layer, kiln::CopyTiles::Part::kCluster, 0, enter,
                [&](uint32_t number, const kiln::CopyTiles::Node& node, int) {
                    const auto cluster = tiles.cluster(layer, number);
                    for (uint32_t i = 0; i < cluster.count; ++i) {
                        const kiln::Copy copy = tiles.copy(cluster.first + i);
                        if (copy.size == 0.0f) continue;
                        ++count;
                        const glm::vec3 more(0.001f);
                        is_good &=
                            glm::all(glm::greaterThanEqual(copy.position, node.box.low - more)) &&
                            glm::all(glm::lessThanEqual(copy.position, node.box.high + more));
                        smallest = std::min(smallest, copy.size);
                        largest = std::max(largest, copy.size);
                        low = glm::min(low, copy.position);
                        high = glm::max(high, copy.position);
                    }
                });
        }
        CHECK(is_good);
        CHECK(smallest >= 0.5f);
        CHECK(smallest < 0.52f);
        CHECK(largest <= 1.5f);
        CHECK(largest > 1.48f);
        CHECK(low.x < -127.0f);
        CHECK(low.z < -127.0f);
        return std::pair(static_cast<double>(count), high);
    };
    const kiln::Result<kiln::CopyTiles> everywhere = kiln::CopyTiles::grow(land, {}, settings);
    REQUIRE(everywhere.ok());
    CHECK(look(everywhere.value()).first == doctest::Approx(2.0 * 256 * 256).epsilon(0.02));
    const auto half = look(kiln::CopyTiles::grow(land, mask, settings).value());
    CHECK(half.first == doctest::Approx(256.0 * 256).epsilon(0.05));
    CHECK(half.second.z < 6.0f);
    settings.max_slope = 10.0f;
    const auto flat = look(kiln::CopyTiles::grow(land, {}, settings).value());
    CHECK(flat.first == doctest::Approx(256.0 * 256).epsilon(0.05));
    CHECK(flat.second.x < 4.0f);

    settings.density = 1000.0f;
    land->size = {16000, 40, 16000};
    CHECK_FALSE(kiln::CopyTiles::grow(land, {}, settings).ok());
}

TEST_CASE("the patches of a landscape cover it once, with fewer points far away") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    // Rises toward +X, in 100 by 100 pixels, so that the last parts are narrower.
    constexpr uint32_t kPoints = 100;
    kiln::Image image;
    image.width = image.height = kPoints;
    image.format = nvrhi::Format::SRGBA8_UNORM;
    for (uint32_t i = 0; i < kPoints * kPoints; ++i) {
        const uint8_t gray = static_cast<uint8_t>(i % kPoints * 2);
        for (const uint8_t value : {gray, gray, gray, uint8_t{255}}) {
            image.pixels.push_back(static_cast<std::byte>(value));
        }
    }
    REQUIRE_FALSE(kiln::write_image(folder.path / "heights.png", image));
    write("hill.terrain.json", R"({"heights": "heights.png", "size": [198, 255, 99]})");
    const auto model = kiln::load_project_model(folder.path, "hill.terrain.json");
    if (!model.ok()) FAIL(kiln::to_string(model.error()));
    CHECK(model.value().parts.empty());
    REQUIRE(model.value().terrain != nullptr);
    const kiln::Terrain& terrain = *model.value().terrain;
    CHECK(terrain.points == kPoints);
    // Every 2 meters it gets 2 meters higher.
    CHECK(terrain.position(0, 0).x == doctest::Approx(-99.0f));
    CHECK(terrain.position(99, 0).x == doctest::Approx(99.0f));
    CHECK(terrain.height(99, 7) == doctest::Approx(198.0f));
    CHECK(terrain.across(0) == 2);
    CHECK(terrain.across(1) == 1);
    CHECK(terrain.patch({0, 1, 1}).low == doctest::Approx(128.0f));
    CHECK(terrain.patch({0, 1, 1}).high == doctest::Approx(198.0f));
    // A slope is flat, so its simpler versions fit exactly, apart from the light on it.
    CHECK(terrain.patch({0, 0, 0}).errors[0] == 0.0f);
    CHECK(terrain.patch({0, 0, 0}).errors[1] == doctest::Approx(0.1f * 2.0f * 2.0f));
    CHECK(terrain.patch({1, 0, 0}).errors[0] == doctest::Approx(0.1f * 2.0f * 2.0f));
    CHECK(terrain.patch({0, 0, 0}).errors[3] == doctest::Approx(0.1f * 8.0f * 2.0f));
    CHECK(terrain.patch({1, 0, 0}).errors[2] == doctest::Approx(0.1f * 8.0f * 2.0f));

    const auto choose = [](const kiln::Terrain& land, glm::vec3 eye) {
        const kiln::Terrain::Box box{eye, eye};
        return land.choose_patches({&box, 1}, 0.001f);
    };
    const auto covered = [&](glm::vec3 eye) {
        std::vector<int> times(size_t{kPoints - 1} * (kPoints - 1), 0);
        for (const kiln::Terrain::Place& place : choose(terrain, eye)) {
            const uint32_t width = kiln::Terrain::kPatchSquares << place.size;
            for (uint32_t z = place.z * width; z < std::min((place.z + 1) * width, 99u); ++z) {
                for (uint32_t x = place.x * width; x < std::min((place.x + 1) * width, 99u); ++x) {
                    ++times[z * 99 + x];
                }
            }
        }
        return std::all_of(times.begin(), times.end(), [](int count) { return count == 1; });
    };
    CHECK(choose(terrain, glm::vec3(0.0f)).size() == 4);
    CHECK(covered(glm::vec3(0.0f)));
    const glm::vec3 far(5000.0f, 0.0f, 0.0f);
    CHECK(choose(terrain, far).size() == 1);
    CHECK(covered(far));

    // A sharp ridge between the points of the larger patches needs all points, a plain does not.
    kiln::Terrain ridge;
    ridge.points = 1025;
    ridge.size = glm::vec3(1024.0f, 100.0f, 1024.0f);
    ridge.heights.assign(size_t{1025} * 1025, 0);
    for (size_t x = 0; x < 1025; ++x) ridge.heights[size_t{33} * 1025 + x] = 65535;
    kiln::measure_patches(ridge);
    CHECK(ridge.patch({0, 3, 0}).errors[1] == doctest::Approx(100.0f));
    CHECK(ridge.patch({3, 0, 0}).errors[0] == doctest::Approx(100.0f));
    CHECK(ridge.patch({3, 0, 1}).errors[4] == doctest::Approx(0.1f * 128.0f));
    for (const kiln::Terrain::Place& place : choose(ridge, far)) {
        CHECK((place.size == 0 || place.z > 0));
    }

    write("wide.terrain.json", R"({"heights": "missing.png"})");
    CHECK_FALSE(kiln::load_project_model(folder.path, "wide.terrain.json").ok());
    write("wide.terrain.json", R"({"size": [1, 1, 1]})");
    CHECK_FALSE(kiln::load_project_model(folder.path, "wide.terrain.json").ok());
}

TEST_CASE("the triangles of patches face up, and strips hang from all of their edges") {
    const kiln::Geometry patch = kiln::make_patch_triangles();
    constexpr uint32_t kRow = kiln::Terrain::kPatchSquares + 1;
    CHECK(patch.indices.size() == (64 * 64 + 4 * 64) * 6);
    REQUIRE(patch.levels.size() == kiln::Terrain::kSimplerPatches);
    CHECK(patch.levels[0].indices.size() == (32 * 32 + 4 * 32) * 6);
    // As the vertex shader places them.
    const auto place = [&](uint32_t number) {
        const uint32_t point = number % (kRow * kRow);
        return glm::vec3(point % kRow, number < kRow * kRow ? 0 : -1, point / kRow);
    };
    const auto check = [&](const kiln::Geometry& mesh, uint32_t first, glm::vec3 corner,
                           float width) {
        std::vector<const std::vector<uint32_t>*> versions = {&mesh.indices};
        for (const kiln::Geometry::Level& level : mesh.levels) versions.push_back(&level.indices);
        for (const std::vector<uint32_t>* indices : versions) {
            float up = 0.0f;
            for (size_t i = 0; i < indices->size(); i += 3) {
                const glm::vec3 a = place((*indices)[i] + first);
                const glm::vec3 b = place((*indices)[i + 1] + first);
                const glm::vec3 c = place((*indices)[i + 2] + first);
                for (const glm::vec3 point : {a, b, c}) {
                    const glm::vec3 inside = point - corner;
                    CHECK(std::min(inside.x, inside.z) >= 0.0f);
                    CHECK(std::max(inside.x, inside.z) <= width);
                }
                const glm::vec3 facing = glm::cross(b - a, c - a);
                up += 0.5f * facing.y;
                if (facing.y == 0.0f) {
                    CHECK(glm::dot(facing, (a + b + c) / 3.0f - corner - 0.5f * width) > 0.0f);
                }
            }
            CHECK(up == doctest::Approx(width * width));
        }
    };
    check(patch, 0, glm::vec3(0.0f), 64.0f);
    const kiln::Geometry block = kiln::make_block_triangles();
    REQUIRE(block.levels.size() == kiln::Terrain::kSimplerPatches);
    check(block, 0, glm::vec3(0.0f), 16.0f);
    check(block, kiln::first_of_block(3, 1), glm::vec3(48.0f, 0.0f, 16.0f), 16.0f);
}

TEST_CASE("validation checks the layers of materials") {
    const TempFolder folder;
    const auto write = [&](const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    };
    const auto validate = [&](const std::string& ground) {
        write("ground.material.json", ground);
        return kiln::validate_project(folder.path).size();
    };
    write("a.scene.json", R"({"entities": {}})");
    write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    write("grass.material.json", "{}");
    REQUIRE_FALSE(kiln::write_image(
        folder.path / "weights.png",
        kiln::Image{4, 4, nvrhi::Format::SRGBA8_UNORM, std::vector<std::byte>(64)}));
    const std::string weights = R"("layer_weights": "weights.png")";
    CHECK(validate(R"({"layers": ["grass.material.json"], )" + weights + "}") == 0);
    CHECK(validate(R"({"layers": ["gras.material.json"], )" + weights + "}") == 1);
    CHECK(validate(R"({"layers": ["grass.material.json"]})") == 1);
    CHECK(validate("{" + weights + "}") == 1);
    CHECK(validate(R"({"layers": ["ground.material.json"], )" + weights + "}") == 1);
}

TEST_CASE("simpler versions of a mesh keep its shape") {
    kiln::Geometry sphere = kiln::make_builtin_mesh("sphere");
    kiln::add_levels(sphere);
    REQUIRE(sphere.levels.size() >= 2);
    size_t last = sphere.indices.size();
    float error = 0.0f;
    for (const kiln::Geometry::Level& level : sphere.levels) {
        CHECK(level.indices.size() < last);
        CHECK(level.error > error);
        CHECK(level.error < 0.2f);
        last = level.indices.size();
        error = level.error;
        for (size_t i = 0; i < level.indices.size(); i += 3) {
            const glm::vec3 middle = (sphere.vertices[level.indices[i]].position +
                                      sphere.vertices[level.indices[i + 1]].position +
                                      sphere.vertices[level.indices[i + 2]].position) /
                                     3.0f;
            CHECK(std::abs(glm::length(middle) - 0.5f) < 1.5f * level.error + 1e-3f);
        }
    }
    // Long bands around the mesh would be in every picture that is taken from its middle.
    kiln::Geometry ball;
    constexpr uint32_t kAcross = 200;
    for (uint32_t i = 0; i <= kAcross * (kAcross + 1); ++i) {
        const float turn = static_cast<float>(i % kAcross) / kAcross * 6.2832f;
        const float tilt = static_cast<float>(i / kAcross) / kAcross * 3.1416f;
        kiln::Vertex vertex{};
        vertex.position = vertex.normal = {std::sin(tilt) * std::cos(turn), std::cos(tilt),
                                           std::sin(tilt) * std::sin(turn)};
        ball.vertices.push_back(vertex);
        if (i >= kAcross * kAcross) continue;
        const uint32_t right = i % kAcross + 1 == kAcross ? i + 1 - kAcross : i + 1;
        ball.indices.insert(ball.indices.end(),
                            {i, right, i + kAcross, right, right + kAcross, i + kAcross});
    }
    kiln::add_levels(ball);
    REQUIRE(!ball.levels.empty());
    const std::vector<uint32_t>& simpler = ball.levels[0].indices;
    REQUIRE(simpler.size() > 10 * kiln::kMeshPart);
    REQUIRE(!ball.regions.empty());
    float sizes = 0.0f;
    float parts = 0.0f;
    size_t found = 0;
    for (uint32_t i = 0; i < ball.regions.size();) {
        const auto& region = ball.region_levels[i * (ball.levels.size() + 1) + 1];
        if (region.count > kiln::kMeshPart) {
            ++i;
            continue;
        }
        CHECK(region.first == found);
        found += region.count;
        glm::vec3 low(2.0f);
        glm::vec3 high(-2.0f);
        for (size_t k = region.first; k < region.first + region.count; ++k) {
            low = glm::min(low, ball.vertices[simpler[k]].position);
            high = glm::max(high, ball.vertices[simpler[k]].position);
        }
        sizes += glm::distance(low, high);
        ++parts;
        i = ball.regions[i].end;
    }
    CHECK(found == simpler.size());
    CHECK(sizes / parts < 1.2f);

    kiln::Geometry cube = kiln::make_builtin_mesh("cube");
    kiln::add_levels(cube);
    CHECK(cube.levels.empty());

    // A cloud of separate triangles, like the needles of a tree.
    kiln::Geometry needles;
    for (uint32_t i = 0; i < 600; ++i) {
        const float turn = static_cast<float>(i) * 2.4f;
        const float height = static_cast<float>(i) / 600.0f;
        const glm::vec3 center(std::cos(turn) * height, height, std::sin(turn) * height);
        for (const glm::vec3 corner :
             {glm::vec3(0.0f), glm::vec3(0.05f, 0, 0), glm::vec3(0, 0.05f, 0)}) {
            kiln::Vertex vertex;
            vertex.position = center + corner;
            needles.indices.push_back(static_cast<uint32_t>(needles.vertices.size()));
            needles.vertices.push_back(vertex);
        }
    }
    kiln::add_levels(needles);
    REQUIRE(!needles.levels.empty());
    // Thin ones are left out later than others, so that those that stay do not get wide.
    CHECK(needles.levels[0].indices.size() < 600 * 3 * 2 / 3);
    CHECK(needles.levels.back().indices.size() < 600 * 3 / 2);
}

// A hilly field with a seam in its image, and with open edges.
kiln::Geometry make_field(uint32_t side) {
    kiln::Geometry field;
    const auto height = [](float x, float z) {
        return 0.3f * std::sin(x * 1.3f) * std::cos(z * 0.9f) + 0.02f * std::sin(x * 9 + z * 7);
    };
    for (uint32_t half = 0; half < 2; ++half) {
        const uint32_t first = static_cast<uint32_t>(field.vertices.size());
        const uint32_t across = side / 2 + 1;
        for (uint32_t i = 0; i < across * (side + 1); ++i) {
            const float x = static_cast<float>(i % across + half * (side / 2)) * 0.1f;
            const float z = static_cast<float>(i / across) * 0.1f;
            kiln::Vertex vertex{};
            vertex.position = {x, height(x, z), z};
            vertex.normal =
                glm::normalize(glm::vec3(height(x - 0.01f, z) - height(x + 0.01f, z), 0.02f,
                                         height(x, z - 0.01f) - height(x, z + 0.01f)));
            // The image starts again in the middle.
            vertex.u = static_cast<float>(i % across) / static_cast<float>(side);
            vertex.v = static_cast<float>(i / across) / static_cast<float>(side);
            field.vertices.push_back(vertex);
            if (i % across + 1 == across || i / across == side) continue;
            const uint32_t at = first + i;
            field.indices.insert(field.indices.end(),
                                 {at, at + across, at + 1, at + 1, at + across, at + across + 1});
        }
    }
    return field;
}

// The triangles of a level without those that have become flat, each from its lowest vertex on.
std::vector<std::array<uint32_t, 3>> triangles_of(const std::vector<uint32_t>& indices) {
    std::vector<std::array<uint32_t, 3>> triangles;
    for (size_t i = 0; i < indices.size(); i += 3) {
        std::array<uint32_t, 3> one{indices[i], indices[i + 1], indices[i + 2]};
        if (one[0] == one[1] || one[1] == one[2] || one[2] == one[0]) continue;
        std::rotate(one.begin(), std::min_element(one.begin(), one.end()), one.end());
        triangles.push_back(one);
    }
    std::sort(triangles.begin(), triangles.end());
    return triangles;
}

TEST_CASE("each level is what the one before it becomes when its vertices have moved") {
    kiln::Geometry field = make_field(160);
    kiln::add_levels(field);
    REQUIRE(field.levels.size() >= 3);
    REQUIRE(field.slides.size() == field.vertices.size());
    for (size_t i = 0; i < field.slides.size(); ++i) {
        const kiln::Slide& slide = field.slides[i];
        if (slide.code == 0) {
            CHECK(slide.target == i);
            continue;
        }
        // Whatever it slides to stays longer, so no vertex ever waits for another.
        const kiln::Slide& next = field.slides[slide.target];
        CHECK((next.code == 0 || next.code > slide.code));
        // The GPU knows the same error.
        const uint8_t code = static_cast<uint8_t>(slide.code);
        CHECK(kiln::slide_code(kiln::slide_error(code)) == code);
    }
    const std::vector<uint32_t>* before = &field.indices;
    float error = 0.0f;
    for (const kiln::Geometry::Level& level : field.levels) {
        CHECK(level.error > error);
        error = level.error;
        std::vector<uint32_t> moved = *before;
        for (uint32_t& index : moved) {
            while (field.slides[index].code != 0 &&
                   kiln::slide_error(static_cast<uint8_t>(field.slides[index].code)) <= error) {
                index = field.slides[index].target;
            }
        }
        CHECK((triangles_of(moved) == triangles_of(level.indices)));
        // The corners of the field are where they were, and the seam has not opened.
        glm::vec3 low(INFINITY);
        glm::vec3 high(-INFINITY);
        std::set<std::array<float, 2>> on_seam[2];
        for (const uint32_t index : level.indices) {
            const glm::vec3 place = field.vertices[index].position;
            low = glm::min(low, place);
            high = glm::max(high, place);
            if (std::abs(place.x - 8.0f) > 1e-4f) continue;
            on_seam[field.vertices[index].u > 0.25f ? 0 : 1].insert({place.y, place.z});
        }
        CHECK(low.x == 0.0f);
        CHECK(low.z == 0.0f);
        CHECK(high.x == doctest::Approx(16.0f));
        CHECK(high.z == doctest::Approx(16.0f));
        CHECK(!on_seam[0].empty());
        CHECK((on_seam[0] == on_seam[1]));
        before = &level.indices;
    }
}

TEST_CASE("the regions of a mesh have each of its triangles once, in all levels") {
    kiln::Geometry field = make_field(160);
    kiln::add_levels(field);
    REQUIRE(field.regions.size() > 10);
    const size_t across = field.levels.size() + 1;
    REQUIRE(field.region_levels.size() == field.regions.size() * across);
    CHECK(field.regions[0].end == field.regions.size());
    for (size_t level = 0; level < across; ++level) {
        CAPTURE(level);
        const std::vector<uint32_t>& indices =
            level == 0 ? field.indices : field.levels[level - 1].indices;
        const auto at = [&](uint32_t number) -> const kiln::Geometry::RegionLevel& {
            return field.region_levels[number * across + level];
        };
        CHECK(at(0).first == 0);
        CHECK(at(0).count == indices.size());
        for (uint32_t i = 0; i < field.regions.size(); ++i) {
            bool is_inside = true;
            for (uint32_t k = at(i).first; k < at(i).first + at(i).count; ++k) {
                const glm::vec3 place = field.vertices[indices[k]].position;
                is_inside &= glm::all(glm::greaterThanEqual(place, at(i).low)) &&
                             glm::all(glm::lessThanEqual(place, at(i).high));
            }
            CHECK(is_inside);
            if (field.regions[i].end == i + 1) continue;
            // The two in it follow each other.
            const uint32_t second = field.regions[i + 1].end;
            CHECK(field.regions[second].end == field.regions[i].end);
            CHECK(at(i + 1).first == at(i).first);
            CHECK(at(second).first == at(i).first + at(i + 1).count);
            CHECK(at(i + 1).count + at(second).count == at(i).count);
        }
    }
}

// 100 bent blades, each a flat strip of 10 triangles that gets narrower.
kiln::Geometry make_tuft(float wide) {
    kiln::Geometry tuft;
    for (int blade = 0; blade < 100; ++blade) {
        const glm::vec3 root(static_cast<float>(blade % 10) * 0.05f, 0.0f,
                             static_cast<float>(blade / 10) * 0.05f);
        const float turn = static_cast<float>(blade) * 2.4f;
        const glm::vec3 side(std::cos(turn), 0.0f, std::sin(turn));
        const glm::vec3 front(-side.z, 0.0f, side.x);
        const uint32_t first = static_cast<uint32_t>(tuft.vertices.size());
        for (uint32_t i = 0; i < 12; ++i) {
            const float up = static_cast<float>(i / 2) / 5.0f;
            const float width = wide * (1.0f - 0.8f * up) * (i % 2 == 0 ? -0.5f : 0.5f);
            kiln::Vertex vertex;
            vertex.position =
                root + side * width + glm::vec3(0, 0.4f * up, 0) + front * 0.1f * up * up;
            vertex.normal = front;
            tuft.vertices.push_back(vertex);
            if (i < 2) continue;
            const uint32_t a = first + i;
            if (i % 2 == 0) tuft.indices.insert(tuft.indices.end(), {a - 2, a - 1, a});
            if (i % 2 == 1) tuft.indices.insert(tuft.indices.end(), {a - 1, a - 2, a});
        }
    }
    return tuft;
}

// How often a GPU that keeps the last 16 vertices computes one, for each triangle.
float computed(std::span<const uint32_t> indices) {
    std::deque<uint32_t> kept;
    size_t count = 0;
    for (const uint32_t index : indices) {
        if (std::find(kept.begin(), kept.end(), index) != kept.end()) continue;
        ++count;
        kept.push_back(index);
        if (kept.size() > 16) kept.pop_front();
    }
    return static_cast<float>(count) * 3.0f / static_cast<float>(indices.size());
}

TEST_CASE("triangles that share vertices follow each other") {
    kiln::Geometry mesh;
    float most = 0.0f;
    SUBCASE("few triangles, without levels") {
        mesh = make_field(12);
        most = 0.85f;
    }
    SUBCASE("without regions") {
        mesh = make_field(28);
        most = 0.8f;
    }
    SUBCASE("with regions") {
        mesh = make_field(100);
        most = 0.8f;
    }
    // Two triangles for each pair of vertices, and one pair more.
    SUBCASE("separate pieces") {
        mesh = make_tuft(0.006f);
        most = 1.3f;
    }
    const auto before = triangles_of(mesh.indices).size();
    // As far apart as they can be.
    std::vector<uint32_t> mixed;
    const size_t count = mesh.indices.size() / 3;
    for (size_t i = 0, at = 0; i < count; ++i, at = (at + 7919) % count) {
        for (size_t k = 0; k < 3; ++k) mixed.push_back(mesh.indices[at * 3 + k]);
    }
    mesh.indices = std::move(mixed);
    REQUIRE(computed(mesh.indices) > 2.0f);
    kiln::add_levels(mesh);
    CHECK(triangles_of(mesh.indices).size() == before);
    CHECK(computed(mesh.indices) < most);
    for (const kiln::Geometry::Level& level : mesh.levels) {
        CAPTURE(level.indices.size());
        // Simple ones have more edges, where vertices have fewer triangles.
        if (level.indices.size() > 3 * 1000) CHECK(computed(level.indices) < most * 1.2f);
    }
}

TEST_CASE("simpler versions of a tuft of grass have fewer, wider blades") {
    constexpr float kWidth = 0.006f;
    kiln::Geometry tuft = make_tuft(kWidth);
    const auto place = [&](uint32_t index) {
        return index < tuft.vertices.size()
                   ? tuft.vertices[index].position
                   : tuft.level_vertices[index - tuft.vertices.size()].position;
    };
    const auto area = [&](const std::vector<uint32_t>& indices) {
        float total = 0.0f;
        for (size_t i = 0; i < indices.size(); i += 3) {
            const glm::vec3 a = place(indices[i]);
            total += 0.5f *
                     glm::length(glm::cross(place(indices[i + 1]) - a, place(indices[i + 2]) - a));
        }
        return total;
    };
    const float whole = area(tuft.indices);
    kiln::add_levels(tuft);
    REQUIRE(tuft.levels.size() >= 3);
    // A few millimeters off, blades only lose their joints. All of them are still there.
    CHECK(tuft.levels[0].error < kWidth);
    CHECK(tuft.levels[0].indices.size() <= 100 * 3 * 7);
    CHECK(tuft.levels[0].indices.size() >= 100 * 3);
    // 5 centimeters off, which is a pixel at 50 meters, most of them are gone.
    size_t left = tuft.indices.size();
    for (const kiln::Geometry::Level& level : tuft.levels) {
        CHECK(level.indices.size() < left);
        if (level.error < 0.05f) left = level.indices.size();
        CHECK(area(level.indices) == doctest::Approx(whole).epsilon(0.15));
    }
    CHECK(left <= 100 * 3);
    // No blade is much wider than the error of its level, or it would show by itself from far away.
    for (const kiln::Geometry::Level& level : tuft.levels) {
        float widest = 0.0f;
        for (size_t i = 0; i < level.indices.size(); i += 3) {
            const glm::vec3 a = place(level.indices[i]);
            const glm::vec3 b = place(level.indices[i + 1]);
            const glm::vec3 c = place(level.indices[i + 2]);
            const float longest =
                std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
            widest = std::max(widest, glm::length(glm::cross(b - a, c - a)) / longest);
        }
        CHECK_MESSAGE(widest < kWidth + 0.5f * level.error, level.error);
    }
    // As tall as before, so that wind moves it in the same way.
    for (const kiln::Vertex& vertex : tuft.level_vertices) {
        CHECK(vertex.position.y > -0.03f);
        CHECK(vertex.position.y < 0.43f);
    }
    // Nothing moves new vertices with a skeleton.
    tuft.skin.resize(tuft.vertices.size());
    kiln::add_levels(tuft);
    CHECK(tuft.level_vertices.empty());
}

TEST_CASE("the sun rises in the east, and is red when it is low") {
    kiln::Atmosphere sky;
    sky.latitude = 0.0f;
    sky.day = 80.0f;  // when days are as long as nights
    CHECK(kiln::daylight(sky).to_sun.y > 0.999f);
    sky.time = 7.0f;
    const kiln::Daylight morning = kiln::daylight(sky);
    // North is along -Z, so east is along X.
    CHECK(morning.to_sun.x > 0.9f);
    CHECK(morning.sun_on_ground.r > 1.2f * morning.sun_on_ground.b);
    CHECK(morning.moon_on_ground == glm::vec3(0.0f));
    sky.time = 1.0f;
    const kiln::Daylight night = kiln::daylight(sky);
    CHECK(night.sun_on_ground == glm::vec3(0.0f));
    CHECK(night.moon_on_ground.b > 0.0f);
    // In the north, the sun is in the south at noon, and higher in summer.
    sky.latitude = 50.0f;
    sky.time = 12.0f;
    sky.day = 172.0f;
    const kiln::Daylight summer = kiln::daylight(sky);
    sky.day = 355.0f;
    const kiln::Daylight winter = kiln::daylight(sky);
    CHECK(summer.to_sun.z > 0.3f);
    CHECK(glm::degrees(std::asin(summer.to_sun.y)) == doctest::Approx(63.4).epsilon(0.01));
    CHECK(glm::degrees(std::asin(winter.to_sun.y)) == doctest::Approx(16.6).epsilon(0.02));
    sky.north = 90.0f;
    CHECK(std::abs(kiln::daylight(sky).to_sun.z) < 0.01f);
}

TEST_CASE("the weights of blend shapes come from the mesh component, the animation, and the file") {
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "face.gltf", R"({"asset": {"version": "2.0"},
        "nodes": [{"mesh": 0}], "buffers": [{"byteLength": 36, "uri":
            "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "meshes": [{"weights": [0.1, 0.2, 0.3], "extras": {"targetNames": ["a", "b", "c"]},
            "primitives": [{"attributes": {"POSITION": 0},
                "targets": [{"POSITION": 0}, {"POSITION": 0}, {"POSITION": 0}]}]}]})"));
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", R"({"entities": {
        "camera": {"camera": {}},
        "face": {"mesh": {"source": "face.gltf", "blend_shapes": {"a": 0.5}}}}})"));
    kiln::Errors errors;
    const auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    REQUIRE(errors.empty());
    const kiln::Entity face = world->find("face");
    kiln::AssetCache assets(folder.path);
    kiln::Ui ui(100, 100);
    const auto weights = [&] {
        const auto scene = kiln::extract_render_scene(*world, assets, ui, glm::vec2(100), errors);
        REQUIRE(scene.instances.size() == 1);
        const auto found = scene.instances[0].shapes;
        return found != nullptr ? *found : std::vector<float>();
    };
    CHECK(weights() == std::vector<float>{0.5f, 0.2f, 0.3f});
    const auto names = std::make_shared<const std::vector<std::string>>(
        std::vector<std::string>{"a", "b", "other"});
    const std::vector<float> animated = {0.7f, 0.8f, 1.0f};
    world->set_shapes(face, std::make_shared<kiln::World::AnimatedShapes>(
                                kiln::World::AnimatedShapes{names, animated, false}));
    CHECK(weights() == std::vector<float>{0.5f, 0.8f, 0.3f});
    // An extension has the last word.
    world->set_shapes(face, std::make_shared<kiln::World::AnimatedShapes>(
                                kiln::World::AnimatedShapes{names, animated, true}));
    CHECK(weights() == std::vector<float>{0.7f, 0.8f, 0.3f});
    world->set_shapes(face, nullptr);
    // At rest, it is drawn like any mesh.
    world->get<kiln::Mesh>(face)->blend_shapes = {{"a", 0.0f}, {"b", 0.0f}, {"c", 0.0f}};
    CHECK(weights().empty());
    CHECK(errors.empty());
    world->get<kiln::Mesh>(face)->blend_shapes = {{"aa", 1.0f}};
    CHECK_FALSE(weights().empty());
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message.find("has no blend shape \"aa\"") != std::string::npos);
    CHECK(errors[0].hint.find("\"a\"") != std::string::npos);
}
