#include "kiln/render/renderer.h"
#include "kiln/assets/grass.h"
#include "kiln/assets/waves.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <string>

#include "kiln/assets/levels.h"
#include "kiln/assets/texture_compression.h"
#include "kiln/core/text.h"
#include "kiln/render/culling.h"
#include "kiln/render/exposure_meter.h"
#include "kiln/render/image_io.h"
#include "kiln/render/probes.h"
#include "kiln/render/scene_queries.h"
#include "kiln/render/shadow_atlas.h"
#include "kiln/render/shadows.h"
#include "kiln/render/swarms.h"
#include "kiln/render/view_options.h"
#include "temp_folder.h"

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
        scene.camera.bloom = 0.0f;
    }
    ~Fixture() {
        for (const std::string& message : device->messages()) FAIL_CHECK(message);
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    void recreate(const kiln::RendererOptions& options) {
        auto made = kiln::Renderer::create(*device, kSize, kSize, options);
        REQUIRE(made.ok());
        renderer = std::move(made.value());
    }

    kiln::FloatImage draw(const std::string& target) {
        do {
            renderer->render(scene);
        } while (!renderer->settled());
        return kiln::to_float(renderer->capture(target).value()).value();
    }

    // Does more work in each frame, which takes far less time where many are needed.
    kiln::FloatImage still(const std::string& target) {
        renderer->render_still(scene);
        return kiln::to_float(renderer->capture(target).value()).value();
    }

    std::unique_ptr<kiln::GpuDevice> device;
    std::unique_ptr<kiln::Renderer> renderer;
    kiln::RenderScene scene;
};

std::shared_ptr<const kiln::CustomShader> shader_from(const std::string& source) {
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "test.glsl", source));
    const auto shader = kiln::CustomShader::load(folder.path / "test.glsl", "test.glsl");
    REQUIRE(shader.ok());
    return shader.value();
}

constexpr uint32_t kCube = 0;
constexpr uint32_t kSphere = 1;
constexpr uint32_t kPlane = 2;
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
    // Nothing is above any point of a sphere, so occlusion must not change this either.
    scene.occlusion_radius = 1.0f;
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
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.005));
}

TEST_CASE_FIXTURE(Fixture, "UI blends over the scene and leaves the image opaque") {
    kiln::GlyphAtlas atlas;
    const auto letter = atlas.glyph(kiln::GlyphAtlas::kRegular, 32, U'o');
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
    CHECK(renderer->timings().size() == 26);
    const auto image = renderer->capture("dept");
    REQUIRE_FALSE(image.ok());
    CHECK(image.error().hint == "did you mean \"depth\"?");
}

namespace {

// A small cube floats in front of a wall. Light comes from the right, so the cube's shadow falls to
// the left of the cube, at kShadow on the wall. kLit is on the wall at the same height.
constexpr glm::vec3 kShadow(-0.45f, 0.0f, -0.95f);
constexpr glm::vec3 kLit(-1.5f, 0.0f, -0.95f);

void add_shadow_scene(kiln::RenderScene& scene) {
    const glm::mat4 one(1.0f);
    scene.instances.push_back(
        {glm::scale(glm::translate(one, glm::vec3(0, 0, -1)), glm::vec3(10, 10, 0.1f)), kCube, 0});
    scene.instances.push_back(
        {glm::scale(glm::translate(one, glm::vec3(0.5f, 0, 0)), glm::vec3(0.4f)), kCube, 0});
}

kiln::RenderScene::LightSource shadow_light(kiln::LightType type) {
    kiln::Light light;
    light.type = type;
    light.outer_angle = 50.0f;
    light.range = 30.0f;
    return {light, glm::vec3(1.5f, 0, 1), glm::normalize(glm::vec3(-1, 0, -1))};
}

// Brightness at a point on the wall, for the fixture's camera.
float at(const kiln::FloatImage& image, glm::vec3 point) {
    const float half_height = (3.0f - point.z) * std::tan(glm::radians(30.0f));
    const glm::vec2 place = glm::vec2(point.x, -point.y) / half_height * 0.5f + 0.5f;
    return image.at(static_cast<uint32_t>(place.x * kSize), static_cast<uint32_t>(place.y * kSize),
                    0);
}

}  // namespace

TEST_CASE_FIXTURE(Fixture, "every kind of light casts shadows, in every direction") {
    add_shadow_scene(scene);
    const kiln::RenderScene original = scene;
    for (const auto type :
         {kiln::LightType::kDirectional, kiln::LightType::kPoint, kiln::LightType::kSpot}) {
        for (const glm::vec3 angles :
             {glm::vec3(0), glm::vec3(0, 90, 0), glm::vec3(0, 180, 0), glm::vec3(0, 270, 0),
              glm::vec3(90, 0, 0), glm::vec3(-90, 0, 0), glm::vec3(20, 30, 40)}) {
            CAPTURE(static_cast<int>(type));
            CAPTURE(angles.x);
            CAPTURE(angles.y);
            glm::mat4 turn = glm::rotate(glm::mat4(1.0f), glm::radians(angles.x), {1, 0, 0});
            turn = glm::rotate(turn, glm::radians(angles.y), {0, 1, 0});
            turn = glm::rotate(turn, glm::radians(angles.z), {0, 0, 1});
            scene.camera_world = turn * original.camera_world;
            for (size_t i = 0; i < scene.instances.size(); ++i) {
                scene.instances[i].world = turn * original.instances[i].world;
            }
            auto light = shadow_light(type);
            light.position = glm::vec3(turn * glm::vec4(light.position, 1.0f));
            light.direction = glm::mat3(turn) * light.direction;
            scene.lights = {light};
            const kiln::FloatImage shadowed = draw("hdr");
            scene.lights[0].light.shadows = false;
            const kiln::FloatImage open = draw("hdr");
            CHECK(at(open, kShadow) > 0.01f);
            CHECK(at(shadowed, kShadow) == 0.0f);
            CHECK(at(shadowed, kLit) == doctest::Approx(at(open, kLit)).epsilon(0.001));
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "shadow maps can be captured, with meters from the light") {
    add_shadow_scene(scene);
    scene.lights = {shadow_light(kiln::LightType::kSpot)};
    const kiln::FloatImage spot = draw("shadow_0");
    // Not larger than the small picture needs.
    REQUIRE(spot.width >= 128);
    REQUIRE(spot.width < 2048);
    // The light looks at an edge of the cube, 0.8 meters away in X and in Z.
    CHECK(spot.at(spot.width / 2, spot.width / 2, 0) ==
          doctest::Approx(0.8 * std::sqrt(2.0)).epsilon(0.005));
    CHECK(renderer->capture("shadow_1").error().message == "there is no shadow map \"shadow_1\"");

    scene.lights = {shadow_light(kiln::LightType::kDirectional)};
    const kiln::FloatImage first = draw("shadow_0");
    const kiln::FloatImage last = draw("shadow_3");
    // The far cascade sees the same scene from farther away, in fewer pixels.
    const auto covered = [](const kiln::FloatImage& image) {
        size_t count = 0;
        for (uint32_t y = 0; y < image.height; y += 8) {
            for (uint32_t x = 0; x < image.width; x += 8) count += image.at(x, y, 0) > 0.0f;
        }
        return count;
    };
    CHECK(covered(first) > covered(last));
    CHECK(covered(last) > 0);
}

TEST_CASE_FIXTURE(Fixture, "a mesh can be left out of shadows") {
    add_shadow_scene(scene);
    scene.lights = {shadow_light(kiln::LightType::kDirectional)};
    CHECK(at(draw("hdr"), kShadow) == 0.0f);
    scene.instances[1].casts_shadows = false;
    CHECK(at(draw("hdr"), kShadow) > 0.01f);
    CHECK(draw("depth").at(39, kCenter, 0) < 3.1f);
}

TEST_CASE_FIXTURE(Fixture, "surfaces do not shadow themselves") {
    for (const auto type :
         {kiln::LightType::kDirectional, kiln::LightType::kPoint, kiln::LightType::kSpot}) {
        for (const float size : {0.0f, 1.0f}) {
            for (const float tilt : {0.0f, 40.0f, 75.0f}) {
                CAPTURE(static_cast<int>(type));
                CAPTURE(size);
                CAPTURE(tilt);
                const glm::mat4 turn =
                    glm::rotate(glm::mat4(1.0f), glm::radians(tilt), glm::vec3(1, 0, 0));
                scene.instances = {{glm::scale(turn, glm::vec3(1.5f, 1.5f, 0.1f)), kCube, 0}};
                if (tilt == 0.0f) scene.instances = {{glm::mat4(1.5f), kSphere, 0}};
                scene.instances[0].world[3] = glm::vec4(0, 0, 0, 1);
                auto light = shadow_light(type);
                light.position = {0, 0.5f, 2.9f};
                light.direction = {0, 0, -1};
                light.light.radius = size * 0.5f;
                light.light.angle = size * 10.0f;
                scene.lights = {light};
                const kiln::FloatImage shadowed = draw("hdr");
                scene.lights[0].light.shadows = false;
                const kiln::FloatImage open = draw("hdr");
                float worst = 1.0f;
                float brightest = 0.0f;
                for (const float value : open.values) brightest = std::max(brightest, value);
                for (size_t i = 0; i < open.values.size(); i += 4) {
                    // Where light only grazes the surface, a little darkening cannot be seen.
                    if (open.values[i] < 0.2f * brightest) continue;
                    worst = std::min(worst, shadowed.values[i] / open.values[i]);
                }
                CHECK(worst > 0.99f);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "larger lights cast softer shadows") {
    add_shadow_scene(scene);
    const auto soft_pixels = [&](kiln::LightType type, float size) {
        scene.lights = {shadow_light(type)};
        scene.lights[0].light.angle = size * 20.0f;
        scene.lights[0].light.radius = size;
        const kiln::FloatImage shadowed = draw("hdr");
        scene.lights[0].light.shadows = false;
        const kiln::FloatImage open = draw("hdr");
        int count = 0;
        // Only the wall. The cube begins next to it.
        for (uint32_t x = 0; x < kCenter - 3; ++x) {
            const float ratio = shadowed.at(x, kCenter, 0) / open.at(x, kCenter, 0);
            if (ratio > 0.02f && ratio < 0.98f) ++count;
        }
        return count;
    };
    for (const auto type : {kiln::LightType::kDirectional, kiln::LightType::kPoint}) {
        CAPTURE(static_cast<int>(type));
        CHECK(soft_pixels(type, 0.0f) <= 1);
        CHECK(soft_pixels(type, 0.5f) >= 3);
    }
}

TEST_CASE("shadow cascades keep their size and move by whole texels") {
    kiln::RenderScene scene;
    scene.lights.push_back(
        {kiln::Light{}, glm::vec3(0.0f), glm::normalize(glm::vec3(1, -2, 0.5f))});
    const kiln::Bounds casters{glm::vec3(-50), glm::vec3(50)};
    const auto before = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
    REQUIRE(before.views.size() == kiln::kShadowCascades);
    scene.camera_world =
        glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(1.37f, 0.21f, -0.6f)), 0.7f,
                    glm::vec3(0.3f, 0.9f, 0.1f));
    const auto after = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
    for (size_t i = 0; i < before.views.size(); ++i) {
        CAPTURE(i);
        CHECK(before.views[i].scale == after.views[i].scale);
        const glm::vec4 moved =
            (after.views[i].view_projection[3] - before.views[i].view_projection[3]) * 0.5f *
            2048.0f;
        CHECK(std::abs(moved.x - std::round(moved.x)) < 0.05f);
        CHECK(std::abs(moved.y - std::round(moved.y)) < 0.05f);
    }
}

TEST_CASE("shadow cascades stay in place while the camera walks a few steps") {
    kiln::RenderScene scene;
    scene.lights.push_back(
        {kiln::Light{}, glm::vec3(0.0f), glm::normalize(glm::vec3(1, -2, 0.5f))});
    const kiln::Bounds casters{glm::vec3(-50), glm::vec3(50)};
    std::array<int, kiln::kShadowCascades> changes{};
    std::vector<kiln::CullView> before;
    for (int step = 0; step < 100; ++step) {
        const glm::vec3 eye(0.02f * static_cast<float>(step), 1.7f, 0.0f);
        scene.camera_world[3] = glm::vec4(eye, 1);
        const auto plan = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
        std::vector<kiln::CullView> now;
        for (const kiln::ShadowView& view : plan.views) {
            now.push_back(kiln::shadow_cull_view(view, eye, glm::vec3(0)));
            // Or a shadow could have more triangles than the surface it falls on.
            CHECK(glm::distance(now.back().eye, eye) <= now.back().eye_error);
        }
        for (size_t i = 0; i < before.size(); ++i) {
            if (now[i].planes != before[i].planes || now[i].eye != before[i].eye) ++changes[i];
        }
        before = std::move(now);
    }
    // Two meters.
    CHECK(changes[0] <= 6);
    CHECK(changes[1] <= 3);
    CHECK(changes[3] <= 1);

    // On both sides of the middle of the world. The renderer compares bytes, and those of -0 are
    // not those of 0.
    for (const kiln::ShadowView& view :
         kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes).views) {
        const glm::vec3 left = kiln::shadow_cull_view(view, glm::vec3(-0.01f), glm::vec3(0)).eye;
        const glm::vec3 right = kiln::shadow_cull_view(view, glm::vec3(0.01f), glm::vec3(0)).eye;
        CHECK(std::memcmp(&left, &right, sizeof(left)) == 0);
    }
}

TEST_CASE("light probes that are far apart have their own shadow maps of the sun") {
    kiln::RenderScene scene;
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::normalize(glm::vec3(0.3f, -1, 0.2f))});
    scene.probes = {{glm::vec3(0.0f), glm::vec3(20, 5, 20), 1.0f},
                    {glm::vec3(5000, 0, 0), glm::vec3(20, 5, 20), 1.0f},
                    {glm::vec3(3, 0, 3), glm::vec3(4), 0.5f}};
    const kiln::ProbeMaps maps = kiln::share_probe_maps(scene.probes);
    REQUIRE(maps.boxes.size() == 2);
    CHECK(maps.of_volume == std::vector<uint32_t>{0, 1, 0});
    // Another planet does not make them any coarser.
    const kiln::Bounds casters{glm::vec3(-1e8f), glm::vec3(1e8f)};
    const auto plan = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
    REQUIRE(plan.lights[0].probe_count == 2);
    for (int i = 0; i < 2; ++i) {
        const kiln::ShadowView& view = plan.views[static_cast<size_t>(plan.lights[0].probes + i)];
        CHECK(view.scale.x < 0.05f);
        CHECK(view.scale.y < 100'000.0f);
        const glm::vec3 middle(view.view_projection *
                               glm::vec4(scene.probes[static_cast<size_t>(i)].center, 1.0f));
        CHECK(glm::length(glm::vec2(middle)) < 0.2f);
    }
}

TEST_CASE("something on the moon does not make the shadows on Earth coarse") {
    kiln::RenderScene scene;
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::normalize(glm::vec3(0.3f, -1, 0.2f))});
    const kiln::Bounds casters{glm::vec3(-50), glm::vec3(50, 3.844e8f, 50)};
    const auto plan = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
    REQUIRE(plan.views.size() == kiln::kShadowCascades);
    for (const kiln::ShadowView& view : plan.views) {
        const auto depth = [&](glm::vec3 place) {
            return (view.view_projection * glm::vec4(place, 1.0f)).z;
        };
        // A roof and the floor below it, in the steps that the map can store.
        const float step = std::nextafter(depth(glm::vec3(0)), 2.0f) - depth(glm::vec3(0));
        CHECK(depth(glm::vec3(0, 3, 0)) - depth(glm::vec3(0)) > 100.0f * step);
        // A mountain that the low sun is behind is still in the map.
        CHECK(depth(glm::vec3(0, 5000, 0)) < 1.0f);
    }
}

TEST_CASE("light probes on another planet have a shadow map that shows only what is there") {
    kiln::RenderScene scene;
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::normalize(glm::vec3(0.3f, -1, 0.2f))});
    const kiln::Bounds casters{glm::vec3(-4e8f), glm::vec3(4e8f)};
    for (const float size : {1.0f, 6.0f, 10.4f, 25.0f}) {
        for (const glm::vec3 center :
             {glm::vec3(3.844e8f, 0, 0), glm::vec3(0, 3.844e8f, 0), glm::vec3(0, 0, 3.844e8f)}) {
            scene.probes = {{center, glm::vec3(size), 1.0f}};
            const auto plan = kiln::plan_shadows(scene, 1.5f, casters, 2048, 1000.0f, scene.probes);
            REQUIRE(plan.lights[0].probe_count == 1);
            const glm::mat4& map =
                plan.views[static_cast<size_t>(plan.lights[0].probes)].view_projection;
            for (int column = 0; column < 4; ++column) {
                CHECK_FALSE(glm::any(glm::isnan(map[column])));
                CHECK_FALSE(glm::any(glm::isinf(map[column])));
            }
            const glm::vec2 here(map * glm::vec4(0, 0, 0, 1));
            CHECK(std::max(std::abs(here.x), std::abs(here.y)) > 1.0f);
        }
    }
}

TEST_CASE("the closest lights get shadows when there are too many") {
    kiln::RenderScene scene;
    kiln::Light light;
    light.type = kiln::LightType::kPoint;
    for (int i = 0; i < 200; ++i) {
        const float away = 0.1f * static_cast<float>(200 - i);
        scene.lights.push_back({light, glm::vec3(0, 0, -away), glm::vec3(0, 0, -1)});
    }
    const kiln::Bounds casters{glm::vec3(-50), glm::vec3(50)};
    const auto plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
    CHECK(plan.views.size() == kiln::kMaxShadowViews / 6 * 6);
    CHECK(plan.lights.front().count == 0);
    CHECK(plan.lights.back().count == 6);
}

TEST_CASE("a lamp on another planet has no shadow maps") {
    kiln::RenderScene scene;
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.range = 17.0f;
    const glm::vec3 far(0, 384400000, 0);
    scene.lights = {{lamp, glm::vec3(5, 3, 0), glm::vec3(0, -1, 0)},
                    {lamp, far, glm::vec3(0, -1, 0)}};
    const kiln::Bounds casters{glm::vec3(-1e9f), glm::vec3(1e9f)};
    const auto counts = [&] {
        const auto plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
        return std::pair(plan.lights[0].count, plan.lights[1].count);
    };
    CHECK(counts() == std::pair(6, 0));
    // The numbers near the origin are good, so light probes there still get the right light.
    scene.camera_world[3] = glm::vec4(far, 1.0f);
    CHECK(counts() == std::pair(6, 6));
}

TEST_CASE("shadow maps are as large as they look, and fit into a few layers") {
    kiln::RenderScene scene;
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.range = 4.0f;
    scene.lights = {{lamp, glm::vec3(0, 0, -3)}, {lamp, glm::vec3(0, 0, -60)}};
    scene.lights.push_back({kiln::Light{}, glm::vec3(0), glm::vec3(0, -1, 0)});
    const kiln::Bounds casters{glm::vec3(-100), glm::vec3(100)};
    auto plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
    const auto size = [&](size_t light) {
        return plan.sizes[static_cast<size_t>(plan.lights[light].first)];
    };
    CHECK(size(0) == 2048);
    CHECK(size(1) == 128);
    CHECK(size(2) == 2048);

    // More suns than there are layers for. From the same direction, they would share their maps.
    scene.lights.clear();
    for (int i = 0; i < 5; ++i) {
        const glm::vec3 direction(0.1f * static_cast<float>(i), -1, 0);
        scene.lights.push_back({kiln::Light{}, glm::vec3(0), glm::normalize(direction)});
    }
    scene.lights.push_back({lamp, glm::vec3(0, 0, -3)});
    plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
    CHECK(size(0) == 1024);
    CHECK(size(5) == 128);
    CHECK(plan.views.size() >= 26);

    // A street of lamps next to the camera. All get maps, and no two maps overlap.
    scene.lights.clear();
    for (int i = 0; i < 100; ++i) {
        const float along = 0.2f * static_cast<float>(i);
        scene.lights.push_back({lamp, glm::vec3(2, 0, -along), glm::vec3(0, 0, -1)});
    }
    kiln::ShadowAtlas atlas(2048);
    for (int frame = 0; frame < 20; ++frame) {
        CAPTURE(frame);
        scene.camera_world[3].z = -0.9f * static_cast<float>(frame);
        // Some lamps move, so that their maps have to change places.
        for (size_t i = 0; i < 100; i += 7) scene.lights[i].position.y += 0.1f;
        plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
        REQUIRE(plan.views.size() == 600);
        atlas.place(plan);
        CHECK(atlas.layers() <= kiln::kMaxShadowLayers);
        std::vector<bool> taken(size_t{atlas.layers()} * 16 * 16);
        int overlaps = 0;
        for (size_t view = 0; view < plan.views.size(); ++view) {
            const kiln::ShadowAtlas::Tile& tile = atlas.tile(view);
            for (uint32_t y = tile.y / 128; y < (tile.y + tile.size) / 128; ++y) {
                for (uint32_t x = tile.x / 128; x < (tile.x + tile.size) / 128; ++x) {
                    const size_t place = (tile.layer * 16 + y) * 16 + x;
                    if (taken[place]) ++overlaps;
                    taken[place] = true;
                }
            }
        }
        CHECK(overlaps == 0);
    }
}

TEST_CASE("a shadow map is only drawn again when it would change") {
    kiln::RenderScene scene;
    kiln::Light lamp;
    lamp.type = kiln::LightType::kSpot;
    scene.lights = {{lamp, glm::vec3(0, 2, 0), glm::vec3(0, -1, 0)},
                    {lamp, glm::vec3(5, 2, 0), glm::vec3(0, -1, 0)}};
    const kiln::Bounds casters{glm::vec3(-9), glm::vec3(9)};
    kiln::ShadowAtlas atlas(2048);
    using Change = kiln::ShadowAtlas::Change;
    const auto place = [&] {
        auto plan = kiln::plan_shadows(scene, 1.0f, casters, 2048, 1000.0f, scene.probes);
        atlas.place(plan);
        REQUIRE(plan.views.size() == 2);
    };
    place();
    CHECK_FALSE(atlas.same_nearby(0, 1));
    // There is nothing to show in the meantime, so neither can wait.
    CHECK(atlas.look_at(0, {1, 1}, {7, 1}, true) == Change::kThings);
    CHECK(atlas.look_at(1, {1, 1}, {7, 1}, true) == Change::kThings);
    place();
    CHECK(atlas.same_nearby(0, 1));
    // Something moved near the light, but not in its cone.
    CHECK_FALSE(atlas.same_nearby(0, 2));
    CHECK(atlas.look_at(0, {2, 1}, {7, 1}, false) == Change::kNone);
    CHECK(atlas.look_at(0, {3, 1}, {8, 1}, true) == Change::kThings);
    // Something gets simpler. The map waits until it is its turn.
    CHECK(atlas.look_at(0, {4, 1}, {8, 2}, true) == Change::kWaits);
    CHECK_FALSE(atlas.same_nearby(0, 4));
    CHECK(atlas.look_at(0, {4, 1}, {8, 2}, false) == Change::kDetail);
    CHECK(atlas.look_at(0, {4, 1}, {8, 2}, false) == Change::kNone);
    // While it waits, nobody has to look again, unless something changes near the light.
    CHECK_FALSE(atlas.waits_again(0, 5));
    CHECK(atlas.look_at(0, {5, 1}, {8, 3}, true) == Change::kWaits);
    CHECK(atlas.waits_again(0, 5));
    CHECK(atlas.waited(0) == 2);
    CHECK_FALSE(atlas.waits_again(0, 6));
    CHECK(atlas.look_at(0, {4, 1}, {8, 2}, false) == Change::kNone);
    CHECK(atlas.waited(0) == 0);
    CHECK_FALSE(atlas.waits_again(0, 5));
    // Out of sight, only other things matter. It is among the first when it is seen again.
    CHECK(atlas.can_stay(0, 1));
    CHECK(atlas.waited(0) == 1);
    CHECK_FALSE(atlas.can_stay(0, 2));
    CHECK(atlas.look_at(0, {4, 2}, {8, 2}, true) == Change::kNone);
    CHECK(atlas.can_stay(0, 2));
    // What moves slowly only matters once it has come this far, or stops, or if something else
    // changes too.
    using Due = kiln::ShadowAtlas::Due;
    const auto due = [&](uint64_t resting, float things, float swaying) {
        return atlas.follow(0, resting, {things, swaying}, {1.0f, 1.0f});
    };
    CHECK(atlas.look_at(0, {6, 2, 9}, {8, 2}, false) == Change::kNone);
    CHECK(due(9, 0.4f, 0.1f) == Due::kNothing);
    CHECK(due(9, 0.4f, 0.1f) == Due::kNothing);
    CHECK(due(9, 0.4f, 0.1f) == Due::kThings);
    // What sways follows later, even if nothing else changes until then.
    CHECK(atlas.look_at(0, {7, 2, 9, true}, {9, 2}, false) == Change::kThings);
    CHECK_FALSE(atlas.same_nearby(0, 7));
    CHECK(due(9, 0.4f, 0.4f) == Due::kNothing);
    CHECK(due(9, 0.0f, 0.4f) == Due::kAll);
    CHECK(atlas.look_at(0, {7, 2, 9}, {9, 2}, false) == Change::kThings);
    CHECK(atlas.same_nearby(0, 7));
    CHECK(due(9, 0.4f, 0.0f) == Due::kNothing);
    CHECK(due(9, 0.0f, 0.0f) == Due::kAll);
    CHECK(due(8, 0.1f, 0.0f) == Due::kAll);
    CHECK(due(9, INFINITY, 0.0f) == Due::kThings);
    CHECK(atlas.look_at(0, {4, 2}, {8, 2}, false) == Change::kThings);
    // Only the second light moves.
    scene.lights[1].position.x = 4.0f;
    place();
    CHECK(atlas.same_nearby(0, 4));
    CHECK_FALSE(atlas.same_nearby(1, 1));
    atlas.clear();
    place();
    CHECK_FALSE(atlas.same_nearby(0, 4));
    // There is no map that could stay.
    CHECK_FALSE(atlas.can_stay(0, 0));
}

// Lamps in a row, each above its own cube on a long floor.
namespace {

// How much the picture of all lights differs from the sum of what each of them does alone, as a
// share of the brightest pixel. On average, and at the worst pixel.
std::pair<float, float> difference_to_sum(Fixture& test) {
    const std::vector<kiln::RenderScene::LightSource> all = test.scene.lights;
    const kiln::FloatImage together = test.still("hdr");
    std::vector<float> sum(size_t{kSize} * kSize);
    for (const kiln::RenderScene::LightSource& light : all) {
        test.scene.lights = {light};
        const kiln::FloatImage alone = test.still("hdr");
        for (size_t i = 0; i < sum.size(); ++i) {
            sum[i] +=
                alone.at(static_cast<uint32_t>(i % kSize), static_cast<uint32_t>(i / kSize), 0);
        }
    }
    test.scene.lights = all;
    float total = 0.0f;
    float worst = 0.0f;
    for (size_t i = 0; i < sum.size(); ++i) {
        const float off = std::abs(sum[i] - together.at(static_cast<uint32_t>(i % kSize),
                                                        static_cast<uint32_t>(i / kSize), 0));
        total += off;
        worst = std::max(worst, off);
    }
    const float brightest = *std::max_element(sum.begin(), sum.end());
    return {total / static_cast<float>(sum.size()) / brightest, worst / brightest};
}

}  // namespace

// Their shadows are only looked up once for all of them.
TEST_CASE_FIXTURE(Fixture, "lamps in the same place give as much light together as alone") {
    add_shadow_scene(scene);
    for (const float angle : {15.0f, 35.0f, 80.0f}) {
        scene.lights.push_back(shadow_light(kiln::LightType::kSpot));
        scene.lights.back().light.outer_angle = angle;
        scene.lights.back().light.inner_angle = 0.5f * angle;
        scene.lights.back().light.radius = 0.1f;
    }
    scene.lights.push_back(shadow_light(kiln::LightType::kPoint));
    scene.lights.back().light.radius = 0.1f;
    scene.lights.back().light.range = 4.0f;
    const auto [average, worst] = difference_to_sum(*this);
    CHECK(average < 0.002f);
    CHECK(worst < 0.04f);
}

// More than fit into one layer of what soft edges are kept in.
TEST_CASE_FIXTURE(Fixture, "many lamps with soft shadows in the same place on a wall add up") {
    add_shadow_scene(scene);
    for (int i = 0; i < 7; ++i) {
        scene.lights.push_back(shadow_light(kiln::LightType::kPoint));
        scene.lights.back().light.radius = 0.3f;
        scene.lights.back().position.y += 0.02f * static_cast<float>(i);
    }
    const auto [average, worst] = difference_to_sum(*this);
    CHECK(average < 0.002f);
    CHECK(worst < 0.03f);
}

// Whether a place is near the edge of a shadow is found out for several pixels at once, with few
// samples. They must not miss something thin.
TEST_CASE_FIXTURE(Fixture, "the shadow of a wire has no gaps") {
    constexpr uint32_t kWide = 512;
    renderer = std::move(kiln::Renderer::create(*device, kWide, kWide).value());
    const glm::mat4 one(1.0f);
    // It leans, so that it crosses tiles in all ways.
    const glm::mat4 lean = glm::rotate(one, 0.2f, glm::vec3(0, 0, 1));
    for (const float away : {0.1f, 0.5f}) {
        CAPTURE(away);
        scene.instances = {
            {glm::scale(glm::translate(one, glm::vec3(0, 0, -1)), glm::vec3(10, 10, 0.1f)), kCube,
             0},
            {glm::scale(glm::translate(one, glm::vec3(0, 0, -0.95f + away)) * lean,
                        glm::vec3(0.012f, 8, 0.012f)),
             kCube, 0}};
        scene.lights = {shadow_light(kiln::LightType::kPoint)};
        scene.lights[0].light.radius = 0.03f;
        const kiln::FloatImage shadowed = draw("hdr");
        scene.lights[0].light.shadows = false;
        const kiln::FloatImage open = draw("hdr");
        float lightest = 0.0f;
        for (uint32_t y = kWide / 4; y < kWide * 3 / 4; ++y) {
            // The wire itself is dark too, so only what is left of it counts.
            float darkest = 1.0f;
            const float middle =
                0.5f * kWide + (static_cast<float>(y) - 0.5f * kWide) * std::tan(0.2f);
            for (uint32_t x = 0; x < static_cast<uint32_t>(middle) - 4; ++x) {
                darkest = std::min(darkest, shadowed.at(x, y, 0) / open.at(x, y, 0));
            }
            lightest = std::max(lightest, darkest);
        }
        CHECK(lightest < (away < 0.2f ? 0.5f : 0.85f));
    }
}

TEST_CASE_FIXTURE(Fixture, "a hundred lights cast shadows, also after something moves") {
    scene.camera_world = glm::lookAt(glm::vec3(0, 30, 0.1f), glm::vec3(0), glm::vec3(0, 1, 0));
    scene.camera_world = glm::inverse(scene.camera_world);
    const glm::mat4 one(1.0f);
    scene.instances = {
        {glm::scale(glm::translate(one, glm::vec3(0, -0.05f, 0)), glm::vec3(60, 0.1f, 60)), kCube,
         0}};
    const auto place = [](int i) {
        return glm::vec3(3.0f * static_cast<float>(i % 10 - 5) + 1.5f, 0,
                         3.0f * static_cast<float>(i / 10 - 5) + 1.5f);
    };
    for (int i = 0; i < 100; ++i) {
        scene.instances.push_back(
            {glm::scale(glm::translate(one, place(i) + glm::vec3(0, 1, 0)), glm::vec3(1.2f)), kCube,
             0});
        kiln::Light lamp;
        lamp.type = kiln::LightType::kPoint;
        lamp.range = 4.0f;
        scene.lights.push_back({lamp, place(i) + glm::vec3(0, 3, 0), glm::vec3(0, -1, 0)});
    }
    // Under each cube it is dark. The camera sees the cubes from above, so look at what each light
    // does to the floor beside its cube, which the cube covers.
    const auto brightness = [&](glm::vec3 point) {
        const float half_height = 30.0f * std::tan(glm::radians(30.0f));
        const glm::vec2 spot = glm::vec2(point.x, point.z) / half_height * 0.5f + 0.5f;
        const kiln::FloatImage image = draw("hdr");
        return image.at(static_cast<uint32_t>(spot.x * kSize),
                        static_cast<uint32_t>(spot.y * kSize), 0);
    };
    const glm::vec3 beside = place(55) + glm::vec3(0.95f, 0, 0);
    const float covered = brightness(beside);
    scene.instances[56].casts_shadows = false;
    const float open = brightness(beside);
    CHECK(covered < 0.6f * open);
    scene.instances[56].casts_shadows = true;
    CHECK(brightness(beside) == doctest::Approx(covered).epsilon(0.02));
    // The cube moves away, and its shadow with it.
    scene.instances[56].world[3].y = 20.0f;
    CHECK(brightness(beside) > 0.9f * open);
}

// Two large walls meet at a right angle, with the corner in the center of the image and both walls
// at 45 degrees to the camera.
TEST_CASE_FIXTURE(Fixture, "occlusion is one half in a corner, and nothing on an open wall") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 4.0f;
    const auto wall = [](float angle) {
        const glm::mat4 turn =
            glm::rotate(glm::mat4(1.0f), glm::radians(angle), glm::vec3(0, 1, 0));
        return glm::scale(glm::translate(turn, glm::vec3(5, 0, -0.05f)), glm::vec3(10, 10, 0.1f));
    };
    scene.instances = {{wall(-45.0f), kCube, 0}};
    CHECK(draw("occlusion").at(kCenter + 6, kCenter, 0) > 0.98f);
    scene.instances.push_back(
        {glm::scale(glm::mat4(1.0f), glm::vec3(-1, 1, 1)) * wall(-45.0f), kCube, 0});
    const kiln::FloatImage corner = draw("occlusion");
    for (const uint32_t x : {kCenter - 2, kCenter + 1}) {
        CAPTURE(x);
        CHECK(corner.at(x, kCenter, 0) == doctest::Approx(0.5).epsilon(0.15));
    }
    CHECK(corner.at(kCenter + 12, kCenter, 0) > corner.at(kCenter + 1, kCenter, 0) + 0.1f);
    scene.occlusion_radius = 0.0f;
    CHECK(draw("occlusion").at(kCenter, kCenter, 0) == 1.0f);
}

// Large enough that most samples come from the small copy of the depth buffer.
TEST_CASE_FIXTURE(Fixture, "occlusion is right in a large picture too") {
    auto large = kiln::Renderer::create(*device, 512, 512, {.antialiasing = true});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 4.0f;
    const auto wall = [](float angle) {
        const glm::mat4 turn =
            glm::rotate(glm::mat4(1.0f), glm::radians(angle), glm::vec3(0, 1, 0));
        return glm::scale(glm::translate(turn, glm::vec3(5, 0, -0.05f)), glm::vec3(10, 10, 0.1f));
    };
    scene.instances = {{wall(-45.0f), kCube, 0}};
    const kiln::FloatImage open = still("occlusion");
    for (const uint32_t x : {260u, 300u, 380u}) CHECK(open.at(x, 256, 0) > 0.98f);
    scene.instances.push_back(
        {glm::scale(glm::mat4(1.0f), glm::vec3(-1, 1, 1)) * wall(-45.0f), kCube, 0});
    const kiln::FloatImage corner = still("occlusion");
    for (const uint32_t x : {250u, 261u}) {
        CAPTURE(x);
        CHECK(corner.at(x, 256, 0) == doctest::Approx(0.5).epsilon(0.1));
    }
    CHECK(corner.at(380, 256, 0) > corner.at(261, 256, 0) + 0.1f);
}

// Along a wall that meets a floor, every place at the same height is equally dark.
TEST_CASE_FIXTURE(Fixture, "occlusion has no stripes") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 1.0f;
    const glm::mat4 one(1.0f);
    scene.instances = {
        {glm::scale(glm::translate(one, glm::vec3(0, 0, -1)), glm::vec3(20, 20, 0.1f)), kCube, 0},
        {glm::scale(glm::translate(one, glm::vec3(0, -1, 0)), glm::vec3(20, 0.1f, 20)), kCube, 0}};
    recreate({.antialiasing = true, .render_scale = 1.0f});
    const kiln::FloatImage image = still("occlusion");
    float widest = 0.0f;
    float darkest = 1.0f;
    for (uint32_t y = 8; y < 46; ++y) {
        float low = 1.0f;
        float high = 0.0f;
        for (uint32_t x = 16; x < 48; ++x) {
            low = std::min(low, image.at(x, y, 0));
            high = std::max(high, image.at(x, y, 0));
        }
        widest = std::max(widest, high - low);
        darkest = std::min(darkest, low);
    }
    CAPTURE(darkest);
    CHECK(darkest < 0.8f);
    CHECK(widest < 0.05f);
}

