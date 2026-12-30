#include "kiln/render/mesh_store.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>

#include "kiln/assets/levels.h"
#include "kiln/render/gpu_device.h"

namespace {

constexpr float kFar = INFINITY;

// A hilly square with 2 * size * size triangles.
std::shared_ptr<const kiln::Geometry> make_hills(uint32_t size, float seed) {
    auto mesh = std::make_shared<kiln::Geometry>();
    for (uint32_t y = 0; y <= size; ++y) {
        for (uint32_t x = 0; x <= size; ++x) {
            const float across = static_cast<float>(x) / static_cast<float>(size);
            const float along = static_cast<float>(y) / static_cast<float>(size);
            const float high =
                0.05f * std::sin(20.0f * across + seed) * std::cos(17.0f * along + seed);
            mesh->vertices.push_back({{across, high, along}, across, {0, 1, 0}, along});
        }
    }
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const uint32_t first = y * (size + 1) + x;
            const uint32_t below = first + size + 1;
            mesh->indices.insert(mesh->indices.end(),
                                 {first, below, first + 1, first + 1, below, below + 1});
        }
    }
    kiln::add_levels(*mesh);
    return mesh;
}

uint64_t bytes_of(const kiln::Geometry& mesh) {
    uint64_t indices = mesh.indices.size();
    for (const kiln::Geometry::Level& level : mesh.levels) indices += level.indices.size();
    return (mesh.vertices.size() + mesh.level_vertices.size()) * sizeof(kiln::PackedVertex) +
           indices * sizeof(uint32_t);
}

struct Fixture {
    Fixture() {
        const char* validation = std::getenv("KILN_TEST_VALIDATION");
        const char* name = std::getenv("KILN_TEST_DEVICE");
        kiln::GpuDeviceOptions options;
        options.validation = validation == nullptr || std::string(validation) != "0";
        options.device_name = name != nullptr ? name : "";
        auto created = kiln::GpuDevice::create(options);
        REQUIRE(created.ok());
        device = std::move(created.value());
        for (int i = 0; i < 12; ++i) {
            meshes.push_back(
                make_hills(40 + 8 * static_cast<uint32_t>(i % 5), static_cast<float>(i)));
            REQUIRE(meshes.back()->levels.size() >= 2);
            all += bytes_of(*meshes.back());
        }
    }
    ~Fixture() {
        for (const std::string& message : device->messages()) FAIL_CHECK(message);
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    void send(const std::function<void(nvrhi::ICommandList*)>& work) {
        const nvrhi::CommandListHandle list = device->rhi()->createCommandList();
        list->open();
        work(list);
        list->close();
        device->rhi()->executeCommandList(list);
    }

    void update(kiln::MeshStore& store, std::vector<float> pixel_sizes, bool hurry = true,
                uint32_t room = 0) {
        store.set_meshes(meshes);
        store.update({std::move(pixel_sizes), 1.0f, room, hurry},
                     [this](const auto& work) { send(work); });
    }

    template <typename T>
    std::vector<T> read(nvrhi::IBuffer* buffer) {
        nvrhi::BufferDesc desc;
        desc.byteSize = buffer->getDesc().byteSize;
        desc.cpuAccess = nvrhi::CpuAccessMode::Read;
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        const nvrhi::BufferHandle copy = kiln::create_buffer(device->rhi(), desc);
        send([&](nvrhi::ICommandList* list) {
            list->copyBuffer(copy, 0, buffer, 0, desc.byteSize);
        });
        device->rhi()->waitForIdle();
        std::vector<T> data(desc.byteSize / sizeof(T));
        const void* mapped = device->rhi()->mapBuffer(copy, nvrhi::CpuAccessMode::Read);
        REQUIRE(mapped != nullptr);
        std::memcpy(data.data(), mapped, data.size() * sizeof(T));
        device->rhi()->unmapBuffer(copy);
        return data;
    }

    // Compares every level that is there with the one on the CPU.
    void check(const kiln::MeshStore& store) {
        const auto vertices = read<kiln::PackedVertex>(store.vertices());
        const auto indices = read<uint32_t>(store.indices());
        const size_t builtin = store.ranges().size() - meshes.size();
        for (size_t i = 0; i < meshes.size(); ++i) {
            CAPTURE(i);
            const kiln::MeshRange& range = store.ranges()[builtin + i];
            const kiln::Geometry& mesh = *meshes[i];
            REQUIRE(range.missing + range.levels.size() == mesh.levels.size());
            for (size_t level = 0; level <= range.levels.size(); ++level) {
                CAPTURE(level);
                const size_t of_mesh = range.missing + level;
                const std::vector<uint32_t>& wanted =
                    of_mesh == 0 ? mesh.indices : mesh.levels[of_mesh - 1].indices;
                const uint32_t first =
                    level == 0 ? range.first_index : range.levels[level - 1].first_index;
                const uint32_t count =
                    level == 0 ? range.index_count : range.levels[level - 1].index_count;
                REQUIRE(count == wanted.size());
                size_t wrong = 0;
                for (size_t k = 0; k < wanted.size(); ++k) {
                    const uint32_t number = wanted[k];
                    const glm::vec3 place =
                        number < mesh.vertices.size()
                            ? mesh.vertices[number].position
                            : mesh.level_vertices[number - mesh.vertices.size()].position;
                    const uint32_t found = indices.at(first + k);
                    const size_t at = static_cast<size_t>(range.first_vertex) + found;
                    wrong += found >= range.vertex_count || vertices.at(at).position != place;
                }
                CHECK(wrong == 0);
            }
        }
    }

    size_t missing(const kiln::MeshStore& store, size_t mesh) const {
        return store.ranges()[store.ranges().size() - meshes.size() + mesh].missing;
    }

    std::unique_ptr<kiln::GpuDevice> device;
    kiln::MeshStore::Meshes meshes;
    uint64_t all = 0;  // bytes of all meshes
};

}  // namespace

