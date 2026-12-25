#include "kiln/render/renderer.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "kiln/render/image_io.h"

namespace {

constexpr uint32_t kSize = 64;

std::string environment_variable(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

struct Fixture {
    Fixture() {
        kiln::GpuDeviceOptions options;
        options.validation = environment_variable("KILN_TEST_VALIDATION") != "0";
        options.device_name = environment_variable("KILN_TEST_DEVICE");
        auto created = kiln::GpuDevice::create(options);
        REQUIRE(created.ok());
        device = std::move(created.value());
        auto made = kiln::Renderer::create(*device, kSize, kSize);
        REQUIRE(made.ok());
        renderer = std::move(made.value());

        // The camera sits 3 meters from the origin and looks at it.
        scene.camera_world[3] = glm::vec4(0, 0, 3, 1);
        scene.materials.resize(1);
    }
    ~Fixture() {
        for (const std::string& message : device->messages()) FAIL_CHECK(message);
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    kiln::FloatImage draw(const std::string& target) {
        renderer->render(scene);
        return kiln::to_float(renderer->capture(target).value()).value();
    }

    std::unique_ptr<kiln::GpuDevice> device;
    std::unique_ptr<kiln::Renderer> renderer;
    kiln::RenderScene scene;
};

constexpr uint32_t kCube = 0;
constexpr uint32_t kSphere = 1;
constexpr uint32_t kCenter = kSize / 2;

}  // namespace

TEST_CASE_FIXTURE(Fixture, "depth and normals match the geometry") {
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    const kiln::FloatImage depth = draw("depth");
    CHECK(depth.at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.0001));
    CHECK(depth.at(0, 0, 0) == 0.0f);
    const kiln::FloatImage normal = draw("normal");
    CHECK(normal.at(kCenter, kCenter, 0) == doctest::Approx(0.0));
    CHECK(normal.at(kCenter, kCenter, 1) == doctest::Approx(0.0));
    CHECK(normal.at(kCenter, kCenter, 2) == doctest::Approx(1.0));
}

TEST_CASE_FIXTURE(Fixture, "up is up and right is right") {
    scene.materials[0].emissive = glm::vec3(1.0f);
    glm::mat4 world(0.2f);
    // Halfway to the top right corner: the view is 2 * 3 * tan(30 degrees) = 3.46 meters high.
    world[3] = glm::vec4(0.866f, 0.866f, 0, 1);
    scene.instances.push_back({world, kCube, 0});
    const kiln::FloatImage hdr = draw("hdr");
    CHECK(hdr.at(kSize * 3 / 4, kSize / 4, 0) > 0.5f);
    CHECK(hdr.at(kSize / 4, kSize * 3 / 4, 0) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture, "a mirrored mesh still shows its front") {
    glm::mat4 world(1.0f);
    world[0][0] = -1.0f;
    scene.instances.push_back({world, kCube, 0});
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.0001));
    CHECK(draw("normal").at(kCenter, kCenter, 2) == doctest::Approx(1.0));
}