// The few samples of a search are far apart then, and each would show the edge once more.
TEST_CASE_FIXTURE(Fixture, "something close in front of a wall does not leave copies of its edge") {
    auto large = kiln::Renderer::create(*device, 512, 512, {.antialiasing = true});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    scene.camera_world[3] = glm::vec4(0, 0, 1, 1);
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 1.0f;
    const auto box = [](glm::vec3 center, glm::vec3 size) {
        return glm::scale(glm::translate(glm::mat4(1.0f), center), size);
    };
    const glm::mat4 slanted = glm::rotate(glm::mat4(1.0f), glm::radians(35.0f), glm::vec3(0, 0, 1));
    scene.instances = {{box({0, 0, -0.05f}, {4, 4, 0.1f}), kCube, 0},
                       {slanted * box({0, -1, 0.15f}, {4, 2, 0.01f}), kCube, 0}};
    for (int i = 0; i < 40; ++i) renderer->render(scene);
    kiln::FloatImage image = kiln::to_float(renderer->capture("occlusion").value()).value();
    // Beside the edge, which goes through the middle, the wall gets brighter so slowly that it is
    // nearly even around each place.
    const glm::vec2 away(-std::sin(glm::radians(35.0f)), -std::cos(glm::radians(35.0f)));
    constexpr uint32_t kReach = 6;
    double uneven = 0.0;
    float darkest = 1.0f;
    int places = 0;
    for (uint32_t y = 100; y < 400; y += 3) {
        for (uint32_t x = 100; x < 400; x += 3) {
            const float from_edge = glm::dot(glm::vec2(x, y) - 256.0f, away);
            if (from_edge < 15.0f || from_edge > 90.0f) continue;
            float around = 0.0f;
            for (uint32_t v = y - kReach; v <= y + kReach; ++v) {
                for (uint32_t u = x - kReach; u <= x + kReach; ++u) around += image.at(u, v, 0);
            }
            around /= (2 * kReach + 1) * (2 * kReach + 1);
            uneven += std::pow(image.at(x, y, 0) - around, 2);
            darkest = std::min(darkest, around);
            ++places;
        }
    }
    uneven = std::sqrt(uneven / places);
    CAPTURE(darkest);
    CHECK(darkest < 0.9f);
    CHECK(uneven < 0.0022);

    // It does not stay dark where something was.
    scene.instances.pop_back();
    for (int i = 0; i < 2; ++i) renderer->render(scene);
    image = kiln::to_float(renderer->capture("occlusion").value()).value();
    float lowest = 1.0f;
    for (uint32_t y = 40; y < 472; ++y) lowest = std::min(lowest, image.at(256, y, 0));
    CHECK(lowest > 0.97f);
}

// Leaves on the ground are such small things next to each other. Each search takes few samples, and
// what is between them must not be missed.
TEST_CASE_FIXTURE(Fixture, "narrow gaps between thin things are dark") {
    auto large = kiln::Renderer::create(*device, 512, 512);
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    scene.camera_world[3] = glm::vec4(0, 0, 1, 1);
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 1.0f;
    const glm::mat4 one(1.0f);
    constexpr float kGap = 0.1f;
    constexpr float kThin = 0.02f;
    constexpr float kHigh = 0.1f;
    scene.instances = {
        {glm::scale(glm::translate(one, glm::vec3(0, 0, -0.05f)), glm::vec3(4, 4, 0.1f)), kCube,
         0}};
    for (int i = -12; i < 12; ++i) {
        const glm::vec3 place((static_cast<float>(i) + 0.5f) * (kGap + kThin), 0, 0.5f * kHigh);
        scene.instances.push_back(
            {glm::scale(glm::translate(one, place), glm::vec3(kThin, 4, kHigh)), kCube, 0});
    }
    const kiln::FloatImage image = draw("occlusion");
    float seen = 0.0f;
    for (uint32_t y = 224; y < 288; ++y) seen += image.at(256, y, 0) / 64.0f;
    // The share of the light that gets to the middle of a long gap.
    const float expected = 0.5f * kGap / std::hypot(0.5f * kGap, kHigh);
    CHECK(seen == doctest::Approx(expected).epsilon(0.12));
}

TEST_CASE_FIXTURE(Fixture, "a thin object in the distance does not darken what is behind it") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 0.5f;
    add_shadow_scene(scene);
    // The wall is 0.75 meters behind the small cube, which is farther than the radius.
    CHECK(at(draw("occlusion"), glm::vec3(0.05f, 0, -0.95f)) > 0.98f);
}

TEST_CASE_FIXTURE(Fixture, "a floor seen at a flat angle does not cover itself") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 1.0f;
    const glm::mat4 floor = glm::translate(glm::mat4(1.0f), glm::vec3(0, -0.5f, 0));
    scene.instances = {{glm::scale(floor, glm::vec3(200, 0.1f, 200)), kCube, 0}};
    const kiln::FloatImage image = draw("occlusion");
    float lowest = 1.0f;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) lowest = std::min(lowest, image.at(x, y, 0));
    }
    CHECK(lowest > 0.99f);
}

TEST_CASE_FIXTURE(Fixture, "meshes can be added, replaced, and removed while running") {
    auto triangle = std::make_shared<kiln::Geometry>();
    for (const glm::vec3 position :
         {glm::vec3(-1, -1, 0), glm::vec3(1, -1, 0), glm::vec3(0, 1, 0)}) {
        triangle->vertices.push_back({position, 0, glm::vec3(0, 0, 1), 0});
    }
    triangle->indices = {0, 1, 2};
    const uint32_t first = static_cast<uint32_t>(kiln::builtin_meshes().size());
    scene.instances = {{glm::mat4(1.0f), kCube, 0}};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.0001));
    scene.meshes = {triangle};
    scene.instances = {{glm::mat4(1.0f), first, 0}};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(3.0).epsilon(0.0001));
    auto closer = std::make_shared<kiln::Geometry>(*triangle);
    for (kiln::Vertex& vertex : closer->vertices) vertex.position.z = 1.0f;
    scene.meshes = {closer};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.0).epsilon(0.0001));
    scene.meshes.clear();
    scene.instances = {{glm::mat4(1.0f), kCube, 0}};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.0001));
}

namespace {

std::shared_ptr<const kiln::Texture> one_color(glm::u8vec4 color, kiln::TextureUse use) {
    std::vector<uint8_t> pixels;
    for (int i = 0; i < 16; ++i) pixels.insert(pixels.end(), {color.r, color.g, color.b, color.a});
    return kiln::make_texture(4, 4, std::move(pixels), use);
}

}  // namespace

TEST_CASE_FIXTURE(Fixture, "images appear the right way up, and tile") {
    // Red at the top left, green at the top right, and blue below.
    std::vector<uint8_t> pixels(64 * 64 * 4, 255);
    for (size_t i = 0; i < 64 * 64; ++i) {
        const bool top = i / 64 < 32;
        const bool left = i % 64 < 32;
        pixels[i * 4] = top && left ? 255 : 0;
        pixels[i * 4 + 1] = top && !left ? 255 : 0;
        pixels[i * 4 + 2] = top ? 0 : 255;
    }
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].textures[kiln::TexturedMaterial::kBaseColor] =
        kiln::make_texture(64, 64, pixels, kiln::TextureUse::kColor);
    scene.instances = {{glm::mat4(1.0f), kCube, 0}};
    // The front of the cube covers about 22 pixels in the middle.
    const auto color = [](const kiln::FloatImage& image, uint32_t x, uint32_t y) {
        return glm::vec3(image.at(x, y, 0), image.at(x, y, 1), image.at(x, y, 2));
    };
    const kiln::FloatImage once = draw("albedo");
    CHECK(color(once, kCenter - 5, kCenter - 5) == glm::vec3(1, 0, 0));
    CHECK(color(once, kCenter + 5, kCenter - 5) == glm::vec3(0, 1, 0));
    CHECK(color(once, kCenter - 5, kCenter + 5) == glm::vec3(0, 0, 1));
    scene.materials[0].tiling = 2.0f;
    const kiln::FloatImage twice = draw("albedo");
    CHECK(twice.at(kCenter - 8, kCenter - 8, 0) > 0.9f);
    CHECK(twice.at(kCenter - 3, kCenter - 8, 1) > 0.9f);
    CHECK(twice.at(kCenter + 3, kCenter - 8, 0) > 0.9f);
}

TEST_CASE_FIXTURE(Fixture, "every image changes its own part of the material") {
    using Slot = kiln::TexturedMaterial;
    kiln::TexturedMaterial& material = scene.materials[0];
    material.base_color = glm::vec3(1.0f);
    material.metallic = 1.0f;
    material.roughness = 1.0f;
    material.emissive = glm::vec3(2.0f);
    material.textures[Slot::kBaseColor] = one_color({128, 128, 128, 255}, kiln::TextureUse::kColor);
    material.textures[Slot::kMetallicRoughness] =
        one_color({0, 102, 51, 255}, kiln::TextureUse::kSurface);
    material.textures[Slot::kEmissive] = one_color({255, 0, 0, 255}, kiln::TextureUse::kColor);
    scene.instances = {{glm::mat4(1.0f), kCube, 0}};
    const kiln::FloatImage albedo = draw("albedo");
    CHECK(albedo.at(kCenter, kCenter, 0) == doctest::Approx(128.0 / 255.0).epsilon(0.005));
    CHECK(albedo.at(kCenter, kCenter, 3) == doctest::Approx(0.2).epsilon(0.02));
    CHECK(draw("normal").at(kCenter, kCenter, 3) == doctest::Approx(0.4).epsilon(0.01));
    CHECK(draw("hdr").at(kCenter, kCenter, 0) == doctest::Approx(2.0));
    CHECK(draw("hdr").at(kCenter, kCenter, 1) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture,
                  "normal maps tilt right with red and up with green, also when mirrored") {
    auto& image = scene.materials[0].textures[kiln::TexturedMaterial::kNormal];
    const auto normal = [&](float mirror) {
        const glm::mat4 world = glm::scale(glm::mat4(1.0f), glm::vec3(mirror, 1, 1));
        scene.instances = {{world, kCube, 0}};
        const kiln::FloatImage result = draw("normal");
        return glm::vec3(result.at(kCenter, kCenter, 0), result.at(kCenter, kCenter, 1),
                         result.at(kCenter, kCenter, 2));
    };
    image = one_color({128, 128, 255, 255}, kiln::TextureUse::kNormal);
    CHECK(glm::distance(normal(1.0f), glm::vec3(0, 0, 1)) < 0.01f);
    image = one_color({218, 128, 218, 255}, kiln::TextureUse::kNormal);
    CHECK(glm::distance(normal(1.0f), glm::vec3(0.7071f, 0, 0.7071f)) < 0.01f);
    CHECK(glm::distance(normal(-1.0f), glm::vec3(-0.7071f, 0, 0.7071f)) < 0.01f);
    image = one_color({128, 218, 218, 255}, kiln::TextureUse::kNormal);
    CHECK(glm::distance(normal(1.0f), glm::vec3(0, 0.7071f, 0.7071f)) < 0.01f);
    CHECK(glm::distance(normal(-1.0f), glm::vec3(0, 0.7071f, 0.7071f)) < 0.01f);
    scene.materials[0].normal_strength = 0.0f;
    CHECK(glm::distance(normal(1.0f), glm::vec3(0, 0, 1)) < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "compressed images look like the originals") {
    using Slot = kiln::TexturedMaterial;
    using Use = kiln::TextureUse;
    // A smooth gradient from orange to blue, and round bumps.
    constexpr int kWidth = 128;
    std::vector<uint8_t> gradient;
    std::vector<uint8_t> bumps;
    for (int i = 0; i < kWidth * kWidth; ++i) {
        const float x = static_cast<float>(i % kWidth) / kWidth;
        const float y = static_cast<float>(i / kWidth) / kWidth;
        const auto byte = [](float value) {
            return static_cast<uint8_t>(std::lround((value * 0.5f + 0.5f) * 255.0f));
        };
        gradient.insert(gradient.end(), {byte(x), byte(0.5f * x), byte(-x), 255});
        const glm::vec3 normal =
            glm::normalize(glm::vec3(std::sin(x * 25.0f), std::sin(y * 25.0f), 1.5f));
        bumps.insert(bumps.end(), {byte(normal.x), byte(normal.y), byte(normal.z), 255});
    }
    kiln::TexturedMaterial& material = scene.materials[0];
    material.base_color = glm::vec3(1.0f);
    material.metallic = 1.0f;
    material.roughness = 1.0f;
    const auto largest_difference = [&](const char* target, float distance) {
        // Far away, the smaller versions are used.
        scene.instances = {{glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -distance)), kCube, 0}};
        const auto picture = [&](bool compressed) {
            const auto set = [&](kiln::TexturedMaterial::Slot slot,
                                 const std::vector<uint8_t>& pixels, Use use) {
                const auto image = kiln::make_texture(kWidth, kWidth, pixels, use);
                material.textures[slot] =
                    compressed ? std::make_shared<const kiln::Texture>(kiln::compress(*image))
                               : image;
            };
            set(Slot::kBaseColor, gradient, Use::kColor);
            set(Slot::kMetallicRoughness, gradient, Use::kSurface);
            set(Slot::kNormal, bumps, Use::kNormal);
            return draw(target);
        };
        const kiln::FloatImage original = picture(false);
        const kiln::FloatImage compressed = picture(true);
        float largest = 0.0f;
        for (size_t i = 0; i < original.values.size(); ++i) {
            largest = std::max(largest, std::abs(original.values[i] - compressed.values[i]));
        }
        return largest;
    };
    for (const float distance : {0.0f, 6.0f}) {
        CAPTURE(distance);
        // Color and metallic, and then directions and roughness.
        CHECK(largest_difference("albedo", distance) < 0.012f);
        CHECK(largest_difference("normal", distance) < 0.05f);
    }
}

TEST_CASE_FIXTURE(Fixture, "thousands of materials can have their own image") {
    constexpr uint32_t kMaterials = 5000;
    scene.materials.resize(kMaterials);
    for (uint32_t i = 0; i < kMaterials; ++i) {
        scene.materials[i].base_color = glm::vec3(1.0f);
        scene.materials[i].textures[kiln::TexturedMaterial::kBaseColor] =
            one_color({static_cast<uint8_t>(i % 256), static_cast<uint8_t>(i / 256), 0, 255},
                      kiln::TextureUse::kColor);
    }
    for (const uint32_t shown : {0u, 2500u, kMaterials - 1}) {
        CAPTURE(shown);
        scene.instances = {{glm::mat4(1.0f), kCube, shown}};
        const kiln::FloatImage albedo = draw("albedo");
        CHECK(albedo.at(kCenter, kCenter, 0) ==
              doctest::Approx(static_cast<float>(shown % 256) / 255.0f).epsilon(0.02));
        CHECK(albedo.at(kCenter, kCenter, 1) ==
              doctest::Approx(static_cast<float>(shown / 256) / 255.0f).epsilon(0.05));
    }
}

TEST_CASE_FIXTURE(Fixture, "images can be swapped every frame") {
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.instances = {{glm::mat4(1.0f), kCube, 0}};
    for (int i = 0; i < 700; ++i) {
        const uint8_t value = static_cast<uint8_t>(i % 256);
        scene.materials[0].textures[kiln::TexturedMaterial::kBaseColor] =
            one_color({value, 0, 0, 255}, kiln::TextureUse::kColor);
        if (i % 100 != 99) {
            renderer->render(scene);
        } else {
            CHECK(draw("albedo").at(kCenter, kCenter, 0) ==
                  doctest::Approx(value / 255.0).epsilon(0.01));
        }
    }
}

namespace {

std::shared_ptr<kiln::Sky> make_sky(uint32_t width, glm::vec3 (*color)(glm::vec3 direction)) {
    auto sky = std::make_shared<kiln::Sky>();
    sky->width = width;
    sky->height = width / 2;
    for (uint32_t y = 0; y < sky->height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(sky->height);
            sky->pixels.push_back(color(kiln::sky_direction(u, v)));
        }
    }
    return sky;
}

}  // namespace

// Each channel grows along one axis, which has known answers for backgrounds and surfaces.
TEST_CASE_FIXTURE(Fixture, "a sky lights surfaces from the right directions") {
    scene.environment = glm::vec3(1.0f);
    scene.sky = make_sky(256, [](glm::vec3 direction) { return 1.0f + direction; });
    const auto pixel = [](const kiln::FloatImage& image, uint32_t x, uint32_t y) {
        return glm::vec3(image.at(x, y, 0), image.at(x, y, 1), image.at(x, y, 2));
    };
    const auto check = [](glm::vec3 value, glm::vec3 expected) {
        for (int c = 0; c < 3; ++c)
            CHECK(value[c] == doctest::Approx(expected[c]).epsilon(0.02).scale(1.0));
    };
    const kiln::FloatImage background = draw("hdr");
    check(pixel(background, kCenter, kCenter), {1.0f, 1.0f, 0.0f});
    const glm::vec3 corner = glm::normalize(glm::vec3(0.577f, 0.577f, -1.0f)) * 0.984f;
    check(pixel(background, kSize - 1, 0), 1.0f + corner);

    // A white cube turned to face the camera with its side toward +X and +Z.
    scene.instances.push_back(
        {glm::rotate(glm::mat4(2.0f), glm::radians(45.0f), glm::vec3(0, 1, 0)), kCube, 0});
    scene.instances[0].world[3] = glm::vec4(-0.7f, 0, 0, 1);
    kiln::TexturedMaterial& material = scene.materials[0];
    material.base_color = glm::vec3(1.0f);
    material.metallic = 0.0f;
    material.roughness = 1.0f;
    const float side = std::sqrt(0.5f);
    // Light that arrives over a half-sphere follows the direction by two thirds.
    const glm::vec3 diffuse = 1.0f + glm::vec3(side, 0, side) * 2.0f / 3.0f;
    const glm::vec3 seen = pixel(draw("hdr"), kCenter, kCenter);
    CHECK(seen.x == doctest::Approx(diffuse.x).epsilon(0.05));
    CHECK(seen.y == doctest::Approx(1.0f).epsilon(0.05));

    // A mirror at 45 degrees shows what is to the right.
    material.metallic = 1.0f;
    material.roughness = 0.0f;
    scene.instances[0].world =
        glm::rotate(glm::mat4(1.0f), glm::radians(45.0f), glm::vec3(0, 1, 0));
    scene.instances[0].world[3] = glm::vec4(-0.3f, 0, 0, 1);
    check(pixel(draw("hdr"), kCenter, kCenter), {2.0f, 1.0f, 1.0f});

    // Turning the sky a quarter to the left moves +X to -Z.
    scene.instances.clear();
    scene.sky_rotation = 90.0f;
    check(pixel(draw("hdr"), kCenter, kCenter), {2.0f, 1.0f, 1.0f});
}

TEST_CASE_FIXTURE(Fixture, "an even sky image is the same as a plain color") {
    scene.environment = glm::vec3(0.5f);
    scene.sky = make_sky(64, [](glm::vec3) { return glm::vec3(1.0f); });
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.materials[0].base_color = glm::vec3(1.0f);
    for (const float roughness : {0.0f, 0.5f, 1.0f}) {
        scene.materials[0].roughness = roughness;
        const kiln::FloatImage hdr = draw("hdr");
        for (uint32_t x = 0; x < kSize; ++x) {
            REQUIRE(hdr.at(x, kCenter, 0) == doctest::Approx(0.5).epsilon(0.01));
        }
    }
}

namespace {

// A thin wall that faces the camera and only gives off light, so that its color is known.
void add_wall(kiln::RenderScene& scene, float z, glm::vec3 color, float opacity,
              float turn = 0.0f) {
    kiln::TexturedMaterial material;
    material.base_color = glm::vec3(0.0f);
    material.emissive = color;
    material.opacity = opacity;
    if (opacity < 1.0f) material.transparency = kiln::Transparency::kFade;
    scene.materials.push_back(material);
    glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, z));
    world = glm::rotate(world, glm::radians(turn), glm::vec3(0, 1, 0));
    scene.instances.push_back({glm::scale(world, glm::vec3(8.0f, 8.0f, 0.001f)), kCube,
                               static_cast<uint32_t>(scene.materials.size() - 1)});
}

glm::vec3 color_at(const kiln::FloatImage& image, uint32_t x, uint32_t y) {
    return {image.at(x, y, 0), image.at(x, y, 1), image.at(x, y, 2)};
}

void check_color(glm::vec3 value, glm::vec3 expected) {
    for (int i = 0; i < 3; ++i) CHECK(value[i] == doctest::Approx(expected[i]).epsilon(0.005));
}

const glm::vec3 kRed(1, 0, 0);
const glm::vec3 kGreen(0, 1, 0);
const glm::vec3 kBlue(0, 0, 1);

}  // namespace

TEST_CASE_FIXTURE(Fixture, "see-through surfaces blend by distance, whatever order they come in") {
    const glm::vec3 expected = kRed * 0.5f + kGreen * 0.5f * 0.25f + kBlue * 0.5f * 0.75f;
    add_wall(scene, 1.0f, kRed, 0.5f);
    add_wall(scene, 0.0f, kGreen, 0.25f);
    add_wall(scene, -1.0f, kBlue, 1.0f);
    add_wall(scene, -2.0f, glm::vec3(1.0f), 0.5f);  // hidden by the solid wall
    check_color(color_at(draw("hdr"), kCenter, kCenter), expected);
    std::reverse(scene.instances.begin(), scene.instances.end());
    check_color(color_at(draw("hdr"), kCenter, kCenter), expected);
}

TEST_CASE_FIXTURE(Fixture, "see-through surfaces can cut through each other") {
    add_wall(scene, 0.0f, kRed, 0.5f, 20.0f);
    add_wall(scene, 0.0f, kGreen, 0.5f, -20.0f);
    const kiln::FloatImage hdr = draw("hdr");
    // Turning to the left brings the right side of a wall away from the camera.
    check_color(color_at(hdr, kSize / 4, kCenter), kRed * 0.5f + kGreen * 0.25f);
    check_color(color_at(hdr, kSize * 3 / 4, kCenter), kRed * 0.25f + kGreen * 0.5f);
}

TEST_CASE_FIXTURE(Fixture, "room for see-through surfaces grows when a scene needs more") {
    for (int i = 0; i < 20; ++i) {
        add_wall(scene, -0.1f * static_cast<float>(i), i % 2 == 0 ? kRed : kGreen, 0.2f);
    }
    glm::vec3 expected(0.0f);
    float visible = 0.2f;
    for (int i = 0; i < 20; ++i, visible *= 0.8f)
        expected += (i % 2 == 0 ? kRed : kGreen) * visible;
    for (int frame = 0; frame < 5; ++frame) renderer->render(scene);
    const kiln::FloatImage hdr = draw("hdr");
    for (const uint32_t x : {4u, kCenter, kSize - 4}) check_color(color_at(hdr, x, x), expected);
}

TEST_CASE_FIXTURE(Fixture, "glass keeps its reflections, and faded surfaces do not") {
    scene.environment = glm::vec3(1.0f);
    add_wall(scene, 0.0f, glm::vec3(0.0f), 0.5f);
    kiln::TexturedMaterial& material = scene.materials.back();
    material.opacity = 0.0f;
    material.roughness = 0.0f;
    // Seen against an even background, a clear pane is invisible either way.
    check_color(color_at(draw("hdr"), kCenter, kCenter), glm::vec3(1.0f));
    material.transparency = kiln::Transparency::kGlass;
    check_color(color_at(draw("hdr"), kCenter, kCenter), glm::vec3(1.0f));
    // In front of something black, only the reflection is left.
    add_wall(scene, -1.0f, glm::vec3(0.0f), 1.0f);
    scene.materials.back().roughness = 1.0f;
    const float behind_glass = draw("hdr").at(kCenter, kCenter, 0);
    scene.instances.erase(scene.instances.begin());
    const float bare = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(behind_glass > bare + 0.03f);
}

TEST_CASE_FIXTURE(Fixture, "cutouts have holes, and so do their shadows") {
    // The left half of the image is invisible.
    std::vector<uint8_t> pixels(size_t{16} * 16 * 4, 255);
    for (size_t i = 0; i < pixels.size(); i += 4) pixels[i + 3] = i / 4 % 16 < 8 ? 0 : 255;
    add_wall(scene, 0.0f, kRed, 1.0f);
    scene.instances[0].mesh = kPlane;
    scene.instances[0].world =
        glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1, 0, 0)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));
    kiln::TexturedMaterial& cutout = scene.materials.back();
    cutout.transparency = kiln::Transparency::kCutout;
    cutout.textures[kiln::TexturedMaterial::kBaseColor] =
        kiln::make_texture(16, 16, pixels, kiln::TextureUse::kCutout);
    add_wall(scene, -1.0f, glm::vec3(0.0f), 1.0f);
    scene.materials.back().base_color = glm::vec3(1.0f);
    const kiln::FloatImage depth = draw("depth");
    CHECK(depth.at(kCenter - 5, kCenter, 0) == doctest::Approx(4.0).epsilon(0.001));
    CHECK(depth.at(kCenter + 5, kCenter, 0) == doctest::Approx(3.0).epsilon(0.001));

    // Light from the front right moves the shadow of the solid half 2 meters to the left.
    kiln::Light light;
    light.angle = 0.0f;
    scene.lights.push_back({light, {}, glm::normalize(glm::vec3(-2.0f, 0.0f, -1.0f))});
    const kiln::FloatImage hdr = draw("hdr");
    CHECK(hdr.at(kCenter - 21, kCenter, 1) == doctest::Approx(0.0f));
    CHECK(hdr.at(1, kCenter, 1) > 0.05f);
    CHECK(hdr.at(kCenter - 8, kCenter, 1) > 0.05f);
}

TEST_CASE_FIXTURE(Fixture, "the shadow of a see-through surface is as dark as it is solid") {
    const auto floor_light = [&](float opacity) {
        scene.instances.clear();
        scene.materials.resize(1);
        add_wall(scene, -1.0f, glm::vec3(0.0f), 1.0f);
        scene.materials.back().base_color = glm::vec3(1.0f);
        if (opacity > 0.0f) {
            add_wall(scene, 4.0f, glm::vec3(0.0f), 0.5f);  // behind the camera
            scene.materials.back().opacity = opacity;
        }
        const kiln::FloatImage hdr = draw("hdr");
        float sum = 0.0f;
        for (uint32_t y = 24; y < 40; ++y) {
            for (uint32_t x = 24; x < 40; ++x) sum += hdr.at(x, y, 1);
        }
        return sum;
    };
    kiln::Light light;
    light.angle = 2.0f;
    scene.lights.push_back({light, {}, glm::vec3(0, 0, -1)});
    const float open = floor_light(0.0f);
    CHECK(floor_light(0.5f) / open == doctest::Approx(0.5).epsilon(0.1));
    CHECK(floor_light(0.2f) / open == doctest::Approx(0.8).epsilon(0.1));
}

TEST_CASE_FIXTURE(Fixture, "double-sided surfaces are visible and lit from behind") {
    // A plane whose top faces away from the camera.
    scene.instances.push_back(
        {glm::rotate(glm::mat4(4.0f), glm::radians(-90.0f), glm::vec3(1, 0, 0)), kPlane, 0});
    scene.instances[0].world[3] = glm::vec4(0, 0, 0, 1);
    CHECK(draw("depth").at(kCenter, kCenter, 0) == 0.0f);
    scene.materials[0].double_sided = true;
    for (const float mirror : {1.0f, -1.0f}) {
        scene.instances[0].world[0] = glm::vec4(4.0f * mirror, 0, 0, 0);
        CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(3.0).epsilon(0.001));
        CHECK(draw("normal").at(kCenter, kCenter, 2) == doctest::Approx(1.0));
    }
}

TEST_CASE("a box is on every side of a cube where some of it can be seen") {
    std::mt19937 random(7);
    std::uniform_real_distribution<float> place(-3.0f, 3.0f);
    std::uniform_real_distribution<float> size(0.0f, 2.0f);
    for (int i = 0; i < 200; ++i) {
        const glm::vec3 low(place(random), place(random), place(random));
        const glm::vec3 high = low + glm::vec3(size(random), size(random), size(random));
        uint32_t seen = 0;
        constexpr int kSteps = 12;
        for (int k = 0; k < (kSteps + 1) * (kSteps + 1) * (kSteps + 1); ++k) {
            const glm::vec3 share = glm::vec3(k % (kSteps + 1), k / (kSteps + 1) % (kSteps + 1),
                                              k / (kSteps + 1) / (kSteps + 1)) /
                                    static_cast<float>(kSteps);
            const glm::vec3 point = glm::mix(low, high, share);
            const glm::vec3 far = glm::abs(point);
            for (int axis = 0; axis < 3; ++axis) {
                if (far[axis] < std::max({far.x, far.y, far.z})) continue;
                seen |= (point[axis] > 0.0f ? 1u : 2u) << (axis * 2);
            }
        }
        // It may be a little more, because these points are not all of the box.
        CHECK((seen & ~kiln::faces_that_see({low, high})) == 0);
    }
    CHECK(kiln::faces_that_see({glm::vec3(2, -1, -1), glm::vec3(3, 1, 1)}) == 1u);
    CHECK(kiln::faces_that_see({glm::vec3(-9, -3, -9), glm::vec3(-1, -2, 9)}) == 0b111010u);
    CHECK(kiln::faces_that_see({glm::vec3(-1), glm::vec3(1)}) == 0b111111u);
}

TEST_CASE("the grid of light probes covers its box, and never has too many") {
    const auto small = kiln::ProbeField::make_grid({glm::vec3(1, 2, 3), glm::vec3(4, 2, 0), 1.0f});
    CHECK(small.counts == glm::uvec3(5, 3, 2));
    CHECK(small.origin == glm::vec3(-1, 1, 2.5f));
    CHECK(small.spacing == 1.0f);
    const auto large = kiln::ProbeField::make_grid({glm::vec3(0), glm::vec3(1000, 10, 1000), 1.0f});
    CHECK(large.total() <= kiln::ProbeField::kMaxProbes);
    CHECK(large.total() > kiln::ProbeField::kMaxProbes / 3);
    CHECK(static_cast<float>(large.counts.x - 1) * large.spacing >= 1000.0f);
}

TEST_CASE("the boxes of light probes that the camera is in or closest to are used") {
    using Volume = kiln::RenderScene::ProbeVolume;
    std::vector<Volume> volumes;
    for (int i = 0; i < 6; ++i) {
        volumes.push_back({glm::vec3(10.0f * static_cast<float>(i), 0, 0), glm::vec3(4), 1.0f,
                           static_cast<uint64_t>(i + 1)});
    }
    const auto chosen = [&](glm::vec3 eye, const std::vector<Volume>& used) {
        std::vector<uint64_t> ids;
        const auto choice = kiln::ProbeField::choose(volumes, eye, 1.0f, used);
        for (const Volume& volume : choice.volumes) ids.push_back(volume.id);
        CHECK(choice.left_out == volumes.size() - ids.size());
        return ids;
    };
    using Ids = std::vector<uint64_t>;
    CHECK(chosen({50, 0, 0}, {}) == Ids{3, 4, 5, 6});
    CHECK(chosen({0, 0, 0}, {}) == Ids{1, 2, 3, 4});

    // Halfway between two sets, the one in use stays.
    const std::vector<Volume> first(volumes.begin(), volumes.begin() + 4);
    const std::vector<Volume> second(volumes.begin() + 1, volumes.begin() + 5);
    for (const float x : {19.5f, 20.5f}) {
        CHECK(chosen({x, 0, 0}, first) == Ids{1, 2, 3, 4});
        CHECK(chosen({x, 0, 0}, second) == Ids{2, 3, 4, 5});
    }
    // But never in place of the one that the camera is in.
    CHECK(chosen({48.1f, 0, 0}, first).back() == 6);

    // A building around all of them keeps the sky out of what is between them.
    volumes.push_back({glm::vec3(25, 0, 0), glm::vec3(60, 10, 10), 4.0f, 7});
    CHECK(chosen({50, 0, 0}, {}).back() == 7);

    // On another planet, nobody sees what they do.
    const glm::vec3 moon(3.8e8f, 0, 0);
    const auto far_away = kiln::ProbeField::choose(volumes, moon, 1.0f, {});
    CHECK(far_away.volumes.empty());
    CHECK(far_away.left_out == 0);
    // Unless they look through a telescope.
    CHECK(kiln::ProbeField::choose(volumes, moon, 1e-3f, {}).volumes.size() == 4);
}

// Five closed rooms in a row, with a lamp in each of them, below a bright sky.
struct Rooms : Fixture {
    Rooms() {
        scene.environment = glm::vec3(1.0f);
        scene.materials[0].base_color = glm::vec3(0.8f);
        kiln::Light light;
        light.type = kiln::LightType::kSpot;
        light.intensity = 20.0f;
        for (int room = 0; room < 5; ++room) {
            const glm::vec3 center(kApart * static_cast<float>(room), 0, 0);
            for (int axis = 0; axis < 3; ++axis) {
                for (const float side : {-1.0f, 1.0f}) {
                    glm::vec3 position = center;
                    glm::vec3 size(4.4f);
                    position[axis] += 2.1f * side;
                    size[axis] = 0.2f;
                    scene.instances.push_back(
                        {glm::scale(glm::translate(glm::mat4(1.0f), position), size), kCube, 0});
                }
            }
            scene.lights.push_back({light, center + glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0)});
            scene.probes.push_back(
                {center, glm::vec3(4), kSpacing, static_cast<uint64_t>(room + 1)});
        }
    }
    void go_to(int room) {
        const glm::vec3 place(kApart * static_cast<float>(room), 0, 1.5f);
        scene.camera_world = glm::translate(glm::mat4(1.0f), place);
    }
    // The wall ahead, which the lamp does not reach.
    float wall() {
        return kiln::to_float(renderer->capture("hdr").value()).value().at(kCenter, kCenter, 0);
    }
    void settle() {
        do {
            renderer->render(scene);
        } while (!renderer->settled());
    }
    static constexpr float kApart = 20.0f;
    static constexpr float kSpacing = 1.34f;  // few probes, for slow software drivers
};

TEST_CASE_FIXTURE(Rooms, "the last of five boxes of light probes works like the first one") {
    go_to(0);
    still("hdr");
    const float first = wall();
    CHECK(first > 0.01f);
    CHECK(first < 0.5f);
    go_to(4);
    still("hdr");
    CHECK(wall() == doctest::Approx(first).epsilon(0.02));
    // Without its box, the sky shines through the walls.
    scene.probes.pop_back();
    still("hdr");
    CHECK(wall() > 2.0f * first);

    // Also for a camera that comes from the other end, while the game runs.
    scene.probes.push_back({glm::vec3(4 * kApart, 0, 0), glm::vec3(4), kSpacing, uint64_t{5}});
    go_to(0);
    still("hdr");
    go_to(4);
    settle();
    CHECK(wall() == doctest::Approx(first).epsilon(0.02));
}

// Places without light yet borrow some from others, but not from a room that is brighter.
TEST_CASE_FIXTURE(Rooms, "a dark room stays dark when its box of light probes comes into use") {
    scene.lights.pop_back();
    // So much to draw that not all probes get their pictures in the first frame.
    for (int i = 0; i < 3000; ++i) {
        const glm::vec3 place(4 * kApart - 1.5f + 0.05f * static_cast<float>(i % 60), -1.9f,
                              -1.5f + 0.06f * static_cast<float>(i / 60));
        scene.instances.push_back(
            {glm::scale(glm::translate(glm::mat4(1.0f), place), glm::vec3(0.3f)), kSphere, 0});
    }
    go_to(0);
    still("hdr");
    const float lit = wall();
    CHECK(lit > 0.01f);
    go_to(4);
    for (int frame = 0; frame < 6; ++frame) {
        CAPTURE(frame);
        renderer->render(scene);
        CHECK(wall() < 0.05f * lit);
    }
}

TEST_CASE_FIXTURE(Rooms, "light probes keep their light when other boxes come and go") {
    go_to(2);
    const auto all = scene.probes;
    scene.probes = {all[0], all[1], all[2], all[3]};
    still("hdr");
    const float before = wall();
    CHECK(before > 0.01f);
    const auto keeps_light = [&] {
        for (int frame = 0; frame < 5; ++frame) {
            renderer->render(scene);
            CHECK(wall() == doctest::Approx(before).epsilon(0.02));
        }
    };
    SUBCASE("one of the same size takes the place of the first") {
        scene.probes = {all[1], all[2], all[3], all[4]};
        keeps_light();
    }
    SUBCASE("a finer one, which has its probes before all others") {
        scene.probes = {all[1], all[2], all[4]};
        scene.probes.back().spacing = 0.8f;
        keeps_light();
    }
    SUBCASE("only one is left") {
        scene.probes = {all[2]};
        keeps_light();
    }
    SUBCASE("before all pictures are taken") {
        recreate({});
        for (int frame = 0; frame < 4; ++frame) renderer->render(scene);
        scene.probes = {all[2], all[3], all[4]};
    }
    settle();
    CHECK(wall() == doctest::Approx(before).epsilon(0.02));
}