TEST_CASE_FIXTURE(Fixture, "meshes that fit are always there") {
    kiln::MeshStore store(device->rhi(), 4 * all);
    update(store, {});
    CHECK_FALSE(store.streams());
    CHECK(store.settled());
    for (size_t i = 0; i < meshes.size(); ++i) CHECK(missing(store, i) == 0);
    check(store);

    // Another one moves none of those before.
    const uint32_t id = store.ranges().back().id;
    meshes.push_back(make_hills(50, 100.0f));
    update(store, {}, false);
    CHECK(store.ranges()[store.ranges().size() - 2].id == id);
    check(store);
}

TEST_CASE_FIXTURE(Fixture, "large meshes only have the levels that the camera needs") {
    kiln::MeshStore store(device->rhi(), all * 3 / 2);
    std::vector<float> sizes(meshes.size(), kFar);
    update(store, sizes);
    CHECK(store.streams());
    for (size_t i = 0; i < meshes.size(); ++i) CHECK(missing(store, i) == meshes[i]->levels.size());
    check(store);

    // For a larger buffer, there would have to be room for both.
    const nvrhi::IBuffer* vertices = store.vertices();

    // Near one of them. The first frame that needs it only begins to load.
    sizes[3] = 0.0f;
    update(store, sizes, false);
    CHECK_FALSE(store.settled());
    for (int i = 0; i < 10 && !store.settled(); ++i) update(store, sizes, false);
    CHECK(store.settled());
    CHECK(missing(store, 3) == 0);
    CHECK(missing(store, 4) == meshes[4]->levels.size());
    check(store);

    CHECK(store.vertices() == vertices);

    // It stays while there is room.
    sizes[3] = kFar;
    update(store, sizes);
    CHECK(missing(store, 3) == 0);
}

TEST_CASE_FIXTURE(Fixture, "with little memory, all meshes are there, but simpler") {
    const uint64_t limit = all / 4;
    kiln::MeshStore store(device->rhi(), limit);
    std::vector<float> sizes(meshes.size(), 1e-5f);
    sizes[0] = 0.0f;
    std::mt19937 random(7);
    for (int round = 0; round < 60; ++round) {
        CAPTURE(round);
        const bool hurry = round % 3 == 0;
        // The camera moves, and now and then a mesh is replaced.
        for (size_t i = 0; i < sizes.size(); ++i) {
            if (random() % 4 == 0)
                sizes[i] = std::pow(10.0f, -1.0f - static_cast<float>(random() % 5));
        }
        if (round % 10 == 9) {
            meshes[random() % meshes.size()] = make_hills(48, static_cast<float>(round));
        }
        update(store, sizes, hurry, round > 30 ? 1000 : 0);
        uint64_t used = store.vertices()->getDesc().byteSize + store.indices()->getDesc().byteSize;
        used -= round > 30 ? 1500 * sizeof(kiln::PackedVertex) : 0;
        CHECK(used <= limit);
        if (round % 6 == 0) check(store);
    }
    check(store);
}

// Otherwise shadows ask for levels that come and go, and are drawn again each time.
TEST_CASE_FIXTURE(Fixture, "with little memory, it is known which levels are always there") {
    uint64_t less = 0;
    SUBCASE("a third") {}
    SUBCASE("a little less") {
        less = 32'000;
    }
    SUBCASE("less") {
        less = 64'000;
    }
    kiln::MeshStore store(device->rhi(), all / 3 - less);
    std::vector<float> sizes;
    uint32_t better = 0;
    std::vector<float> scales;
    for (int step = 0; step < 40; ++step) {
        CAPTURE(step);
        // The camera goes back and forth a little.
        const float away = 0.004f + 0.0002f * static_cast<float>(step % 4);
        sizes.assign(meshes.size(), away);
        update(store, sizes, step == 0);
        scales.push_back(store.error_scale());
        const size_t builtin = store.ranges().size() - meshes.size();
        for (size_t i = 0; i < meshes.size(); ++i) {
            std::vector<kiln::MeshLevel> levels;
            for (const auto& level : meshes[i]->levels) levels.push_back({0, 0, level.error});
            const uint32_t missing = store.ranges()[builtin + i].missing;
            CHECK(kiln::level_for(levels, away * store.error_scale()) >= missing);
            better += kiln::level_for(levels, away) < missing ? 1 : 0;
        }
    }
    // Without the scale, some would not be there.
    CHECK(better > 0);
    CHECK(scales.front() > 1.0f);
    // It may only change until it has found its place.
    CHECK(std::count(scales.begin() + 4, scales.end(), scales.back()) ==
          static_cast<std::ptrdiff_t>(scales.size()) - 4);
}
