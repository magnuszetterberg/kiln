#include "kiln/assets/custom_shader.h"

#include <doctest/doctest.h>

#include <string>

#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "temp_folder.h"

namespace {

using Loaded = kiln::Result<std::shared_ptr<const kiln::CustomShader>>;

struct ShaderFolder {
    Loaded load(const std::string& source) const {
        write("a.glsl", source);
        return kiln::CustomShader::load(folder.path / "a.glsl", "a.glsl");
    }
    void write(const std::string& name, const std::string& content) const {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content));
    }

    TempFolder folder;
};

const std::string kSurface = "void surface(inout Surface surface, Place at) {";

}  // namespace

TEST_CASE("a shader tells its functions and its parameters") {
    const ShaderFolder folder;
    const Loaded shader = folder.load(
        "uniform float speed = 1.5;  // in turns per second\r\n"
        "uniform float width;\n" +
        kSurface + " surface.roughness = speed * width * clouds(at.position, 3); }\n");
    REQUIRE(shader.ok());
    CHECK(shader.value()->has_surface());
    CHECK_FALSE(shader.value()->has_vertex());
    CHECK_FALSE(shader.value()->has_picture());
    REQUIRE(shader.value()->parameters().size() == 2);
    CHECK(shader.value()->parameters()[0].name == "speed");
    const kiln::CustomShader::Values values = shader.value()->values({{"width", 3.0f}});
    CHECK(values[0] == 1.5f);
    CHECK(values[1] == 3.0f);
}

TEST_CASE("a shader tells what moves its vertices") {
    const ShaderFolder folder;
    const auto told = [&](const std::string& more, const std::string& vertex) {
        const Loaded shader = folder.load(
            more + "\nvoid vertex(inout vec3 position, inout vec3 normal, Place at) {" + vertex +
            "}\nvoid surface(inout Surface s, Place at) { s.roughness = at.time * at.view.x; }\n");
        REQUIRE(shader.ok());
        CHECK(shader.value()->surface_follows().time);
        CHECK(shader.value()->surface_follows().camera);
        const kiln::CustomShader::Follows follows = shader.value()->vertex_follows();
        return std::string(follows.time ? "t" : "") + (follows.sun ? "s" : "") +
               (follows.camera ? "c" : "");
    };
    CHECK(told("", "position += at.normal;  // not at.time\n") == "");
    CHECK(told("/* frame.clock */", "{ float view = 1.0; position.y += view; }") == "");
    CHECK(told("", "position.y += sin(at . time);") == "t");
    CHECK(told("", "position += at.view;") == "c");
    CHECK(told("", "position += frame.air_sun.xyz;") == "s");
    CHECK(told("", "position += frame.air_sun.xyz + frame.camera_position.xyz;") == "sc");
    // Anything else from inside of Kiln can change at any time.
    CHECK(told("", "position += frame.air_sunlight.xyz;") == "tsc");
    CHECK(told("", "position.x += frame.clock.x;") == "tsc");
    // Through other functions, and macros, but not in those that nobody calls.
    const std::string wind =
        "float wind(Place p) { if (p.uv.x > 0.0) { return p.time; } return 0.0; }\n"
        "float gust(Place p)\n{ return 2.0 * wind(p); }";
    CHECK(told(wind, "position.x += 1.0;") == "");
    CHECK(told(wind, "position.x += gust(at);") == "t");
    CHECK(told(wind + "\n#define WIND gust(at)", "position.x += WIND;") == "t");
    CHECK(told("const float kSizes[2] = {1.0, 2.0};\nstruct Two { float a; };",
               "position.x += kSizes[1];") == "");
}

