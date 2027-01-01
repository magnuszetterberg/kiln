#include "kiln/render/fluids.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/packing.hpp>
#include <string>

#include "kiln/render/compute_pass.h"
#include "kiln/render/gpu_device.h"
#include "kiln/render/ripples.h"
#include "kiln/render/shaders.h"

namespace {

struct Drop {
    glm::vec3 place;
    glm::vec3 speed;
};

struct Pool {
    Pool() {
        const char* validation = std::getenv("KILN_TEST_VALIDATION");
        const char* name = std::getenv("KILN_TEST_DEVICE");
        kiln::GpuDeviceOptions options;
        options.validation = validation == nullptr || std::string(validation) != "0";
        options.device_name = name != nullptr ? name : "";
        auto created = kiln::GpuDevice::create(options);
        REQUIRE(created.ok());
        device = std::move(created.value());
        fluids = std::make_unique<kiln::Fluids>(device->rhi());
        REQUIRE(fluids->ready());
        commands = device->rhi()->createCommandList();
        scene.time = 1.0;
        kiln::RenderScene::FluidPlace place;
        place.fluid.size = {1.6f, 1.6f, 0.8f};
        place.fluid.detail = 0.05f;
        place.fluid.count = 40000;
        place.id = 1;
        scene.fluids = {place};
        // A basin of 0.8 by 0.4 meters, with its floor at 0.
        add_box({0.0f, -0.1f, 0.0f}, {1.2f, 0.2f, 0.8f});
        add_box({-0.5f, 0.0f, 0.0f}, {0.2f, 1.2f, 0.8f});
        add_box({0.5f, 0.0f, 0.0f}, {0.2f, 1.2f, 0.8f});
        add_box({0.0f, 0.0f, -0.3f}, {1.2f, 1.2f, 0.2f});
        add_box({0.0f, 0.0f, 0.3f}, {1.2f, 1.2f, 0.2f});
    }
    ~Pool() {
        for (const std::string& message : device->messages()) FAIL_CHECK(message);
    }
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

    size_t add_box(glm::vec3 middle, glm::vec3 size) {
        kiln::RenderScene::FluidBody body;
        body.place = glm::translate(glm::mat4(1.0f), middle);
        body.half = 0.5f * size;
        body.id = scene.fluid_bodies.size() + 1;
        scene.fluid_bodies.push_back(body);
        return scene.fluid_bodies.size() - 1;
    }
    void pour(glm::vec3 place, float liters_per_second) {
        kiln::RenderScene::FluidSourcePlace source;
        source.place = glm::rotate(glm::translate(glm::mat4(1.0f), place), glm::radians(-90.0f),
                                   glm::vec3(1, 0, 0));
        source.source.flow = liters_per_second;
        source.source.radius = 0.1f;
        scene.fluid_sources = {source};
    }
    void wait(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f + 0.5f); ++i) {
            commands->open();
            fluids->step(commands, scene);
            commands->close();
            device->rhi()->executeCommandList(commands);
            scene.time += 1.0 / 60.0;
            if (i % 30 == 29) device->rhi()->waitForIdle();
        }
        device->rhi()->waitForIdle();
        device->rhi()->runGarbageCollection();
    }
    template <typename T>
    std::vector<T> read(nvrhi::IBuffer* buffer, size_t count) {
        nvrhi::BufferDesc desc;
        desc.byteSize = std::max<size_t>(count, 1) * sizeof(T);
        desc.cpuAccess = nvrhi::CpuAccessMode::Read;
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        const nvrhi::BufferHandle copy = device->rhi()->createBuffer(desc);
        commands->open();
        commands->copyBuffer(copy, 0, buffer, 0, desc.byteSize);
        commands->close();
        device->rhi()->executeCommandList(commands);
        device->rhi()->waitForIdle();
        std::vector<T> result(count);
        std::memcpy(result.data(), device->rhi()->mapBuffer(copy, nvrhi::CpuAccessMode::Read),
                    count * sizeof(T));
        device->rhi()->unmapBuffer(copy);
        return result;
    }
    std::vector<Drop> drops() {
        const kiln::Fluids::Volume& volume = fluids->volumes().at(0);
        const uint32_t count = read<uint32_t>(volume.counts, 1)[0];
        std::vector<Drop> found;
        for (const auto& p : read<kiln::Fluids::Particle>(volume.particles[volume.turn], count)) {
            found.push_back({volume.corner + p.place * volume.cell,
                             {glm::unpackHalf2x16(p.moves[0]), glm::unpackHalf2x16(p.moves[1]).x}});
        }
        return found;
    }

    std::unique_ptr<kiln::GpuDevice> device;
    std::unique_ptr<kiln::Fluids> fluids;
    nvrhi::CommandListHandle commands;
    kiln::RenderScene scene;
};

