#include <doctest/doctest.h>
#include "kiln/assets/air.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <numbers>
#include <string>
#include <utility>

#include "kiln/assets/asset_cache.h"
#include "kiln/assets/levels.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/assets/tangents.h"
#include "kiln/assets/texture.h"
#include "kiln/core/text.h"
#include "kiln/render/image_io.h"
#include "kiln/render/render_scene.h"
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
    CHECK(kiln::make_texture(2, 1, stripes, kiln::TextureUse::kData)->levels[1][0] == 128);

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
    REQUIRE(scene.instances.size() == 1);
    CHECK(scene.instances[0].world[3] == glm::vec4(0, 1, -5, 1));
    CHECK(glm::length(scene.instances[0].world[0]) == doctest::Approx(2.0f));
    CHECK(scene.instances[0].world[0].z == doctest::Approx(-2.0f));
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

TEST_CASE("a terrain follows its image at every level of detail") {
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
    CHECK(model.value().parts.size() == 4 * 4);
    float highest = 0.0f;
    for (const kiln::Model::Part& part : model.value().parts) {
        CHECK(part.near < part.far);
        for (const kiln::Vertex& vertex : part.geometry->vertices) {
            // Every 2 meters it gets 2 meters higher. The strips at the edges hang below that.
            CHECK(vertex.position.y <= vertex.position.x + 99.0f + 0.01f);
            highest = std::max(highest, vertex.position.y);
            CHECK(vertex.normal.x == doctest::Approx(-std::sqrt(0.5f)).epsilon(0.001));
            CHECK(vertex.normal.y == doctest::Approx(std::sqrt(0.5f)).epsilon(0.001));
        }
        const std::vector<kiln::Vertex>& vertices = part.geometry->vertices;
        for (size_t i = 0; i + 2 < part.geometry->indices.size(); i += 3) {
            const uint32_t* corner = &part.geometry->indices[i];
            const glm::vec3 a = vertices[corner[0]].position;
            const glm::vec3 up =
                glm::cross(vertices[corner[1]].position - a, vertices[corner[2]].position - a);
            CHECK(up.y >= -0.001f);
        }
    }
    CHECK(highest == doctest::Approx(198.0f));
    // A slope is flat, so its simpler versions fit exactly, apart from the light on it.
    const std::vector<kiln::Geometry::Level>& levels = model.value().parts[0].geometry->levels;
    REQUIRE(levels.size() == 4);
    CHECK(levels[0].indices.size() == 32 * 32 * 6);
    CHECK(levels[0].error == doctest::Approx(0.1f * 2.0f * 2.0f));

    write("wide.terrain.json", R"({"heights": "missing.png"})");
    CHECK_FALSE(kiln::load_project_model(folder.path, "wide.terrain.json").ok());
    write("wide.terrain.json", R"({"size": [1, 1, 1]})");
    CHECK_FALSE(kiln::load_project_model(folder.path, "wide.terrain.json").ok());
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
    CHECK(needles.levels[0].indices.size() < 600 * 3 / 2);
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