// A white room of 4 meters around the camera, with a red wall to the left, and light probes.
TEST_CASE_FIXTURE(Fixture, "light bounces in a room, and the sky does not leak in") {
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f));
    scene.environment = glm::vec3(1.0f);
    scene.probes = {{glm::vec3(0.0f), glm::vec3(4.0f), 1.0f}};
    scene.materials.resize(2);
    scene.materials[0].base_color = glm::vec3(0.8f);
    scene.materials[1].base_color = glm::vec3(0.8f, 0.0f, 0.0f);
    for (int axis = 0; axis < 3; ++axis) {
        for (const float side : {-1.0f, 1.0f}) {
            glm::vec3 position(0.0f);
            glm::vec3 size(4.4f);
            position[axis] = 2.1f * side;
            size[axis] = 0.2f;
            const glm::mat4 world = glm::scale(glm::translate(glm::mat4(1.0f), position), size);
            scene.instances.push_back({world, kCube, axis == 0 && side < 0.0f ? 1u : 0u});
        }
    }
    const auto brightest = [](const kiln::FloatImage& image) {
        float highest = 0.0f;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) highest = std::max(highest, image.at(x, y, 0));
        }
        return highest;
    };
    CHECK(brightest(draw("hdr")) < 0.002f);

    // A light points at the red wall, and the wall ahead of the camera only sees what bounces.
    kiln::Light light;
    light.type = kiln::LightType::kSpot;
    light.intensity = 20.0f;
    scene.lights.push_back({light, glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0)});
    const kiln::FloatImage lit = draw("hdr");
    const uint32_t left = 20;
    CHECK(lit.at(left, kCenter, 0) > 0.05f);
    CHECK(lit.at(left, kCenter, 0) > 5.0f * lit.at(left, kCenter, 1));
    CHECK(lit.at(left, kCenter, 0) > lit.at(kSize - left, kCenter, 0));

    // Far fewer frames with more work in each lead to the same light.
    recreate({});
    renderer->render_still(scene);
    const kiln::FloatImage still = kiln::to_float(renderer->capture("hdr").value()).value();
    CHECK(still.at(left, kCenter, 0) == doctest::Approx(lit.at(left, kCenter, 0)).epsilon(0.01));

    // Turned off, all of it goes away again.
    scene.lights.clear();
    CHECK(brightest(draw("hdr")) < 0.002f);

    // Without the ceiling, the sky reaches the walls.
    scene.instances.erase(scene.instances.begin() + 3);
    const kiln::FloatImage open = draw("hdr");
    CHECK(open.at(kCenter, kCenter, 2) > 0.2f);
    CHECK(open.at(kCenter, kCenter, 2) < 0.8f);
}

TEST_CASE_FIXTURE(Fixture, "light probes rest while lamps move far away from them") {
    scene.probes = {{glm::vec3(0.0f), glm::vec3(2.0f), 1.0f}};
    scene.materials.resize(1);
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    kiln::Light light;
    light.type = kiln::LightType::kPoint;
    light.range = 5.0f;
    scene.lights = {{light, glm::vec3(0, 0, 3)}, {light, glm::vec3(100, 0, 0)}};
    draw("hdr");
    REQUIRE(renderer->settled());
    scene.lights[1].position.x = 101.0f;
    renderer->render(scene);
    CHECK(renderer->settled());
    scene.lights[0].position.x = 1.0f;
    renderer->render(scene);
    CHECK_FALSE(renderer->settled());
}

// A screen in a parked ship kept all probes in a hall at work for as long as it changed.
TEST_CASE_FIXTURE(Fixture,
                  "light probes rest while something small and far away changes its look") {
    scene.probes = {{glm::vec3(0.0f), glm::vec3(2.0f), 1.0f}};
    scene.materials.resize(3);
    const glm::mat4 small = glm::scale(glm::mat4(1.0f), glm::vec3(0.1f));
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.instances.push_back(
        {glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 9)) * small, kCube, 1});
    scene.instances.push_back(
        {glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f)) * small, kCube, 2});
    draw("hdr");
    REQUIRE(renderer->settled());
    scene.materials[1].emissive = glm::vec3(5.0f);
    renderer->render(scene);
    CHECK(renderer->settled());
    scene.materials[2].emissive = glm::vec3(5.0f);
    renderer->render(scene);
    CHECK_FALSE(renderer->settled());
}

// Light that changes from one probe to the next must not show where cells or boxes end. The camera
// looks at a partition next to shelves, where many probes have no clear view.
TEST_CASE_FIXTURE(Fixture, "bounced light has no edges between probes, or where boxes meet") {
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(-0.8f, 0, -0.6f)),
                                     glm::radians(-80.0f), glm::vec3(0, 1, 0));
    scene.materials.resize(2);
    scene.materials[0].base_color = glm::vec3(0.5f);
    scene.materials[1].emissive = glm::vec3(2.0f);
    const auto box = [&](glm::vec3 center, glm::vec3 size, uint32_t material) {
        const glm::mat4 world = glm::scale(glm::translate(glm::mat4(1.0f), center), size);
        scene.instances.push_back({world, kCube, material});
    };
    box({0, 0, -2.1f}, {8, 8, 0.2f}, 0);
    for (const float height : {-0.9f, 0.0f, 0.9f}) {
        box({-0.4f, height, -1.6f}, {2.2f, 0.08f, 0.8f}, 0);
    }
    box({1.5f, 0, -1.0f}, {0.2f, 4, 2.0f}, 0);
    // A large lamp to the left.
    box({-3.5f, 0, 0}, {0.2f, 5, 4}, 1);
    // How suddenly light changes on the wall, as a share of the brightest.
    const auto steepest = [&] {
        const kiln::FloatImage hdr = still("hdr");
        float brightest = 0.0f;
        float step = 0.0f;
        for (uint32_t y = 8; y + 8 < kSize; ++y) {
            for (uint32_t x = 24; x < 48; ++x) {
                const auto slope = [&](uint32_t right, uint32_t down) {
                    return std::abs(hdr.at(x + right, y + down, 0) +
                                    hdr.at(x - right, y - down, 0) - 2.0f * hdr.at(x, y, 0));
                };
                brightest = std::max(brightest, hdr.at(x, y, 0));
                step = std::max({step, slope(1, 0), slope(0, 1)});
            }
        }
        CHECK(brightest > 0.02f);
        return step / brightest;
    };
    scene.probes = {{glm::vec3(0, 0, -0.5f), glm::vec3(8, 5, 4), 1.0f}};
    CHECK(steepest() < 0.025f);
    // A finer box that ends between the shelf and the partition.
    scene.probes.push_back({glm::vec3(-0.4f, 0, -1.4f), glm::vec3(2.4f, 1.6f, 1.2f), 0.4f});
    CHECK(steepest() < 0.025f);
}

// Something always moves in a game. It must not keep probes that do not notice it from their work.
TEST_CASE_FIXTURE(Fixture, "bounced light arrives soon while things move") {
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f));
    scene.probes = {{glm::vec3(0.0f), glm::vec3(10, 4, 10), 1.0f}};
    scene.materials[0].base_color = glm::vec3(0.8f);
    const auto box = [&](glm::vec3 center, glm::vec3 size) {
        const glm::mat4 world = glm::scale(glm::translate(glm::mat4(1.0f), center), size);
        scene.instances.push_back({world, kCube, 0});
    };
    box({0, 0, -2.1f}, {4, 4, 0.2f});
    box({0, -2.1f, 0}, {10, 0.2f, 10});
    box({5, -1.8f, 5}, {0.4f, 0.4f, 0.4f});
    kiln::Light light;
    light.type = kiln::LightType::kSpot;
    light.intensity = 40.0f;
    scene.lights.push_back({light, glm::vec3(0, 1, -0.5f), glm::vec3(0, -1, 0.3f)});
    for (int frame = 0; frame < 120; ++frame) {
        scene.instances.back().world[3].x = 5.0f - 0.02f * static_cast<float>(frame);
        renderer->render(scene);
    }
    const float now =
        kiln::to_float(renderer->capture("hdr").value()).value().at(kCenter, kCenter, 0);
    const float settled = still("hdr").at(kCenter, kCenter, 0);
    CHECK(settled > 0.01f);
    CHECK(now == doctest::Approx(settled).epsilon(0.1));
}

// A room in a ship, or a game that puts its origin somewhere else.
TEST_CASE_FIXTURE(Fixture,
                  "light probes keep their light when everything around them moves along") {
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f));
    scene.probes = {{glm::vec3(0.0f), glm::vec3(10, 4, 10), 1.0f}};
    scene.materials[0].base_color = glm::vec3(0.8f);
    const auto box = [&](glm::vec3 center, glm::vec3 size) {
        const glm::mat4 world = glm::scale(glm::translate(glm::mat4(1.0f), center), size);
        scene.instances.push_back({world, kCube, 0});
    };
    box({0, 0, -2.1f}, {4, 4, 0.2f});
    box({0, -2.1f, 0}, {10, 0.2f, 10});
    box({3, -1.0f, 0}, {0.4f, 2.0f, 0.4f});
    kiln::Light light;
    light.type = kiln::LightType::kSpot;
    light.intensity = 40.0f;
    scene.lights.push_back({light, glm::vec3(0, 1, -0.5f), glm::vec3(0, -1, 0.3f)});
    const auto now = [&] {
        return kiln::to_float(renderer->capture("hdr").value()).value().at(kCenter, kCenter, 0);
    };
    int frames = 0;
    for (; frames < 1000 && (frames < 10 || !renderer->settled()); ++frames) {
        renderer->render(scene);
    }
    const float before = now();
    CHECK(before > 0.01f);
    // Not all bounces are needed: 605 probes with 60 each would take more than 500 frames.
    CHECK(frames < 350);
    CHECK(before == doctest::Approx(still("hdr").at(kCenter, kCenter, 0)).epsilon(0.02));

    const auto move = [&](glm::vec3 by, bool with_probes) {
        for (auto& instance : scene.instances) instance.world[3] += glm::vec4(by, 0.0f);
        scene.camera_world[3] += glm::vec4(by, 0.0f);
        scene.lights[0].position += by;
        if (with_probes) scene.probes[0].center += by;
    };
    move({5000.0f, -300.0f, 70.3f}, true);
    renderer->render(scene);
    CHECK(now() == doctest::Approx(before).epsilon(0.03));

    // What does not come along is seen again.
    scene.instances.back().world[3].x -= 2.0f;
    renderer->render(scene);
    CHECK_FALSE(renderer->settled());
}

// Sunlight that enters a room through a gap must light it, even when nothing on screen shows the
// gap, and must not come through the walls.
// With many detailed things around, it takes seconds until all probes have taken their pictures.
TEST_CASE_FIXTURE(Fixture, "no place is black while light probes are not ready") {
    scene.environment = glm::vec3(1.0f);
    scene.probes = {{glm::vec3(0, 0, 0), glm::vec3(40, 6, 40), 2.0f}};
    const glm::mat4 one(1.0f);
    scene.instances = {
        {glm::scale(glm::translate(one, glm::vec3(0, -1, 0)), glm::vec3(60, 0.1f, 60)), kCube, 0}};
    for (int i = 0; i < 3000; ++i) {
        const glm::vec3 place(static_cast<float>(i % 60) * 0.6f - 18.0f, 1.0f,
                              8.0f + static_cast<float>(i / 60) * 0.2f);
        scene.instances.push_back(
            {glm::scale(glm::translate(one, place), glm::vec3(0.5f)), kSphere, 0});
    }
    // After a few frames, it is known which probes are in the floor.
    for (int i = 0; i < 6; ++i) renderer->render(scene);
    REQUIRE_FALSE(renderer->settled());
    // The floor about 12 meters away. In the end, it is about as bright as the one in front.
    const kiln::FloatImage image = kiln::to_float(renderer->capture("hdr").value()).value();
    CHECK(image.at(kCenter, 36, 0) > 0.5f);
    CHECK(image.at(kCenter, 60, 0) > 0.7f);
}

TEST_CASE_FIXTURE(Fixture, "walls keep sunlight away from light probes") {
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f));
    scene.probes = {{glm::vec3(0.0f), glm::vec3(4.0f), 1.0f}};
    scene.materials[0].base_color = glm::vec3(0.8f);
    kiln::Light sun;
    sun.intensity = 3.0f;
    // Cascades end long before the walls, so only the shadow map of the probes covers them. The
    // wall ahead faces away from the sun, so all of its light has bounced.
    sun.shadow_distance = 1.0f;
    scene.lights.push_back({sun, {}, glm::normalize(glm::vec3(0.1f, -1.0f, 0.2f))});
    glm::mat4 walls = glm::scale(glm::mat4(1.0f), glm::vec3(4.0f));
    scene.instances.push_back({walls, kCube, 0});
    scene.materials[0].double_sided = true;
    const auto ahead = [&] { return draw("hdr").at(kCenter, kCenter, 0); };
    const float closed = ahead();
    // Take away the cube and leave its floor and the wall ahead.
    scene.instances.clear();
    glm::mat4 floor =
        glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -2, 0)), glm::vec3(4, 0.1f, 4));
    scene.instances.push_back({floor, kCube, 0});
    glm::mat4 wall =
        glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -2)), glm::vec3(4, 4, 0.1f));
    scene.instances.push_back({wall, kCube, 0});
    const float open = ahead();
    CAPTURE(closed);
    CHECK(open > 0.05f);
    CHECK(closed < open * 0.2f);
}

TEST_CASE_FIXTURE(Fixture, "antialiasing smooths edges, also when the scene is drawn smaller") {
    scene.materials[0].emissive = glm::vec3(1.0f);
    scene.instances.push_back({glm::rotate(glm::mat4(1.0f), 0.3f, glm::vec3(0, 0, 1)), kCube, 0});
    const auto light = [&](const kiln::FloatImage& image, int& in_between) {
        float sum = 0.0f;
        in_between = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                const float value = image.at(x, y, 0);
                sum += value;
                if (value > 0.1f && value < 0.9f) ++in_between;
            }
        }
        return sum;
    };
    int hard = 0;
    const float expected = light(draw("hdr"), hard);
    CHECK(hard == 0);
    for (const float scale : {1.0f, 0.5f}) {
        CAPTURE(scale);
        recreate({.antialiasing = true, .reflections = false, .render_scale = scale});
        const kiln::FloatImage image = draw("hdr");
        REQUIRE(image.width == kSize);
        int smooth = 0;
        // Slightly darker, because edges are averaged as they are shown, not as light.
        CHECK(light(image, smooth) == doctest::Approx(expected * 0.96f).epsilon(0.05));
        CHECK(smooth > 30);
        CHECK(image.at(kCenter, kCenter, 0) == doctest::Approx(1.0).epsilon(0.02));
        CHECK(draw("final").width == kSize);
    }
}

TEST_CASE_FIXTURE(Fixture, "antialiasing keeps slow movement even") {
    // Soft hills with little contrast, as in sand and water.
    scene.materials[0].custom = shader_from(R"(
void surface(inout Surface surface, Place at) {
    const vec2 place = at.position.xy * 16.0;
    surface.emissive = vec3(0.3 + 0.02 * noise(place / 12.0));
})");
    scene.instances.push_back(
        {glm::scale(glm::mat4(1.0f), glm::vec3(40.0f, 40.0f, 1.0f)), kCube, 0});
    scene.camera.fov = glm::degrees(2.0f * std::atan(2.0f / 2.5f));  // 16 pixels per meter
    recreate({.antialiasing = true, .reflections = false, .render_scale = 1.0f});
    // In pixels per picture. Whole ones to the side, so that two pictures are easy to compare.
    constexpr uint32_t kAcross = 4;
    constexpr float kDown = 0.3f;
    std::vector<float> soft;
    std::vector<float> steps;
    for (int frame = 0; frame < 46; ++frame) {
        const float moved = static_cast<float>(frame) / 16.0f;
        scene.camera_world[3] = glm::vec4(kAcross * moved, kDown * moved, 3.0f, 1.0f);
        renderer->render(scene);
        if (frame < 15) continue;
        const kiln::FloatImage image = kiln::to_float(renderer->capture("hdr").value()).value();
        std::vector<float> now(kSize * kSize);
        for (uint32_t y = 2; y < kSize - 2; ++y) {
            for (uint32_t x = 2; x < kSize - 2; ++x) {
                for (uint32_t i = 0; i < 25; ++i) {
                    now[y * kSize + x] += image.at(x + i % 5 - 2, y + i / 5 - 2, 0) / 25.0f;
                }
            }
        }
        // The movement that explains the difference best (Lucas and Kanade 1981).
        float along = 0.0f;
        float slopes = 0.0f;
        for (uint32_t y = 4; y < kSize - 4 && !soft.empty(); ++y) {
            for (uint32_t x = 4; x < kSize - 4 - kAcross; ++x) {
                const uint32_t a = y * kSize + x + kAcross;
                const uint32_t b = y * kSize + x;
                const float slope =
                    (soft[a + kSize] - soft[a - kSize] + now[b + kSize] - now[b - kSize]) / 4.0f;
                along += slope * (soft[a] - now[b]);
                slopes += slope * slope;
            }
        }
        if (!soft.empty()) steps.push_back(along / slopes);
        soft = std::move(now);
    }
    float unevenness = 0.0f;
    for (const float step : steps) {
        unevenness += std::abs(step - kDown) / static_cast<float>(steps.size());
    }
    CHECK(unevenness < 0.035f);
}

TEST_CASE_FIXTURE(Fixture, "sharpness brings out detail without going too far") {
    // Bars that are about 3 pixels wide.
    scene.materials[0].emissive = glm::vec3(0.5f);
    scene.environment = glm::vec3(0.02f);
    for (int i = -8; i <= 8; ++i) {
        const glm::vec3 place(0.25f * static_cast<float>(i), 0.0f, 0.0f);
        scene.instances.push_back(
            {glm::scale(glm::translate(glm::mat4(1.0f), place), glm::vec3(0.125f, 4.0f, 0.125f)),
             kCube, 0});
    }
    const auto contrast = [](const kiln::FloatImage& image, float& low, float& high) {
        double sum = 0.0;
        low = 1.0f;
        high = 0.0f;
        for (uint32_t x = 12; x < kSize - 12; ++x) {
            const float value = image.at(x, kCenter, 0);
            sum += std::abs(static_cast<double>(value - image.at(x + 1, kCenter, 0)));
            low = std::min(low, value);
            high = std::max(high, value);
        }
        return sum;
    };
    float low = 0.0f;
    float high = 0.0f;
    // Nothing is soft without antialiasing.
    scene.camera.sharpness = 1.0f;
    const auto plain = still("final").values;
    scene.camera.sharpness = 0.0f;
    CHECK(still("final").values == plain);

    recreate({.antialiasing = true, .reflections = false, .render_scale = 0.5f});
    const double soft = contrast(still("final"), low, high);
    scene.camera.sharpness = kiln::Camera().sharpness;
    const double usual = contrast(still("final"), low, high);
    scene.camera.sharpness = 1.0f;
    const double sharp = contrast(still("final"), low, high);
    CHECK(usual > 1.02 * soft);
    CHECK(sharp > 1.05 * usual);
    // Never so much that a pixel ends up black or white.
    CHECK(low > 0.0f);
    CHECK(high < 0.99f);
}

TEST_CASE_FIXTURE(Fixture, "quality settings turn off occlusion and probes, and shrink shadows") {
    add_shadow_scene(scene);
    scene.lights.push_back(shadow_light(kiln::LightType::kDirectional));
    scene.environment = glm::vec3(0.5f);
    scene.occlusion_radius = 1.0f;
    const kiln::FloatImage best = draw("hdr");
    recreate({.shadow_resolution = 512});
    const kiln::FloatImage coarse = draw("hdr");
    float largest = 0.0f;
    float sum = 0.0f;
    for (size_t i = 0; i < best.values.size(); ++i) {
        const float difference = std::abs(best.values[i] - coarse.values[i]);
        largest = std::max(largest, difference);
        sum += difference;
    }
    // Only edges of shadows change.
    CHECK(largest > 0.0f);
    CHECK(sum / static_cast<float>(best.values.size()) < 0.02f);

    recreate({.occlusion = false});
    const kiln::FloatImage open = draw("occlusion");
    CHECK(*std::min_element(open.values.begin(), open.values.end()) == 1.0f);

    recreate({});
    const kiln::FloatImage sky_only = draw("hdr");
    scene.probes = {{glm::vec3(0.0f), glm::vec3(4.0f), 1.0f}};
    CHECK(draw("hdr").values != sky_only.values);
    recreate({.probes = false});
    CHECK(draw("hdr").values == sky_only.values);
}

TEST_CASE_FIXTURE(Fixture, "moving things stay sharp and leave no trail") {
    scene.materials[0].emissive = glm::vec3(1.0f);
    recreate({.antialiasing = true, .reflections = false, .render_scale = 1.0f});
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.instances[0].id = 1;
    for (int frame = 0; frame <= 40; ++frame) {
        const float x = -1.0f + 0.05f * static_cast<float>(frame);
        scene.instances[0].world[3] = glm::vec4(x, 0, 0, 1);
        renderer->render(scene);
    }
    const kiln::FloatImage image = kiln::to_float(renderer->capture("hdr").value()).value();
    // The cube covers 0.5 to 1.5 meters, and its left side is seen up to a distance of 3.5 meters.
    const float left = 0.5f * kSize + 0.5f * (0.5f * kSize / std::tan(glm::radians(30.0f)) / 3.5f);
    for (uint32_t x = 0; x < kSize; ++x) {
        CAPTURE(x);
        const float value = image.at(x, kCenter, 0);
        if (static_cast<float>(x) + 3.0f < left) CHECK(value < 0.03f);
        if (static_cast<float>(x) > left + 2.0f) CHECK(value > 0.95f);
    }
}

TEST_CASE_FIXTURE(Fixture, "smooth floors reflect what is on the screen") {
    // A glowing wall stands at the end of a floor that is a mirror.
    scene.materials.resize(2);
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].metallic = 1.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[1].emissive = glm::vec3(0.0f, 1.0f, 0.0f);
    glm::mat4 floor = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -0.5f, 0)),
                                 glm::vec3(10.0f, 1.0f, 10.0f));
    scene.instances.push_back({floor, kPlane, 0});
    glm::mat4 wall = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0.5f, -2)),
                                glm::vec3(4.0f, 2.0f, 0.1f));
    scene.instances.push_back({wall, kCube, 1});
    // Where the ray from the camera meets the floor between it and the wall.
    const uint32_t row = kSize * 3 / 4;
    recreate({.antialiasing = true, .reflections = false, .render_scale = 1.0f});
    CHECK(draw("hdr").at(kCenter, row, 1) < 0.01f);
    recreate({.antialiasing = true, .reflections = true, .render_scale = 1.0f});
    const kiln::FloatImage image = draw("hdr");
    CHECK(image.at(kCenter, row, 1) > 0.8f);
    CHECK(image.at(kCenter, row, 1) < 1.1f);
    CHECK(image.at(kCenter, row, 0) < 0.05f);
}

TEST_CASE_FIXTURE(Fixture,
                  "a slightly rough floor reflects as much as a mirror, also behind posts") {
    // Posts stand on a metal floor, in front of a glowing wall. Rays from the floor pass behind
    // them on their way to the wall. It is only on the right, so a look in a wrong place does not
    // find it.
    scene.materials.resize(3);
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].metallic = 1.0f;
    scene.materials[1].emissive = glm::vec3(0.0f, 1.0f, 0.0f);
    scene.materials[2].base_color = glm::vec3(0.0f);
    const auto box = [&](glm::vec3 middle, glm::vec3 size, uint32_t material) {
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), middle);
        scene.instances.push_back({glm::scale(place, size), kCube, material});
    };
    box({0, -1.0f, 0}, {10.0f, 1.0f, 10.0f}, 0);
    box({4.1f, 1.0f, -2}, {8.0f, 3.0f, 0.1f}, 1);
    for (int i = -4; i <= 4; ++i) {
        box({static_cast<float>(i) * 0.25f, 0.2f, -0.5f}, {0.03f, 0.8f, 0.03f}, 2);
    }
    // Neither side is a multiple of the tiles and groups of the shaders.
    constexpr uint32_t kWidth = 1533;
    constexpr uint32_t kHeight = 1021;
    const auto reflected = [&](float roughness) {
        scene.materials[0].roughness = roughness;
        renderer = std::move(kiln::Renderer::create(*device, kWidth, kHeight,
                                                    {.antialiasing = true, .reflections = true})
                                 .value());
        const kiln::FloatImage image = draw("hdr");
        float sum = 0.0f;
        uint32_t count = 0;
        for (uint32_t y = kHeight * 11 / 16; y < kHeight * 13 / 16; ++y) {
            for (uint32_t x = kWidth * 5 / 8; x < kWidth * 7 / 8; ++x, ++count)
                sum += image.at(x, y, 1);
        }
        return sum / static_cast<float>(count);
    };
    const float mirror = reflected(0.0f);
    CHECK(mirror > 0.5f);
    CHECK(reflected(0.15f) == doctest::Approx(mirror).epsilon(0.05));
    CHECK(reflected(0.3f) == doctest::Approx(mirror).epsilon(0.1));
}

TEST_CASE_FIXTURE(Fixture, "fog hides distant things and thins out with height") {
    scene.environment = glm::vec3(0.5f);
    scene.occlusion_radius = 0.0f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.materials[0].emissive = glm::vec3(2.0f, 0.0f, 0.0f);
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    const float clear = draw("hdr").at(kCenter, kCenter, 0);
    scene.fog.density = 0.4f;  // 2.5 meters leave exp(-1)
    const kiln::FloatImage foggy = draw("hdr");
    const float left = std::exp(-1.0f);
    CHECK(foggy.at(kCenter, kCenter, 0) ==
          doctest::Approx(clear * left + 0.5f * (1.0f - left)).epsilon(0.03));
    // The camera is one falloff length above where the density holds.
    scene.fog.falloff = 0.1f;
    scene.fog.height = -10.0f;
    const float thin = std::exp(-std::exp(-1.0f));
    CHECK(draw("hdr").at(kCenter, kCenter, 0) ==
          doctest::Approx(clear * thin + 0.5f * (1.0f - thin)).epsilon(0.03));
}

// The camera is more than 100 / falloff meters above the fog, where its density at the camera is
// too small for a float. All fog on the way down is density / falloff.
TEST_CASE_FIXTURE(Fixture, "fog is as thick from high above as from below") {
    constexpr float kHigh = 700.0f;
    constexpr float kFalloff = 0.16f;
    scene.environment = glm::vec3(0.5f);
    scene.occlusion_radius = 0.0f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.materials[0].emissive = glm::vec3(2.0f, 0.0f, 0.0f);
    scene.fog.falloff = kFalloff;
    const auto seen = [&](glm::vec3 eye, glm::vec3 thing, float fog) {
        const glm::vec3 up = eye.y == thing.y ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
        scene.camera_world = glm::inverse(glm::lookAt(eye, thing, up));
        scene.instances = {
            {glm::scale(glm::translate(glm::mat4(1.0f), thing), glm::vec3(100.0f)), kCube, 0}};
        scene.fog.density = fog * kFalloff;
        ++scene.cut;
        return draw("hdr").at(kCenter, kCenter, 0);
    };
    const glm::vec3 high(0, kHigh, 0);
    const glm::vec3 low(0, -50, 0);  // its top is where the density holds
    const float clear = seen(high, low, 0.0f);
    CHECK(clear == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(seen(high, low, 0.0006f) == doctest::Approx(clear).epsilon(0.005));
    const float left = std::exp(-1.0f);
    CHECK(seen(high, low, 1.0f) ==
          doctest::Approx(clear * left + 0.5f * (1.0f - left)).epsilon(0.03));
    // Up through all of it, and level above it.
    CHECK(seen(glm::vec3(0), high, 1.0f) ==
          doctest::Approx(clear * left + 0.5f * (1.0f - left)).epsilon(0.03));
    CHECK(seen(high, high + glm::vec3(0, 0, -500), 1.0f) == doctest::Approx(clear).epsilon(0.005));
}

TEST_CASE_FIXTURE(Fixture, "bright things glow without adding light") {
    scene.materials[0].emissive = glm::vec3(1.5f);
    scene.instances.push_back({glm::mat4(0.4f), kCube, 0});
    scene.instances[0].world[3] = glm::vec4(0, 0, 0, 1);
    const auto beside = [&] { return draw("final").at(kCenter + 9, kCenter, 0); };
    const float bright = draw("final").at(kCenter, kCenter, 0);
    CHECK(beside() == 0.0f);
    scene.camera.bloom = 0.3f;
    CHECK(beside() > 0.005f);
    CHECK(draw("final").at(kCenter, kCenter, 0) < bright);
}

TEST_CASE_FIXTURE(Fixture,
                  "animated meshes are drawn, lit, and followed where their bones put them") {
    // A cube whose upper half follows a second bone.
    auto mesh = std::make_shared<kiln::Geometry>(kiln::make_builtin_mesh("cube"));
    for (const kiln::Vertex& vertex : mesh->vertices) {
        mesh->skin.push_back({glm::uvec4(vertex.position.y > 0.0f ? 1 : 0, 0, 0, 0)});
    }
    scene.meshes.push_back(mesh);
    const auto cube = static_cast<uint32_t>(kiln::builtin_meshes().size());
    const auto pose = [](glm::vec3 low, glm::vec3 high) {
        return std::make_shared<const std::vector<glm::mat4>>(std::vector<glm::mat4>{
            glm::translate(glm::mat4(1.0f), low), glm::translate(glm::mat4(1.0f), high)});
    };
    // One moves toward the camera, and the other keeps its place at rest.
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {-0.8f, 0, 0}), cube, 0, true, 1,
                               pose({0, 0, 1}, {0, 0, 1})});
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {0.8f, 0, 0}), cube, 0, true, 2,
                               pose({0, 0, 0}, {0, 0, 0})});
    kiln::FloatImage depth = draw("depth");
    CHECK(depth.at(kCenter - 20, kCenter, 0) == doctest::Approx(1.5).epsilon(0.001));
    CHECK(depth.at(kCenter + 16, kCenter, 0) == doctest::Approx(2.5).epsilon(0.001));

    // Leaning back turns the normal of the front up.
    scene.instances.pop_back();
    scene.instances[0] = {glm::mat4(1.0f), cube, 0, true, 1, pose({0, 0, 0}, {0, 0, -1})};
    renderer->render(scene);
    depth = kiln::to_float(renderer->capture("depth").value()).value();
    CHECK(depth.at(kCenter, kCenter, 0) == doctest::Approx(3.0).epsilon(0.02));

    // Motion is only tracked for antialiasing. Standing still, nothing moves.
    kiln::RendererOptions options;
    options.antialiasing = true;
    recreate(options);
    renderer->render(scene);
    renderer->render(scene);
    CHECK(
        kiln::to_float(renderer->capture("velocity").value()).value().at(kCenter, kCenter + 8, 0) ==
        doctest::Approx(0.0).epsilon(0.0001));
    // Then the whole mesh goes right by a tenth of a meter.
    scene.instances[0].pose = pose({0.1f, 0, 0}, {0.1f, 0, -1});
    renderer->render(scene);
    const float moved =
        kiln::to_float(renderer->capture("velocity").value()).value().at(kCenter, kCenter + 8, 0);
    depth = kiln::to_float(renderer->capture("depth").value()).value();
    const float view_width =
        2.0f * std::tan(glm::radians(scene.camera.fov) * 0.5f) * depth.at(kCenter, kCenter + 8, 0);
    CHECK(moved == doctest::Approx(0.1f / view_width).epsilon(0.01));
}

TEST_CASE_FIXTURE(Fixture, "blend shapes move vertices before bones do") {
    // Two shapes move a cube toward the camera and to the right.
    auto mesh = std::make_shared<kiln::Geometry>(kiln::make_builtin_mesh("cube"));
    kiln::BlendShapes& shapes = mesh->shapes;
    shapes.names = {"unused", "near", "right"};
    shapes.rest = {0.0f, 0.0f, 0.0f};
    shapes.first = {0};
    for (size_t i = 0; i < mesh->vertices.size(); ++i) {
        shapes.moves.emplace_back(0, glm::vec3(100), glm::vec3(1));
        shapes.moves.emplace_back(1, glm::vec3(0, 0, 1), glm::vec3(0));
        shapes.moves.emplace_back(2, glm::vec3(1, 0, 0), glm::vec3(0));
        shapes.first.push_back(static_cast<uint32_t>(shapes.moves.size()));
    }
    scene.meshes.push_back(mesh);
    const auto cube = static_cast<uint32_t>(kiln::builtin_meshes().size());
    const auto weights = [](float near, float right) {
        return std::make_shared<const std::vector<float>>(std::vector<float>{0.0f, near, right});
    };
    // The same mesh in two forms, next to one at rest.
    const auto at = [](float x) { return glm::translate(glm::mat4(1.0f), {x, 0, 0}); };
    scene.instances.push_back({at(-0.8f), cube, 0, true, 1, nullptr, weights(1, 0)});
    scene.instances.push_back({at(0.8f), cube, 0, true, 2, nullptr, weights(0.5f, 0)});
    kiln::FloatImage depth = draw("depth");
    CHECK(depth.at(kCenter - 20, kCenter, 0) == doctest::Approx(1.5).epsilon(0.001));
    CHECK(depth.at(kCenter + 18, kCenter, 0) == doctest::Approx(2.0).epsilon(0.001));
    scene.instances[1].shapes = nullptr;
    CHECK(draw("depth").at(kCenter + 16, kCenter, 0) == doctest::Approx(2.5).epsilon(0.001));

    // Bones that turn the cube by 90 degrees around Y also turn where the shape moves it, so that
    // right becomes away from the camera.
    auto skinned = std::make_shared<kiln::Geometry>(*mesh);
    skinned->skin.resize(skinned->vertices.size());
    scene.meshes.push_back(skinned);
    const auto turned = std::make_shared<const std::vector<glm::mat4>>(std::vector<glm::mat4>{
        glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0, 1, 0))});
    scene.instances = {{glm::mat4(1.0f), cube + 1, 0, true, 3, turned, weights(0, 1)}};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(3.5).epsilon(0.001));

    // The motion that antialiasing needs, when a shape begins, and when it ends.
    kiln::RendererOptions options;
    options.antialiasing = true;
    recreate(options);
    scene.instances = {{glm::mat4(1.0f), cube, 0, true, 4}};
    const auto motion = [&] {
        renderer->render(scene);
        return kiln::to_float(renderer->capture("velocity").value())
            .value()
            .at(kCenter, kCenter, 0);
    };
    renderer->render(scene);
    CHECK(motion() == doctest::Approx(0.0).epsilon(0.0001));
    const float view_width = 2.0f * std::tan(glm::radians(scene.camera.fov) * 0.5f) * 2.5f;
    scene.instances[0].shapes = weights(0, 0.1f);
    CHECK(motion() == doctest::Approx(0.1f / view_width).epsilon(0.01));
    CHECK(motion() == doctest::Approx(0.0).epsilon(0.0001));
    scene.instances[0].shapes = nullptr;
    CHECK(motion() == doctest::Approx(-0.1f / view_width).epsilon(0.01));
    CHECK(motion() == doctest::Approx(0.0).epsilon(0.0001));
}

TEST_CASE_FIXTURE(Fixture, "bones can carry a mesh far away from its entity") {
    auto mesh = std::make_shared<kiln::Geometry>(kiln::make_builtin_mesh("cube"));
    mesh->skin.resize(mesh->vertices.size());
    for (kiln::VertexSkin& skin : mesh->skin) skin.binds.x = 1;
    scene.meshes.push_back(mesh);
    const auto cube = static_cast<uint32_t>(kiln::builtin_meshes().size());
    const auto at = [](float x) { return glm::translate(glm::mat4(1.0f), {x, 0, 0}); };
    // The entity is far to the left. Another bone, which moves nothing of it, is even farther away.
    const auto pose =
        std::make_shared<const std::vector<glm::mat4>>(std::vector<glm::mat4>{at(900), at(50)});
    scene.instances = {{at(-50), cube, 0, true, 1, pose}};
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.001));
}

TEST_CASE_FIXTURE(Fixture, "blend shapes turn normals") {
    auto mesh = std::make_shared<kiln::Geometry>(kiln::make_builtin_mesh("plane"));
    kiln::BlendShapes& shapes = mesh->shapes;
    shapes.names = {"tilt"};
    shapes.rest = {0.0f};
    shapes.first = {0};
    for (const kiln::Vertex& vertex : mesh->vertices) {
        // From up to toward -X, without moving anything.
        shapes.moves.emplace_back(0, glm::vec3(0), glm::vec3(-1, 0, 0) - vertex.normal);
        shapes.first.push_back(static_cast<uint32_t>(shapes.moves.size()));
    }
    scene.meshes.push_back(mesh);
    const auto plane = static_cast<uint32_t>(kiln::builtin_meshes().size());
    // It faces the camera, and a sun shines the way the camera looks.
    const glm::mat4 facing = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1, 0, 0));
    scene.instances.push_back({facing, plane, 0, true, 1});
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0), glm::vec3(0, 0, -1)});
    const float straight = draw("hdr").at(kCenter, kCenter, 0);
    REQUIRE(straight > 0.01f);
    scene.instances[0].shapes = std::make_shared<const std::vector<float>>(1, 0.5f);
    const float tilted = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(tilted < 0.85f * straight);
    CHECK(tilted > 0.5f * straight);
}

