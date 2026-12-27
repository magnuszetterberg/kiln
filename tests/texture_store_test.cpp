#include "kiln/render/texture_store.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "kiln/assets/texture.h"
#include "kiln/render/gpu_device.h"

namespace {

constexpr uint32_t kSide = 1024;
// About, with all smaller versions.
constexpr uint64_t kBytes = uint64_t{kSide} * kSide * 4 * 4 / 3;
constexpr uint64_t kCount = 12;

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
        const std::vector<uint8_t> pixels(size_t{kSide} * kSide * 4, 200);
        for (uint64_t i = 0; i < kCount; ++i) {
            images.push_back(kiln::make_texture(kSide, kSide, pixels, kiln::TextureUse::kColor));
        }
    }
    ~Fixture() {
        for (const std::string& message : device->messages()) FAIL_CHECK(message);
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    // Returns how many images can be seen.
    size_t draw(kiln::TextureStore& store, uint64_t room, bool at_once = true) {
        store.start_frame(room, at_once);
        size_t shown = 0;
        for (const auto& image : images) {
            shown += store.slots(image).image != kiln::TextureStore::kNone ? 1 : 0;
        }
        store.finish_frame();
        device->rhi()->runGarbageCollection();
        return shown;
    }
    // Until nothing changes anymore.
    void settle(kiln::TextureStore& store, uint64_t room) {
        for (int frame = 0; frame < 400; ++frame) {
            const size_t shown = draw(store, room);
            fewest = std::min(fewest, shown);
            most = std::max(most, store.bytes_on_gpu());
            if (store.is_busy()) continue;
            CHECK(shown == kCount);
            // Until the GPU has given back what was replaced.
            for (int more = 0; more < 10; ++more) draw(store, room);
            return;
        }
        FAIL("it never settles");
    }

    std::unique_ptr<kiln::GpuDevice> device;
    std::vector<std::shared_ptr<const kiln::Texture>> images;
    uint64_t most = 0;
    size_t fewest = kCount;
};

}  // namespace

TEST_CASE_FIXTURE(Fixture, "images that get smaller take little more memory meanwhile") {
    for (const bool at_once : {true, false}) {
        kiln::TextureStore store(device->rhi());
        for (int frame = 0; frame < 200; ++frame) draw(store, UINT64_MAX, at_once);
        const uint64_t all = store.bytes_on_gpu();
        CHECK(all == doctest::Approx(static_cast<double>(kCount * kBytes)).epsilon(0.001));
        // Something else takes memory, so there is suddenly half the room.
        const uint64_t room = all / 2;
        most = 0;
        settle(store, room);
        CHECK(store.bytes_on_gpu() <= room);
        // Those of one image, or a sixteenth of the room.
        CHECK(most <= all + std::max(room / 16, kBytes / 4 + 1024));
        // They come back.
        settle(store, UINT64_MAX);
        CHECK(store.bytes_on_gpu() == all);
    }
    CHECK(fewest == kCount);
}

TEST_CASE_FIXTURE(Fixture, "images get smaller instead of ending the game without memory") {
    // The driver promises more than there is.
    const uint64_t memory = kCount * kBytes / 3;
    kiln::TextureStore store(device->rhi(), memory);
    settle(store, UINT64_MAX);
    CHECK(most <= memory);
    // Some of it is left for everything else.
    CHECK(store.bytes_on_gpu() <= memory / 10 * 9);
    // But they are not much smaller than they need to be.
    CHECK(store.bytes_on_gpu() >= memory / 4);
}