float height_below(std::vector<Drop> drops, float share) {
    const auto at =
        drops.begin() + static_cast<std::ptrdiff_t>(share * static_cast<float>(drops.size() - 1));
    std::nth_element(drops.begin(), at, drops.end(),
                     [](const Drop& a, const Drop& b) { return a.place.y < b.place.y; });
    return at->place.y;
}

float average_speed(const std::vector<Drop>& drops) {
    float sum = 0.0f;
    for (const Drop& drop : drops) sum += glm::length(drop.speed);
    return sum / static_cast<float>(drops.size());
}

}  // namespace

TEST_CASE_FIXTURE(Pool, "poured water fills a basin as high as its volume, and comes to rest") {
    pour({0.0f, 0.5f, 0.0f}, 32.0f);
    wait(2.0f);
    scene.fluid_sources.clear();
    // 64 liters on 0.32 square meters.
    for (int i = 0; i < 5; ++i) {
        wait(2.0f);
        const std::vector<Drop> all = drops();
        MESSAGE(all.size() << " drops, top " << height_below(all, 0.98f) << ", middle "
                           << height_below(all, 0.5f) << ", speed " << average_speed(all));
    }
    const std::vector<Drop> all = drops();
    // Each has a quarter of a cell.
    CHECK(all.size() == doctest::Approx(64.0 / 0.03125).epsilon(0.01));
    CHECK(std::abs(height_below(all, 0.98f) - 0.2f) < 0.02f);
    CHECK(std::abs(height_below(all, 0.5f) - 0.1f) < 0.01f);
    CHECK(average_speed(all) < 0.05f);
}

TEST_CASE_FIXTURE(Pool, "deep water is squeezed nowhere, wherever the floor is in the grid") {
    for (const float offset : {0.0f, 0.0125f, 0.025f, 0.0375f}) {
        CAPTURE(offset);
        scene.fluids[0].center = {0.0f, offset, 0.4f * offset};
        scene.fluids[0].id += 1;
        // 160 liters on 0.32 square meters.
        pour({0.1f, 0.75f, 0.0f}, 40.0f);
        wait(4.0f);
        scene.fluid_sources.clear();
        wait(3.0f);
        const std::vector<Drop> all = drops();
        CHECK(std::abs(height_below(all, 0.98f) - 0.5f) < 0.04f);
        std::array<float, 10> layers{};
        for (const Drop& drop : all) {
            const auto layer = static_cast<size_t>(std::max(drop.place.y, 0.0f) / 0.05f);
            if (layer < layers.size()) layers[layer] += 1.0f;
        }
        const float usual = 0.32f * 0.05f / 0.16f * static_cast<float>(all.size());
        for (size_t i = 0; i < 8; ++i) {
            CAPTURE(i);
            CHECK(std::abs(layers[i] / usual - 1.0f) < 0.2f);
        }
    }
}

TEST_CASE_FIXTURE(Pool, "water falls as fast as everything else, and what leaves the box is gone") {
    scene.fluid_bodies.clear();
    pour({0.0f, 0.7f, 0.0f}, 20.0f);
    wait(1.0f);
    // From 0.64 m/s at the source, over a meter.
    const float start = 0.02f / (3.14159f * 0.01f);
    const float expected = std::sqrt(start * start + 2.0f * 9.81f * 1.0f);
    float sum = 0.0f;
    float count = 0.0f;
    for (const Drop& drop : drops()) {
        CHECK(drop.place.y > -0.91f);
        if (std::abs(drop.place.y + 0.3f) > 0.05f) continue;
        sum -= drop.speed.y;
        count += 1.0f;
    }
    CHECK(count > 10.0f);
    CHECK(std::abs(sum / count - expected) < 0.05f * expected);
    scene.fluid_sources.clear();
    wait(1.0f);
    CHECK(drops().empty());
}

TEST_CASE_FIXTURE(Pool, "water runs over the lowest edge, and nowhere else") {
    // The wall on the right is only 0.15 meters high.
    scene.fluid_bodies[2].place[3].y = -0.45f;
    pour({-0.2f, 0.5f, 0.0f}, 10.0f);
    wait(8.0f);
    float highest = 0.0f;
    size_t right = 0;
    size_t elsewhere = 0;
    size_t inside = 0;
    for (const Drop& drop : drops()) {
        const glm::vec3 p = drop.place;
        if (p.x > 0.6f) {
            ++right;
        } else if (p.x < -0.4f || std::abs(p.z) > 0.2f || p.y < 0.0f) {
            ++elsewhere;
        } else if (p.x < 0.4f) {
            ++inside;
            if (p.x > 0.0f) highest = std::max(highest, p.y);
        }
    }
    MESSAGE(right << " over the edge, " << inside << " inside up to " << highest);
    CHECK(right > 20);
    CHECK(elsewhere == 0);
    CHECK(highest > 0.15f);
    CHECK(highest < 0.27f);
    // As much runs out as is poured, so it stays as full as it is.
    wait(3.0f);
    size_t later = 0;
    for (const Drop& drop : drops()) {
        if (std::abs(drop.place.x) < 0.4f && drop.place.y > 0.0f) ++later;
    }
    CHECK(std::abs(static_cast<float>(later) / static_cast<float>(inside) - 1.0f) < 0.1f);
}