// Like those that bones move: the probes would never rest next to a face that talks.
TEST_CASE_FIXTURE(Fixture, "meshes that blend shapes move do not take light from probes") {
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1.5f));
    scene.probes = {{glm::vec3(0.0f), glm::vec3(4.0f), 1.0f}};
    scene.materials[0].base_color = glm::vec3(0.8f);
    scene.materials[0].double_sided = true;
    auto mesh = std::make_shared<kiln::Geometry>(kiln::make_builtin_mesh("cube"));
    mesh->shapes.names = {"still"};
    mesh->shapes.rest = {0.0f};
    mesh->shapes.first = {0};
    for (size_t i = 0; i < mesh->vertices.size(); ++i) {
        mesh->shapes.moves.emplace_back(0, glm::vec3(0), glm::vec3(0));
        mesh->shapes.first.push_back(static_cast<uint32_t>(i + 1));
    }
    scene.meshes.push_back(mesh);
    kiln::Light sun;
    sun.intensity = 3.0f;
    // Only the shadow map of the probes reaches the roof.
    sun.shadow_distance = 1.0f;
    scene.lights.push_back({sun, {}, glm::normalize(glm::vec3(0.1f, -1.0f, 0.2f))});
    const auto box = [](glm::vec3 center, glm::vec3 size) {
        return glm::scale(glm::translate(glm::mat4(1.0f), center), size);
    };
    scene.instances.push_back({box({0, -2, 0}, {4, 0.1f, 4}), kCube, 0});
    scene.instances.push_back({box({0, 0, -2}, {4, 4, 0.1f}), kCube, 0});
    const auto ahead = [&] { return draw("hdr").at(kCenter, kCenter, 0); };
    const float open = ahead();
    REQUIRE(open > 0.05f);
    const auto cube = static_cast<uint32_t>(kiln::builtin_meshes().size());
    scene.instances.push_back({box({0, 3, 0}, {12, 0.1f, 12}), cube, 0, true, 1});
    CHECK(ahead() < 0.5f * open);
    scene.instances.back().shapes = std::make_shared<const std::vector<float>>(1, 0.5f);
    CHECK(ahead() == doctest::Approx(open).epsilon(0.05));
}

TEST_CASE_FIXTURE(Fixture, "mirrors show large meshes where blend shapes move them") {
    scene.materials.resize(2);
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].metallic = 1.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[1].emissive = glm::vec3(0.0f, 1.0f, 0.0f);
    scene.materials[1].double_sided = true;
    scene.mirrors.push_back({glm::vec3(0.0f), 0.6f, 64});
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.instances[0].mirror = 0;
    // A wall with enough triangles to be culled in parts. At rest, it is far to the right of what
    // the ball reflects to the camera.
    auto wall = std::make_shared<kiln::Geometry>();
    constexpr uint32_t kCells = 64;
    static_assert(kCells * kCells * 6 > 2 * kiln::kMeshPart);
    wall->shapes.names = {"aside"};
    wall->shapes.rest = {0.0f};
    wall->shapes.first = {0};
    for (uint32_t y = 0; y <= kCells; ++y) {
        for (uint32_t x = 0; x <= kCells; ++x) {
            const glm::vec2 at = glm::vec2(x, y) / static_cast<float>(kCells) - 0.5f;
            kiln::Vertex vertex;
            vertex.position = {12.0f + 10.0f * at.x, 10.0f * at.y, 6.0f};
            vertex.normal = {0, 0, -1};
            wall->vertices.push_back(vertex);
            wall->shapes.moves.emplace_back(0, glm::vec3(-12, 0, 0), glm::vec3(0));
            wall->shapes.first.push_back(static_cast<uint32_t>(wall->shapes.moves.size()));
            if (x == kCells || y == kCells) continue;
            const uint32_t i = y * (kCells + 1) + x;
            const uint32_t above = i + kCells + 1;
            wall->indices.insert(wall->indices.end(), {i, above, i + 1, i + 1, above, above + 1});
        }
    }
    scene.meshes.push_back(wall);
    const auto mesh = static_cast<uint32_t>(kiln::builtin_meshes().size());
    scene.instances.push_back({glm::mat4(1.0f), mesh, 1, true, 1});
    const auto green = [&] { return draw("hdr").at(kCenter, kCenter, 1); };
    CHECK(green() < 0.01f);
    scene.instances[1].shapes = std::make_shared<const std::vector<float>>(1, 1.0f);
    CHECK(green() == doctest::Approx(1.0f).epsilon(0.1));
}

TEST_CASE("culling keeps what a view can see, and drops what it cannot") {
    // Looks along -Z from the origin, 90 degrees wide and high.
    const kiln::CullView view = kiln::camera_cull_view(
        glm::infinitePerspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.1f), glm::vec3(0.0f), 500.0f);
    CHECK(kiln::can_see(view, {{0, 0, -10}, 1.0f}));
    CHECK(kiln::can_see(view, {{0, 0, 0}, 1.0f}));
    CHECK(kiln::can_see(view, {{10.5f, 0, -10}, 1.0f}));
    CHECK_FALSE(kiln::can_see(view, {{12, 0, -10}, 1.0f}));
    CHECK_FALSE(kiln::can_see(view, {{-12, 0, -10}, 1.0f}));
    CHECK_FALSE(kiln::can_see(view, {{0, 12, -10}, 1.0f}));
    CHECK_FALSE(kiln::can_see(view, {{0, -12, -10}, 1.0f}));
    CHECK_FALSE(kiln::can_see(view, {{0, 0, 10}, 1.0f}));
    // Far away it is visible until it is much smaller than a pixel.
    CHECK(kiln::can_see(view, {{0, 0, -500}, 0.5f}));
    CHECK_FALSE(kiln::can_see(view, {{0, 0, -5000}, 0.5f}));
}

TEST_CASE_FIXTURE(Fixture, "something beside the picture still casts its shadow into it") {
    // A wall that faces the camera, and a sun from the far right that a box stands in front of.
    const glm::mat4 one(1.0f);
    scene.instances.push_back(
        {glm::scale(glm::translate(one, glm::vec3(0, 0, -1)), glm::vec3(10, 10, 0.1f)), kCube, 0});
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0), glm::normalize(glm::vec3(-3, 0, -1))});
    const kiln::FloatImage open = draw("hdr");
    CHECK(at(open, glm::vec3(0, 0, -0.95f)) > 0.01f);
    scene.instances.push_back(
        {glm::scale(glm::translate(one, glm::vec3(6, 0, 1.05f)), glm::vec3(0.5f)), kCube, 0});
    const kiln::FloatImage image = draw("hdr");
    CHECK(at(image, glm::vec3(0, 0, -0.95f)) == 0.0f);
    const glm::vec3 beside(-1.5f, 0, -0.95f);
    CHECK(at(image, beside) == doctest::Approx(at(open, beside)).epsilon(0.01));
}

TEST_CASE_FIXTURE(Fixture, "particles hide, glow, and stay behind solid things") {
    const auto particle = [](glm::vec3 position, glm::vec3 color, float opacity) {
        kiln::Sprite sprite;
        sprite.position = position;
        sprite.size = 1.0f;
        sprite.color = color;
        sprite.opacity = opacity;
        return sprite;
    };
    const auto center = [&](uint32_t channel) { return draw("hdr").at(kCenter, kCenter, channel); };
    const auto show = [&](const std::vector<kiln::Sprite>& sprites, float glow) {
        scene.sprites = {{kiln::ParticleLook::kSpark, "", glow, sprites}};
        scene.sprite_materials = {0};
    };
    scene.environment = glm::vec3(0.5f);
    const glm::vec3 red(1, 0, 0);
    const glm::vec3 green(0, 1, 0);

    CHECK(center(0) == doctest::Approx(0.5f).epsilon(0.01));
    show({particle({0, 0, 0}, red, 1.0f)}, 0.0f);
    CHECK(center(0) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(center(1) < 0.02f);
    // The closer one wins, in either order.
    show({particle({0, 0, 0}, red, 1.0f), particle({0, 0, 1}, green, 1.0f)}, 0.0f);
    CHECK(center(1) > 0.45f);
    show({particle({0, 0, 1}, green, 1.0f), particle({0, 0, 0}, red, 1.0f)}, 0.0f);
    CHECK(center(1) > 0.45f);
    show({particle({0, 0, 0}, red, 1.0f)}, 9.0f);
    CHECK(center(0) > 5.0f);

    show({particle({0, 0, 0}, red, 1.0f)}, 9.0f);
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1)), kCube, 0});
    CHECK(center(0) == doctest::Approx(center(1)).epsilon(0.01));
}

TEST_CASE_FIXTURE(Fixture, "shadows and lamps change the light on smoke") {
    kiln::Sprite puff;
    puff.size = 1.5f;
    puff.seed = 7;
    scene.sprites = {{kiln::ParticleLook::kSmoke, "", 0.0f, {puff}}};
    scene.sprite_materials = {0};
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    scene.lights.push_back({sun, glm::vec3(0), glm::vec3(0, -1, 0)});
    const float lit = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(lit > 0.05f);
    scene.instances.push_back(
        {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, 4, 0)), glm::vec3(8, 0.2f, 8)),
         kCube, 0});
    CHECK(draw("hdr").at(kCenter, kCenter, 0) < 0.1f * lit);
}

TEST_CASE_FIXTURE(Fixture, "a split picture shows on each side what it shows alone") {
    scene.materials[0].emissive = glm::vec3(0.5f, 0.0f, 0.0f);
    scene.environment = glm::vec3(0.3f);
    scene.camera.bloom = 0.0f;
    add_shadow_scene(scene);
    auto other = std::make_shared<kiln::RenderScene>(scene);
    other->materials[0].emissive = glm::vec3(0.0f, 0.5f, 0.0f);
    other->instances[1].world =
        glm::translate(glm::mat4(1.0f), glm::vec3(-0.6f, 0.2f, 0)) * glm::mat4(glm::mat3(0.3f));
    for (const bool smooth : {false, true}) {
        CAPTURE(smooth);
        const kiln::RendererOptions options{.antialiasing = smooth};
        recreate(options);
        scene.comparison.reset();
        const kiln::FloatImage right = still("final");
        const kiln::FloatImage left = [&] {
            renderer->render_still(*other);
            return kiln::to_float(renderer->capture("final").value()).value();
        }();
        recreate(options);
        kiln::Compare settings;
        settings.angle = 20.0f;
        settings.line = 2.0f;
        settings.line_color = glm::vec3(0.0f, 0.0f, 1.0f);
        scene.comparison = {settings, other};
        // A person sees the first line after some pictures with the line elsewhere.
        for (const float split : {0.2f, 0.5f}) {
            scene.comparison->settings.split = split;
            for (int frame = 0; frame < 3; ++frame) renderer->render(scene);
        }
        const kiln::FloatImage both = still("final");
        for (const uint32_t y : {4u, kCenter, kSize - 5}) {
            CAPTURE(y);
            // It leans to the right at the bottom.
            const float down = static_cast<float>(y) + 0.5f - 0.5f * static_cast<float>(kSize);
            const float line =
                0.5f * static_cast<float>(kSize) + down * std::tan(glm::radians(settings.angle));
            bool found = false;
            for (uint32_t x = 0; x < kSize; ++x) {
                CAPTURE(x);
                const float away = static_cast<float>(x) + 0.5f - line;
                if (std::abs(away) < 0.5f) {
                    CHECK(both.at(x, y, 2) > 0.6f);
                    found = true;
                }
                if (std::abs(away) < 2.5f) continue;
                const kiln::FloatImage& alone = away < 0.0f ? left : right;
                for (uint32_t channel = 0; channel < 3; ++channel) {
                    CHECK(both.at(x, y, channel) ==
                          doctest::Approx(alone.at(x, y, channel)).epsilon(0.02));
                }
            }
            CHECK(found);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "each side of a split picture says how much work it was") {
    scene.instances.push_back(
        {glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -40.0f)), kSphere, 0});
    const uint32_t alone = [&] {
        renderer->render(scene);
        return renderer->shown_triangles();
    }();
    CHECK(renderer->work()[0].triangles == 0);
    CHECK(renderer->work()[1].triangles == alone);

    auto other = std::make_shared<kiln::RenderScene>(scene);
    other->draws_all = true;
    scene.comparison = {kiln::Compare(), other};
    for (int frame = 0; frame < 5; ++frame) renderer->render(scene);
    const std::array<kiln::SideWork, 2> work = renderer->work();
    CHECK(work[1].triangles == alone);
    CHECK(work[0].triangles > 2 * alone);
    CHECK(renderer->shown_triangles() == work[0].triangles + work[1].triangles);
    CHECK(work[0].gpu_ms > 0.0f);
    CHECK(work[1].gpu_ms > 0.0f);

    scene.comparison.reset();
    renderer->render(scene);
    CHECK(renderer->work()[0].triangles == 0);
}

TEST_CASE_FIXTURE(Fixture, "UI shows images, tinted and turned") {
    // Red on the left, and see-through on the right.
    const auto image =
        kiln::make_texture(2, 1, {255, 0, 0, 255, 255, 0, 0, 0}, kiln::TextureUse::kColorAlpha);
    kiln::TexturedMaterial material;
    material.textures[kiln::TexturedMaterial::kBaseColor] = image;
    scene.materials.push_back(material);
    kiln::UiQuad quad{glm::vec4(16, 16, 32, 32), glm::vec4(1.0f), glm::vec2(0.0f), 0.0f,
                      kiln::UiQuad::kImage};
    quad.image = 1.0f;
    scene.ui = {quad};
    kiln::FloatImage shown = draw("final");
    const float background = shown.at(4, 4, 0);
    CHECK(shown.at(18, 32, 0) > 0.95f);
    CHECK(shown.at(18, 32, 1) < 0.05f);
    CHECK(shown.at(24, 60, 0) == doctest::Approx(background));

    // A quarter turn clockwise moves the left side to the top.
    scene.ui[0].image = 1.0f;
    scene.ui[0].rect = glm::vec4(16, 28, 32, 8);
    scene.ui[0].turn = glm::radians(90.0f);
    shown = draw("final");
    CHECK(shown.at(32, 20, 0) > 0.95f);
    CHECK(shown.at(18, 32, 0) == doctest::Approx(background));
    CHECK(shown.at(32, 12, 0) == doctest::Approx(background));
}

TEST_CASE_FIXTURE(Fixture, "layers blend by their weights") {
    // The left half shows the first layer, and the right half the third.
    std::vector<uint8_t> weights;
    for (int i = 0; i < 64; ++i) {
        const bool left = i % 8 < 4;
        for (const bool on : {left, false, !left, false}) weights.push_back(on ? 255 : 0);
    }
    kiln::TexturedMaterial ground;
    ground.base_color = glm::vec3(1.0f, 1.0f, 0.5f);
    ground.layers = {"red", "green", "blue"};
    ground.layer_materials = {1, 2, 3, 0};
    ground.weights = kiln::make_texture(8, 8, weights, kiln::TextureUse::kWeights);
    scene.materials.assign(4, {});
    scene.materials[0] = ground;
    scene.materials[1].base_color = glm::vec3(0.8f, 0.0f, 0.0f);
    scene.materials[2].base_color = glm::vec3(0.0f, 0.8f, 0.0f);
    scene.materials[3].base_color = glm::vec3(0.0f, 0.0f, 0.8f);
    scene.instances.push_back({glm::rotate(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)),
                                           glm::radians(90.0f), glm::vec3(1, 0, 0)),
                               kPlane, 0});
    const kiln::FloatImage albedo = draw("albedo");
    CHECK(albedo.at(kCenter - 14, kCenter, 0) > 0.5f);
    CHECK(albedo.at(kCenter - 14, kCenter, 2) < 0.01f);
    CHECK(albedo.at(kCenter + 14, kCenter, 0) < 0.01f);
    CHECK(albedo.at(kCenter + 14, kCenter, 1) < 0.01f);
    CHECK(albedo.at(kCenter + 14, kCenter, 2) > 0.3f);
    CHECK(albedo.at(kCenter + 14, kCenter, 2) < 0.8f * albedo.at(kCenter - 14, kCenter, 0));
}

TEST_CASE_FIXTURE(Fixture, "waves tilt a surface, and move") {
    scene.materials[0].waves = 0.5f;
    scene.materials[0].wave_length = 0.5f;
    scene.instances.push_back({glm::scale(glm::mat4(1.0f), glm::vec3(20.0f)), kPlane, 0});
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 3, 0)) *
                         glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(1, 0, 0));
    const kiln::FloatImage first = draw("normal");
    scene.time = 0.3f;
    const kiln::FloatImage second = draw("normal");
    float tilt = 0.0f;
    float change = 0.0f;
    for (uint32_t i = 0; i < kSize; ++i) {
        tilt = std::max(tilt, std::abs(first.at(i, kCenter, 0)));
        change = std::max(change, std::abs(first.at(i, kCenter, 0) - second.at(i, kCenter, 0)));
        CHECK(first.at(i, kCenter, 1) > 0.5f);
    }
    CHECK(tilt > 0.05f);
    CHECK(change > 0.05f);
}

TEST_CASE_FIXTURE(Fixture, "a still picture shows nothing of the pictures before") {
    kiln::RendererOptions options;
    options.antialiasing = true;
    options.reflections = true;
    recreate(options);
    scene.environment = glm::vec3(0.5f);
    scene.materials[0].roughness = 0.1f;
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0, true, 1});
    const kiln::FloatImage first = draw("hdr");
    scene.instances[0].world = glm::translate(glm::mat4(1.0f), glm::vec3(0.7f, 0.2f, 0.0f));
    renderer->render_still(scene);
    scene.instances[0].world = glm::mat4(1.0f);
    renderer->render_still(scene);
    const kiln::FloatImage again = kiln::to_float(renderer->capture("hdr").value()).value();
    float difference = 0.0f;
    for (size_t i = 0; i < first.values.size(); ++i) {
        difference = std::max(difference, std::abs(first.values[i] - again.values[i]));
    }
    CHECK(difference == 0.0f);
}

TEST_CASE_FIXTURE(Fixture,
                  "an area light is like a spot light from afar, and like its parts up close") {
    recreate({.level_error = 0.0f});  // the edges of a simpler sphere are not smooth enough
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.materials[0].roughness = 0.4f;
    const auto shine = [&](glm::vec3 position, glm::vec2 size, float intensity) {
        kiln::Light light;
        light.type = kiln::LightType::kArea;
        light.shadows = false;
        light.range = 10000.0f;
        light.width = size.x;
        light.height = size.y;
        light.intensity = intensity;
        scene.lights.push_back({light, position, glm::vec3(0, 0, -1)});
    };
    const auto difference = [&](const kiln::FloatImage& a, const kiln::FloatImage& b) {
        float largest = 0.0f;
        float brightest = 0.0f;
        for (size_t i = 0; i < a.values.size(); i += 4) {
            largest = std::max(largest, std::abs(a.values[i] - b.values[i]));
            brightest = std::max(brightest, a.values[i]);
        }
        CHECK(brightest > 0.01f);
        return largest / brightest;
    };
    shine({0, 0, 30}, {1, 1}, 1000);
    const kiln::FloatImage area = draw("hdr");
    scene.lights[0].light.type = kiln::LightType::kPoint;
    CHECK(difference(draw("hdr"), area) < 0.05f);

    // Rough surfaces scatter light from the whole rectangle as if it came from its middle, which is
    // not exact. Reflections are.
    for (const auto& [metallic, tolerance] : {std::pair(0.0f, 0.15f), std::pair(1.0f, 0.005f)}) {
        scene.materials[0].metallic = metallic;
        scene.lights.clear();
        shine({0.5f, 0.5f, 1.5f}, {2, 1}, 8);
        const kiln::FloatImage whole = draw("hdr");
        scene.lights.clear();
        for (int i = 0; i < 8; ++i) {
            const glm::vec2 offset(0.5f * static_cast<float>(i % 4) - 0.75f,
                                   0.5f * static_cast<float>(i / 4) - 0.25f);
            shine({0.5f + offset.x, 0.5f + offset.y, 1.5f}, {0.5f, 0.5f}, 1);
        }
        CHECK(difference(whole, draw("hdr")) < tolerance);
    }

    // Nothing shines out of its back.
    scene.lights.clear();
    shine({0, 0, -2}, {2, 2}, 100);
    const kiln::FloatImage behind = draw("hdr");
    CHECK(*std::max_element(behind.values.begin(), behind.values.begin() + 4 * kSize * kCenter) <=
          1.0f);
    CHECK(behind.at(kCenter, kCenter, 0) == 0.0f);
}

namespace {

// The brightest and the darkest pixel of a part of a row.
std::pair<float, float> range_of(const kiln::FloatImage& image, uint32_t row, uint32_t from,
                                 uint32_t to) {
    std::pair<float, float> range(INFINITY, -INFINITY);
    for (uint32_t x = from; x < to; ++x) {
        range.first = std::min(range.first, image.at(x, row, 0));
        range.second = std::max(range.second, image.at(x, row, 0));
    }
    return range;
}

}  // namespace

TEST_CASE("a picture with a shape of its own is centered between equal bars") {
    const auto same = [](const kiln::PictureArea& area, glm::uvec2 corner, glm::uvec2 size) {
        CHECK(area.corner == corner);
        CHECK(area.size == size);
    };
    same(kiln::picture_area(1920, 1080, 0.0f), {0, 0}, {1920, 1080});
    same(kiln::picture_area(1920, 1080, 2.0f), {0, 60}, {1920, 960});
    same(kiln::picture_area(1920, 1080, 1.0f), {420, 0}, {1080, 1080});
    same(kiln::picture_area(1920, 1080, 16.0f / 9.0f), {0, 0}, {1920, 1080});
    // Never nothing, however strange the window is.
    for (const glm::uvec2 window : {glm::uvec2(1, 1), glm::uvec2(1, 900), glm::uvec2(900, 1)}) {
        const kiln::PictureArea area = kiln::picture_area(window.x, window.y, 2.39f);
        CHECK(area.size.x > 0);
        CHECK(area.size.y > 0);
        CHECK(area.corner.x + area.size.x <= window.x);
        CHECK(area.corner.y + area.size.y <= window.y);
    }
}

TEST_CASE_FIXTURE(Fixture, "the scene and the UI stay between the bars") {
    kiln::RendererOptions options;
    options.picture_aspect = 2.0f;
    recreate(options);
    scene.environment = glm::vec3(1.0f);
    // The left half of the picture
    scene.ui.push_back({glm::vec4(0, 0, 32, 32), glm::vec4(0, 1, 0, 1), glm::vec2(0.0f), 0.0f,
                        kiln::UiQuad::kBox, 0.0f, 0.0f, glm::vec2(0.0f), glm::vec4(0, 0, 32, 32)});
    const kiln::FloatImage image = draw("final");
    REQUIRE(image.height == kSize);
    const uint32_t bar = kSize / 4;
    for (const uint32_t row : {0u, bar - 1, kSize - bar, kSize - 1}) {
        CAPTURE(row);
        CHECK(range_of(image, row, 0, kSize).second == 0.0f);
        CHECK(image.at(0, row, 3) == 1.0f);
    }
    for (const uint32_t row : {bar, kSize - bar - 1}) {
        CAPTURE(row);
        CHECK(image.at(0, row, 0) == 0.0f);
        CHECK(image.at(0, row, 1) == 1.0f);
        CHECK(image.at(kSize - 1, row, 0) > 0.5f);
    }
    CHECK(draw("hdr").height == kSize / 2);
}

TEST_CASE_FIXTURE(Fixture, "only what is in focus is sharp") {
    // The edge between a bright wall and nothing goes through the middle.
    scene.materials[0].emissive = glm::vec3(1.0f);
    glm::mat4 wall = glm::scale(glm::mat4(1.0f), glm::vec3(4.0f, 8.0f, 0.1f));
    wall[3] = glm::vec4(-2.0f, 0.0f, 0.0f, 1.0f);
    scene.instances.push_back({wall, kCube, 0});
    const kiln::FloatImage sharp = draw("final");
    scene.camera.f_stop = 0.05f;  // a tiny picture needs a lot of blur to show it
    scene.camera.focus = 2.95f;
    const kiln::FloatImage focused = draw("final");
    scene.camera.focus = 0.5f;
    const kiln::FloatImage blurred = draw("final");
    const auto beside = [&](const kiln::FloatImage& image) {
        return image.at(kCenter + 2, kCenter, 0);
    };
    CHECK(beside(sharp) == 0.0f);
    CHECK(beside(focused) < 0.02f);
    CHECK(beside(blurred) > 0.05f);
    // Far from the edge nothing changes.
    CHECK(blurred.at(4, kCenter, 0) == doctest::Approx(sharp.at(4, kCenter, 0)).epsilon(0.02));
    CHECK(blurred.at(kSize - 4, kCenter, 0) < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "moving things smear while the shutter is open, but not over a cut") {
    kiln::RendererOptions options;
    options.antialiasing = true;
    recreate(options);
    scene.materials[0].emissive = glm::vec3(1.0f);
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0, true, 1});
    scene.frame_seconds = 1.0f / 60.0f;
    const auto show_at = [&](float x) {
        scene.instances[0].world[3] = glm::vec4(x, 0, 0, 1);
        renderer->render(scene);
        return kiln::to_float(renderer->capture("final").value()).value();
    };
    // How many pixels of the middle row are neither the cube nor empty.
    const auto smeared = [&](const kiln::FloatImage& image) {
        int count = 0;
        for (uint32_t x = 0; x < kSize; ++x) {
            const float value = image.at(x, kCenter, 0);
            if (value > 0.05f && value < 0.7f) ++count;
        }
        return count;
    };
    const auto after_move = [&](bool cut) {
        for (int i = 0; i < 20; ++i) show_at(-0.6f);
        if (cut) ++scene.cut;
        return smeared(show_at(0.0f));
    };
    const int closed = after_move(false);
    scene.camera.shutter = 1.0f / 60.0f;
    CHECK(after_move(false) >= closed + 6);
    CHECK(after_move(true) <= 4);
}

TEST_CASE_FIXTURE(Fixture, "a mirror reflects what is behind the camera, if the camera sees it") {
    scene.materials.resize(2);
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].metallic = 1.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[1].emissive = glm::vec3(0.0f, 1.0f, 0.0f);
    kiln::RenderScene::Instance ball{glm::mat4(1.0f), kSphere, 0};
    scene.instances.push_back(ball);
    glm::mat4 wall = glm::scale(glm::mat4(1.0f), glm::vec3(10.0f, 10.0f, 0.1f));
    wall[3] = glm::vec4(0.0f, 0.0f, 6.0f, 1.0f);
    scene.instances.push_back({wall, kCube, 1});
    const auto green = [&] { return draw("hdr").at(kCenter, kCenter, 1); };
    CHECK(green() < 0.01f);
    scene.mirrors.push_back({glm::vec3(0.0f), 0.6f, 64});
    scene.instances[0].mirror = 0;
    CHECK(green() == doctest::Approx(1.0f).epsilon(0.1));
    // One that is closer, but beside the picture, does not take its place.
    scene.mirrors.push_back({glm::vec3(0.0f, 0.0f, 4.0f), 0.1f, 64});
    CHECK(green() == doctest::Approx(1.0f).epsilon(0.1));
    // Too far away for this surface.
    scene.mirrors = {{glm::vec3(0.0f, 1.0f, 0.0f), 0.2f, 64}};
    CHECK(green() < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "light shafts end in the shadow of a wall") {
    scene.fog.density = 0.3f;
    scene.fog.shafts = 1.0f;
    // Without anything that casts shadows there would be no shadow map, and no shafts.
    glm::mat4 floor = glm::mat4(1.0f);
    floor[3] = glm::vec4(0.0f, -8.0f, 0.0f, 1.0f);
    scene.instances.push_back({floor, kCube, 0});
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    sun.intensity = 10.0f;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::vec3(0, -1, 0)});
    const float open = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(open > 0.01f);
    // A roof above everything that the camera sees
    glm::mat4 roof = glm::scale(glm::mat4(1.0f), glm::vec3(60.0f, 0.1f, 60.0f));
    roof[3] = glm::vec4(0.0f, 10.0f, 0.0f, 1.0f);
    scene.instances.push_back({roof, kCube, 0});
    CHECK(draw("hdr").at(kCenter, kCenter, 0) < open * 0.4f);
    scene.instances.pop_back();
    CHECK(draw("hdr").at(kCenter, kCenter, 0) == doctest::Approx(open).epsilon(0.2));
}

TEST_CASE_FIXTURE(Fixture, "a film look changes colors, corners, and grain, each on its own") {
    scene.environment = glm::vec3(0.6f, 0.3f, 0.15f);
    const kiln::FloatImage plain = draw("final");
    const auto pixel = [&](uint32_t x, uint32_t y, const kiln::Film& film) {
        scene.film = film;
        const kiln::FloatImage image = draw("final");
        return glm::vec3(image.at(x, y, 0), image.at(x, y, 1), image.at(x, y, 2));
    };
    const glm::vec3 before(plain.at(kCenter, kCenter, 0), plain.at(kCenter, kCenter, 1),
                           plain.at(kCenter, kCenter, 2));
    const auto middle = [&](const kiln::Film& film) { return pixel(kCenter, kCenter, film); };
    kiln::Film neutral;
    neutral.look = kiln::FilmLook::kNeutral;
    CHECK(glm::distance(middle(neutral), before) < 0.005f);
    CHECK(glm::distance(middle({}), before) > 0.02f);

    kiln::Film film = neutral;
    film.saturation = 0.0f;
    const glm::vec3 gray = middle(film);
    CHECK(gray.r == doctest::Approx(gray.b).epsilon(0.02));
    film = neutral;
    film.highlights = {1.0f, 1.0f, 0.0f};
    CHECK(middle(film).b < before.b * 0.8f);
    film = neutral;
    film.vignette = 1.0f;
    CHECK(middle(film).r == doctest::Approx(before.r).epsilon(0.02));
    CHECK(pixel(0, 0, film).r < before.r * 0.7f);
    film = neutral;
    film.grain = 0.2f;
    scene.film = film;
    const auto [darkest, brightest] = range_of(draw("final"), kCenter, 0, kSize);
    CHECK(brightest - darkest > 0.05f);
    // And it moves.
    const kiln::FloatImage one = draw("final");
    CHECK(one.values != draw("final").values);
}

TEST_CASE_FIXTURE(Fixture, "very bright things draw streaks to their sides") {
    scene.camera.bloom = 0.1f;
    scene.materials[0].emissive = glm::vec3(80.0f);
    scene.instances.push_back({glm::scale(glm::mat4(1.0f), glm::vec3(0.6f)), kCube, 0});
    kiln::Film film;
    film.look = kiln::FilmLook::kNeutral;
    scene.film = film;
    const kiln::FloatImage without = draw("final");
    scene.film->streaks = 1.0f;
    const kiln::FloatImage with = draw("final");
    const uint32_t beside = kCenter + kSize / 4;
    CHECK(with.at(beside, kCenter, 2) > without.at(beside, kCenter, 2) + 0.05f);
    CHECK(with.at(kCenter, beside, 2) ==
          doctest::Approx(without.at(kCenter, beside, 2)).epsilon(0.02));
}

TEST_CASE_FIXTURE(Fixture, "leaving out what is hidden saves triangles, and changes nothing") {
    scene.materials.resize(3);
    scene.materials[1].base_color = {0.9f, 0.2f, 0.1f};
    scene.materials[2].transparency = kiln::Transparency::kFade;
    scene.environment = glm::vec3(0.5f);
    // Rows of balls behind a wall with a gap, and one that can be seen through in front of some.
    for (int x = -8; x <= 8; ++x) {
        for (int z = 0; z < 8; ++z) {
            glm::mat4 world(1.0f);
            world[3] = glm::vec4(static_cast<float>(x) * 0.6f, 0, -2.0f - static_cast<float>(z), 1);
            scene.instances.push_back({glm::scale(world, glm::vec3(0.5f)), kSphere, 1});
        }
    }
    const auto wall = [&](float x, float width, uint32_t material, float z) {
        glm::mat4 world(1.0f);
        world[3] = glm::vec4(x, 0, z, 1);
        scene.instances.push_back(
            {glm::scale(world, glm::vec3(width, 8.0f, 0.1f)), kCube, material});
    };
    wall(-3.4f, 6.0f, 0, 0.0f);
    wall(3.4f, 6.0f, 0, 0.0f);
    wall(0.2f, 0.3f, 2, 0.5f);
    wall(-3.4f, 1.0f, 2, -1.0f);

    // The camera moves, and jumps once. Each picture must be the same as without.
    std::vector<kiln::FloatImage> expected;
    std::vector<uint32_t> triangles;
    for (const uint32_t from : {UINT32_MAX, 0u}) {
        recreate({.antialiasing = true, .hidden_culling_from = from});
        scene.camera_world = glm::mat4(1.0f);
        scene.cut = 0;
        size_t shown = 0;
        for (int frame = 0; frame < 24; ++frame) {
            const float step = static_cast<float>(frame);
            scene.camera_world[3] =
                glm::vec4(-1.0f + 0.1f * step, 0.02f * step, frame < 16 ? 3.0f : -1.2f, 1);
            if (frame == 16) ++scene.cut;
            renderer->render(scene);
            for (const char* target : {"depth", "hdr"}) {
                const auto image = kiln::to_float(renderer->capture(target).value()).value();
                if (from != 0) {
                    expected.push_back(image);
                } else {
                    CAPTURE(frame);
                    CHECK(image.values == expected[shown++].values);
                }
            }
            if (frame == 15) triangles.push_back(renderer->shown_triangles());
        }
    }
    CHECK(triangles[1] > 0);
    CHECK(triangles[1] < triangles[0] * 2 / 3);
}

TEST_CASE_FIXTURE(Fixture, "pictures are the same if only parts of the meshes are there") {
    scene.environment = glm::vec3(0.4f);
    kiln::Light light;
    light.type = kiln::LightType::kDirectional;
    scene.lights.push_back({light, glm::vec3(0), glm::normalize(glm::vec3(-1, -1, -1))});
    const uint32_t builtin = static_cast<uint32_t>(kiln::builtin_meshes().size());
    uint64_t bytes = 0;
    for (uint32_t i = 0; i < 10; ++i) {
        kiln::Geometry ball = kiln::make_builtin_mesh("sphere");
        kiln::add_levels(ball);
        REQUIRE(ball.levels.size() >= 2);
        bytes += (ball.vertices.size() + ball.level_vertices.size()) * sizeof(kiln::Vertex);
        bytes += ball.indices.size() * sizeof(uint32_t);
        for (const auto& level : ball.levels) bytes += level.indices.size() * sizeof(uint32_t);
        scene.meshes.push_back(std::make_shared<const kiln::Geometry>(std::move(ball)));
        const float along = -6.0f * static_cast<float>(i);
        const glm::vec3 place(i % 2 == 0 ? -0.8f : 0.8f, 0, along);
        scene.instances.push_back({glm::translate(glm::mat4(1.0f), place), builtin + i, 0});
    }
    const auto pictures = [&](uint64_t limit) {
        recreate({.antialiasing = true, .meshes_limit = limit});
        std::vector<kiln::FloatImage> images;
        for (int step = 0; step < 8; ++step) {
            scene.camera_world[3] = glm::vec4(0, 0, 14.0f - 6.0f * static_cast<float>(step), 1);
            images.push_back(still("hdr"));
        }
        return images;
    };
    const auto expected = pictures(4 * bytes);
    const auto in_parts = pictures(bytes * 3 / 2);
    for (size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        CHECK(expected[i].values == in_parts[i].values);
    }

    // In a game, detail arrives soon after a jump.
    scene.streams = true;
    recreate({.meshes_limit = bytes * 3 / 2});
    scene.camera_world[3] = glm::vec4(0, 0, 200, 1);
    draw("hdr");
    scene.camera_world[3] = glm::vec4(0, 0, 1.2f, 1);
    ++scene.cut;
    const kiln::FloatImage arrived = draw("normal");
    recreate({.meshes_limit = 4 * bytes});
    CHECK(arrived.values == draw("normal").values);
}

TEST_CASE_FIXTURE(Fixture, "far things have fewer triangles, and look the same") {
    scene.environment = glm::vec3(0.4f);
    kiln::Light light;
    light.type = kiln::LightType::kDirectional;
    scene.lights.push_back({light, glm::vec3(0), glm::normalize(glm::vec3(-1, -1, -1))});
    std::vector<kiln::FloatImage> images;
    std::vector<uint32_t> triangles;
    for (const float error : {0.0f, 0.7f}) {
        recreate({.antialiasing = true, .level_error = error});
        for (const float distance : {0.0f, 12.0f, 60.0f}) {
            // Always as large in the picture.
            const float size = (distance + 3.0f) / 3.0f;
            glm::mat4 world(1.0f);
            world[3] = glm::vec4(0, 0, -distance, 1);
            scene.instances = {{glm::scale(world, glm::vec3(0.6f * size)), kSphere, 0}};
            images.push_back(draw("hdr"));
            triangles.push_back(renderer->shown_triangles());
        }
    }
    CHECK(triangles[4] < triangles[1] / 2);
    CHECK(triangles[4] == triangles[5]);
    CHECK(images[1].at(kCenter, kCenter, 0) > 0.0f);
    for (size_t i = 0; i < 3; ++i) {
        CAPTURE(i);
        float sum = 0.0f;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                sum += std::abs(images[i].at(x, y, 0) - images[i + 3].at(x, y, 0));
            }
        }
        CHECK(sum / static_cast<float>(kSize * kSize) < 0.002f);
    }
}