TEST_CASE("every stage of a shader compiles, whatever functions it has") {
    using Stage = kiln::CustomShader::Stage;
    const std::string surface = "uniform float size = 1.0;\n" + kSurface +
                                " if (at.uv.x > size) discard;"
                                " surface.base_color *= image(at.uv + dFdx(at.uv)); }\n";
    const std::string vertex =
        "void vertex(inout vec3 position, inout vec3 normal, Place at) {"
        " position += normal * noise(at.local + at.time) * image(at.uv).r; }\n";
    const std::string picture =
        "vec3 picture(vec2 uv) { return seen(uv) * min(distance_at(uv), 1.0); }\n";
    const ShaderFolder folder;
    for (const std::string& source : {surface, vertex, surface + vertex + picture}) {
        const Loaded shader = folder.load(source);
        REQUIRE(shader.ok());
        for (size_t i = 0; i < static_cast<size_t>(Stage::kPicture); ++i) {
            CAPTURE(i);
            // Without a function for vertices, only pixels change in the shadows.
            CHECK_FALSE(shader.value()->code(static_cast<Stage>(i)).empty());
        }
    }
    const Loaded only_picture = folder.load(picture);
    REQUIRE(only_picture.ok());
    CHECK_FALSE(only_picture.value()->code(Stage::kPicture).empty());
}

TEST_CASE("mistakes in a shader are found with their line") {
    const ShaderFolder folder;
    const auto line_of = [&](const std::string& source) {
        const Loaded shader = folder.load(source);
        REQUIRE_FALSE(shader.ok());
        CHECK(shader.error().file == "a.glsl");
        CHECK_FALSE(shader.error().hint.empty());
        return shader.error().line;
    };
    CHECK(line_of("\n" + kSurface + "\n  surface.colour = vec4(1.0);\n}\n") == 3);
    CHECK(line_of(kSurface + "\n  missing();\n}\n") == 2);
    CHECK(line_of("uniform vec3 color;\n" + kSurface + "}\n") == 1);
    CHECK(line_of("float nothing() { return 1.0; }\n") == 0);
    std::string many;
    for (int i = 0; i < 17; ++i) many += "uniform float p" + std::to_string(i) + ";\n";
    CHECK(line_of(many + kSurface + "}\n") == 17);
    // Nobody should have to know what Kiln calls the functions inside.
    const Loaded wrong = folder.load("\nvoid surface(inout Surface surface) {}\n");
    REQUIRE_FALSE(wrong.ok());
    CHECK(wrong.error().message.find("custom_") == std::string::npos);
}

TEST_CASE("validation checks shaders, and the names of their parameters") {
    const ShaderFolder folder;
    folder.write("project.json", R"({"name": "a", "main_scene": "a.scene.json"})");
    folder.write("glow.glsl", "uniform float power = 1.0;\n" + kSurface +
                                  " surface.emissive = vec3(power); }\n");
    folder.write("old.glsl", "vec3 picture(vec2 uv) { return seen(uv); }\n");
    const auto validate = [&](const std::string& material, const std::string& mesh = "{}",
                              const std::string& film = "{}") {
        folder.write("a.material.json", material);
        folder.write("a.scene.json", R"({"entities": {"a": {"mesh": {"source": "cube", "material":
            "a.material.json", "parameters": )" +
                                         mesh + R"(}, "film": )" + film + "}}}");
        return kiln::validate_project(folder.folder.path);
    };
    const std::string glow = R"({"shader": "glow.glsl")";
    CHECK(validate(glow + R"(, "parameters": {"power": 2}})", R"({"power": 3})",
                   R"({"shader": "old.glsl"})")
              .empty());
    const kiln::Errors typo = validate(glow + R"(, "parameters": {"powr": 2}})");
    REQUIRE(typo.size() == 1);
    CHECK(typo[0].hint == "did you mean \"power\"?");
    CHECK(validate(glow + "}", R"({"powr": 2})").size() == 1);
    CHECK(validate(R"({"shader": "glo.glsl"})").size() == 1);
    CHECK(validate(R"({"shader": "old.glsl"})").size() == 1);
    CHECK(validate("{}", "{}", R"({"shader": "glow.glsl"})").size() == 1);
    folder.write("broken.glsl", kSurface + " oops }\n");
    CHECK(validate("{}").size() == 1);
}