// A perfectly white surface lit equally from everywhere must vanish against the background.
TEST_CASE_FIXTURE(Fixture, "white surfaces neither gain nor lose energy") {
    scene.environment = glm::vec3(0.5f);
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.materials[0].base_color = glm::vec3(1.0f);
    for (const float metallic : {0.0f, 1.0f}) {
        for (const float roughness : {0.0f, 0.3f, 1.0f}) {
            CAPTURE(metallic);
            CAPTURE(roughness);
            scene.materials[0].metallic = metallic;
            scene.materials[0].roughness = roughness;
            const kiln::FloatImage hdr = draw("hdr");
            float lowest = 1.0f;
            float highest = 0.0f;
            for (uint32_t y = 0; y < kSize; ++y) {
                for (uint32_t x = 0; x < kSize; ++x) {
                    lowest = std::min(lowest, hdr.at(x, y, 0));
                    highest = std::max(highest, hdr.at(x, y, 0));
                }
            }
            CHECK(lowest == doctest::Approx(0.5).epsilon(0.01));
            CHECK(highest == doctest::Approx(0.5).epsilon(0.01));
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "point lights follow the inverse square law") {
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    kiln::Light light;
    light.type = kiln::LightType::kPoint;
    light.range = 1000.0f;
    scene.lights.push_back({light, glm::vec3(0, 0, 1.5f), glm::vec3(0, 0, -1)});
    const float near_light = draw("hdr").at(kCenter, kCenter, 0);
    scene.lights[0].position.z = 2.5f;
    const float far_light = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(near_light > 0.0f);
    CHECK(near_light / far_light == doctest::Approx(4.0).epsilon(0.02));
}

TEST_CASE_FIXTURE(Fixture, "a spot light only lights its cone") {
    glm::mat4 wall(1.0f);
    wall[0][0] = wall[1][1] = 10.0f;
    scene.instances.push_back({wall, kCube, 0});
    kiln::Light light;
    light.type = kiln::LightType::kSpot;
    light.inner_angle = 5.0f;
    light.outer_angle = 10.0f;
    scene.lights.push_back({light, glm::vec3(0, 0, 3), glm::vec3(0, 0, -1)});
    const kiln::FloatImage hdr = draw("hdr");
    CHECK(hdr.at(kCenter, kCenter, 0) > 0.0f);
    CHECK(hdr.at(4, kCenter, 0) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture, "the same scene renders to identical pixels") {
    scene.environment = glm::vec3(0.1f, 0.2f, 0.3f);
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.lights.push_back({kiln::Light{}, glm::vec3(0.0f), glm::vec3(0, 0, -1)});
    const std::vector<float> first = draw("final").values;
    CHECK(draw("final").values == first);
}

TEST_CASE_FIXTURE(Fixture, "an empty scene shows the environment, and buffers can grow") {
    scene.environment = glm::vec3(0.25f);
    CHECK(draw("hdr").at(3, 3, 1) == 0.25f);
    for (int i = 0; i < 500; ++i) scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.001));
}

TEST_CASE_FIXTURE(Fixture, "UI blends over the scene and leaves the image opaque") {
    kiln::GlyphAtlas atlas;
    const auto letter = atlas.glyph(false, 32, U'o');
    scene.glyphs = &atlas;
    const glm::vec4 white(1.0f);
    scene.ui.push_back({glm::vec4(0, 0, 32, 32), white, glm::vec2(0.0f), 12.0f, 0.0f});
    scene.ui.push_back(
        {glm::vec4(32, 0, 32, 32), glm::vec4(1, 1, 1, 0.5f), glm::vec2(0.0f), 0.0f, 0.0f});
    scene.ui.push_back({glm::vec4(0, 32, letter.width, letter.height), white,
                        glm::vec2(letter.x, letter.y), 0.0f, 1.0f});
    const kiln::FloatImage image = draw("final");
    const float background = image.at(60, 60, 0);
    CHECK(background < 0.1f);
    CHECK(image.at(16, 16, 0) == doctest::Approx(1.0));
    CHECK(image.at(0, 0, 0) == doctest::Approx(background));
    CHECK(image.at(48, 16, 0) > background);
    CHECK(image.at(48, 16, 0) < 0.95f);
    // The hole in the letter shows the scene.
    CHECK(image.at(letter.width / 2, 32 + letter.height / 2, 0) == doctest::Approx(background));
    float brightest = 0.0f;
    for (uint32_t x = 0; x < letter.width; ++x) {
        brightest = std::max(brightest, image.at(x, 32 + letter.height / 2, 0));
    }
    CHECK(brightest > 0.9f);
    float lowest_alpha = 1.0f;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x)
            lowest_alpha = std::min(lowest_alpha, image.at(x, y, 3));
    }
    CHECK(lowest_alpha == 1.0f);
}

TEST_CASE_FIXTURE(Fixture, "timings cover every pass, and unknown targets give a suggestion") {
    renderer->render(scene);
    CHECK(renderer->timings().size() == 4);
    const auto image = renderer->capture("dept");
    REQUIRE_FALSE(image.ok());
    CHECK(image.error().hint == "did you mean \"depth\"?");
}