// A closed room with bumpy walls, seen from the inside. Has a million triangles or so.
kiln::Geometry make_cave(uint32_t around, float roughness = 0.3f) {
    kiln::Geometry cave;
    const uint32_t rings = around / 2;
    for (uint32_t ring = 0; ring <= rings; ++ring) {
        const float tilt = static_cast<float>(ring) / static_cast<float>(rings) * 3.14159265f;
        for (uint32_t i = 0; i < around; ++i) {
            const float turn = static_cast<float>(i) / static_cast<float>(around) * 6.2831853f;
            const glm::vec3 out(std::sin(tilt) * std::cos(turn), std::cos(tilt),
                                std::sin(tilt) * std::sin(turn));
            const float bumps = std::sin(out.x * 31) * std::sin(out.y * 27) * std::sin(out.z * 29);
            kiln::Vertex vertex{};
            vertex.position = out * (10.0f + roughness * bumps);
            vertex.normal = -out;
            cave.vertices.push_back(vertex);
            if (ring == rings) continue;
            const uint32_t at = ring * around + i;
            const uint32_t right = i + 1 == around ? at + 1 - around : at + 1;
            cave.indices.insert(cave.indices.end(),
                                {at, at + around, right, right, at + around, right + around});
        }
    }
    return cave;
}

TEST_CASE_FIXTURE(Fixture, "a large mesh has no holes where simple and fine regions meet") {
    kiln::Geometry cave = make_cave(600);
    const uint64_t whole = cave.indices.size() / 3;
    kiln::add_levels(cave);
    REQUIRE(!cave.regions.empty());
    scene.meshes.push_back(std::make_shared<const kiln::Geometry>(std::move(cave)));
    const uint32_t mesh = static_cast<uint32_t>(kiln::builtin_meshes().size());
    scene.instances = {{glm::mat4(1.0f), mesh, 0}};
    std::mt19937 random(5);
    std::uniform_real_distribution<float> any(-1.0f, 1.0f);
    uint32_t least = UINT32_MAX;
    for (int i = 0; i < 40; ++i) {
        CAPTURE(i);
        // Close to a wall, so that many levels are in the picture at once.
        const glm::vec3 out = glm::normalize(glm::vec3{any(random), any(random), any(random)});
        const glm::vec3 look = glm::normalize(glm::vec3{any(random), any(random), any(random)});
        scene.camera_world = glm::inverse(glm::lookAt(out * 9.2f, out * 9.2f + look, {0, 1, 0}));
        const kiln::FloatImage depth = still("depth");
        size_t holes = 0;
        for (const float value : depth.values) holes += value <= 0.0f || !(value < 25.0f);
        CHECK(holes == 0);
        least = std::min(least, renderer->shown_triangles());
    }
    CHECK(least < whole / 20);
}

TEST_CASE_FIXTURE(Fixture, "a large mesh does not shadow itself where its levels change") {
    // The camera and the light are in a smooth ball, where nothing can be in the way.
    kiln::Geometry cave = make_cave(600, 0.0f);
    kiln::add_levels(cave);
    REQUIRE(!cave.regions.empty());
    scene.meshes.push_back(std::make_shared<const kiln::Geometry>(std::move(cave)));
    scene.instances = {{glm::mat4(1.0f), static_cast<uint32_t>(kiln::builtin_meshes().size()), 0}};
    auto light = shadow_light(kiln::LightType::kPoint);
    // The farther a lamp reaches, the larger are the steps in which its map follows the camera.
    light.light.range = 100.0f;
    light.light.radius = 0.0f;
    for (const float away : {9.0f, 8.8f, 8.0f, 6.0f, 6.1f, 0.0f}) {
        CAPTURE(away);
        scene.camera_world = glm::inverse(glm::lookAt(glm::vec3(away, 0, 0), {9, 3, 9}, {0, 1, 0}));
        light.light.shadows = true;
        light.position = {0, 0, 0};
        scene.lights = {light};
        const kiln::FloatImage shadowed = still("hdr");
        scene.lights[0].light.shadows = false;
        const kiln::FloatImage open = still("hdr");
        float worst = 1.0f;
        for (size_t i = 0; i < open.values.size(); i += 4) {
            REQUIRE(open.values[i] > 0.0f);
            worst = std::min(worst, shadowed.values[i] / open.values[i]);
        }
        CHECK(worst > 0.95f);
    }
}

TEST_CASE_FIXTURE(Fixture, "levels that are too simple to show leave thin shadows alone") {
    // A low board on a floor, whose shadow is as short as what simpler levels could be off by.
    kiln::Geometry floor = kiln::make_builtin_mesh("cube");
    floor.levels.push_back({floor.indices, 0.0f, 0});
    const uint32_t mesh = static_cast<uint32_t>(kiln::builtin_meshes().size());
    for (const float error : {100.0f, 0.001f}) {
        floor.levels[0].error = error;
        scene.meshes.push_back(std::make_shared<const kiln::Geometry>(floor));
    }
    auto light = shadow_light(kiln::LightType::kPoint);
    light.light.range = 100.0f;
    light.light.radius = 0.0f;
    light.position = {-3, 3, 0};
    scene.lights = {light};
    scene.camera_world = glm::inverse(glm::lookAt(glm::vec3(0, 3, 0.1f), {0, 0, 0}, {0, 1, 0}));
    const glm::mat4 flat =
        glm::translate(glm::mat4(1.0f), {0, -0.5f, 0}) * glm::scale(glm::mat4(1.0f), {20, 1, 20});
    const glm::mat4 board = glm::scale(glm::mat4(1.0f), {1, 0.1f, 1});
    const auto draw_on = [&](uint32_t number) {
        scene.instances = {{flat, number, 0}, {board, 0, 0}};
        return still("hdr").values;
    };
    const std::vector<float> plain = draw_on(0);
    CHECK(draw_on(mesh) == plain);
    // One that can show does change it, or this would test nothing.
    CHECK(draw_on(mesh + 1) != plain);
}

TEST_CASE_FIXTURE(Fixture, "a mesh gets simpler without a jump") {
    kiln::Geometry ball = make_cave(300);
    // Seen from the outside.
    for (size_t i = 0; i < ball.indices.size(); i += 3)
        std::swap(ball.indices[i], ball.indices[i + 1]);
    for (kiln::Vertex& vertex : ball.vertices) vertex.normal = -vertex.normal;
    // One bone bends its upper half to the side.
    kiln::World::Pose pose;
    SUBCASE("at rest") {}
    SUBCASE("animated") {
        for (const kiln::Vertex& vertex : ball.vertices) {
            const float share = glm::clamp(vertex.position.y * 0.1f, 0.0f, 1.0f);
            ball.skin.push_back({glm::uvec4(0, 1, 0, 0), glm::vec4(1.0f - share, share, 0, 0)});
        }
        const glm::mat4 bent =
            glm::translate(glm::rotate(glm::mat4(1.0f), 0.5f, {0, 0, 1}), glm::vec3(1, 0, 0));
        pose = std::make_shared<const std::vector<glm::mat4>>(
            std::vector<glm::mat4>{glm::mat4(1.0f), bent});
    }
    kiln::add_levels(ball);
    REQUIRE(ball.levels.size() >= 5);
    // The same with the triangles of the level before in each one. By the time that a level is
    // drawn, that one has become the same surface, so it must not matter which of them it is.
    kiln::Geometry finer = ball;
    const size_t across = ball.levels.size() + 1;
    for (size_t level = 1; level < across; ++level) {
        finer.levels[level - 1].indices =
            level == 1 ? ball.indices : ball.levels[level - 2].indices;
        for (size_t i = level; i < ball.region_levels.size(); i += across) {
            finer.region_levels[i].first = ball.region_levels[i - 1].first;
            finer.region_levels[i].count = ball.region_levels[i - 1].count;
        }
    }
    const uint32_t mesh = static_cast<uint32_t>(kiln::builtin_meshes().size());
    scene.meshes = {std::make_shared<const kiln::Geometry>(std::move(ball)),
                    std::make_shared<const kiln::Geometry>(std::move(finer))};
    const uint32_t whole = static_cast<uint32_t>(scene.meshes[0]->indices.size() / 3);
    std::set<uint32_t> counts;
    for (float distance = 1.5f; distance < 14.0f; distance *= 1.07f) {
        CAPTURE(distance);
        scene.camera_world[3] = glm::vec4(0, 0, distance, 1);
        const glm::mat4 world = glm::scale(glm::mat4(1.0f), glm::vec3(0.1f));
        scene.instances = {{world, mesh, 0, true, 1, pose}};
        const kiln::FloatImage normal = still("normal");
        const kiln::FloatImage depth = still("depth");
        const uint32_t triangles = renderer->shown_triangles();
        counts.insert(triangles);
        scene.instances = {{world, mesh + 1, 0, true, 1, pose}};
        const kiln::FloatImage other = still("normal");
        // Rounding may differ in the last bit.
        float worst = 0.0f;
        for (size_t i = 0; i < normal.values.size(); ++i) {
            worst = std::max(worst, std::abs(other.values[i] - normal.values[i]));
        }
        CHECK(worst < 1e-3f);
        CHECK((still("depth").values == depth.values));
        // Up close, both are the whole mesh.
        CHECK((renderer->shown_triangles() > triangles || triangles == whole));
    }
    CHECK(counts.size() >= 5);
}

TEST_CASE_FIXTURE(Fixture, "copies look like single meshes, within their distance limits") {
    scene.environment = glm::vec3(0.1f);
    kiln::Light sun;
    sun.intensity = 3.0f;
    scene.lights.push_back({sun, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.5f))});
    scene.materials.resize(2);
    scene.materials[1].base_color = glm::vec3(0.1f, 0.6f, 0.1f);
    const glm::mat4 floor =
        glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, -10}), glm::vec3(40, 0.1f, 40));
    const auto single = [&](const glm::mat4& world, uint32_t mesh) {
        scene.instances.push_back({world, mesh, 1});
    };
    const auto places = [](float height) {
        std::vector<kiln::Copy> all;
        for (int i = 0; i < 300; ++i) {
            const glm::vec3 place(static_cast<float>(i % 20) - 9.5f, height, -i / 20);
            // Copies keep their size as a half float, which these fit into.
            all.push_back({place * 0.8f, 0.0f, 0.1875f + 0.03125f * static_cast<float>(i % 7)});
        }
        return all;
    };
    const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), 0.3f, glm::vec3(0, 1, 0));
    const glm::vec3 eye(scene.camera_world[3]);
    const auto compare = [&](float least, float most, float height) {
        const std::vector<kiln::Copy> all = places(height);
        scene.instances = {{floor, kCube, 0}};
        scene.copies.clear();
        size_t shown = 0;
        for (const kiln::Copy& copy : all) {
            const glm::mat4 place = copy.matrix();
            const float away = glm::distance(glm::vec3((turn * place)[3]), eye);
            if (away < least || (most > 0.0f && away >= most)) continue;
            single(turn * place, kSphere);
            ++shown;
        }
        const kiln::FloatImage expected = still("final");
        scene.instances = {{floor, kCube, 0}};
        kiln::RenderScene::CopiedMesh copies;
        copies.world = turn;
        copies.places = std::make_shared<const kiln::CopyTiles>(all);
        copies.mesh = kSphere;
        copies.material = 1;
        copies.min_distance = least;
        copies.max_distance = most;
        scene.copies = {copies};
        const kiln::FloatImage found = still("final");
        float worst = 0.0f;
        for (size_t i = 0; i < found.values.size(); ++i) {
            worst = std::max(worst, std::abs(found.values[i] - expected.values[i]));
        }
        CHECK(worst < 0.02f);
        return shown;
    };
    CHECK(compare(0.0f, 0.0f, 0.0f) == 300);
    // Another file with places, and limits that go through the middle of them.
    const size_t some = compare(4.0f, 9.0f, 0.5f);
    CHECK(some > 50);
    CHECK(some < 250);
    CHECK(compare(100.0f, 200.0f, 0.5f) == 0);
}

TEST_CASE_FIXTURE(Fixture, "the GPU chooses the same copies as the CPU, also for shadows") {
    scene.environment = glm::vec3(0.1f);
    kiln::Light sun;
    sun.intensity = 3.0f;
    scene.lights.push_back({sun, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.5f))});
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 128 * 128; ++i) {
        const float size = 0.2f + 0.02f * static_cast<float>(i % 7);
        places.push_back(
            {glm::vec3(i % 128 - 64, -1, i / 128 - 120) * 0.7f, static_cast<float>(i % 360), size});
    }
    const auto tiles = std::make_shared<const kiln::CopyTiles>(places);
    // Two meshes that take turns, as with the simple version of a tree.
    for (const uint32_t mesh : {kCube, kSphere}) {
        kiln::RenderScene::CopiedMesh copies;
        copies.places = tiles;
        copies.mesh = mesh;
        copies.world = glm::rotate(glm::mat4(1.0f), 0.3f, glm::vec3(0, 1, 0));
        (mesh == kCube ? copies.max_distance : copies.min_distance) = 15.0f;
        scene.copies.push_back(copies);
    }
    const auto put = [&](glm::vec3 place, glm::vec3 size) {
        scene.instances.push_back(
            {glm::scale(glm::translate(glm::mat4(1.0f), place), size), kCube, 0});
    };
    put({0, -1, -40}, {200, 0.1f, 200});
    put({2, 0, -6}, {3, 4, 0.2f});
    std::vector<kiln::FloatImage> expected;
    std::vector<uint32_t> triangles;
    for (const uint32_t from : {UINT32_MAX, 0u}) {
        recreate({.antialiasing = true, .hidden_culling_from = from});
        for (int frame = 0; frame < 16; ++frame) {
            scene.camera_world[3] = glm::vec4(-2.0f + 0.2f * static_cast<float>(frame), 0.5f, 3, 1);
            renderer->render(scene);
            if (frame % 5 != 0) continue;
            const auto image = kiln::to_float(renderer->capture("hdr").value()).value();
            if (from != 0) {
                expected.push_back(image);
                continue;
            }
            size_t different = 0;
            const kiln::FloatImage& other = expected[static_cast<size_t>(frame / 5)];
            for (size_t i = 0; i < image.values.size(); ++i) {
                different += std::abs(image.values[i] - other.values[i]) > 0.02f ? 1 : 0;
            }
            // Those that change over from one mesh to the other can do so a little earlier or
            // later.
            CHECK(different < image.values.size() / 200);
        }
        triangles.push_back(renderer->shown_triangles());
    }
    CHECK(triangles[1] > 0);
    CHECK(triangles[1] < triangles[0]);
}

TEST_CASE_FIXTURE(Fixture,
                  "copies dissolve from one mesh into another, and no pixel has both or none") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 0.0f;
    // A wall of cubes, red when they are near and green when they are far.
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 400; ++i) places.push_back({glm::vec3(i % 20 - 10, i / 20 - 10, 0)});
    const auto tiles = std::make_shared<const kiln::CopyTiles>(places);
    scene.materials.resize(3);
    scene.materials[1].base_color = glm::vec3(1, 0, 0);
    scene.materials[2].base_color = glm::vec3(0, 1, 0);
    for (const uint32_t material : {1u, 2u}) {
        kiln::RenderScene::CopiedMesh copies;
        copies.places = tiles;
        copies.mesh = kCube;
        copies.material = material;
        (material == 1 ? copies.max_distance : copies.min_distance) = 10.0f;
        copies.dissolve = 0.4f;
        scene.copies.push_back(copies);
    }
    // Chosen by the CPU, and by the GPU. Leaves have a shader of their own.
    for (const auto& [from, finish] :
         {std::pair(UINT32_MAX, kiln::Finish::kPlain), std::pair(0u, kiln::Finish::kPlain),
          std::pair(0u, kiln::Finish::kLeaf)}) {
        CAPTURE(from);
        for (kiln::TexturedMaterial& material : scene.materials) material.finish = finish;
        recreate({.antialiasing = false, .hidden_culling_from = from});
        float before = -0.01f;
        for (const float away : {7.0f, 9.0f, 10.0f, 11.0f, 14.0f}) {
            CAPTURE(away);
            scene.camera = {.fov = 10.0f};
            scene.camera_world = glm::translate(glm::mat4(1.0f), {0, 0, away + 0.01f});
            renderer->render(scene);
            renderer->render(scene);
            const kiln::FloatImage image =
                kiln::to_float(renderer->capture("albedo").value()).value();
            float green = 0.0f;
            bool is_right = true;
            for (uint32_t y = 0; y < kSize; ++y) {
                for (uint32_t x = 0; x < kSize; ++x) {
                    const glm::vec3 color = color_at(image, x, y);
                    is_right = is_right && std::abs(color.r + color.g - 1.0f) < 0.01f &&
                               color.r * color.g < 0.01f;
                    green += color.g / static_cast<float>(kSize * kSize);
                }
            }
            CHECK(is_right);
            // More and more of the other one, as far as the camera has come through the 4 meters.
            CHECK(green == doctest::Approx(glm::clamp((away - 8.0f) / 4.0f, 0.0f, 1.0f))
                               .epsilon(0.05)
                               .scale(1.0));
            CHECK(green > before);
            before = green;
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "of some meshes, only the shadow is seen") {
    scene.environment = glm::vec3(0.1f);
    scene.lights.push_back({kiln::Light(), glm::vec3(0), glm::vec3(0, -1, 0)});
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), {0, 9, 0}),
                                     -glm::half_pi<float>(), glm::vec3(1, 0, 0));
    const glm::mat4 floor =
        glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(50, 0.1f, 50));
    const auto picture = [&](bool is_copy, bool only_shadow) {
        scene.instances = {{floor, kCube, 0}};
        scene.copies.clear();
        if (is_copy) {
            kiln::RenderScene::CopiedMesh copies;
            copies.places =
                std::make_shared<const kiln::CopyTiles>(std::vector<kiln::Copy>{{glm::vec3(0)}});
            copies.mesh = kCube;
            copies.only_shadow = only_shadow;
            scene.copies = {copies};
        } else {
            scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
            scene.instances.back().only_shadow = only_shadow;
        }
        return std::pair(color_at(still("hdr"), kCenter, kCenter).g,
                         color_at(still("depth"), kCenter, kCenter).r);
    };
    for (const bool is_copy : {false, true}) {
        CAPTURE(is_copy);
        const auto [lit, near] = picture(is_copy, false);
        const auto [dark, far] = picture(is_copy, true);
        CHECK(near != doctest::Approx(far).epsilon(0.01));
        CHECK(dark < 0.5f * lit);
    }
}

TEST_CASE("the shadow maps of a lamp stay the same while the camera walks a few steps") {
    kiln::ShadowView view;
    view.view_projection = glm::perspectiveRH_ZO(1.5f, 1.0f, 17.0f, 0.02f);
    view.scale = glm::vec4(0.001f, 0.02f, 17.0f, 0.0f);
    const glm::vec3 light(0, 5, 0);
    for (const float away : {0.0f, 10.0f, 200.0f}) {
        int changes = 0;
        glm::vec3 before(0);
        for (int step = 0; step < 100; ++step) {
            const glm::vec3 eye(away + 0.02f * static_cast<float>(step), 1.7f, 0.0f);
            const kiln::CullView seen = kiln::shadow_cull_view(view, eye, light);
            CHECK(glm::distance(seen.eye, eye) <= seen.eye_error);
            // Not much simpler than what the camera sees.
            CHECK(seen.eye_error < 0.25f * std::max(away, 17.0f));
            if (step > 0 && seen.eye != before) ++changes;
            before = seen.eye;
        }
        CHECK(changes <= 2);
    }
}

// A forest in which each tree has a simple version from some distance on, with the sun and a lamp.
TEST_CASE_FIXTURE(Fixture, "shadow maps of copies are kept while the camera moves, and are right") {
    scene.environment = glm::vec3(0.1f);
    kiln::Light sun;
    sun.shadow_distance = 40.0f;
    scene.lights.push_back({sun, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.5f))});
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.range = 6.0f;
    scene.lights.push_back({lamp, glm::vec3(0, 3, -6), glm::vec3(0, -1, 0)});
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 128 * 128; ++i) {
        const float size = 0.2f + 0.02f * static_cast<float>(i % 7);
        places.push_back(
            {glm::vec3(i % 128 - 64, -1, i / 128 - 64) * 0.7f, static_cast<float>(i % 360), size});
    }
    const auto tiles = std::make_shared<const kiln::CopyTiles>(places);
    for (const uint32_t mesh : {kCube, kSphere}) {
        kiln::RenderScene::CopiedMesh copies;
        copies.places = tiles;
        copies.mesh = mesh;
        (mesh == kCube ? copies.max_distance : copies.min_distance) = 15.0f;
        scene.copies.push_back(copies);
    }
    scene.instances.push_back(
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(200, 0.1f, 200)), kCube,
         0});
    constexpr int kMaps = kiln::kShadowCascades + 6;
    // Chosen by the CPU, and by the GPU.
    for (const uint32_t from : {UINT32_MAX, 0u}) {
        recreate({.shadow_resolution = 512, .hidden_culling_from = from});
        const auto maps = [&] {
            // Until none is waiting.
            do {
                renderer->render(scene);
            } while (!renderer->settled());
            renderer->render(scene);
            CHECK(renderer->drawn_shadow_maps() == 0);
            std::vector<kiln::FloatImage> all;
            for (int i = 0; i < kMaps; ++i) {
                const auto map = renderer->capture("shadow_" + std::to_string(i));
                REQUIRE(map.ok());
                all.push_back(kiln::to_float(map.value()).value());
            }
            return all;
        };
        scene.camera_world[3] = glm::vec4(0, 0.5f, 3, 1);
        maps();
        // Two meters. All maps in every frame would be a thousand.
        uint32_t drawn = 0;
        for (int step = 1; step <= 100; ++step) {
            scene.camera_world[3].x = 0.02f * static_cast<float>(step);
            renderer->render(scene);
            drawn += renderer->drawn_shadow_maps();
        }
        CHECK(drawn > 0);
        CHECK(drawn < 100);
        // Far enough that most trees near the limit have changed over.
        for (int step = 1; step <= 60; ++step) {
            scene.camera_world[3].z = 3.0f - 0.2f * static_cast<float>(step);
            renderer->render(scene);
        }
        const std::vector<kiln::FloatImage> kept = maps();
        recreate({.shadow_resolution = 512, .hidden_culling_from = from});
        const std::vector<kiln::FloatImage> fresh = maps();
        for (size_t i = 0; i < kMaps; ++i) CHECK(kept[i].values == fresh[i].values);
    }
}

TEST_CASE_FIXTURE(Fixture, "lamps out of sight only get new shadow maps when things move there") {
    scene.environment = glm::vec3(0.1f);
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.range = 6.0f;
    scene.lights.push_back({lamp, glm::vec3(0, 3, -6), glm::vec3(0, -1, 0)});
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 64 * 64; ++i) {
        places.push_back(
            {glm::vec3(i % 64 - 32, -1, i / 64 - 32) * 0.7f, static_cast<float>(i % 360), 0.3f});
    }
    const auto tiles = std::make_shared<const kiln::CopyTiles>(places);
    for (const uint32_t mesh : {kCube, kSphere}) {
        kiln::RenderScene::CopiedMesh copies;
        copies.places = tiles;
        copies.mesh = mesh;
        (mesh == kCube ? copies.max_distance : copies.min_distance) = 15.0f;
        scene.copies.push_back(copies);
    }
    scene.instances = {{glm::translate(glm::mat4(1.0f), {0, 1, -6}), kCube, 0}};
    recreate({.shadow_resolution = 512});
    const auto settle = [&] {
        do {
            renderer->render(scene);
        } while (!renderer->settled());
    };
    const auto maps = [&] {
        settle();
        std::vector<kiln::FloatImage> all;
        for (int i = 0; i < 6; ++i) {
            const auto map = renderer->capture("shadow_" + std::to_string(i));
            REQUIRE(map.ok());
            all.push_back(kiln::to_float(map.value()).value());
        }
        return all;
    };
    const glm::mat4 start = glm::translate(glm::mat4(1.0f), {0, 0.5f, 3});
    scene.camera_world = start;
    const std::vector<kiln::FloatImage> first = maps();
    // The camera turns around and walks away. The trees near the lamp change over to the simple
    // version meanwhile, but the maps only change when they look smaller.
    scene.camera_world = glm::rotate(start, glm::pi<float>(), glm::vec3(0, 1, 0));
    uint32_t drawn = 0;
    for (int step = 0; step < 100; ++step) {
        scene.camera_world[3].z += 0.2f;
        renderer->render(scene);
        drawn += renderer->drawn_shadow_maps();
    }
    CHECK(drawn <= 12);
    // Its light can still get to where the camera is, by way of light probes.
    scene.instances[0].world[3].x = 0.5f;
    renderer->render(scene);
    CHECK(renderer->drawn_shadow_maps() > 0);
    renderer->render(scene);
    CHECK(renderer->drawn_shadow_maps() == 0);
    // Everything is right again when it is seen.
    scene.camera_world = start;
    const std::vector<kiln::FloatImage> kept = maps();
    recreate({.shadow_resolution = 512});
    const std::vector<kiln::FloatImage> fresh = maps();
    bool has_changed = false;
    for (size_t i = 0; i < fresh.size(); ++i) {
        CHECK(kept[i].values == fresh[i].values);
        has_changed |= kept[i].values != first[i].values;
    }
    CHECK(has_changed);
}

TEST_CASE_FIXTURE(Fixture, "a large image is blurred at first, and stays so without room") {
    // Stripes of one pixel, which the smaller versions blend to gray.
    constexpr uint32_t kWide = 2048;
    std::vector<uint8_t> pixels;
    for (uint32_t i = 0; i < kWide * kWide; ++i) {
        const uint8_t value = i % 2 == 0 ? 255 : 0;
        pixels.insert(pixels.end(), {value, value, value, 255});
    }
    const auto stripes = kiln::make_texture(kWide, kWide, pixels, kiln::TextureUse::kColor);
    scene.environment = glm::vec3(1.0f);
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.materials[0].textures[kiln::TexturedMaterial::kBaseColor] = stripes;
    // So close that each stripe covers a few pixels of the picture.
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(100.0f)), kCube, 0}};
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 50.4f));
    const auto contrast = [&] {
        const kiln::FloatImage image = kiln::to_float(renderer->capture("hdr").value()).value();
        float low = INFINITY;
        float high = 0.0f;
        for (uint32_t x = 0; x < kSize; ++x) {
            low = std::min(low, image.at(x, kCenter, 1));
            high = std::max(high, image.at(x, kCenter, 1));
        }
        return high / std::max(low, 1e-4f);
    };
    // A software driver counts what other programs leave of the computer's memory.
    const kiln::RendererOptions enough{.images_limit = 1 << 30};
    recreate(enough);
    renderer->render(scene);
    const float whole = contrast();
    CHECK(whole > 3.0f);

    scene.streams = true;
    recreate(enough);
    renderer->render(scene);
    CHECK(contrast() < 1.5f);
    for (int frame = 0; frame < 20; ++frame) renderer->render(scene);
    CHECK(contrast() == doctest::Approx(whole).epsilon(0.05));

    for (const bool streams : {true, false}) {
        scene.streams = streams;
        recreate({.images_limit = 8 << 20});
        for (int frame = 0; frame < 20; ++frame) renderer->render(scene);
        CHECK(contrast() < 1.5f);
    }
}

namespace {

glm::mat4 looking(glm::vec3 direction, glm::vec3 from = glm::vec3(0, 2, 0)) {
    const glm::vec3 up = std::abs(direction.y) > 0.9f ? glm::vec3(0, 0, -1) : glm::vec3(0, 1, 0);
    return glm::inverse(glm::lookAt(from, from + direction, up));
}

}  // namespace

// Neighbors look at different places in the fog. If they do not count the same, that shows.
TEST_CASE_FIXTURE(Fixture, "fog around a lamp has no lines") {
    constexpr uint32_t kWidth = 512;
    auto large = kiln::Renderer::create(*device, kWidth, kWidth, {.antialiasing = false});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    scene.fog.density = 0.05f;
    scene.fog.shafts = 1.0f;
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -8)), glm::vec3(40, 40, 0.1f)),
         kCube, 0}};
    scene.camera_world = glm::mat4(1.0f);
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.intensity = 5.0f;
    lamp.radius = 0.05f;
    lamp.range = 20.0f;
    scene.lights.push_back({lamp, glm::vec3(0, 0, -4), glm::vec3(0, -1, 0)});
    const kiln::FloatImage image = draw("hdr");
    float ripple = 0.0f;
    int count = 0;
    for (uint32_t y = 300; y < 340; ++y) {
        for (uint32_t x = 300; x < 340; ++x, ++count) {
            const float here = image.at(x, y, 0);
            const float beside = 0.5f * (image.at(x - 2, y, 0) + image.at(x + 2, y, 0));
            ripple += std::abs(here - beside) / here;
        }
    }
    CHECK(ripple / static_cast<float>(count) < 0.01f);
}

// Even steps along the way of the camera would only sometimes find the bright fog next to a lamp.
TEST_CASE_FIXTURE(Fixture, "fog next to a lamp has no dots") {
    constexpr uint32_t kWidth = 512;
    constexpr uint32_t kMiddle = kWidth / 2;
    // Antialiasing would hide some of them.
    auto large = kiln::Renderer::create(*device, kWidth, kWidth, {.antialiasing = false});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    scene.fog.density = 0.05f;
    scene.fog.shafts = 1.0f;
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -8)), glm::vec3(40, 40, 0.1f)),
         kCube, 0}};
    scene.camera_world = glm::mat4(1.0f);
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.intensity = 5.0f;
    lamp.radius = 0.05f;
    lamp.range = 20.0f;
    scene.lights.push_back({lamp, glm::vec3(0, 0, -4), glm::vec3(0, -1, 0)});
    const kiln::FloatImage image = draw("hdr");
    // Eight places that are equally far from the lamp are equally bright.
    float uneven = 0.0f;
    int rings = 0;
    for (uint32_t a = 0; a < 3; ++a) {
        for (uint32_t b = a; b < 3; ++b, ++rings) {
            float low = 1e9f;
            float high = 0.0f;
            for (const auto& [x, y] : {std::pair(a, b), std::pair(b, a)}) {
                for (const uint32_t column : {kMiddle + x, kMiddle - 1 - x}) {
                    for (const uint32_t row : {kMiddle + y, kMiddle - 1 - y}) {
                        low = std::min(low, image.at(column, row, 0));
                        high = std::max(high, image.at(column, row, 0));
                    }
                }
            }
            uneven += (high - low) / high;
        }
    }
    CHECK(uneven / static_cast<float>(rings) < 0.2f);
}

// The places that are looked at for a lamp are not reached by steps from the camera, so the fog on
// the way to them is worked out.
TEST_CASE_FIXTURE(Fixture, "fog between the camera and a lamp dims its glow") {
    scene.fog.density = 0.05f;
    scene.fog.shafts = 1.0f;
    // A black floor, with a lamp 2 meters above it, seen from 28 meters above the lamp.
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(40, 0.1f, 40)), kCube, 0}};
    scene.camera_world = looking(glm::vec3(0, -1, 0), glm::vec3(0, 30, 0));
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.intensity = 5.0f;
    lamp.radius = 0.05f;
    lamp.range = 3.0f;
    scene.lights.push_back({lamp, glm::vec3(0, 2, 0), glm::vec3(0, -1, 0)});
    const float even = draw("hdr").at(kCenter, kCenter, 0);
    // As thick at the lamp, but thinner above it, which takes away exp(-0.1) on the way, not
    // exp(-1.4). The fog right above the lamp glows less too, by about a quarter.
    scene.fog.height = 2.0f;
    scene.fog.falloff = 0.5f;
    const float thin_above = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(even / thin_above > std::exp(-1.3f));
    CHECK(even / thin_above < std::exp(-1.3f) / 0.65f);
}

// The soft edge of such a shadow can need more space than there is in any shadow map.
TEST_CASE_FIXTURE(Fixture, "a very wide sun does not shine through a roof") {
    const auto box = [](glm::vec3 center, glm::vec3 size) {
        return glm::scale(glm::translate(glm::mat4(1.0f), center), size);
    };
    scene.instances = {{box({0, -0.05f, 0}, {200, 0.1f, 200}), kCube, 0},
                       {box({0, 12, 0}, {200, 0.1f, 200}), kCube, 0}};
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    sun.intensity = 10.0f;
    sun.shadow_distance = 60.0f;
    for (const float angle : {0.5f, 3.0f, 8.0f}) {
        CAPTURE(angle);
        sun.angle = angle;
        scene.lights = {{sun, glm::vec3(0.0f), glm::normalize(glm::vec3(0.37f, -0.93f, -0.04f))}};
        for (const float turn : {0.0f, 1.1f, 2.5f}) {
            CAPTURE(turn);
            scene.camera_world = looking(
                glm::normalize(glm::vec3(std::sin(turn), -0.5f, std::cos(turn))), {0, 2, 0});
            const kiln::FloatImage image = draw("hdr");
            float brightest = 0.0f;
            // The lower half shows the floor up to a few meters away.
            for (uint32_t y = kCenter; y < kSize; ++y) {
                for (uint32_t x = 0; x < kSize; ++x) {
                    brightest = std::max(brightest, image.at(x, y, 0));
                }
            }
            CHECK(brightest < 0.02f);
        }
    }
}

// The middle of the light is behind the bump then, but not all of it.
TEST_CASE_FIXTURE(Fixture, "rough bumps at the edge of a large light are not too bright") {
    scene.materials[0].base_color = glm::vec3(0.5f);
    scene.materials[0].roughness = 1.0f;
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -1, 0)), glm::vec3(60, 2, 60)),
         kCube, 0}};
    kiln::Light lamp;
    lamp.type = kiln::LightType::kArea;
    lamp.intensity = 100.0f;
    lamp.width = lamp.height = 8.0f;
    lamp.range = 60.0f;
    lamp.shadows = false;
    scene.lights = {{lamp, glm::vec3(0, 6, -2), glm::vec3(0, -1, 0)}};
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -1, -1)), {0, 2, 0});
    auto& image = scene.materials[0].textures[kiln::TexturedMaterial::kNormal];
    const auto seen = [&](float turn, float tilt) {
        const auto byte = [](float value) {
            return static_cast<uint8_t>(std::lround(value * 127.0f + 128.0f));
        };
        image = one_color({byte(std::cos(turn) * std::sin(tilt)),
                           byte(std::sin(turn) * std::sin(tilt)), byte(std::cos(tilt)), 255},
                          kiln::TextureUse::kNormal);
        return draw("hdr").at(kCenter, kCenter, 0);
    };
    const float facing = seen(0.0f, 0.0f);
    CHECK(facing > 0.1f);
    // What faces the light gets the most.
    for (const float turn : {0.0f, 1.5708f, 3.1416f, 4.7124f}) {
        for (const float tilt : {1.3f, 1.45f, 1.55f}) {
            CAPTURE(turn);
            CAPTURE(tilt);
            CHECK(seen(turn, tilt) < facing);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "rough ground between high walls reflects little of the sky") {
    scene.environment = glm::vec3(1.0f);
    scene.occlusion_radius = 0.0f;
    // Only reflections, no light that enters a surface.
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.materials[0].roughness = 0.8f;
    const auto box = [](glm::vec3 center, glm::vec3 size) {
        return glm::scale(glm::translate(glm::mat4(1.0f), center), size);
    };
    scene.instances = {{box({0, -0.5f, 0}, {40, 1, 40}), kCube, 0}};
    scene.probes = {{glm::vec3(0, 2, 0), glm::vec3(3, 5, 10), 1.0f}};
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.6f, -1)), {0, 1.5f, 2});
    const float open = draw("hdr").at(kCenter, kCenter, 0);
    CHECK(open > 0.01f);
    // About a tenth of the sky is left.
    scene.instances.push_back({box({-2, 7.5f, 0}, {1, 15, 40}), kCube, 0});
    scene.instances.push_back({box({2, 7.5f, 0}, {1, 15, 40}), kCube, 0});
    CHECK(draw("hdr").at(kCenter, kCenter, 0) < 0.2f * open);
}