TEST_CASE_FIXTURE(Pool, "a block that moves into water lifts it, and water closes behind it") {
    pour({0.0f, 0.5f, 0.0f}, 32.0f);
    wait(2.0f);
    scene.fluid_sources.clear();
    const size_t block = add_box({0.0f, 0.75f, 0.0f}, {0.3f, 0.6f, 0.4f});
    wait(2.0f);
    const size_t before = drops().size();
    const auto move_to = [&](float height, float speed) {
        float& y = scene.fluid_bodies[block].place[3].y;
        while (std::abs(y - height) > 1e-4f) {
            y += std::clamp(height - y, -speed / 60.0f, speed / 60.0f);
            wait(1.0f / 60.0f);
        }
    };
    move_to(0.4f, 0.5f);
    wait(4.0f);
    // It is 0.1 meters above the floor, and takes 0.3 of 0.8 meters of what is higher.
    const float expected = 0.1f + (0.064f - 0.032f) / (0.5f * 0.4f);
    std::vector<Drop> all = drops();
    CHECK(all.size() == before);
    CHECK(std::abs(height_below(all, 0.98f) - expected) < 0.03f);
    size_t within = 0;
    for (const Drop& drop : all) {
        if (std::abs(drop.place.x) < 0.145f && drop.place.y > 0.105f) ++within;
    }
    CHECK(within == 0);
    move_to(0.75f, 0.5f);
    wait(4.0f);
    all = drops();
    CHECK(all.size() == before);
    CHECK(std::abs(height_below(all, 0.98f) - 0.2f) < 0.02f);
}

TEST_CASE_FIXTURE(Pool, "blocks side by side hold water, wherever the grid is") {
    scene.fluid_bodies.clear();
    constexpr float kSide = 0.23f;
    for (int x = -2; x <= 2; ++x) {
        for (int z = -1; z <= 1; ++z) {
            const glm::vec3 place = kSide * glm::vec3(x, 0, z) + glm::vec3(0.013f, 0.007f, 0.004f);
            add_box(place, glm::vec3(kSide));
            const bool inside = std::abs(x) < 2 && z == 0;
            if (!inside) add_box(place + glm::vec3(0, kSide, 0), glm::vec3(kSide));
        }
    }
    // Three quarters of what fits.
    pour({0.0f, 0.6f, 0.0f}, 13.7f);
    wait(2.0f);
    scene.fluid_sources.clear();
    const size_t before = drops().size();
    wait(6.0f);
    size_t outside = 0;
    for (const Drop& drop : drops()) {
        const glm::vec3 p = drop.place - glm::vec3(0.013f, 0.007f, 0.004f);
        if (std::abs(p.x) > 1.5f * kSide || std::abs(p.z) > 0.5f * kSide || p.y < 0.5f * kSide) {
            if (outside < 8) MESSAGE((p.x / kSide) << " " << (p.y / kSide) << " " << (p.z / kSide));
            ++outside;
        }
    }
    MESSAGE(before << " drops, later " << drops().size() << ", outside " << outside);
    CHECK(drops().size() == before);
    CHECK(outside == 0);
}

