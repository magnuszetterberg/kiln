#include "kiln/assets/grass.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "kiln/assets/custom_shader.h"

TEST_CASE("the shader of grass compiles for everything that draws it") {
    const auto& shader = kiln::CustomShader::grass();
    REQUIRE(shader);
    using Stage = kiln::CustomShader::Stage;
    for (const Stage stage :
         {Stage::kVertex, Stage::kSolid, Stage::kRichSolid, Stage::kShadowVertex}) {
        CHECK(!shader->code(stage).empty());
    }
}

TEST_CASE("tufts have as many blades as the density needs") {
    kiln::GrassTuft tuft;
    for (const float density : {0.5f, 5.0f, 60.0f, 350.0f, 4000.0f}) {
        tuft.density = density;
        CHECK(tuft.blades() >= 1);
        CHECK(tuft.blades() <= 32);
        CHECK(tuft.tufts() * static_cast<float>(tuft.blades()) == doctest::Approx(density));
    }
}

TEST_CASE("simple levels of grass have fewer triangles and vertices") {
    for (const float density : {1.0f, 100.0f, 2000.0f}) {
        kiln::GrassTuft tuft;
        tuft.density = density;
        const kiln::Geometry mesh = make_grass_tuft(tuft);
        CHECK(mesh.indices.size() == tuft.blades() * 7 * 3);
        REQUIRE(mesh.slides.size() == mesh.vertices.size());
        REQUIRE(mesh.levels.size() >= 2);
        // As many as copies of a mesh can have.
        REQUIRE(mesh.levels.size() <= 8);
        size_t before = mesh.indices.size();
        float error = 0.0f;
        for (const kiln::Geometry::Level& level : mesh.levels) {
            CHECK(level.indices.size() < before);
            CHECK(level.error > error);
            before = level.indices.size();
            error = level.error;
            // Only the first vertices, and none that are on their way to others by then.
            for (const uint32_t index : level.indices) {
                REQUIRE(index < level.vertex_count);
                const kiln::Slide& slide = mesh.slides[index];
                CHECK((slide.code == 0 || kiln::slide_error(static_cast<uint8_t>(slide.code)) >
                                              level.error * 1.0001f));
            }
        }
        for (const kiln::Slide& slide : mesh.slides) REQUIRE(slide.target < mesh.slides.size());
    }
}