TEST_CASE_FIXTURE(Fixture, "the GPU grows the same on a landscape as the CPU") {
    scene.environment = glm::vec3(0.6f);
    auto land = std::make_shared<kiln::Terrain>();
    land->points = 65;
    land->size = {128, 6, 128};
    for (uint32_t z = 0; z < land->points; ++z) {
        for (uint32_t x = 0; x < land->points; ++x) {
            land->heights.push_back(static_cast<uint16_t>(
                (std::sin(0.4f * static_cast<float>(x)) * std::cos(0.3f * static_cast<float>(z)) +
                 1.0f) *
                30000.0f));
        }
    }
    kiln::measure_patches(*land);
    kiln::CoverMask mask{8, 8, {}};
    for (int i = 0; i < 64; ++i) mask.pixels.push_back(static_cast<uint8_t>(i % 5 * 60));
    kiln::RenderScene::CopiedMesh cover;
    cover.places = std::make_shared<const kiln::CopyTiles>(
        kiln::CopyTiles::grow(land, mask, {1.5f, 0.3f, 0.6f, 60.0f, 7}).value());
    cover.mesh = kCube;
    cover.max_distance = 45.0f;
    cover.casts_shadows = false;
    scene.copies = {cover};
    // Far away, others would remain.
    scene.draws_all = true;
    scene.camera_world = looking(glm::normalize(glm::vec3(0.3f, -0.4f, -1)), {0, 14, 20});
    const kiln::FloatImage grown = still("depth");

    // The same places, but stored.
    std::vector<kiln::Copy> places;
    for (const kiln::CopyTiles::Layer& layer : cover.places->layers()) {
        for (uint32_t i = 0; i < layer.cluster_count * kiln::CopyTiles::kPerCluster; ++i) {
            kiln::Copy copy = cover.places->copy(layer.first_copy + i);
            const glm::vec3 eye(0, 14, 20);
            const float away = glm::distance(copy.position, eye);
            if (copy.size == 0.0f || away >= 45.0f) continue;
            // They get smaller toward the end.
            copy.size *= std::min((45.0f - away) / (0.3f * 45.0f), 1.0f);
            places.push_back(copy);
        }
    }
    CHECK(places.size() > 1000);
    scene.copies[0].places = std::make_shared<const kiln::CopyTiles>(places);
    scene.copies[0].max_distance = 0.0f;
    const kiln::FloatImage stored = still("depth");
    size_t different = 0;
    size_t covered = 0;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            const float a = grown.at(x, y, 0);
            const float b = stored.at(x, y, 0);
            covered += b > 0.0f ? 1 : 0;
            different += std::abs(a - b) > 0.02f * std::max(a, b) ? 1 : 0;
        }
    }
    CHECK(covered > kSize * kSize / 10);
    CHECK(different < kSize * kSize / 50);
}

TEST_CASE_FIXTURE(Fixture,
                  "with little memory, there are fewer copies far away, and none are lost near") {
    scene.environment = glm::vec3(1.0f);
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 256 * 256; ++i) {
        places.push_back({glm::vec3(i % 256 - 128, -2, -i / 256), 0.0f, 0.5f});
    }
    kiln::RenderScene::CopiedMesh copies;
    copies.places = std::make_shared<const kiln::CopyTiles>(places);
    copies.mesh = kCube;
    scene.copies = {copies};
    const auto covered = [&](uint32_t from_row, uint32_t to_row) {
        const kiln::FloatImage image = still("depth");
        size_t count = 0;
        for (uint32_t y = from_row; y < to_row; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) count += image.at(x, y, 0) > 0.0f ? 1 : 0;
        }
        return static_cast<float>(count) / static_cast<float>((to_row - from_row) * kSize);
    };
    const float near_before = covered(kSize * 3 / 4, kSize);
    const float far_before = covered(kSize / 2 + 1, kSize / 2 + 4);
    recreate({.copies_limit = 16 * 1024 * 16});
    CHECK(covered(kSize * 3 / 4, kSize) == doctest::Approx(near_before).epsilon(0.05));
    CHECK(covered(kSize / 2 + 1, kSize / 2 + 4) == doctest::Approx(far_before).epsilon(0.35));
}

TEST_CASE_FIXTURE(Fixture, "everything in the picture is drawn once") {
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    renderer->render(scene);
    CHECK(renderer->shown_triangles() == 12);
    scene.instances.clear();
    kiln::RenderScene::CopiedMesh copies;
    copies.places = std::make_shared<const kiln::CopyTiles>(std::vector<kiln::Copy>(3));
    copies.mesh = kCube;
    scene.copies = {copies};
    renderer->render(scene);
    CHECK(renderer->shown_triangles() == 3 * 12);
}

TEST_CASE_FIXTURE(Fixture, "copies that nobody sees cost next to nothing") {
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 100'000; ++i) places.push_back({glm::vec3(i % 400, 0, i / 400)});
    kiln::RenderScene::CopiedMesh copies;
    copies.places = std::make_shared<const kiln::CopyTiles>(places);
    copies.mesh = kSphere;
    const auto prepare = [&](glm::vec3 where, float most) {
        copies.world = glm::translate(glm::mat4(1.0f), where);
        copies.max_distance = most;
        scene.copies = {copies};
        float fastest = INFINITY;
        // The first frame sends them to the GPU. Others can be slow when the computer is busy.
        for (int frame = 0; frame < 20; ++frame) {
            scene.camera_world[3].x += 0.01f;
            renderer->render(scene);
            if (frame > 0) fastest = std::min(fastest, renderer->timings()[0].cpu_ms);
        }
        return fastest;
    };
    REQUIRE(renderer->timings()[0].pass == std::string("prepare"));
    CHECK(prepare({-200, 0, 10}, 0.0f) < 1.0f);    // behind the camera
    CHECK(prepare({-200, 0, -300}, 1.0f) < 1.0f);  // too far away
    CHECK(renderer->shown_triangles() == 0);
}

TEST_CASE_FIXTURE(Fixture, "a landscape is as high as its image, and casts shadows") {
    // A slope that rises by 1 meter for every meter toward -Z, in patches of every size.
    kiln::Terrain terrain;
    terrain.points = 1025;
    terrain.size = glm::vec3(1024.0f);
    for (uint32_t i = 0; i < terrain.points * terrain.points; ++i) {
        terrain.heights.push_back(
            static_cast<uint16_t>(65535.0f * static_cast<float>(1024 - i / 1025) / 1024.0f));
    }
    kiln::measure_patches(terrain);
    scene.camera_world = glm::mat4(1.0f);
    // The slope goes through the middle of the picture 30 meters away.
    scene.camera.far_plane = 5000.0f;
    kiln::RenderScene::Ground ground;
    ground.world = glm::translate(glm::mat4(1.0f), glm::vec3(0, -512.0f, -30.0f));
    ground.terrain = std::make_shared<const kiln::Terrain>(terrain);
    scene.grounds = {ground};
    scene.environment = glm::vec3(1.0f);
    const kiln::FloatImage depth = still("depth");
    CHECK(depth.at(kCenter, kCenter, 0) == doctest::Approx(30.0f).epsilon(0.02));
    // Lower in the picture it is nearer: where the line of sight and the slope meet.
    const float down = (12.0f - 0.5f) / static_cast<float>(kCenter) *
                       std::tan(glm::radians(scene.camera.fov) * 0.5f);
    CHECK(depth.at(kCenter, kCenter + 11, 0) ==
          doctest::Approx(30.0f / (1.0f + down)).epsilon(0.02));
    const kiln::FloatImage normal = still("normal");
    CHECK(normal.at(kCenter, kCenter, 1) == doctest::Approx(std::sqrt(0.5f)).epsilon(0.01));
    CHECK(normal.at(kCenter, kCenter, 2) == doctest::Approx(std::sqrt(0.5f)).epsilon(0.01));
    const auto picked = kiln::pick_entity(scene, glm::vec2(100), glm::vec2(50));
    REQUIRE(picked);
    CHECK(picked->distance == doctest::Approx(30.0f).epsilon(0.001));

    // Light from behind the slope.
    kiln::Light sun;
    sun.intensity = 3.0f;
    scene.environment = glm::vec3(0.0f);
    scene.lights.push_back({sun, glm::vec3(0), glm::normalize(glm::vec3(0, -1, -0.5f))});
    CHECK(still("hdr").at(kCenter, kCenter, 0) > 0.1f);
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, 20, -20}), glm::vec3(60, 1, 60)), kCube,
         0}};
    CHECK(still("hdr").at(kCenter, kCenter, 0) < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "a shader of the game changes surfaces, with parameters") {
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.materials.resize(2);
    scene.materials[0].custom = shader_from(R"(
uniform float power = 1.0;
uniform float edge = 0.0;
void surface(inout Surface surface, Place at) {
    surface.emissive = vec3(power, at.time, at.local.z);
    if (at.local.x > edge) surface.base_color.a = 0.0;
})");
    scene.materials[0].custom_values = scene.materials[0].custom->values({{"power", 3.0f}});
    scene.time = 2.0f;
    const auto check = [&] {
        const kiln::FloatImage hdr = draw("hdr");
        CHECK(hdr.at(kCenter - 6, kCenter, 0) == doctest::Approx(3.0).epsilon(0.01));
        CHECK(hdr.at(kCenter - 6, kCenter, 1) == doctest::Approx(2.0).epsilon(0.01));
        CHECK(hdr.at(kCenter - 6, kCenter, 2) == doctest::Approx(0.5).epsilon(0.01));
        return hdr.at(kCenter + 6, kCenter, 0);
    };
    CHECK(check() == doctest::Approx(3.0).epsilon(0.01));  // solid things ignore the opacity
    scene.materials[0].transparency = kiln::Transparency::kCutout;
    CHECK(check() == 0.0f);
    scene.materials[0].transparency = kiln::Transparency::kFade;
    check();
    // Another material without the shader looks as always, also next to it.
    scene.materials[0].transparency = kiln::Transparency::kNone;
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {1.2f, 0, 0}), kCube, 1});
    check();
    CHECK(draw("hdr").at(kCenter + 22, kCenter, 0) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture, "a shader of the game moves vertices, their shadows, and the culling") {
    scene.materials.resize(2);
    scene.materials[1].custom = shader_from(R"(
uniform float height = 0.0;
void vertex(inout vec3 position, inout vec3 normal, Place at) {
    position.x += height;
})");
    // It is beside the picture, and its shader brings it to the middle.
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {-9, 0, 0}), kCube, 1});
    CHECK(draw("depth").at(kCenter, kCenter, 0) == 0.0f);
    scene.materials[1].custom_values = scene.materials[1].custom->values({{"height", 9.0f}});
    scene.materials[1].reach = 9.0f;
    CHECK(draw("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.0001));

    // Light from the camera, and a wall behind. The shadow follows.
    glm::mat4 wall = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {1, 0, 0});
    wall[3] = glm::vec4(0, 0, -2, 1);
    wall = glm::scale(wall, glm::vec3(20.0f));
    scene.instances.push_back({wall, kPlane, 0});
    kiln::Light light;
    light.type = kiln::LightType::kDirectional;
    scene.lights.push_back({light, glm::vec3(0), glm::normalize(glm::vec3(1, 0, -1))});
    const kiln::FloatImage hdr = draw("hdr");
    CHECK(hdr.at(kSize - 8, kCenter, 0) < 0.3f * hdr.at(8, kCenter, 0));
}

TEST_CASE_FIXTURE(Fixture, "things that a shader moves leave no trail") {
    scene.materials[0].emissive = glm::vec3(1.0f);
    scene.materials[0].reach = 5.0f;
    scene.materials[0].custom = shader_from(R"(
void vertex(inout vec3 position, inout vec3 normal, Place at) {
    position.x += at.time;
})");
    scene.instances.push_back({glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)), kCube, 0});
    scene.instances[0].id = 1;
    recreate({.antialiasing = true, .reflections = false, .render_scale = 1.0f});
    scene.time = -1.0f;
    for (int i = 0; i < 40; ++i) {
        scene.time += 0.025f;
        renderer->render(scene);
    }
    const kiln::FloatImage hdr = kiln::to_float(renderer->capture("hdr").value()).value();
    CHECK(hdr.at(kCenter, kCenter, 0) > 0.9f);
    CHECK(hdr.at(kCenter - 6, kCenter, 0) < 0.02f);
}

TEST_CASE_FIXTURE(Fixture, "a shader of the game changes the finished picture") {
    scene.materials[0].emissive = glm::vec3(0.5f);
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    const kiln::FloatImage before = draw("final");
    scene.picture_shader = shader_from(R"(
uniform float strength = 1.0;
vec3 picture(vec2 uv) {
    if (uv.x > 0.5) return seen(uv);
    return vec3(strength, distance_at(uv) < 3.0 ? 1.0 : 0.0, 0.0);
})");
    scene.picture_values = scene.picture_shader->values({{"strength", 0.0f}});
    const kiln::FloatImage after = draw("final");
    CHECK(after.at(kCenter + 6, kCenter, 0) == before.at(kCenter + 6, kCenter, 0));
    CHECK(after.at(kCenter - 6, kCenter, 0) == 0.0f);
    CHECK(after.at(kCenter - 6, kCenter, 1) == 1.0f);
    CHECK(after.at(2, 2, 1) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture, "decals change what is in their box") {
    // A cube in front of a wall, and a decal that shines on both from the camera.
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.instances.push_back(
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, 0, -1}), {9, 9, 0.1f}), kCube, 0});
    scene.materials.resize(3);
    scene.materials[1].base_color = glm::vec3(0.0f, 0.5f, 0.0f);
    scene.materials[1].emissive = glm::vec3(0.0f, 2.0f, 0.0f);
    scene.materials[1].roughness = 1.0f;
    scene.materials[2].emissive = glm::vec3(3.0f, 0.0f, 0.0f);
    kiln::RenderScene::DecalPlace decal;
    decal.world =
        glm::scale(glm::translate(glm::mat4(1.0f), {0.25f, 0.25f, 0.5f}), {0.5f, 0.5f, 0.2f});
    decal.material = 1;
    scene.decals.push_back(decal);
    const auto pixel = [&](const kiln::FloatImage& image, uint32_t x, uint32_t y) {
        return glm::vec3(image.at(x, y, 0), image.at(x, y, 1), image.at(x, y, 2));
    };
    const auto at_middle = [&](const kiln::FloatImage& image) {
        return pixel(image, kCenter + 5, kCenter - 5);
    };
    kiln::FloatImage hdr = draw("hdr");
    CHECK(at_middle(hdr) == glm::vec3(0.0f, 2.0f, 0.0f));
    CHECK(pixel(hdr, kCenter - 5, kCenter - 5) == glm::vec3(0.0f));  // to the left of it
    CHECK(pixel(hdr, kCenter + 5, kCenter + 5) == glm::vec3(0.0f));  // below
    CHECK(draw("albedo").at(kCenter + 5, kCenter - 5, 0) == 0.0f);
    CHECK(draw("normal").at(kCenter + 5, kCenter - 5, 3) == doctest::Approx(1.0));

    // One above the other, by their place in the list, and half visible.
    scene.decals.push_back(decal);
    scene.decals[1].material = 2;
    scene.decals[1].opacity = 0.5f;
    CHECK(at_middle(draw("hdr")).r == doctest::Approx(1.5).epsilon(0.01));
    CHECK(at_middle(draw("hdr")).g == doctest::Approx(1.0).epsilon(0.01));
    std::swap(scene.decals[0], scene.decals[1]);
    CHECK(at_middle(draw("hdr")) == glm::vec3(0.0f, 2.0f, 0.0f));

    // Not on things that show none, and not on surfaces that are turned away.
    scene.instances[0].decals = false;
    CHECK(at_middle(draw("hdr")) == glm::vec3(0.0f));
    scene.instances[0].decals = true;
    scene.decals.resize(1);
    scene.decals[0].material = 1;
    scene.decals[0].opacity = 1.0f;
    scene.decals[0].world =
        glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), {0.25f, 0.25f, 0.5f}),
                               glm::radians(80.0f), {0, 1, 0}),
                   glm::vec3(0.5f));
    CHECK(at_middle(draw("hdr")) == glm::vec3(0.0f));
}

TEST_CASE_FIXTURE(Fixture, "more decals than one set holds") {
    scene.instances.push_back({glm::scale(glm::mat4(1.0f), {9, 9, 1}), kCube, 0});
    scene.materials.resize(2);
    scene.materials[1].emissive = glm::vec3(1.0f);
    for (int i = 0; i < 100; ++i) {
        const glm::vec3 place(-1.0f + 0.22f * static_cast<float>(i % 10),
                              -1.0f + 0.22f * static_cast<float>(i / 10), 0.5f);
        scene.decals.push_back(
            {glm::scale(glm::translate(glm::mat4(1.0f), place), glm::vec3(0.2f)), 1, 1.0f, 70.0f});
    }
    const kiln::FloatImage hdr = draw("hdr");
    // The middle of each one glows. 64 pixels show 2.89 meters.
    for (const kiln::RenderScene::DecalPlace& decal : scene.decals) {
        const glm::vec2 place = glm::vec2(decal.world[3]) * (64.0f / 2.89f) + 32.0f;
        CAPTURE(place.x);
        CAPTURE(place.y);
        CHECK(hdr.at(static_cast<uint32_t>(place.x), static_cast<uint32_t>(64.0f - place.y), 0) ==
              1.0f);
    }
}

TEST_CASE_FIXTURE(Fixture, "surfaces with a finish neither gain nor lose energy") {
    scene.environment = glm::vec3(0.5f);
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    kiln::Material& material = scene.materials[0];
    material.base_color = glm::vec3(1.0f);
    using kiln::Finish;
    for (const Finish finish :
         {Finish::kClearCoat, Finish::kSkin, Finish::kCloth, Finish::kBrushed}) {
        for (const float metallic : {0.0f, 1.0f}) {
            for (const float roughness : {0.1f, 0.5f, 1.0f}) {
                for (const float strength : {0.5f, 1.0f}) {
                    CAPTURE(static_cast<int>(finish));
                    CAPTURE(metallic);
                    CAPTURE(roughness);
                    CAPTURE(strength);
                    material.finish = finish;
                    material.metallic = metallic;
                    material.roughness = 0.5f;
                    material.finish_strength = strength;
                    material.finish_roughness = roughness;
                    const kiln::FloatImage hdr = draw("hdr");
                    float lowest = 1.0f;
                    float highest = 0.0f;
                    for (uint32_t y = 0; y < kSize; ++y) {
                        for (uint32_t x = 0; x < kSize; ++x) {
                            lowest = std::min(lowest, hdr.at(x, y, 0));
                            highest = std::max(highest, hdr.at(x, y, 0));
                        }
                    }
                    CHECK(lowest == doctest::Approx(0.5).epsilon(0.02));
                    CHECK(highest == doctest::Approx(0.5).epsilon(0.02));
                }
            }
        }
    }
}

// Light can go both ways, so what reaches the camera from lamps all around is what a lamp at the
// camera would send all around.
TEST_CASE_FIXTURE(Fixture, "a finish gives off no more light than it gets from a lamp") {
    glm::mat4 flat(1.0f);
    flat[0] *= 20.0f;
    flat[1] = glm::vec4(0, 0, 1, 0);
    flat[2] = glm::vec4(0, -20, 0, 0);
    scene.instances.push_back({flat, kPlane, 0});
    scene.lights.resize(1);
    scene.lights[0].light.type = kiln::LightType::kDirectional;
    scene.lights[0].light.intensity = 1.0f;
    scene.lights[0].light.shadows = false;
    kiln::Material& material = scene.materials[0];
    material.base_color = glm::vec3(1.0f);
    material.roughness = 0.6f;
    const auto reflected = [&] {
        float sum = 0.0f;
        constexpr int kSteps = 12;
        for (int i = 0; i < kSteps; ++i) {
            for (int j = 0; j < kSteps; ++j) {
                // Evenly spread by the light that reaches the surface.
                const float sine = std::sqrt((static_cast<float>(i) + 0.5f) / kSteps);
                const float angle = (static_cast<float>(j) + 0.5f) / kSteps * glm::two_pi<float>();
                const glm::vec3 to_lamp(sine * std::cos(angle), sine * std::sin(angle),
                                        std::sqrt(1.0f - sine * sine));
                scene.lights[0].direction = -to_lamp;
                sum += draw("hdr").at(kCenter, kCenter, 0) / to_lamp.z;
            }
        }
        return sum / (kSteps * kSteps);
    };
    const float plain = reflected();
    using kiln::Finish;
    for (const Finish finish :
         {Finish::kClearCoat, Finish::kSkin, Finish::kCloth, Finish::kBrushed}) {
        CAPTURE(static_cast<int>(finish));
        material.finish = finish;
        material.finish_roughness = 0.4f;
        // At full strength, highlights are too narrow for this many lamps.
        material.finish_strength = finish == Finish::kBrushed ? 0.5f : 1.0f;
        material.metallic = finish == Finish::kBrushed ? 1.0f : 0.0f;
        const float with_finish = reflected();
        CHECK(with_finish < plain * 1.05f);
        CHECK(with_finish > plain * 0.8f);
    }
}

TEST_CASE_FIXTURE(Fixture, "each finish has its own look") {
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    sun.intensity = 3.0f;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::vec3(0, 0, -1)});
    kiln::Material& material = scene.materials[0];
    material.base_color = glm::vec3(0.5f);
    material.roughness = 0.7f;
    using kiln::Finish;
    // The sphere has a radius of 0.5, which is 9.5 pixels.
    constexpr uint32_t kEdge = kCenter + 8;
    const kiln::FloatImage plain = draw("hdr");
    CHECK(plain.at(kEdge, kCenter, 0) == doctest::Approx(plain.at(kCenter, kEdge, 0)).epsilon(0.1));

    material.finish = Finish::kClearCoat;
    material.finish_roughness = 0.2f;
    const kiln::FloatImage coat = draw("hdr");
    CHECK(coat.at(kCenter, kCenter, 0) > plain.at(kCenter, kCenter, 0) * 1.5f);
    CHECK(coat.at(kEdge, kCenter, 0) < plain.at(kEdge, kCenter, 0));

    material.finish = Finish::kCloth;
    material.finish_roughness = 0.3f;
    const kiln::FloatImage cloth = draw("hdr");
    CHECK(cloth.at(kCenter, kCenter, 0) < plain.at(kCenter, kCenter, 0) * 1.02f);
    CHECK(cloth.at(kEdge, kCenter, 0) > plain.at(kEdge, kCenter, 0) * 1.1f);

    // The scratches run around the sphere, so its highlight is taller than it is wide.
    material.finish = Finish::kBrushed;
    material.metallic = 1.0f;
    material.roughness = 0.5f;
    const kiln::FloatImage brushed = draw("hdr");
    CHECK(brushed.at(kCenter, kCenter + 5, 0) > brushed.at(kCenter + 5, kCenter, 0) * 3.0f);
}

TEST_CASE_FIXTURE(Fixture, "light spreads in skin, and red light the farthest") {
    // A wall that is lit on its left half.
    glm::mat4 wall(1.0f);
    wall[2][2] = 0.01f;
    scene.instances.push_back({wall, kCube, 0});
    scene.camera_world[3].z = 1.0f;
    glm::mat4 shade(1.0f);
    shade[3] = glm::vec4(0.5f, 0, 1.6f, 1);
    scene.instances.push_back({shade, kCube, 0});
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    sun.intensity = 3.0f;
    scene.lights.push_back({sun, glm::vec3(0.0f), glm::vec3(0, 0, -1)});
    kiln::Material& material = scene.materials[0];
    material.base_color = glm::vec3(0.8f);
    const kiln::FloatImage plain = draw("hdr");
    REQUIRE(plain.at(kCenter - 20, kCenter, 0) > 0.1f);
    CHECK(plain.at(kCenter + 3, kCenter, 0) < 0.01f);
    material.finish = kiln::Finish::kSkin;
    material.spread = 0.1f;
    const kiln::FloatImage skin = draw("hdr");
    CHECK(skin.at(kCenter + 3, kCenter, 0) > 0.01f);
    CHECK(skin.at(kCenter + 3, kCenter, 0) > skin.at(kCenter + 3, kCenter, 1) * 1.3f);
    CHECK(skin.at(kCenter + 3, kCenter, 1) > skin.at(kCenter + 3, kCenter, 2));
    // Far from the shadow, nothing changes.
    CHECK(skin.at(kCenter - 20, kCenter, 0) ==
          doctest::Approx(plain.at(kCenter - 20, kCenter, 0)).epsilon(0.05));
    // Without any of the finish, all is as before.
    material.finish_strength = 0.0f;
    CHECK(draw("hdr").at(kCenter + 3, kCenter, 0) < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "a game's own shader keeps the finish of its material") {
    scene.environment = glm::vec3(0.0f);
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    scene.lights.push_back({kiln::Light{}, glm::vec3(0.0f), glm::vec3(0, 0, -1)});
    scene.lights[0].light.type = kiln::LightType::kDirectional;
    kiln::TexturedMaterial& material = scene.materials[0];
    material.roughness = 0.7f;
    material.finish = kiln::Finish::kClearCoat;
    const float expected = draw("hdr").at(kCenter, kCenter, 0);
    material.custom = shader_from("void surface(inout Surface surface, Place at) {}\n");
    CHECK(draw("hdr").at(kCenter, kCenter, 0) == doctest::Approx(expected));
}

TEST_CASE_FIXTURE(Fixture, "glass bends what is behind it, like a lens or like a pane") {
    // Behind the glass, the left half is red and the right half is green.
    scene.materials.resize(3);
    scene.materials[0].transparency = kiln::Transparency::kGlass;
    scene.materials[0].opacity = 0.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[0].thickness = 1.0f;
    scene.materials[1].base_color = scene.materials[2].base_color = glm::vec3(0.0f);
    scene.materials[1].emissive = glm::vec3(1, 0, 0);
    scene.materials[2].emissive = glm::vec3(0, 1, 0);
    glm::mat4 half(4.0f);
    half[3] = glm::vec4(-2, 0, -4, 1);
    scene.instances.push_back({half, kCube, 1});
    half[3].x = 2.0f;
    scene.instances.push_back({half, kCube, 2});
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    const kiln::FloatImage plain = draw("hdr");
    CHECK(plain.at(kCenter - 4, kCenter, 0) > 0.8f);
    CHECK(plain.at(kCenter - 4, kCenter, 1) < 0.05f);

    // A ball turns the picture around. Beside it, nothing changes.
    scene.materials[0].refraction = 1.5f;
    const kiln::FloatImage ball = draw("hdr");
    CHECK(ball.at(kCenter - 4, kCenter, 0) < 0.05f);
    CHECK(ball.at(kCenter - 4, kCenter, 1) > 0.8f);
    CHECK(ball.at(kCenter + 4, kCenter, 0) > 0.8f);
    CHECK(ball.at(8, kCenter, 0) == doctest::Approx(plain.at(8, kCenter, 0)).epsilon(0.001));

    // A pane that is seen straight does nothing but reflect a little.
    glm::mat4 flat(1.0f);
    flat[2][2] = 0.1f;
    scene.instances.back() = {flat, kCube, 0};
    scene.materials[0].thickness = 0.1f;
    const kiln::FloatImage pane = draw("hdr");
    CHECK(pane.at(kCenter - 4, kCenter, 0) == doctest::Approx(0.96).epsilon(0.02));
    CHECK(pane.at(kCenter - 4, kCenter, 1) < 0.05f);

    // Turned by 45 degrees, it moves what is behind by a third of its thickness, or 2 pixels.
    flat = glm::rotate(glm::mat4(1.0f), glm::radians(45.0f), glm::vec3(0, 1, 0));
    flat[2] *= 0.6f;
    scene.instances.back() = {flat, kCube, 0};
    scene.materials[0].thickness = 0.6f;
    const kiln::FloatImage turned = draw("hdr");
    const bool left = turned.at(kCenter - 1, kCenter, 1) > 0.5f;
    const bool right = turned.at(kCenter + 1, kCenter, 0) > 0.5f;
    CHECK(left != right);

    // Rough glass mixes both sides. Tinted glass takes away the other colors.
    scene.instances.back() = {glm::mat4(1.0f), kCube, 0};
    scene.materials[0].thickness = 0.1f;
    scene.materials[0].roughness = 0.6f;
    const kiln::FloatImage rough = draw("hdr");
    CHECK(rough.at(kCenter - 2, kCenter, 0) > 0.2f);
    CHECK(rough.at(kCenter - 2, kCenter, 1) > 0.1f);
    scene.materials[0].opacity = 1.0f;
    scene.materials[0].base_color = glm::vec3(1, 0, 0);
    const kiln::FloatImage tinted = draw("hdr");
    CHECK(tinted.at(kCenter - 2, kCenter, 0) > 0.2f);
    CHECK(tinted.at(kCenter - 2, kCenter, 1) < 0.05f);
}

namespace {

constexpr float kStripe = 0.6f;

bool is_red(float x) {
    return static_cast<int>(std::floor(x / kStripe)) % 2 == 0;
}

// A wall with red and green stripes, 2 meters behind the origin.
void add_striped_wall(kiln::RenderScene& scene) {
    scene.materials.resize(3);
    scene.materials[1].base_color = scene.materials[2].base_color = glm::vec3(0.0f);
    scene.materials[1].emissive = glm::vec3(1, 0, 0);
    scene.materials[2].emissive = glm::vec3(0, 1, 0);
    for (int i = -8; i < 8; ++i) {
        const float middle = (static_cast<float>(i) + 0.5f) * kStripe;
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(middle, 0, -2.5f));
        scene.instances.push_back(
            {glm::scale(place, glm::vec3(kStripe, 8, 1)), kCube, is_red(middle) ? 1u : 2u});
    }
}

// Where the light that reaches the camera of the fixture from this direction comes from, on that
// wall. It goes through an ellipsoid around the origin. Nothing if it misses, or does not get out.
std::optional<glm::vec2> through_ellipsoid(glm::vec3 direction, glm::vec3 radii, float index) {
    glm::vec3 from(0, 0, 3);
    for (const bool entering : {true, false}) {
        // In a space where it is a ball with a radius of 1.
        const glm::vec3 o = from / radii;
        const glm::vec3 d = direction / radii;
        const float a = glm::dot(d, d);
        const float b = glm::dot(o, d);
        const float root = b * b - a * (glm::dot(o, o) - 1.0f);
        if (root <= 0.0f) return std::nullopt;
        from += direction * ((-b + (entering ? -1.0f : 1.0f) * std::sqrt(root)) / a);
        const glm::vec3 normal = glm::normalize(from / radii / radii);
        direction =
            glm::refract(direction, entering ? normal : -normal, entering ? 1.0f / index : index);
        if (glm::dot(direction, direction) < 0.5f) return std::nullopt;
    }
    if (direction.z > -0.1f) return std::nullopt;
    return glm::vec2(from + direction * ((-2.0f - from.z) / direction.z));
}

}  // namespace

TEST_CASE_FIXTURE(Fixture, "glass of any shape bends light like the real one") {
    constexpr float kIndex = 1.45f;
    add_striped_wall(scene);
    scene.materials[0].transparency = kiln::Transparency::kGlass;
    scene.materials[0].opacity = 0.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[0].refraction = kIndex;
    scene.materials[0].thickness = 1.0f;
    scene.instances.push_back({glm::mat4(1.0f), kSphere, 0});
    for (const glm::vec3 radii : {glm::vec3(0.7f), glm::vec3(0.6f, 0.9f, 1.0f),
                                  glm::vec3(0.9f, 0.7f, 0.2f), glm::vec3(1.0f, 0.5f, 0.6f)}) {
        CAPTURE(radii.x);
        CAPTURE(radii.z);
        scene.instances.back().world = glm::scale(glm::mat4(1.0f), radii * 2.0f);
        const kiln::FloatImage seen = draw("hdr");
        const auto trace = [&](uint32_t x, uint32_t y) {
            const glm::vec2 off =
                ((glm::vec2(x, y) + 0.5f) / (0.5f * kSize) - 1.0f) * std::tan(glm::radians(30.0f));
            return through_ellipsoid(glm::normalize(glm::vec3(off.x, -off.y, -1.0f)), radii,
                                     kIndex);
        };
        int count = 0;
        int right = 0;
        for (uint32_t y = 0; y < kSize - 1; ++y) {
            for (uint32_t x = 0; x < kSize - 1; ++x) {
                const auto hit = trace(x, y);
                const auto beside = trace(x + 1, y);
                const auto below = trace(x, y + 1);
                if (!hit || !beside || !below) continue;
                // Only where a pixel shows one stripe, and nothing from beside the screen.
                const float into_stripe = hit->x / kStripe - std::floor(hit->x / kStripe);
                if (std::abs(into_stripe - 0.5f) > 0.25f) continue;
                if (glm::distance(*hit, *beside) + glm::distance(*hit, *below) > 0.4f) continue;
                if (std::max(std::abs(hit->x), std::abs(hit->y)) > 2.7f) continue;
                ++count;
                if ((seen.at(x, y, 0) > seen.at(x, y, 1)) == is_red(hit->x)) ++right;
            }
        }
        CHECK(count > 100);
        CHECK(right > count * 0.97);
    }
}

TEST_CASE_FIXTURE(Fixture, "glass shows what is on the other side of a split picture") {
    add_striped_wall(scene);
    auto other = std::make_shared<kiln::RenderScene>(scene);
    scene.materials[0].transparency = kiln::Transparency::kGlass;
    scene.materials[0].opacity = 0.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[0].refraction = 1.5f;
    scene.materials[0].thickness = 1.0f;
    scene.instances.push_back({glm::mat4(1.6f), kSphere, 0});
    scene.instances.back().world[3] = glm::vec4(0.7f, 0.0f, 0.0f, 1.0f);
    const kiln::FloatImage alone = draw("final");
    kiln::Compare settings;
    settings.split = 0.7f;
    settings.line = 0.0f;
    settings.angle = 0.0f;
    scene.comparison = {settings, other};
    const kiln::FloatImage both = draw("final");
    // The ball turns the picture around, so its right half shows what is left of the line.
    for (uint32_t x = kSize * 7 / 10 + 1; x < kSize; ++x) {
        CAPTURE(x);
        for (const uint32_t channel : {0u, 1u}) {
            CHECK(both.at(x, kCenter, channel) ==
                  doctest::Approx(alone.at(x, kCenter, channel)).epsilon(0.03));
        }
    }
}

TEST_CASE_FIXTURE(Fixture,
                  "see-through things show behind glass that bends, and hide its picture") {
    scene.environment = glm::vec3(0.5f);
    scene.materials.resize(2);
    scene.materials[0].transparency = kiln::Transparency::kGlass;
    scene.materials[0].opacity = 0.0f;
    scene.materials[0].thickness = 0.1f;
    scene.materials[1].transparency = kiln::Transparency::kFade;
    scene.materials[1].base_color = glm::vec3(0.0f);
    scene.materials[1].emissive = glm::vec3(0, 0.5f, 0);
    scene.materials[1].opacity = 0.99f;
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {0, 0, -2}), kCube, 1});
    const kiln::FloatImage plain = draw("hdr");
    scene.materials[0].refraction = 1.5f;
    const kiln::FloatImage bent = draw("hdr");
    for (const uint32_t channel : {0u, 1u, 2u}) {
        CAPTURE(channel);
        CHECK(bent.at(kCenter, kCenter, channel) ==
              doctest::Approx(plain.at(kCenter, kCenter, channel)).epsilon(0.03));
        CHECK(bent.at(2, 2, channel) == doctest::Approx(0.5).epsilon(0.001));
    }
}

// Straight down from above, with the camera's up toward -Z.
static glm::mat4 looking_down(float height) {
    return glm::inverse(glm::lookAt(glm::vec3(0, height, 0), glm::vec3(0), glm::vec3(0, 0, -1)));
}

TEST_CASE_FIXTURE(Fixture, "the waves on the screen are the ones that scripts know") {
    kiln::Water water;
    water.width = water.length = 400.0f;
    water.wind = 12.0f;
    water.fetch = 5000.0f;
    water.direction = 30.0f;
    // The middle is somewhere else, and turned.
    const glm::mat4 entity = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(20, 1, -7)),
                                         glm::radians(40.0f), glm::vec3(0, 1, 0));
    const kiln::WaveSet waves = kiln::make_waves(water);
    REQUIRE(waves.typical_height > 0.1f);
    scene.waters = {{kiln::water_place(entity), water}};
    constexpr float kHeight = 12.0f;
    scene.camera_world = looking_down(kHeight);
    const float half_width = std::tan(glm::radians(scene.camera.fov) * 0.5f);
    for (const double time : {0.0, 3.7, 5000.25}) {
        CAPTURE(time);
        scene.time = time;
        const kiln::FloatImage depth = draw("depth");
        double difference = 0.0;
        double height = 0.0;
        for (uint32_t y = 2; y < kSize; y += 5) {
            for (uint32_t x = 2; x < kSize; x += 5) {
                const float away = depth.at(x, y, 0);
                const glm::vec2 off =
                    (2.0f * (glm::vec2(x, y) + 0.5f) / static_cast<float>(kSize) - 1.0f) *
                    half_width * away;
                const glm::vec3 seen(off.x, kHeight - away, off.y);
                const glm::vec3 local(glm::inverse(scene.waters[0].place) * glm::vec4(seen, 1.0f));
                const float expected =
                    kiln::waves_at(water, waves, {local.x, local.z}, time).height;
                difference =
                    std::max(difference, static_cast<double>(std::abs(expected - local.y)));
                height = std::max(height, static_cast<double>(std::abs(expected)));
            }
        }
        CHECK(height > 0.15);
        CHECK(difference < 0.04);
    }
}

TEST_CASE_FIXTURE(Fixture, "waves break in strong wind, whatever was drawn before") {
    scene.environment = glm::vec3(1.0f);
    kiln::Water water;
    water.width = water.length = 2000.0f;
    water.fetch = 40000.0f;
    water.color = {0.0f, 0.05f, 0.1f};
    scene.camera_world = looking_down(60.0f);
    const auto draw_sea = [&](float wind, float foam, double time) {
        water.wind = wind;
        water.foam = foam;
        scene.waters = {{glm::mat4(1.0f), water}};
        scene.time = time;
        return draw("hdr");
    };
    // Only foam is about as bright as the sky.
    const auto white_in = [&](const kiln::FloatImage& image) {
        uint32_t white = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) white += image.at(x, y, 0) > 0.3f ? 1 : 0;
        }
        return static_cast<float>(white) / static_cast<float>(kSize * kSize);
    };
    const kiln::FloatImage storm = draw_sea(18.0f, 1.0f, 10.0);
    const float white = white_in(storm);
    CHECK(white > 0.005f);
    CHECK(white < 0.3f);
    CHECK(white_in(draw_sea(18.0f, 0.0f, 10.0)) == 0.0f);
    CHECK(white_in(draw_sea(4.0f, 1.0f, 10.0)) < 0.001f);
    draw_sea(18.0f, 1.0f, 3.0);
    const kiln::FloatImage again = draw_sea(18.0f, 1.0f, 10.0);
    float difference = 0.0f;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            difference = std::max(difference, std::abs(again.at(x, y, 0) - storm.at(x, y, 0)));
        }
    }
    CHECK(difference < 1e-3f);
}