// Runs the filter that makes one surface of drops along rows.
TEST_CASE_FIXTURE(Pool, "drops in front of a pool do not smear over it, and it gets smooth") {
    struct Job {  // must match fluid_smooth.comp
        glm::ivec2 way{1, 0};
        float pixels = 500.0f;
        float radius = 0.02f;
        float wide = 3.0f;
        uint32_t is_first = 0;
    };
    constexpr uint32_t kWidth = 64;
    nvrhi::IDevice* rhi = device->rhi();
    using Item = nvrhi::BindingLayoutItem;
    using Resource = nvrhi::BindingSetItem;
    const kiln::ComputePass pass(
        rhi, kiln::shaders::fluid_smooth_comp(),
        {Item::PushConstants(0, sizeof(Job)), Item::Texture_SRV(0), Item::Texture_UAV(0)});
    REQUIRE(pass.ready());
    const auto format = nvrhi::Format::R32_FLOAT;
    const nvrhi::TextureHandle from =
        kiln::make_storage_texture(rhi, "distances", format, kWidth, kWidth);
    const nvrhi::TextureHandle to =
        kiln::make_storage_texture(rhi, "smooth", format, kWidth, kWidth);
    const nvrhi::BindingSetHandle bindings =
        pass.bind({Resource::PushConstants(0, sizeof(Job)), Resource::Texture_SRV(0, from),
                   Resource::Texture_UAV(0, to)});
    // One row of distances is enough.
    const auto smooth = [&](const auto& distance) {
        std::vector<float> values(kWidth * kWidth);
        for (uint32_t i = 0; i < values.size(); ++i) values[i] = distance(i % kWidth);
        nvrhi::TextureDesc desc = to->getDesc();
        desc.isUAV = false;
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        const nvrhi::StagingTextureHandle copy =
            rhi->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        commands->open();
        commands->writeTexture(from, 0, 0, values.data(), kWidth * sizeof(float));
        pass.run(commands, bindings, kWidth, kWidth, 1, Job{});
        commands->copyTexture(copy, nvrhi::TextureSlice(), to, nvrhi::TextureSlice());
        commands->close();
        rhi->executeCommandList(commands);
        rhi->waitForIdle();
        size_t pitch = 0;
        const void* data =
            rhi->mapStagingTexture(copy, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch);
        std::array<float, kWidth> row{};
        std::memcpy(row.data(), data, sizeof(row));
        rhi->unmapStagingTexture(copy);
        return row;
    };
    // A pool whose odd pixels are closer than its even ones
    const auto even = smooth([](uint32_t x) { return x % 2 == 0 ? 5.01f : 4.99f; });
    for (uint32_t x = 24; x < 40; ++x) {
        CAPTURE(x);
        CHECK(even[x] == doctest::Approx(5.0f).epsilon(0.0004));
    }
    // Drops to the right, each a little closer than the one before
    const auto drops = smooth(
        [](uint32_t x) { return x <= 32 ? 5.0f : 5.0f - 0.035f * static_cast<float>(x - 32); });
    CHECK(drops[32] > 5.0f - 0.03f);
    CHECK(drops[31] > 5.0f - 0.02f);
}

TEST_CASE_FIXTURE(Pool, "a stream that falls into a lake makes rings, which spread and calm down") {
    scene.fluid_bodies.clear();
    kiln::RenderScene::WaterPlace lake;
    lake.water.width = lake.water.length = 5.0f;
    scene.waters = {lake};
    pour({0.0f, 0.6f, 0.0f}, 10.0f);
    kiln::Ripples ripples(device->rhi());
    REQUIRE(ripples.ready());
    constexpr uint32_t kSize = kiln::Ripples::kSize;
    const auto flow = [&](float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f + 0.5f); ++i) {
            commands->open();
            fluids->step(commands, scene);
            ripples.place(scene);
            ripples.step(commands, scene, *fluids);
            commands->close();
            device->rhi()->executeCommandList(commands);
            scene.time += 1.0 / 60.0;
            if (i % 30 == 29) device->rhi()->waitForIdle();
        }
    };
    // How high the ripples are on average, so many meters from the stream.
    const auto height_at = [&](float from, float to) {
        const auto cells = read<kiln::Ripples::Cell>(
            ripples.cells(), size_t{2} * kiln::Ripples::kMaxWaters * kSize * kSize);
        const size_t first = size_t{ripples.turn()} * kiln::Ripples::kMaxWaters * kSize * kSize;
        const glm::vec4 map = ripples.map(0);
        float sum = 0.0f;
        int count = 0;
        for (uint32_t y = 0; y < kSize; ++y) {
            for (uint32_t x = 0; x < kSize; ++x) {
                const glm::vec2 at = glm::vec2(map) + (glm::vec2(x, y) + 0.5f) / (map.z * kSize);
                if (glm::length(at) < from || glm::length(at) > to) continue;
                const float height = cells[first + y * kSize + x].height;
                REQUIRE(std::isfinite(height));
                sum += height * height;
                ++count;
            }
        }
        return std::sqrt(sum / static_cast<float>(count));
    };
    flow(1.0f);
    CHECK(ripples.map(0).z > 0.0f);
    const float close = height_at(0.0f, 0.3f);
    CHECK(close > 0.0005f);
    CHECK(close < 0.05f);
    // They have not got this far.
    CHECK(height_at(1.2f, 1.6f) < 0.02f * close);
    flow(3.0f);
    const float far = height_at(1.2f, 1.6f);
    CHECK(far > 0.02f * height_at(0.0f, 0.3f));
    scene.fluid_sources.clear();
    flow(8.0f);
    CHECK(height_at(0.0f, 1.6f) < 0.2f * far);
    // Without flowing water that reaches it, a lake has no map.
    scene.waters[0].place = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -5.0f, 0.0f));
    ripples.place(scene);
    CHECK(ripples.map(0).z == 0.0f);
}