TEST_CASE_FIXTURE(Fixture, "deep water hides the ground, and clear water does not") {
    scene.environment = glm::vec3(1.0f);
    scene.materials[0].base_color = {1.0f, 0.2f, 0.1f};
    kiln::Water water;
    water.width = water.length = 30.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = {0.0f, 0.2f, 0.4f};
    scene.camera_world = looking_down(3.0f);
    const auto color_of = [&](float ground, float clarity) {
        scene.instances = {{glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, ground, 0)),
                                       glm::vec3(60, 1, 60)),
                            kCube, 0}};
        water.clarity = clarity;
        scene.waters = {{glm::mat4(1.0f), water}};
        const kiln::FloatImage image = draw("hdr");
        return glm::vec3(image.at(kCenter, kCenter, 0), image.at(kCenter, kCenter, 1),
                         image.at(kCenter, kCenter, 2));
    };
    const glm::vec3 dry = color_of(0.5f, 5.0f);
    CHECK(dry.r > 4.0f * dry.b);
    const glm::vec3 shallow = color_of(-0.55f, 20.0f);
    CHECK(shallow.r > 0.8f * dry.r);
    const glm::vec3 deep = color_of(-10.0f, 5.0f);
    // Only its own color, and the reflection of the sky.
    CHECK(deep.b == doctest::Approx(0.4 + 0.02).epsilon(0.05));
    CHECK(deep.r < 0.05f);
    // Seen from below the surface, everything far away has that color too.
    water.clarity = 1.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, -1, 0));
    const kiln::FloatImage inside = draw("hdr");
    CHECK(inside.at(kCenter, kSize - 4, 2) > 5.0f * inside.at(kCenter, kSize - 4, 0));
    CHECK(inside.at(kCenter, kSize - 4, 2) > 0.1f);
}

TEST_CASE_FIXTURE(Fixture, "poured water fills a basin, and colors what is below it") {
    scene.environment = glm::vec3(1.0f);
    scene.materials[0].base_color = {1.0f, 0.2f, 0.1f};
    const auto add_box = [&](glm::vec3 center, glm::vec3 size) {
        kiln::RenderScene::FluidBody body;
        body.place = glm::translate(glm::mat4(1.0f), center);
        body.half = 0.5f * size;
        body.id = scene.fluid_bodies.size() + 1;
        scene.fluid_bodies.push_back(body);
        scene.instances.push_back({glm::scale(body.place, size), kCube, 0});
    };
    scene.instances.clear();
    add_box({0, -0.5f, 0}, {3, 1, 3});
    add_box({-0.75f, 0.25f, 0}, {0.5f, 0.5f, 2});
    add_box({0.75f, 0.25f, 0}, {0.5f, 0.5f, 2});
    add_box({0, 0.25f, -0.75f}, {1, 0.5f, 0.5f});
    add_box({0, 0.25f, 0.75f}, {1, 0.5f, 0.5f});
    kiln::RenderScene::FluidPlace place;
    place.center = {0, 0.5f, 0};
    place.fluid.size = {1.6f, 1.4f, 1.6f};
    place.fluid.detail = 0.06f;
    place.fluid.count = 20000;
    place.fluid.color = {0.0f, 0.2f, 0.4f};
    place.fluid.clarity = 0.3f;
    place.fluid.foam = 0.0f;
    place.id = 1;
    scene.fluids = {place};
    kiln::RenderScene::FluidSourcePlace source;
    source.place = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.3f, 0.9f, 0.3f)),
                               glm::radians(-90.0f), glm::vec3(1, 0, 0));
    source.source.flow = 100.0f;
    scene.camera_world = looking_down(3.0f);
    scene.time = 1.0;
    const auto color = [&] {
        const kiln::FloatImage image = draw("hdr");
        return glm::vec3(image.at(kCenter, kCenter, 0), image.at(kCenter, kCenter, 1),
                         image.at(kCenter, kCenter, 2));
    };
    const glm::vec3 dry = color();
    CHECK(dry.r > 4.0f * dry.b);
    // It runs for three seconds, and then comes to rest.
    scene.fluid_sources = {source};
    for (int i = 0; i < 3; ++i) {
        scene.time += 1.0;
        draw("hdr");
    }
    scene.fluid_sources.clear();
    for (int i = 0; i < 4; ++i) {
        scene.time += 1.0;
        draw("hdr");
    }
    const glm::vec3 full = color();
    CHECK(full.b > 0.2f);
    CHECK(full.b > 2.0f * full.r);
    // Without the component, the water is gone.
    scene.fluids.clear();
    const glm::vec3 after = color();
    CHECK(after.r == doctest::Approx(dry.r).epsilon(0.05));
}

TEST_CASE_FIXTURE(Fixture,
                  "water shines on what is in it, and light loses its red on the way down") {
    kiln::Water water;
    water.width = water.length = 60.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = {0.0f, 0.2f, 0.4f};
    water.clarity = 20.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.lights = {{kiln::Light{}, glm::vec3(0), glm::vec3(0, -1, 0)}};
    // A wall in front of the camera, with a roof that keeps the sun away, or without.
    const auto wall_at = [&](float height, bool has_roof) {
        const auto box = [&](glm::vec3 center, glm::vec3 size) {
            return glm::scale(glm::translate(glm::mat4(1.0f), center + glm::vec3(0, height, 0)),
                              size);
        };
        scene.instances = {{box({0, -1, -2}, {8, 0.1f, 8}), kCube, 0}};
        if (has_roof) scene.instances.push_back({box({0, 1.5f, -2}, {30, 0.1f, 30}), kCube, 0});
        scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, height, 1));
        const kiln::FloatImage image = draw("hdr");
        const uint32_t y = kCenter + 16;
        return glm::vec3(image.at(kCenter, y, 0), image.at(kCenter, y, 1), image.at(kCenter, y, 2));
    };
    const glm::vec3 shade = wall_at(-3.0f, true);
    CHECK(shade.b > 0.05f);
    CHECK(shade.b > 2.0f * shade.r);
    const glm::vec3 high = wall_at(-3.0f, false);
    const glm::vec3 low = wall_at(-15.0f, false);
    CHECK(low.r / low.b < 0.7f * high.r / high.b);
    // The surface from below, and the sky behind it, are not things in the water.
    scene.instances.clear();
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0, -3, 0)),
                                     glm::radians(60.0f), glm::vec3(1, 0, 0));
    const kiln::FloatImage up = draw("hdr");
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) CHECK(std::isfinite(up.at(x, y, 1)));
    }
}

TEST_CASE_FIXTURE(Fixture, "see-through things in water look like solid ones") {
    kiln::Water water;
    water.width = water.length = 60.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = {0.0f, 0.2f, 0.4f};
    water.clarity = 20.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.environment = glm::vec3(1.0f);
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, -4, 0));
    const auto look = [&](float away, bool see_through) {
        scene.materials[0].transparency =
            see_through ? kiln::Transparency::kFade : kiln::Transparency::kNone;
        scene.instances = {{glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -4, -away)),
                                       glm::vec3(away, away, 0.1f)),
                            kCube, 0}};
        const kiln::FloatImage image = draw("hdr");
        return glm::vec3(image.at(kCenter, kCenter, 0), image.at(kCenter, kCenter, 1),
                         image.at(kCenter, kCenter, 2));
    };
    for (const float away : {2.0f, 6.0f, 15.0f}) {
        const glm::vec3 solid = look(away, false);
        const glm::vec3 clear = look(away, true);
        for (int i = 0; i < 3; ++i) CHECK(clear[i] == doctest::Approx(solid[i]).epsilon(0.1));
    }
}

TEST_CASE_FIXTURE(Fixture, "what water hides is not drawn, and its picture is the same") {
    kiln::Water water;
    water.width = water.length = 400.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = {0.0f, 0.2f, 0.4f};
    water.clarity = 10.0f;  // so everything is hidden after 31 meters
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.environment = glm::vec3(1.0f);
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, -5, 0));
    const auto look = [&](float away) {
        scene.instances = {
            {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -5, -away)), glm::vec3(4.0f)),
             kCube, 0}};
        draw("hdr");  // the waves are known after the first picture
        const kiln::FloatImage image = draw("hdr");
        return std::pair(renderer->shown_triangles(),
                         glm::vec3(image.at(kCenter, kCenter, 0), image.at(kCenter, kCenter, 1),
                                   image.at(kCenter, kCenter, 2)));
    };
    const auto [near_count, near_color] = look(20.0f);
    CHECK(near_count > 0);
    const auto [edge_count, edge_color] = look(30.0f);
    CHECK(edge_count > 0);
    const auto [far_count, far_color] = look(40.0f);
    CHECK(far_count == 0);
    for (int i = 0; i < 3; ++i) CHECK(std::abs(far_color[i] - edge_color[i]) < 0.01f);
    // Above the water, it is only a thing in the distance.
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 3, 0));
    CHECK(look(40.0f).first > 0);
}

TEST_CASE_FIXTURE(Fixture, "a lamp deep in water shows colors that the sun does not") {
    kiln::Water water;
    water.width = water.length = 400.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = {0.0f, 0.02f, 0.04f};
    water.clarity = 25.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -30, -2)), glm::vec3(8, 8, 0.1f)),
         kCube, 0}};
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, -30, 0));
    const auto red_share = [&](const kiln::Light& light, glm::vec3 position, glm::vec3 direction) {
        scene.lights = {{light, position, direction}};
        const kiln::FloatImage image = draw("hdr");
        return image.at(kCenter, kCenter, 0) / image.at(kCenter, kCenter, 2);
    };
    kiln::Light sun;
    sun.intensity = 50.0f;
    kiln::Light torch;
    torch.type = kiln::LightType::kSpot;
    torch.intensity = 50.0f;
    torch.range = 10.0f;
    const float by_day = red_share(sun, glm::vec3(0), glm::normalize(glm::vec3(0, -1, -1)));
    const float by_torch = red_share(torch, glm::vec3(0, -30, 0), glm::vec3(0, 0, -1));
    CHECK(by_day < 0.4f);
    CHECK(by_torch > 0.6f);
}

TEST_CASE_FIXTURE(Fixture, "shadows on water fall on its surface, not on the ground below") {
    // A roof above the camera ends in the middle of its picture, as far as the sun is concerned. On
    // the ground, its shadow would end 3 meters to the left, which is out of the picture.
    scene.environment = glm::vec3(0.1f);
    kiln::Water water;
    water.width = water.length = 30.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.clarity = 0.3f;
    water.color = glm::vec3(0.5f);
    scene.waters = {{glm::mat4(1.0f), water}};
    scene.camera_world = looking_down(3.0f);
    const auto box = [&](glm::vec3 middle, glm::vec3 size) {
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), middle);
        scene.instances.push_back({glm::scale(place, size), kCube, 0});
    };
    box({0, -3.5f, 0}, {60, 1, 60});
    const auto picture = [&] { return draw("hdr"); };
    const kiln::FloatImage without_sun = picture();
    kiln::Light sun;
    sun.type = kiln::LightType::kDirectional;
    sun.intensity = 3.0f;
    sun.shadows = true;
    const glm::vec3 direction = glm::normalize(glm::vec3(-1, -1, 0));
    scene.lights = {{sun, glm::vec3(0.0f), direction, glm::vec3(0, 0, 1)}};
    const kiln::FloatImage without_roof = picture();
    box({-6.0f, 4.05f, 0}, {20, 0.1f, 20});
    const kiln::FloatImage image = picture();
    for (const uint32_t y : {kSize / 8, kCenter, kSize * 7 / 8}) {
        const uint32_t left = kSize / 8;
        const uint32_t right = kSize * 7 / 8;
        CHECK(without_roof.at(left, y, 1) > 2.0f * without_sun.at(left, y, 1));
        CHECK(image.at(left, y, 1) == doctest::Approx(without_sun.at(left, y, 1)).epsilon(0.02));
        CHECK(image.at(right, y, 1) == doctest::Approx(without_roof.at(right, y, 1)).epsilon(0.02));
    }
}

TEST_CASE_FIXTURE(Fixture, "water shows the ground where bent light comes from") {
    scene.environment = glm::vec3(1.0f);
    scene.materials.resize(2);
    scene.materials[0].base_color = {0.0f, 0.05f, 0.3f};
    scene.materials[1].base_color = {1.0f, 0.0f, 0.0f};
    kiln::Water water;
    water.width = water.length = 100.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = glm::vec3(0.0f);
    water.clarity = 100.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    // Two meters above the water, which is one meter deep.
    scene.camera_world = glm::translate(glm::mat4(1.0f), glm::vec3(0, 2, 0));
    const float half_height = std::tan(glm::radians(scene.camera.fov) * 0.5f);
    const auto box = [](float along, float length, float height) {
        return glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0, -1 - 0.5f * height, -along)),
                          glm::vec3(100, height, length));
    };
    const auto rows_with_bar = [&](float along, float length) {
        scene.instances = {{box(0, 100, 1), kCube, 0}, {box(along, length, 0.98f), kCube, 1}};
        // A little higher than the ground.
        scene.instances[1].world[3].y += 0.01f;
        const kiln::FloatImage image = draw("hdr");
        std::vector<uint32_t> rows;
        for (uint32_t y = 0; y < kSize; ++y) {
            if (image.at(kCenter, y, 0) > 1.5f * image.at(kCenter, y, 2)) rows.push_back(y);
        }
        return rows;
    };
    // Light from a bar on the ground leaves the water 8 meters away from the camera.
    const float flat = 8.0f / std::hypot(8.0f, 2.0f);
    const float inside = std::tan(std::asin(flat / 1.333f));
    const std::vector<uint32_t> seen = rows_with_bar(8.0f + inside, 1.2f);
    REQUIRE(!seen.empty());
    const float expected = (0.5f + 0.5f * (2.0f / 8.0f) / half_height) * kSize;
    CHECK(0.5f * static_cast<float>(seen.front() + seen.back() + 1) ==
          doctest::Approx(expected).epsilon(0.03));

    // A bar at the lower edge of the picture must not be stretched over many rows above it. Without
    // water, it covers two.
    const std::vector<uint32_t> last = rows_with_bar(3.0f / half_height, 0.4f);
    CHECK(last.size() <= 3);
}

TEST_CASE_FIXTURE(Fixture, "things in front of water do not leave their shape in it") {
    scene.environment = glm::vec3(1.0f);
    scene.materials.resize(3);
    scene.materials[0].base_color = glm::vec3(0.05f);
    scene.materials[1].base_color = glm::vec3(0.9f);
    scene.materials[2].base_color = glm::vec3(0.0f);
    kiln::Water water;
    water.width = water.length = 100.0f;
    water.wind = 0.0f;
    water.foam = 0.0f;
    water.color = glm::vec3(0.0f);
    water.clarity = 100.0f;
    scene.waters = {{glm::mat4(1.0f), water}};
    // Two meters above the water, which is one meter deep. The ground is bright from 13 meters on.
    // Between 9 and 12 meters, only light that does not bend would come from there.
    scene.camera.fov = 20.0f;
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0, 2, 0)),
                                     glm::radians(-14.0f), glm::vec3(1, 0, 0));
    const auto box = [](glm::vec3 center, glm::vec3 size) {
        return glm::scale(glm::translate(glm::mat4(1.0f), center), size);
    };
    scene.instances = {{box({0, -1.5f, 0}, {100, 1, 26}), kCube, 0},
                       {box({0, -1.5f, -38}, {100, 1, 50}), kCube, 1}};
    const kiln::FloatImage without = draw("hdr");
    // In front of the place where the light comes from.
    SUBCASE("a branch") {
        scene.instances.push_back({box({0, 1.13f, -3}, {10, 0.06f, 0.06f}), kCube, 2});
    }
    SUBCASE("a stem") {
        scene.instances.push_back({box({0, 0.66f, -3}, {0.06f, 1, 0.06f}), kCube, 2});
    }
    const kiln::FloatImage with = draw("hdr");
    const kiln::FloatImage depth = draw("depth");
    uint32_t top = 0;
    while (top < kSize && depth.at(kCenter, top, 0) > 3.5f) ++top;
    REQUIRE(top > 20);
    REQUIRE(top < kSize);
    for (uint32_t y = 0; y + 1 < top; ++y) {
        CAPTURE(y);
        CHECK(with.at(kCenter, y, 0) == doctest::Approx(without.at(kCenter, y, 0)).epsilon(0.1));
    }
}

namespace {

// A scene with nothing but this sky.
void show_sky(kiln::RenderScene& scene, const kiln::Atmosphere& settings) {
    scene.environment = glm::vec3(1.0f);
    scene.lights.clear();
    scene.set_atmosphere(settings);
}

}  // namespace

TEST_CASE_FIXTURE(Fixture, "the sky is blue at noon, red at sunset, and dark at night") {
    kiln::Atmosphere sky;
    sky.clouds = 0.0f;
    show_sky(scene, sky);
    scene.camera_world = looking({0, 1, 0});
    const glm::vec3 noon = color_at(still("hdr"), 4, 4);
    CHECK(noon.b > 2.0f * noon.r);
    CHECK(noon.b > 0.15f);

    sky.time = 20.0f;
    show_sky(scene, sky);
    const glm::vec3 to_sun = scene.air->light.to_sun;
    REQUIRE(std::abs(to_sun.y) < 0.03f);
    scene.camera_world = looking(glm::normalize(glm::vec3(to_sun.x, 0.1f, to_sun.z)));
    const glm::vec3 sunset = color_at(still("hdr"), kCenter + 6, kCenter + 4);
    CHECK(sunset.r > 2.0f * sunset.b);
    // Straight up it is still blue.
    scene.camera_world = looking({0, 1, 0});
    const glm::vec3 above = color_at(still("hdr"), 4, 4);
    CHECK(above.b > above.r);
    CHECK(above.b < 0.3f * noon.b);

    sky.time = 0.0f;
    sky.stars = 0.0f;
    show_sky(scene, sky);
    const glm::vec3 night = color_at(still("hdr"), 4, 4);
    CHECK(night.b < 0.05f * noon.b);
    CHECK(night.b > 0.001f);
}

TEST_CASE_FIXTURE(Fixture,
                  "the light of the sun goes through the same air on the CPU and the GPU") {
    kiln::Atmosphere sky;
    sky.clouds = 0.0f;
    for (const float time : {12.0f, 18.5f}) {
        CAPTURE(time);
        sky.time = time;
        show_sky(scene, sky);
        const kiln::Daylight& day = scene.air->light;
        scene.camera_world = looking(day.to_sun);
        const kiln::FloatImage image = still("hdr");
        const glm::vec3 sun = color_at(image, kCenter, kCenter) - color_at(image, kCenter + 3, 32);
        REQUIRE(sun.g > 10.0f);
        const glm::vec3 expected = day.sun_on_ground;
        CHECK(sun.r / sun.g == doctest::Approx(expected.r / expected.g).epsilon(0.05));
        CHECK(sun.b / sun.g == doctest::Approx(expected.b / expected.g).epsilon(0.05));
    }
}

TEST_CASE_FIXTURE(Fixture, "a day changes smoothly, and what is around follows") {
    kiln::Atmosphere sky;
    sky.clouds = 0.0f;
    sky.stars = 0.0f;
    // White ground that only the sky lights.
    scene.materials[0].base_color = glm::vec3(1.0f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(50, 1, 50)), kCube, 0}};
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.2f, -1)), {0, 4, 0});
    glm::vec2 before(0.0f);
    for (float time = 17.0f; time < 22.0f; time += 0.25f) {
        CAPTURE(time);
        sky.time = time;
        show_sky(scene, sky);
        scene.lights.clear();
        const kiln::FloatImage image = still("hdr");
        const glm::vec2 now(color_at(image, kCenter, 2).g, color_at(image, kCenter, kSize - 4).g);
        CHECK(now.x > 0.0f);
        // The ground is as bright as the middle of the sky above it.
        CHECK(now.y > 0.2f * now.x);
        CHECK(now.y < 5.0f * now.x);
        if (before.x > 0.0f) {
            CHECK(now.x < 1.2f * before.x);
            CHECK(now.x > 0.3f * before.x);
            CHECK(now.y > 0.3f * before.y);
        }
        before = now;
    }
}

TEST_CASE_FIXTURE(Fixture, "clouds hide the sky, and their shade is on the ground") {
    kiln::Atmosphere sky;
    scene.materials[0].base_color = glm::vec3(0.5f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(4000, 1, 4000)), kCube, 0}};
    std::vector<glm::vec3> above;
    std::vector<float> ground;
    for (const float amount : {0.0f, 1.0f}) {
        sky.clouds = amount;
        show_sky(scene, sky);
        scene.camera_world = looking({0, 1, 0});
        above.push_back(color_at(still("hdr"), 4, 4));
        scene.camera_world = looking({0, -1, 0}, {0, 50, 0});
        ground.push_back(color_at(still("hdr"), 4, 4).g);
    }
    CHECK(above[0].b > 2.0f * above[0].r);
    CHECK(above[1].b < 1.7f * above[1].r);
    CHECK(ground[1] < 0.6f * ground[0]);
    CHECK(ground[1] > 0.05f * ground[0]);
    // With some clouds, places differ, and the wind moves them.
    sky.clouds = 0.4f;
    sky.wind = 100.0f;
    show_sky(scene, sky);
    scene.camera_world = looking({0, -1, 0}, {0, 900, 0});
    const auto darkest_and_brightest = [](const kiln::FloatImage& image) {
        glm::vec2 found(1e9f, 0.0f);
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                found = {std::min(found.x, image.at(x, y, 1)),
                         std::max(found.y, image.at(x, y, 1))};
            }
        }
        return found;
    };
    float lowest = 1e9f;
    float highest = 0.0f;
    std::vector<float> corner;
    for (const double time : {0.0, 25.0, 50.0}) {
        scene.time = time;
        const kiln::FloatImage image = still("hdr");
        const glm::vec2 range = darkest_and_brightest(image);
        lowest = std::min(lowest, range.x);
        highest = std::max(highest, range.y);
        corner.push_back(image.at(kCenter, kCenter, 1));
    }
    CHECK(highest > 1.5f * lowest);
    CHECK(corner[0] != corner[1]);
}

TEST_CASE_FIXTURE(Fixture, "the rising sun lights clouds little by little") {
    kiln::Atmosphere sky;
    sky.clouds = 1.0f;
    sky.moonlight = 4.0f;
    scene.camera_world = looking({0, 0.5f, -1});
    std::vector<float> red;
    for (float hour = 4.0f; hour < 7.0f; hour += 0.02f) {
        sky.time = hour;
        show_sky(scene, sky);
        red.push_back(color_at(still("hdr"), kCenter, 4).r);
    }
    const float lowest = *std::min_element(red.begin(), red.end());
    const float highest = *std::max_element(red.begin(), red.end());
    CHECK(highest > 3.0f * lowest);
    for (size_t i = 1; i < red.size(); ++i) {
        CAPTURE(i);
        CHECK(std::abs(red[i] - red[i - 1]) < 0.12f * std::max(red[i], red[i - 1]));
    }
}

TEST_CASE_FIXTURE(Fixture,
                  "a camera inside of a cloud sees neither land nor sky, but what is near") {
    kiln::Atmosphere sky;
    sky.clouds = 1.0f;
    scene.camera.far_plane = 1e6f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(1e5f, 1, 1e5f)), kCube, 0}};
    const glm::vec3 inside(0, sky.cloud_height + 0.3f * sky.cloud_thickness, 0);
    show_sky(scene, sky);
    scene.camera_world = looking({0, -1, 0}, inside);
    const glm::vec3 down = color_at(still("hdr"), kCenter, kCenter);
    scene.camera_world = looking({0, 0, -1}, inside);
    const glm::vec3 ahead = color_at(still("hdr"), kCenter, kCenter);
    // Without clouds, the land is nearly black from here.
    sky.clouds = 0.0f;
    show_sky(scene, sky);
    scene.camera_world = looking({0, -1, 0}, inside);
    const glm::vec3 land = color_at(still("hdr"), kCenter, kCenter);
    CHECK(down.g > 3.0f * land.g);
    CHECK(down.b < 1.6f * down.r);
    CHECK(ahead.b < 1.6f * ahead.r);
    // The cockpit that the camera is in has no fog.
    sky.clouds = 1.0f;
    show_sky(scene, sky);
    scene.instances.push_back(
        {glm::scale(glm::translate(glm::mat4(1.0f), inside - glm::vec3(0, 5, 0)),
                    glm::vec3(20, 1, 20)),
         kCube, 0});
    CHECK(color_at(still("hdr"), kCenter, kCenter).g < 0.5f * down.g);
}

TEST_CASE_FIXTURE(Fixture, "from space, the sky is black, and clouds cover the land") {
    kiln::Atmosphere sky;
    sky.sunlight = 1.0f;
    sky.stars = 0.0f;
    sky.clouds = 0.0f;
    scene.camera.far_plane = 1e7f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(1e6f, 1, 1e6f)), kCube, 0}};
    show_sky(scene, sky);
    scene.camera_world = looking({0, 1, 0});
    const float day = color_at(still("hdr"), 4, 4).b;
    scene.camera_world = looking({0, 1, 0}, {0, 400'000, 0});
    CHECK(color_at(still("hdr"), 4, 4).b < 0.01f * day);

    // In the corners, this flat land is higher than the clouds, which follow the round Earth.
    scene.camera_world = looking({0, -1, 0}, {0, 400'000, 0});
    const float land = color_at(still("hdr"), kCenter, kCenter).g;
    sky.clouds = 1.0f;
    show_sky(scene, sky);
    CHECK(color_at(still("hdr"), kCenter, kCenter).g > land + 0.1f);
}

TEST_CASE_FIXTURE(Fixture, "clouds cover a lake as they cover the land around it") {
    kiln::Atmosphere sky;
    sky.stars = 0.0f;
    scene.camera.far_plane = 1e6f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(1e5f, 1, 1e5f)), kCube, 0}};
    scene.camera_world = looking({0, -1, 0}, {0, 8'000, 0});
    kiln::Water water;
    water.width = water.length = 20'000.0f;
    water.color = glm::vec3(0.0f);
    const auto green = [&](float clouds, bool lake) {
        sky.clouds = clouds;
        show_sky(scene, sky);
        scene.waters.clear();
        if (lake) scene.waters = {{glm::translate(glm::mat4(1.0f), {0, 10, 0}), water}};
        return color_at(still("hdr"), kCenter, kCenter).g;
    };
    const float land = green(1.0f, false);
    CHECK(land > 3.0f * green(0.0f, true));
    CHECK(green(1.0f, true) == doctest::Approx(land).epsilon(0.1));
}

TEST_CASE_FIXTURE(Fixture, "air turns distant land blue, but not what is near") {
    kiln::Atmosphere sky;
    sky.clouds = 0.0f;
    scene.camera.far_plane = 1e6f;
    scene.materials[0].base_color = glm::vec3(0.0f);
    const auto wall = [&](float away, float air) {
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -away));
        scene.instances = {{glm::scale(place, glm::vec3(4.0f * away, 4.0f * away, 1)), kCube, 0}};
        sky.air_before_land = air;
        show_sky(scene, sky);
        scene.camera_world = looking({0, 0, -1});
        return color_at(still("hdr"), 4, 4);
    };
    const glm::vec3 without = wall(30'000.0f, 0.0f);
    const glm::vec3 with = wall(30'000.0f, 1.0f);
    CHECK(with.b > without.b + 0.1f);
    CHECK(with.b > with.r);
    CHECK(std::abs(wall(20.0f, 1.0f).b - wall(20.0f, 0.0f).b) < 0.01f);
}

TEST_CASE_FIXTURE(Fixture, "the shade of clouds has no stripes far away") {
    kiln::Atmosphere sky;
    sky.clouds = 0.4f;
    scene.camera.far_plane = 1e6f;
    scene.materials[0].base_color = glm::vec3(0.5f);
    scene.instances = {{glm::scale(glm::mat4(1.0f), glm::vec3(1e5f, 1, 1e5f)), kCube, 0}};
    show_sky(scene, sky);
    // Lower than the clouds, at land that is 10 kilometers away.
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.1f, -1)), {0, 1000, 0});
    const kiln::FloatImage image = still("hdr");
    float lowest = 1e9f;
    float highest = 0.0f;
    for (uint32_t x = 0; x < kSize; ++x) {
        lowest = std::min(lowest, image.at(x, kCenter, 1));
        highest = std::max(highest, image.at(x, kCenter, 1));
    }
    CHECK(highest < 1.2f * lowest);
}

// How much pictures differ on average, compared to how bright they are.
float difference(const kiln::FloatImage& a, const kiln::FloatImage& b) {
    float sum = 0.0f;
    float light = 0.0f;
    for (uint32_t y = 0; y < a.height; ++y) {
        for (uint32_t x = 0; x < a.width; ++x) {
            sum += std::abs(a.at(x, y, 1) - b.at(x, y, 1));
            light += a.at(x, y, 1);
        }
    }
    return sum / light;
}

TEST_CASE_FIXTURE(Fixture, "the sky starts at the height of its entity") {
    kiln::Atmosphere sky;
    sky.clouds = 0.6f;
    sky.wind = 0.0f;
    sky.air_before_land = 1.0f;
    scene.camera.far_plane = 1e7f;
    scene.materials[0].base_color = glm::vec3(0.3f);
    recreate({.antialiasing = false, .reflections = false});
    const auto view = [&](float height, float sea_height) {
        const glm::mat4 sea = glm::translate(glm::mat4(1.0f), glm::vec3(0, sea_height - 1.0f, 0));
        scene.instances = {{glm::scale(sea, glm::vec3(1e6f, 1, 1e6f)), kCube, 0}};
        scene.environment = glm::vec3(1.0f);
        scene.lights.clear();
        scene.set_atmosphere(sky, sea_height);
        // Turned in the middle of the world, because it is too coarse for that up there.
        scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.4f, -1)));
        scene.camera_world[3].y = sea_height + height;
        return still("hdr");
    };
    // Below the clouds, just above them, and in space.
    for (const float height : {500.0f, 6000.0f, 400'000.0f}) {
        CAPTURE(height);
        const kiln::FloatImage expected = view(height, 0.0f);
        CHECK(difference(expected, view(height, -height)) < 0.01f);
        // Another height is not the same picture.
        CHECK(difference(expected, view(height + 0.5f * height, 0.0f)) > 0.02f);
    }
}

TEST_CASE_FIXTURE(Fixture, "clouds do not shake kilometers from the middle of the world") {
    kiln::Atmosphere sky;
    sky.clouds = 0.5f;
    sky.wind = 0.0f;
    show_sky(scene, sky);
    recreate({.antialiasing = false, .reflections = false});
    std::optional<kiln::FloatImage> before;
    for (int i = 0; i < 8; ++i) {
        // A step to the side changes next to nothing about clouds.
        scene.camera_world =
            looking({0, 0.4f, -1}, {5000.0f + 0.013f * static_cast<float>(i), 2, 4000});
        kiln::FloatImage now = still("hdr");
        if (before) CHECK(difference(*before, now) < 0.0005f);
        before = std::move(now);
    }
}

TEST_CASE_FIXTURE(Fixture, "antialiasing follows clouds in the wind") {
    kiln::Atmosphere sky;
    sky.clouds = 0.5f;
    sky.wind = 6000.0f;  // about a pixel in every picture
    show_sky(scene, sky);
    scene.camera_world = looking({0, 0.6f, -1});
    recreate({.antialiasing = true, .reflections = false});
    for (int i = 0; i < 40; ++i) {
        scene.time += 1.0 / 60.0;
        renderer->render(scene);
    }
    const kiln::FloatImage moving = kiln::to_float(renderer->capture("hdr").value()).value();
    CHECK(difference(still("hdr"), moving) < 0.06f);
}

TEST_CASE_FIXTURE(Fixture, "clouds have no stripes from the steps through them") {
    auto large = kiln::Renderer::create(*device, 512, 256, {.antialiasing = true});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    kiln::Atmosphere sky;
    sky.clouds = 0.5f;
    sky.wind = 0.0f;
    show_sky(scene, sky);
    // The flatter the view, the farther apart the steps are.
    scene.camera.fov = 15.0f;
    scene.camera_world = looking({0, 0.2f, -1});
    const auto next = [&](int frames) {
        for (int i = 0; i < frames; ++i) renderer->render(scene);
        return kiln::to_float(renderer->capture("hdr").value()).value();
    };
    const kiln::FloatImage seen = next(40);
    // Nothing moves, so all that is different from the average of many pictures is noise.
    constexpr int kPictures = 24;
    std::vector<float> average(size_t{seen.width} * seen.height, 0.0f);
    for (int i = 0; i < kPictures; ++i) {
        const kiln::FloatImage picture = next(3);
        for (uint32_t y = 0; y < seen.height; ++y) {
            for (uint32_t x = 0; x < seen.width; ++x) {
                average[size_t{y} * seen.width + x] += picture.at(x, y, 0) / kPictures;
            }
        }
    }
    double noise = 0.0;
    double light = 0.0;
    for (uint32_t y = 0; y < seen.height; ++y) {
        for (uint32_t x = 0; x < seen.width; ++x) {
            const float expected = average[size_t{y} * seen.width + x];
            noise += static_cast<double>(std::abs(seen.at(x, y, 0) - expected));
            light += static_cast<double>(expected);
        }
    }
    CAPTURE(noise / light);
    CHECK(noise / light < 0.004);
}

// Clouds that rush past change their shape, so few frames are added up for them. The steps through
// them showed as stripes then.
TEST_CASE_FIXTURE(Fixture, "clouds have no stripes while the camera flies past them") {
    auto large = kiln::Renderer::create(*device, 512, 256, {.antialiasing = true});
    REQUIRE(large.ok());
    renderer = std::move(large.value());
    kiln::Atmosphere sky;
    sky.clouds = 0.4f;
    sky.wind = 0.0f;
    show_sky(scene, sky);
    scene.camera.fov = 30.0f;
    scene.camera_world = looking(glm::normalize(glm::vec3(0, 0.1f, -1)));
    scene.camera_world[3] = glm::vec4(0, 700, 0, 1);
    const auto next = [&] {
        scene.camera_world[3].y += 500.0f / 60.0f;  // meters in a frame
        renderer->render(scene);
        return kiln::to_float(renderer->capture("hdr").value()).value();
    };
    for (int i = 0; i < 40; ++i) next();
    const kiln::FloatImage before = next();
    const kiln::FloatImage seen = next();
    // Stripes are somewhere else in each frame, and change from one pixel to the next.
    double stripes = 0.0;
    double light = 0.0;
    for (uint32_t y = 1; y + 1 < seen.height; ++y) {
        for (uint32_t x = 1; x + 1 < seen.width; ++x) {
            const auto change = [&](uint32_t i, uint32_t j) {
                return static_cast<double>(seen.at(i, j, 0) - before.at(i, j, 0));
            };
            stripes += std::abs(change(x, y) - 0.25 * (change(x - 1, y) + change(x + 1, y) +
                                                       change(x, y - 1) + change(x, y + 1)));
            light += static_cast<double>(seen.at(x, y, 0));
        }
    }
    CAPTURE(stripes / light);
    CHECK(stripes / light < 0.004);
}

TEST_CASE_FIXTURE(Fixture, "clouds in a reflection move in every picture") {
    kiln::Atmosphere sky;
    sky.clouds = 0.5f;
    sky.wind = 3000.0f;
    show_sky(scene, sky);
    scene.materials[0].roughness = 0.0f;
    scene.materials[0].metallic = 1.0f;
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(50, 1, 50)), kCube, 0}};
    scene.camera_world = looking({0, -1, -1}, {0, 5, 0});
    recreate({.antialiasing = false, .reflections = false});
    std::vector<float> changes;
    std::optional<kiln::FloatImage> before;
    for (int i = 0; i < 66; ++i) {
        scene.time += 1.0 / 60.0;
        renderer->render(scene);
        kiln::FloatImage now = kiln::to_float(renderer->capture("hdr").value()).value();
        // The first ones are drawn at once, and the next ones are not ready yet.
        if (before && i > 26) changes.push_back(difference(*before, now));
        before = std::move(now);
    }
    const float all = std::accumulate(changes.begin(), changes.end(), 0.0f);
    const float even = all / static_cast<float>(changes.size());
    CHECK(even > 0.0f);
    CHECK(*std::ranges::min_element(changes) > 0.5f * even);
    CHECK(*std::ranges::max_element(changes) < 2.0f * even);
}

TEST_CASE_FIXTURE(Fixture, "a still of a sky does not depend on the frames before it") {
    kiln::Atmosphere sky;
    sky.clouds = 0.5f;
    show_sky(scene, sky);
    scene.materials[0].roughness = 0.1f;
    scene.materials[0].metallic = 1.0f;
    scene.instances = {{glm::mat4(1.0f), kSphere, 0}};
    const std::vector<float> first = still("hdr").values;
    sky.time = 20.0f;
    show_sky(scene, sky);
    for (int i = 0; i < 5; ++i) renderer->render(scene);
    // Without an atmosphere, and back.
    scene.air.reset();
    renderer->render(scene);
    CHECK(color_at(kiln::to_float(renderer->capture("hdr").value()).value(), 2, 2).r > 0.5f);
    sky.time = 12.0f;
    show_sky(scene, sky);
    CHECK(still("hdr").values == first);
}

TEST_CASE("the average brightness ignores lamps and shadows, and black alone has none") {
    std::vector<uint32_t> counts(kiln::ExposureMeter::kBins, 0);
    CHECK_FALSE(kiln::ExposureMeter::average(counts));
    counts[0] = 1000;
    CHECK_FALSE(kiln::ExposureMeter::average(counts));
    // 5 bins are a stop, and 80 of them reach up to a brightness of 1.
    counts[80] = 700;
    CHECK(*kiln::ExposureMeter::average(counts) == doctest::Approx(0.1));
    counts[10] = 200;
    counts[120] = 90;
    CHECK(*kiln::ExposureMeter::average(counts) == doctest::Approx(0.1));
}

TEST_CASE("eyes get used to light quickly, to the dark slowly, and not beyond the limits") {
    kiln::AutoExposure settings;
    settings.strength = 1.0f;
    const float gray = std::log2(0.18f);
    CHECK(kiln::adapted_exposure(settings, gray) == doctest::Approx(0.0));
    CHECK(kiln::adapted_exposure(settings, gray - 2.0f) == doctest::Approx(2.0));
    CHECK(kiln::adapted_exposure(settings, -30.0f) == settings.max);
    CHECK(kiln::adapted_exposure(settings, 20.0f) == settings.min);
    const float to_dark = kiln::adapt_exposure(settings, 0.0f, 4.0f, 0.1f);
    const float to_bright = kiln::adapt_exposure(settings, 0.0f, -4.0f, 0.1f);
    CHECK(to_dark > 0.0f);
    CHECK(-to_bright > 2.0f * to_dark);
    // Many small steps are the same as one large step.
    float now = 0.0f;
    for (int i = 0; i < 60; ++i) now = kiln::adapt_exposure(settings, now, 4.0f, 1.0f / 60.0f);
    CHECK(now == doctest::Approx(kiln::adapt_exposure(settings, 0.0f, 4.0f, 1.0f)).epsilon(0.001));
}

TEST_CASE_FIXTURE(Fixture, "a camera gets used to the dark over time, but not in a still") {
    scene.auto_exposure = kiln::AutoExposure();
    scene.auto_exposure->strength = 1.0f;
    scene.frame_seconds = 0.1f;
    const auto shown = [&] {
        return kiln::to_float(renderer->capture("final").value()).value().at(8, 8, 0);
    };
    scene.environment = glm::vec3(1.0f);
    renderer->render(scene);
    const float bright = shown();
    // The first picture is right at once, whatever the light is.
    scene.environment = glm::vec3(0.05f);
    renderer->render_still(scene);
    const float dark = shown();
    CHECK(dark == doctest::Approx(bright).epsilon(0.05));
    CHECK(dark > 0.1f);

    scene.environment = glm::vec3(1.0f);
    renderer->render_still(scene);
    scene.environment = glm::vec3(0.05f);
    float before = 0.0f;
    for (int i = 0; i < 40; ++i) {
        renderer->render(scene);
        if (i == 0) CHECK(shown() < 0.3f * dark);
        CHECK(shown() >= before * 0.98f);
        before = shown();
    }
    CHECK(before == doctest::Approx(dark).epsilon(0.05));
    // A cut does not show the way there.
    scene.environment = glm::vec3(1.0f);
    ++scene.cut;
    renderer->render(scene);
    CHECK(shown() == doctest::Approx(bright).epsilon(0.05));
    // Limits hold, and the camera's own exposure is added.
    scene.auto_exposure->max = 0.0f;
    scene.environment = glm::vec3(0.05f);
    renderer->render_still(scene);
    CHECK(shown() < 0.5f * dark);
    scene.camera.exposure = 3.0f;
    renderer->render_still(scene);
    CHECK(shown() > 0.9f * dark);
}

namespace {

float brightest(const kiln::FloatImage& image, uint32_t first_row, uint32_t last_row) {
    float found = 0.0f;
    for (uint32_t y = first_row; y < last_row; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) found = std::max(found, image.at(x, y, 0));
    }
    return found;
}

}  // namespace

TEST_CASE("the numbers of a swarm stay small, however long a game runs") {
    kiln::RenderScene::SwarmPlace place;
    place.swarm.fill = true;
    place.swarm.box = {3.0f, 4.0f, 5.0f};
    place.swarm.wind = {2.0f, 0.0f, -7.0f};
    place.swarm.speed = 1.5f;
    const double hour = 1000.0 * 3600.0;
    const kiln::GpuSwarm before = kiln::gpu_swarm(place, hour, 0.0);
    const kiln::GpuSwarm after = kiln::gpu_swarm(place, hour + 0.25, 0.25);
    CHECK(after.clock.y == 0.25f);
    const glm::vec3 expected(0.5f, -0.375f, -1.75f);
    for (int axis = 0; axis < 3; ++axis) {
        CHECK(before.drift[axis] >= 0.0f);
        CHECK(before.drift[axis] <= place.swarm.box[axis]);
        // Whole boxes make no difference.
        const float moved = after.drift[axis] - before.drift[axis] - expected[axis];
        CHECK(std::abs(std::remainder(moved, place.swarm.box[axis])) < 0.001f);
    }
}

TEST_CASE_FIXTURE(Fixture, "particles of a swarm are in front of or behind things, and move") {
    scene.environment = glm::vec3(0.0f);
    kiln::RenderScene::SwarmPlace place;
    place.swarm.look = kiln::SwarmLook::kSolid;
    place.swarm.count = 20000;
    place.swarm.fill = true;
    place.swarm.box = {8.0f, 8.0f, 0.02f};
    place.swarm.speed = 0.0f;
    place.swarm.size = 0.2f;
    place.swarm.wind = {1.2f, 0.0f, 0.0f};
    scene.swarms = {place};
    // Behind the cube, so only what is next to it shows.
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    scene.swarms[0].world[3] = glm::vec4(0, 0, -1, 1);
    kiln::FloatImage depth = still("depth");
    CHECK(depth.at(kCenter, kCenter, 0) == doctest::Approx(2.5).epsilon(0.001));
    CHECK(depth.at(4, kCenter, 0) == doctest::Approx(4.0).epsilon(0.01));
    scene.swarms[0].world[3] = glm::vec4(0, 0, 1, 1);
    CHECK(still("depth").at(kCenter, kCenter, 0) == doctest::Approx(2.0).epsilon(0.01));
    // In a still nothing moves. From one picture to the next, the wind carries them.
    CHECK(kiln::to_float(renderer->capture("velocity").value()).value().at(9, 9, 0) == 0.0f);
    scene.time = 0.1;
    renderer->render(scene);
    const kiln::FloatImage velocity = kiln::to_float(renderer->capture("velocity").value()).value();
    // 12 centimeters of the 2.31 meters that can be seen at this distance.
    const float expected = 0.12f / (2.0f * 2.0f * std::tan(glm::radians(30.0f)));
    CHECK(velocity.at(kCenter, kCenter, 0) == doctest::Approx(expected).epsilon(0.02));
    CHECK(velocity.at(kCenter, kCenter, 1) == doctest::Approx(0.0));
}

TEST_CASE_FIXTURE(Fixture, "a burst of a swarm starts, lands, and ends") {
    scene.environment = glm::vec3(0.0f);
    kiln::RenderScene::SwarmPlace place;
    place.swarm.count = 5000;
    place.swarm.loop = false;
    place.swarm.start = 5.0f;
    place.swarm.life = 2.0f;
    place.swarm.speed = 3.0f;
    place.swarm.spread = 180.0f;
    place.swarm.gravity = 1.0f;
    place.swarm.lands = true;
    place.swarm.ground = -0.8f;
    place.swarm.size = 0.05f;
    scene.swarms = {place};
    scene.time = 4.9;
    CHECK(brightest(still("hdr"), 0, kSize) == 0.0f);
    scene.time = 5.2;
    const kiln::FloatImage early = still("hdr");
    CHECK(early.at(kCenter, kCenter, 0) > 0.0f);
    CHECK(brightest(early, 0, 4) == 0.0f);
    // On the ground, which starts at 3/4 of the height and comes closer. None is below it.
    scene.time = 6.1;
    const std::vector<float> landed = still("hdr").values;
    CHECK(brightest(still("hdr"), kSize * 3 / 4, kSize * 7 / 8) > 0.0f);
    scene.swarms[0].swarm.lands = false;
    CHECK(brightest(still("hdr"), 0, kSize * 5 / 8) == 0.0f);
    scene.swarms[0].swarm.lands = true;
    // The same time gives the same picture, whatever was drawn before.
    CHECK(still("hdr").values == landed);
    scene.time = 7.3;
    CHECK(brightest(still("hdr"), 0, kSize) == 0.0f);
}

TEST_CASE_FIXTURE(Fixture, "a view without shadows, and one with only the edges of triangles") {
    add_shadow_scene(scene);
    scene.lights = {shadow_light(kiln::LightType::kSpot)};
    const kiln::RenderScene original = scene;
    const std::vector<float> before = draw("hdr").values;
    kiln::ViewOptions options;
    options.shadows = false;
    kiln::apply_view(scene, options);
    CHECK(at(draw("hdr"), kShadow) > 0.01f);

    if (device->info().wireframe) {
        scene = original;
        options = {};
        options.wireframe = true;
        kiln::apply_view(scene, options);
        const kiln::FloatImage wires = draw("hdr");
        size_t lines = 0;
        size_t dark = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                (wires.at(x, y, 0) > 0.0f ? lines : dark) += 1;
            }
        }
        // The edges of a cube and the diagonals of its sides, and one diagonal of the wall.
        CHECK(lines > 60);
        CHECK(dark > kSize * kSize / 2);
    }
    // Nothing stays when all is as before.
    scene = original;
    CHECK(draw("hdr").values == before);
}

TEST_CASE_FIXTURE(Fixture, "screen reflections can be turned off for a view") {
    kiln::RendererOptions with;
    with.antialiasing = true;
    with.reflections = true;
    recreate(with);
    // A mirror on the floor shows a glowing cube that stands on it.
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 3)),
                                     glm::radians(-18.0f), glm::vec3(1, 0, 0));
    scene.materials.resize(2);
    scene.materials[0].metallic = 1.0f;
    scene.materials[0].roughness = 0.0f;
    scene.materials[1].emissive = glm::vec3(1.0f);
    scene.instances.push_back(
        {glm::scale(glm::mat4(1.0f), glm::vec3(8.0f, 1.0f, 8.0f)), kPlane, 0});
    scene.instances.push_back(
        {glm::translate(glm::mat4(1.0f), glm::vec3(0, 0.5f, -0.5f)), kCube, 1});
    const auto below = [&] {
        const kiln::FloatImage image = still("hdr");
        return image.at(kCenter, kSize * 7 / 10, 0);
    };
    CHECK(below() > 0.3f);
    kiln::ViewOptions options;
    options.reflections = false;
    kiln::apply_view(scene, options);
    CHECK(below() < 0.05f);
    scene.screen_reflections = true;
    CHECK(below() > 0.3f);
}

TEST_CASE_FIXTURE(Fixture, "thin things that face everywhere have no dark spots") {
    // Blades that cast no shadows, like grass, on a floor in the sun. Only a cube behind the camera
    // casts one, so there must be shadow maps, but nothing in the picture is in a shadow.
    scene.camera_world = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 3)),
                                     glm::radians(-18.0f), glm::vec3(1, 0, 0));
    scene.instances.push_back(
        {glm::scale(glm::mat4(1.0f), glm::vec3(40.0f, 1.0f, 40.0f)), kPlane, 0});
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), glm::vec3(0, 0.5f, 8)), kCube, 0});
    uint32_t state = 1;
    const auto random = [&](float low, float high) {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>(state >> 8) / 16777216.0f;
    };
    for (int i = 0; i < 6000; ++i) {
        glm::mat4 world = glm::translate(
            glm::mat4(1.0f), glm::vec3(random(-6.0f, 6.0f), 0.1f, random(-10.0f, 1.5f)));
        world = glm::rotate(world, random(0.0f, 6.28f), glm::vec3(0, 1, 0));
        world = glm::rotate(world, random(-0.6f, 0.6f), glm::vec3(1, 0, 0));
        scene.instances.push_back({glm::scale(world, glm::vec3(0.012f, 0.3f, 0.002f)), kCube, 0});
        scene.instances.back().casts_shadows = false;
    }
    scene.lights = {shadow_light(kiln::LightType::kDirectional)};
    scene.lights[0].direction = glm::normalize(glm::vec3(0.6f, -0.7f, 0.4f));
    // Large enough for many small tiles, which decide together where shadows have edges.
    constexpr uint32_t kWide = 320;
    auto made = kiln::Renderer::create(*device, kWide, kWide);
    REQUIRE(made.ok());
    renderer = std::move(made.value());
    const kiln::FloatImage with = still("hdr");
    CHECK(renderer->drawn_shadow_maps() > 0);
    scene.lights[0].light.shadows = false;
    const kiln::FloatImage without = still("hdr");
    size_t spots = 0;
    for (uint32_t y = 0; y < kWide; ++y) {
        for (uint32_t x = 0; x < kWide; ++x) {
            // Faces that the sun only grazes can be in the soft shadow of the floor that they stand
            // in.
            if (without.at(x, y, 0) > 0.06f && with.at(x, y, 0) < 0.3f * without.at(x, y, 0))
                ++spots;
        }
    }
    CHECK(spots == 0);
}

TEST_CASE_FIXTURE(Fixture, "shadow maps in which only some things move are right") {
    kiln::Light sun;
    kiln::Light lamp;
    lamp.type = kiln::LightType::kPoint;
    lamp.range = 8.0f;
    kiln::Light torch;
    torch.type = kiln::LightType::kSpot;
    torch.range = 12.0f;
    scene.lights = {{sun, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.4f))},
                    {lamp, glm::vec3(0.5f, 1.5f, 0), glm::vec3(0, -1, 0)},
                    {torch, glm::vec3(0, 1, 3), glm::normalize(glm::vec3(0, -0.3f, -1))}};
    scene.materials.resize(2);
    scene.materials[1].custom = shader_from(
        "void vertex(inout vec3 position, inout vec3 normal, Place at) {\n"
        "    position.x += 0.3 * sin(at.time * 5.0);\n}\n");
    scene.materials[1].reach = 0.3f;
    scene.instances.push_back(
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(30, 0.1f, 30)), kCube,
         0});
    const auto place = [](float x, float y, float z) {
        return glm::scale(glm::translate(glm::mat4(1.0f), {x, y, z}), glm::vec3(0.4f));
    };
    for (int i = 0; i < 25; ++i) {
        scene.instances.push_back({place(static_cast<float>(i % 5) * 1.5f - 3.0f, -0.6f,
                                         static_cast<float>(i / 5) * 1.5f - 4.0f),
                                   i % 2 == 0 ? kCube : kSphere, i == 7 ? 1u : 0u});
    }
    for (size_t i = 0; i < scene.instances.size(); ++i) scene.instances[i].id = i + 1;
    const std::vector<kiln::RenderScene::Instance> start = scene.instances;
    // One of them is only for light probes.
    scene.probes.push_back({glm::vec3(0, 0, -1), glm::vec3(4), 1.0f});
    constexpr int kMaps = kiln::kShadowCascades + 1 + 6 + 1;
    const auto maps = [&] {
        std::vector<std::vector<float>> all;
        for (int i = 0; i < kMaps; ++i) {
            const auto map = renderer->capture("shadow_" + std::to_string(i));
            REQUIRE(map.ok());
            all.push_back(kiln::to_float(map.value()).value().values);
        }
        return all;
    };
    const kiln::RendererOptions options{.shadow_resolution = 256};
    recreate(options);
    std::vector<std::vector<std::vector<float>>> seen;
    std::vector<kiln::RenderScene> scenes;
    for (int step = 0; step < 90; ++step) {
        const float t = static_cast<float>(step) * 0.05f;
        scene.time = step < 70 ? 1.0 + t : 4.5;
        // One goes around, one jumps to and fro, and stops, and one is gone for a while.
        scene.instances = start;
        scene.instances[3].world = place(2.0f * std::cos(t), 0.4f, 2.0f * std::sin(t) - 1.0f);
        scene.instances[9].world =
            place(step / 4 % 2 == 0 || step > 20 ? 1.0f : -1.5f, 1.0f, -2.0f);
        // What stood still for long moves too, and the camera steps to the side.
        if (step >= 45) scene.instances[12].world = place(0.0f, 0.9f, -1.0f + 0.05f * t);
        if (step >= 60) scene.camera_world[3].x = 1.5f;
        if (step >= 30 && step < 40) scene.instances.erase(scene.instances.begin() + 15);
        renderer->render(scene);
        if (step % 9 != 8) continue;
        while (!renderer->settled()) renderer->render(scene);
        seen.push_back(maps());
        scenes.push_back(scene);
    }
    for (size_t i = 0; i < scenes.size(); ++i) {
        recreate(options);
        scene = scenes[i];
        draw("hdr");
        const std::vector<std::vector<float>> fresh = maps();
        for (size_t map = 0; map < fresh.size(); ++map) {
            CAPTURE(i);
            CAPTURE(map);
            CHECK(seen[i][map] == fresh[map]);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "shadow maps of the sun wait for slow things to move by a texel") {
    scene.lights = {{kiln::Light{}, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.4f))}};
    scene.materials.resize(2);
    scene.materials[1].custom = shader_from(
        "void vertex(inout vec3 position, inout vec3 normal, Place at) {\n"
        "    position.x += 0.1 * sin(at.time);\n}\n");
    scene.materials[1].reach = 0.1f;
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(30, 0.1f, 30)), kCube,
         0},
        {glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)), kCube, 1}};
    for (size_t i = 0; i < scene.instances.size(); ++i) scene.instances[i].id = i + 1;
    recreate({.shadow_resolution = 256});
    const auto drawn_in = [&](int frames, float step) {
        uint32_t drawn = 0;
        for (int i = 0; i < frames; ++i) {
            scene.time += 1.0f / 60.0f;
            scene.instances[1].world[3].x += step;
            renderer->render(scene);
            drawn += renderer->drawn_shadow_maps();
        }
        return drawn;
    };
    drawn_in(10, 0.0f);
    constexpr uint32_t kAll = 60 * kiln::kShadowCascades;
    // About 15 times in a second, and not in every frame. The nearest map does not show it.
    const uint32_t swaying = drawn_in(60, 0.0f);
    CHECK(swaying >= 14 * (kiln::kShadowCascades - 1));
    CHECK(swaying < kAll / 2);
    CHECK(drawn_in(60, 0.001f) < kAll / 2);
    // Fast things are never late.
    for (int i = 0; i < 20; ++i) CHECK(drawn_in(1, i % 2 == 0 ? 2.0f : -2.0f) >= 3);
    CHECK(drawn_in(1, -30.0f) > 0);
    // What has stopped has its exact shadow. Time stands still for this.
    while (!renderer->settled()) renderer->render(scene);
    const auto map = [&] {
        return kiln::to_float(renderer->capture("shadow_3").value()).value().values;
    };
    const std::vector<float> kept = map();
    recreate({.shadow_resolution = 256});
    draw("hdr");
    CHECK(kept == map());
}

// A shader that moves vertices does not always move them over time. Those that it only puts
// somewhere else had new shadows in every frame.
TEST_CASE_FIXTURE(Fixture, "a shader that does not follow the time keeps its shadows") {
    scene.lights = {{kiln::Light{}, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.4f))}};
    scene.materials.resize(2);
    scene.materials[1].reach = 0.5f;
    kiln::RenderScene::CopiedMesh copies;
    copies.places = std::make_shared<const kiln::CopyTiles>(
        std::vector<kiln::Copy>{{glm::vec3(-1, 0, -1), 0.0f, 0.4f}});
    copies.mesh = kSphere;
    copies.material = 1;
    scene.copies.push_back(copies);
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(30, 0.1f, 30)), kCube,
         0},
        {glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)), kCube, 1}};
    for (size_t i = 0; i < scene.instances.size(); ++i) scene.instances[i].id = i + 1;
    const auto drawn_in = [&](int frames, float camera_step) {
        uint32_t drawn = 0;
        for (int i = 0; i < frames; ++i) {
            scene.time += 1.0f / 60.0f;
            scene.camera_world[3].x += camera_step;
            renderer->render(scene);
            drawn += renderer->drawn_shadow_maps();
        }
        return drawn;
    };
    const auto start = [&](const std::string& move) {
        scene.materials[1].custom = shader_from(
            "uniform float more = 0.0;\n"
            "void vertex(inout vec3 position, inout vec3 normal, Place at) {\n    " +
            move + "\n}\n");
        scene.materials[1].custom_values = {};
        recreate({.shadow_resolution = 256});
        drawn_in(50, 0.0f);
    };
    // Steps of the camera that are too small to move the maps of the sun.
    constexpr float kStep = 1e-4f;
    start("position.x += 0.2 + more;");
    CHECK(drawn_in(30, 0.0f) == 0);
    CHECK(drawn_in(30, kStep) == 0);
    // Parameters still count, and the shadow is exact as soon as they stay the same.
    scene.materials[1].custom_values[0] = 0.2f;
    CHECK(drawn_in(3, 0.0f) > 0);
    const auto map = [&] {
        return kiln::to_float(renderer->capture("shadow_0").value()).value().values;
    };
    const std::vector<float> kept = map();
    recreate({.shadow_resolution = 256});
    draw("hdr");
    CHECK(kept == map());

    start("position += 0.2 * at.view;");
    CHECK(drawn_in(30, 0.0f) == 0);
    CHECK(drawn_in(30, kStep) > 0);
    CHECK(drawn_in(50, 0.0f) < 30);
    CHECK(drawn_in(30, 0.0f) == 0);

    start("position.x += 0.2 * sin(at.time);");
    CHECK(drawn_in(30, 0.0f) > 0);

    kiln::Atmosphere sky;
    show_sky(scene, sky);
    start("position += 0.2 * frame.air_sun.xyz;");
    CHECK(drawn_in(30, 0.0f) == 0);
    sky.time += 0.01f;
    show_sky(scene, sky);
    CHECK(drawn_in(3, 0.0f) > 0);
}

TEST_CASE_FIXTURE(Fixture, "shadow maps are right while things move among copies that sway") {
    scene.lights = {{kiln::Light{}, glm::vec3(0), glm::normalize(glm::vec3(-0.5f, -1, -0.4f))}};
    // It counts as swaying, but stays in place. So all maps must be right, and not only later.
    scene.materials.resize(2);
    scene.materials[1].custom = shader_from(
        "void vertex(inout vec3 position, inout vec3 normal, Place at) {\n"
        "    position.x += 0.0 * at.time;\n}\n");
    scene.materials[1].reach = 0.05f;
    std::vector<kiln::Copy> places;
    for (int i = 0; i < 400; ++i) {
        places.push_back({glm::vec3(i % 20 - 10, -1, i / 20 - 14), 0.0f, 0.3f});
    }
    kiln::RenderScene::CopiedMesh copies;
    copies.places = std::make_shared<const kiln::CopyTiles>(places);
    copies.mesh = kSphere;
    copies.material = 1;
    scene.copies.push_back(copies);
    scene.instances = {
        {glm::scale(glm::translate(glm::mat4(1.0f), {0, -1, 0}), glm::vec3(30, 0.1f, 30)), kCube,
         0},
        {glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)), kCube, 0}};
    for (size_t i = 0; i < scene.instances.size(); ++i) scene.instances[i].id = i + 1;
    const auto maps = [&] {
        std::vector<std::vector<float>> all;
        for (int i = 0; i < kiln::kShadowCascades; ++i) {
            const auto map = renderer->capture("shadow_" + std::to_string(i));
            REQUIRE(map.ok());
            all.push_back(kiln::to_float(map.value()).value().values);
        }
        return all;
    };
    // Chosen by the CPU, and by the GPU.
    for (const uint32_t from : {UINT32_MAX, 0u}) {
        const kiln::RendererOptions options{.shadow_resolution = 256, .hidden_culling_from = from};
        recreate(options);
        std::vector<kiln::RenderScene> scenes;
        std::vector<std::vector<std::vector<float>>> seen;
        for (int step = 0; step < 60; ++step) {
            scene.time += 1.0f / 60.0f;
            // Far in each frame, so that it is never late. It rests for a while, and goes on.
            if (step < 30 || step > 40) {
                scene.instances[1].world[3].x = 3.0f * std::sin(static_cast<float>(step));
            }
            renderer->render(scene);
            if (step < 12 || step % 5 != 0) continue;
            seen.push_back(maps());
            scenes.push_back(scene);
        }
        for (size_t i = 0; i < scenes.size(); ++i) {
            CAPTURE(from);
            CAPTURE(i);
            recreate(options);
            scene = scenes[i];
            while (!renderer->settled()) renderer->render(scene);
            CHECK(seen[i] == maps());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "noise for the shaders of games knows its slope") {
    scene.materials[0].custom = shader_from(R"(
void surface(inout Surface surface, Place at) {
    vec3 p = at.position * 3.0 + 7.3;
    vec3 slope;
    float here = noise(p, slope);
    const float e = 0.01;
    vec3 change = vec3(noise(p + vec3(e, 0, 0)) - noise(p - vec3(e, 0, 0)),
                       noise(p + vec3(0, e, 0)) - noise(p - vec3(0, e, 0)),
                       noise(p + vec3(0, 0, e)) - noise(p - vec3(0, 0, e))) / (2.0 * e);
    vec3 three = random3(floor(p));
    bool fits = abs(here - noise(p)) < 1e-5 && distance(change, slope) < 0.01 && length(slope) > 0.0;
    bool differs = three.x != three.y && three.y != three.z && all(lessThan(three, vec3(1.0)));
    surface.base_color.rgb = vec3(0.0);
    surface.emissive = vec3(fits ? 1.0 : 0.0, differs ? 1.0 : 0.0, 0.0);
})");
    scene.instances.push_back({glm::mat4(1.0f), kCube, 0});
    const kiln::FloatImage hdr = draw("hdr");
    for (const uint32_t x : {kCenter - 6, kCenter, kCenter + 5}) {
        CHECK(hdr.at(x, kCenter + 3, 0) == doctest::Approx(1.0).epsilon(0.01));
        CHECK(hdr.at(x, kCenter + 3, 1) == doctest::Approx(1.0).epsilon(0.01));
    }
}

TEST_CASE_FIXTURE(Fixture, "lights from the same direction share their shadows") {
    add_shadow_scene(scene);
    scene.lights = {shadow_light(kiln::LightType::kDirectional)};
    scene.lights[0].light.intensity = 3.0f;
    const kiln::FloatImage one = draw("hdr");
    recreate({});
    draw("hdr");
    const auto moon = scene.lights[0];
    scene.lights[0].light.intensity = 1.0f;
    scene.lights.push_back(moon);
    scene.lights[1].light.intensity = 2.0f;
    const kiln::RenderScene both = scene;
    const auto plan = [&](const kiln::RenderScene& of) {
        const kiln::Bounds casters{glm::vec3(-3), glm::vec3(3)};
        return kiln::plan_shadows(of, 1.0f, casters, 1024, 1000.0f, of.probes);
    };
    CHECK(plan(scene).views.size() == kiln::kShadowCascades);
    CHECK(plan(scene).lights[0].first == plan(scene).lights[1].first);
    CHECK(plan(scene).lights[0].count == kiln::kShadowCascades);
    const kiln::FloatImage two = draw("hdr");
    for (size_t i = 0; i < one.values.size(); ++i) {
        CHECK(two.values[i] == doctest::Approx(one.values[i]).epsilon(0.02));
    }
    // One that clearly comes from elsewhere has its own, and so has one without shadows.
    scene.lights[1].direction = glm::normalize(moon.direction + glm::vec3(0, 0.02f, 0));
    CHECK(plan(scene).views.size() == 2 * kiln::kShadowCascades);
    scene = both;
    scene.lights[0].light.shadows = false;
    CHECK(plan(scene).views.size() == kiln::kShadowCascades);
    CHECK(plan(scene).lights[0].count == 0);
}

namespace {

// Rings of hills around the middle, in 65535 parts of the height.
float hills(float x, float z) {
    return 30000.0f + 20000.0f * std::sin(0.4f * std::sqrt(x * x + z * z));
}

// A meadow on a landscape of 40 meters, up to a height of 4.
kiln::RenderScene::CopiedMesh meadow(kiln::RenderScene& scene, const kiln::GrassTuft& tuft,
                                     const kiln::GrassLook& look) {
    auto land = std::make_shared<kiln::Terrain>();
    land->points = 33;
    land->size = {40, 4, 40};
    for (uint32_t z = 0; z < land->points; ++z) {
        for (uint32_t x = 0; x < land->points; ++x) {
            land->heights.push_back(static_cast<uint16_t>(
                hills(static_cast<float>(x) - 16.0f, static_cast<float>(z) - 16.0f)));
        }
    }
    kiln::measure_patches(*land);
    kiln::RenderScene::CopiedMesh grass;
    grass.places = std::make_shared<const kiln::CopyTiles>(
        kiln::CopyTiles::grow(land, {}, {tuft.tufts(), 0.9f, 1.1f, 90.0f, 3}).value());
    grass.mesh = static_cast<uint32_t>(kiln::builtin_meshes().size() + scene.meshes.size());
    scene.meshes.push_back(std::make_shared<kiln::Geometry>(kiln::make_grass_tuft(tuft)));
    grass.material = static_cast<uint32_t>(scene.materials.size());
    scene.materials.push_back(kiln::grass_material(tuft, look, 90.0f));
    grass.casts_shadows = false;
    grass.max_distance = 200.0f;
    return grass;
}

double mean_of(const kiln::FloatImage& image, uint32_t channel) {
    double sum = 0.0;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) sum += image.at(x, y, channel);
    }
    return sum / (double{kSize} * kSize);
}

}  // namespace

TEST_CASE_FIXTURE(Fixture, "each blade of grass stands on the landscape") {
    kiln::GrassTuft tuft;
    tuft.density = 40.0f;
    tuft.height = 0.2f;
    tuft.width = 0.1f;
    tuft.bend = 1.5f;
    scene.copies = {meadow(scene, tuft, {.wind = 0.0f})};
    scene.camera_world = looking({0, -1, 0}, {0, 10, 0});
    const kiln::FloatImage depth = still("depth");
    const float half = std::tan(glm::radians(scene.camera.fov) * 0.5f);
    size_t found = 0;
    size_t wrong = 0;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            const float away = depth.at(x, y, 0);
            if (away == 0.0f) continue;
            ++found;
            const auto aside = [&](uint32_t pixel) {
                const float share = (static_cast<float>(pixel) + 0.5f) / static_cast<float>(kSize);
                // In squares of the landscape.
                return (share * 2.0f - 1.0f) * half * away / 40.0f * 32.0f;
            };
            const float ground = hills(aside(x), aside(y)) / 65535.0f * 4.0f;
            const float above = 10.0f - away - ground;
            wrong += above > -0.15f && above < 0.5f ? 0 : 1;
        }
    }
    CHECK(found > 30);
    CHECK(wrong <= found / 50);
}

TEST_CASE_FIXTURE(Fixture, "grass covers as much with fewer blades") {
    scene.occlusion_radius = 0.0f;
    kiln::GrassTuft tuft;
    // Thin enough for some of the ground to be seen in between.
    tuft.density = 120.0f;
    tuft.width = 0.01f;
    scene.copies = {meadow(scene, tuft, {})};
    for (const float away : {6.0f, 20.0f, 60.0f}) {
        CAPTURE(away);
        const glm::vec3 view = glm::normalize(glm::vec3(0.1f, -0.7f, -1));
        scene.camera_world = looking(view, -view * away);
        // At any distance, the same part of the meadow.
        scene.camera.fov = glm::degrees(2.0f * std::atan(3.0f / away));
        kiln::RenderScene::LightSource sun;
        sun.light.type = kiln::LightType::kDirectional;
        sun.light.intensity = 5.0f;
        sun.light.shadows = false;
        sun.direction = glm::normalize(glm::vec3(0.2f, -1, -0.3f));
        scene.lights = {sun};
        scene.draws_all = true;
        const double all = mean_of(still("hdr"), 1);
        const uint32_t most = renderer->shown_triangles();
        scene.draws_all = false;
        const double fewer = mean_of(still("hdr"), 1);
        CHECK(all > 0.0);
        CHECK(fewer == doctest::Approx(all).epsilon(0.2));
        if (away > 10.0f) CHECK(renderer->shown_triangles() < most / 2);
    }
}

TEST_CASE_FIXTURE(Fixture, "light shines through leaves and grass") {
    // A sheet between the camera and the sun.
    scene.instances = {{glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {1, 0, 0}), kPlane, 0}};
    scene.materials[0].double_sided = true;
    scene.materials[0].base_color = {0.2f, 0.5f, 0.1f};
    kiln::RenderScene::LightSource sun;
    sun.light.type = kiln::LightType::kDirectional;
    sun.light.intensity = 5.0f;
    sun.direction = {0, 0, 1};
    scene.lights = {sun};
    CHECK(draw("hdr").at(kCenter, kCenter, 1) < 0.001f);
    scene.materials[0].finish = kiln::Finish::kLeaf;
    const kiln::FloatImage leaf = draw("hdr");
    CHECK(leaf.at(kCenter, kCenter, 1) > 0.1f);
    CHECK(leaf.at(kCenter, kCenter, 1) > 2.0f * leaf.at(kCenter, kCenter, 0));
    // Not if something is in the way.
    scene.instances.push_back({glm::translate(glm::mat4(1.0f), {0, 0, -2}), kCube, 0});
    CHECK(draw("hdr").at(kCenter, kCenter, 1) < 0.01f);

    // A black leaf with the sun behind the camera only mirrors. A shader can take that away.
    scene.instances.pop_back();
    scene.lights[0].direction = {0, 0, -1};
    scene.materials[0].base_color = glm::vec3(0.0f);
    const float mirrors = draw("hdr").at(kCenter, kCenter, 1);
    CHECK(mirrors > 0.01f);
    scene.materials[0].custom =
        shader_from("void surface(inout Surface surface, Place at) { surface.shine = 0.25; }\n");
    CHECK(draw("hdr").at(kCenter, kCenter, 1) == doctest::Approx(0.25f * mirrors).epsilon(0.05));
    scene.materials[0].custom = nullptr;
    scene.instances.clear();

    kiln::GrassTuft tuft;
    scene.copies = {meadow(scene, tuft, {.translucency = 0.0f})};
    scene.lights[0].direction = glm::normalize(glm::vec3(0, -0.3f, 1));
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.3f, -1)), {0, 4, 6});
    const double without = mean_of(still("hdr"), 1);
    scene.materials[scene.copies[0].material].finish_strength = 1.0f;
    CHECK(mean_of(still("hdr"), 1) > 1.3 * without);
}

TEST_CASE_FIXTURE(Fixture, "wind moves the tips of grass and not its roots") {
    kiln::GrassTuft tuft;
    tuft.density = 400.0f;
    scene.copies = {meadow(scene, tuft, {.wind = 8.0f})};
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.5f, -1)), {0, 4, 6});
    const auto changed = [&] {
        scene.time = 10.0f;
        const kiln::FloatImage before = still("depth");
        scene.time = 11.3f;
        const kiln::FloatImage after = still("depth");
        size_t count = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                count += std::abs(before.at(x, y, 0) - after.at(x, y, 0)) > 0.005f ? 1 : 0;
            }
        }
        return count;
    };
    CHECK(changed() > kSize * kSize / 20);
    kiln::TexturedMaterial& material = scene.materials[scene.copies[0].material];
    material = kiln::grass_material(tuft, {.wind = 0.0f}, 90.0f);
    CHECK(changed() == 0);
}

TEST_CASE_FIXTURE(Fixture, "grass can be seen without textures and as wires") {
    kiln::GrassTuft tuft;
    scene.environment = glm::vec3(0.5f);
    const auto grass = meadow(scene, tuft, {});
    scene.camera_world = looking(glm::normalize(glm::vec3(0, -0.5f, -1)), {0, 4, 6});
    const kiln::RenderScene empty = scene;
    scene.copies = {grass};
    const kiln::RenderScene full = scene;
    for (const bool wires : {false, true}) {
        if (wires && !device->info().wireframe) continue;
        CAPTURE(wires);
        kiln::ViewOptions options;
        options.textures = false;
        options.wireframe = wires;
        scene = empty;
        kiln::apply_view(scene, options);
        const kiln::FloatImage without = draw("hdr");
        scene = full;
        kiln::apply_view(scene, options);
        const kiln::FloatImage with = draw("hdr");
        size_t different = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                different += std::abs(with.at(x, y, 1) - without.at(x, y, 1)) > 0.01f ? 1 : 0;
            }
        }
        CHECK(different > kSize * kSize / 20);
    }
}
