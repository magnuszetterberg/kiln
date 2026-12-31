#include "kiln/render/fluids.h"

#include <algorithm>
#include <cmath>

namespace kiln {
namespace {

// Must match fluid.glsl.
constexpr uint32_t kTileSide = 4;
constexpr uint32_t kTileCells = kTileSide * kTileSide * kTileSide;
constexpr float kUsualCount = 4.0f;
constexpr float kMargin = 2.0f;  // cells around the box, for what is next to the water
constexpr uint32_t kGroup = 64;
constexpr float kGravity = 9.81f;

constexpr int kPressRounds = 3;
// After a longer pause, the rest is left out. A GPU that works too long on one picture is stopped.
constexpr int kMostSteps = 120;

struct Job {
    glm::uvec4 tiles;
    float cell;
    float dt;
    float gravity;
    float passed;
    uint32_t bodies;
    uint32_t step_number;
    uint32_t option;
    uint32_t amount;
    float foam;
};
struct CountJob {
    uint32_t option;
    uint32_t most;
};
struct GpuSource {
    glm::mat4 place;
    glm::vec4 shape;
};
struct Sums {
    uint32_t faces[3];
    uint32_t filled;
};
struct Balance {
    float flows_out;
    float too_much;
    uint32_t low;
    uint32_t high;
};
// Of the numbers in a list that has 8 bits for each, with 0 for none.
constexpr uint32_t kMostBodies = 255;

nvrhi::BufferHandle make_buffer(nvrhi::IDevice* device, const char* name, size_t stride,
                                size_t count, bool writable = true, bool indirect = false) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.byteSize = stride * std::max<size_t>(count, 1);
    desc.canHaveUAVs = writable;
    desc.isDrawIndirectArgs = indirect;
    desc.initialState =
        writable ? nvrhi::ResourceStates::UnorderedAccess : nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_buffer(device, desc);
}

float surrounding_radius(const RenderScene::FluidBody& body) {
    return body.round +
           (body.cylinder ? std::hypot(body.half.x, body.half.y) : glm::length(body.half));
}

}  // namespace

Fluids::Fluids(nvrhi::IDevice* device) : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    std::vector<Item> items = {Item::PushConstants(0, sizeof(Job)), Item::StructuredBuffer_SRV(0),
                               Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2)};
    for (uint32_t slot = 0; slot < 10; ++slot) items.push_back(Item::StructuredBuffer_UAV(slot));
    const ShaderCode codes[kPasses] = {shaders::fluid_pour_comp(),    shaders::fluid_mark_comp(),
                                       shaders::fluid_list_comp(),    shaders::fluid_solids_comp(),
                                       shaders::fluid_gather_comp(),  shaders::fluid_pull_comp(),
                                       shaders::fluid_balance_comp(), shaders::fluid_press_comp(),
                                       shaders::fluid_push_comp(),    shaders::fluid_move_comp()};
    for (size_t pass = 0; pass < kPasses; ++pass) {
        passes_[pass] = pass == 0 ? ComputePass(device, codes[pass], items)
                                  : ComputePass(device, codes[pass], passes_[0]);
    }
    count_ = ComputePass(device, shaders::fluid_count_comp(),
                         {Item::PushConstants(0, sizeof(CountJob)), Item::StructuredBuffer_UAV(0),
                          Item::StructuredBuffer_UAV(1)});
}

bool Fluids::ready() const {
    return count_.ready() && std::all_of(passes_.begin(), passes_.end(),
                                         [](const ComputePass& pass) { return pass.ready(); });
}

void Fluids::make(Volume& volume) {
    volume.cell = volume.settings.detail;
    const glm::vec3 cells = volume.settings.size / volume.cell + 2.0f * kMargin;
    volume.tiles = glm::uvec3(glm::ceil(cells / static_cast<float>(kTileSide)));
    const size_t tiles = size_t{volume.tiles.x} * volume.tiles.y * volume.tiles.z;
    const size_t all = tiles * kTileCells;
    const size_t most = static_cast<size_t>(volume.settings.count);
    for (nvrhi::BufferHandle& particles : volume.particles) {
        particles = make_buffer(device_, "fluid particles", sizeof(Particle), most);
    }
    volume.counts = make_buffer(device_, "fluid counts", sizeof(uint32_t), 4);
    volume.particle_groups =
        make_buffer(device_, "fluid particle groups", sizeof(uint32_t), 4, true, true);
    volume.tile_groups = make_buffer(device_, "fluid tile groups", sizeof(uint32_t), 4, true, true);
    volume.draws = make_buffer(device_, "fluid draws", sizeof(uint32_t), 4, true, true);
    volume.marks = make_buffer(device_, "fluid marks", sizeof(uint32_t), tiles);
    volume.grid = {make_buffer(device_, "fluid tiles", sizeof(uint32_t), tiles),
                   make_buffer(device_, "fluid sums", sizeof(Sums), all),
                   make_buffer(device_, "fluid speeds", sizeof(glm::vec4), all),
                   make_buffer(device_, "fluid solids", 3 * sizeof(uint32_t), all),
                   make_buffer(device_, "fluid pressure", sizeof(glm::vec2), all),
                   make_buffer(device_, "fluid balance", sizeof(Balance), all)};
    using Item = nvrhi::BindingSetItem;
    const std::array<nvrhi::IBuffer*, 3> groups{volume.particle_groups, volume.tile_groups,
                                                volume.draws};
    for (size_t i = 0; i < groups.size(); ++i) {
        volume.count_bindings[i] = count_.bind({Item::PushConstants(0, sizeof(CountJob)),
                                                Item::StructuredBuffer_UAV(0, volume.counts),
                                                Item::StructuredBuffer_UAV(1, groups[i])});
    }
}

uint32_t Fluids::upload(nvrhi::ICommandList* commands, Volume& volume, const RenderScene& scene) {
    if (volume.solids_corner != volume.corner) {
        volume.solids_corner = volume.corner;
        volume.known.clear();
        volume.all_bodies.clear();
        commands->clearBufferUInt(volume.grid[3], 0);
    }
    const glm::vec3 far_corner = volume.corner + glm::vec3(volume.tiles * kTileSide) * volume.cell;
    const glm::vec3 last(volume.tiles - 1u);
    std::vector<bool> is_changed(size_t{volume.tiles.x} * volume.tiles.y * volume.tiles.z);
    std::vector<uint32_t> changed;
    const auto change = [&](const Known& body) {
        for (uint32_t z = body.low.z; z <= body.high.z; ++z) {
            for (uint32_t y = body.low.y; y <= body.high.y; ++y) {
                for (uint32_t x = body.low.x; x <= body.high.x; ++x) {
                    const uint32_t tile = (z * volume.tiles.y + y) * volume.tiles.x + x;
                    if (!is_changed[tile]) changed.push_back(tile);
                    is_changed[tile] = true;
                }
            }
        }
    };
    std::unordered_map<uint64_t, Known> known;
    std::vector<uint64_t> added;
    std::vector<bool> is_used(kMostBodies);
    for (const RenderScene::FluidBody& body : scene.fluid_bodies) {
        const glm::vec3 middle(body.place[3]);
        const glm::vec3 nearest = glm::clamp(middle, volume.corner, far_corner);
        const float reach = surrounding_radius(body) + 3.0f * volume.cell;
        if (glm::distance(middle, nearest) > reach) continue;
        if (known.size() == kMostBodies) break;
        Known now{};
        now.place = body.place;
        now.place[3] -= glm::vec4(volume.corner, 0.0f);
        now.size = glm::vec4(body.half, body.round);
        now.cylinder = body.cylinder;
        const glm::vec3 half =
            body.cylinder ? glm::vec3(body.half.x, body.half.y, body.half.x) : body.half;
        const glm::vec3 around = glm::abs(glm::vec3(body.place[0])) * half.x +
                                 glm::abs(glm::vec3(body.place[1])) * half.y +
                                 glm::abs(glm::vec3(body.place[2])) * half.z + body.round +
                                 2.0f * volume.cell;
        const float side = volume.cell * kTileSide;
        now.low = glm::clamp((glm::vec3(now.place[3]) - around) / side, glm::vec3(0.0f), last);
        now.high = glm::clamp((glm::vec3(now.place[3]) + around) / side, glm::vec3(0.0f), last);
        const auto before = volume.known.find(body.id);
        if (before == volume.known.end()) {
            added.push_back(body.id);
            change(now);
        } else {
            now.number = before->second.number;
            is_used[now.number] = true;
            Body& stored = volume.all_bodies[now.number];
            const bool moves = before->second.place != now.place;
            if (moves || before->second.size != now.size ||
                before->second.cylinder != now.cylinder) {
                change(before->second);
                change(now);
            }
            stored.past = before->second.place;
            stored.shape.y = moves ? 1.0f : 0.0f;
        }
        known[body.id] = now;
    }
    for (const auto& [id, before] : volume.known) {
        if (known.contains(id)) continue;
        change(before);
        // Too small to be anywhere.
        volume.all_bodies[before.number].shape.z = -1e9f;
    }
    uint32_t free = 0;
    for (const uint64_t id : added) {
        while (is_used[free]) ++free;
        is_used[free] = true;
        Known& body = known[id];
        body.number = free;
        if (volume.all_bodies.size() <= free) volume.all_bodies.resize(free + 1);
        volume.all_bodies[free].past = body.place;
        volume.all_bodies[free].shape.y = 0.0f;
    }
    for (const auto& [id, body] : known) {
        Body& stored = volume.all_bodies[body.number];
        stored.to_local = glm::inverse(body.place);
        stored.size = body.size;
        stored.shape.x = body.cylinder ? 1.0f : 0.0f;
        stored.shape.z = body.size.w + (body.cylinder ? glm::length(glm::vec2(body.size))
                                                      : glm::length(glm::vec3(body.size)));
    }
    volume.known = std::move(known);
    std::vector<GpuSource> sources;
    for (const RenderScene::FluidSourcePlace& source : scene.fluid_sources) {
        glm::mat4 place = source.place;
        place[3] -= glm::vec4(volume.corner, 0.0f);
        const float radius = source.source.radius;
        const float speed = 0.001f * source.source.flow / (3.14159265f * radius * radius);
        sources.push_back({place, {radius, speed, 0.0f, 0.0f}});
    }
    const auto write = [&](nvrhi::BufferHandle& buffer, const char* name, const auto& values) {
        const size_t bytes = values.size() * sizeof(values[0]);
        if (!buffer || buffer->getDesc().byteSize < bytes) {
            buffer = make_buffer(device_, name, sizeof(values[0]), 2 * values.size() + 8, false);
            volume.bindings = {};
        }
        if (bytes > 0) commands->writeBuffer(buffer, values.data(), bytes);
    };
    write(volume.bodies, "fluid bodies", volume.all_bodies);
    write(volume.changed, "fluid changed tiles", changed);
    write(volume.sources, "fluid sources", sources);
    const auto count = static_cast<uint32_t>(changed.size());
    if (volume.bindings[0]) return count;
    using Item = nvrhi::BindingSetItem;
    for (size_t turn = 0; turn < 2; ++turn) {
        std::vector<Item> items = {Item::PushConstants(0, sizeof(Job)),
                                   Item::StructuredBuffer_SRV(0, volume.bodies),
                                   Item::StructuredBuffer_SRV(1, volume.sources),
                                   Item::StructuredBuffer_SRV(2, volume.changed),
                                   Item::StructuredBuffer_UAV(0, volume.particles[turn]),
                                   Item::StructuredBuffer_UAV(1, volume.particles[1 - turn]),
                                   Item::StructuredBuffer_UAV(2, volume.counts),
                                   Item::StructuredBuffer_UAV(3, volume.marks)};
        for (uint32_t i = 0; i < volume.grid.size(); ++i) {
            items.push_back(Item::StructuredBuffer_UAV(4 + i, volume.grid[i]));
        }
        volume.bindings[turn] = passes_[0].bind(items);
    }
    return count;
}

void Fluids::step(nvrhi::ICommandList* commands, const RenderScene& scene) {
    // Those that are still there with the same grid keep their water.
    std::vector<Volume> volumes;
    for (const RenderScene::FluidPlace& place : scene.fluids) {
        const auto known = std::find_if(volumes_.begin(), volumes_.end(), [&](const Volume& v) {
            return v.id == place.id && v.settings.size == place.fluid.size &&
                   v.settings.detail == place.fluid.detail && v.settings.count == place.fluid.count;
        });
        if (known != volumes_.end()) {
            volumes.push_back(std::move(*known));
            known->id = ~uint64_t{0};
        } else {
            volumes.emplace_back();
            volumes.back().id = place.id;
            volumes.back().settings = place.fluid;
            make(volumes.back());
        }
        Volume& volume = volumes.back();
        volume.settings = place.fluid;
        volume.corner = place.center - 0.5f * place.fluid.size - kMargin * volume.cell;
    }
    volumes_ = std::move(volumes);

    const bool goes_on = scene.time >= time_ && time_ > 0.0;
    time_ = scene.time;
    if (!goes_on) done_ = uploaded_ = scene.time;
    constexpr double kStep = 1.0 / kStepsPerSecond;
    // A little more, because the time of a game is a sum of steps that are not exact.
    int steps = static_cast<int>((scene.time - done_) / kStep + 0.01);
    done_ += steps * kStep;
    steps = std::min(steps, kMostSteps);
    // Between steps, drops are only drawn a bit further along their way.
    const auto passed = static_cast<float>(scene.time - uploaded_);
    if (goes_on && steps == 0) return;
    uploaded_ = scene.time;
    for (Volume& volume : volumes_) {
        if (volume.is_new) {
            commands->clearBufferUInt(volume.counts, 0);
            commands->clearBufferUInt(volume.draws, 0);
            commands->clearBufferUInt(volume.grid[1], 0);
            commands->clearBufferUInt(volume.grid[3], 0);
            commands->clearBufferUInt(volume.grid[4], 0);  // pressure is a first guess
            volume.solids_corner = volume.corner;
            volume.is_new = false;
        }
        const uint32_t changed = upload(commands, volume, scene);
        Job job{};
        const auto most = static_cast<uint32_t>(volume.settings.count);
        job.tiles = glm::uvec4(volume.tiles, most);
        job.cell = volume.cell;
        job.dt = static_cast<float>(kStep);
        job.gravity = kGravity;
        job.passed = passed;
        job.bodies = static_cast<uint32_t>(volume.all_bodies.size());
        job.foam = volume.settings.foam;
        const uint32_t tiles = volume.tiles.x * volume.tiles.y * volume.tiles.z;
        const auto count = [&](uint32_t option) {
            count_.run_groups(commands, volume.count_bindings[option], 1, CountJob{option, most});
        };
        // NVRHI only lets a pass wait for the one before if its resources are others, or if the
        // state of one was set by hand.
        const auto after_the_last = [&] {
            for (const nvrhi::BufferHandle& buffer : volume.grid) {
                commands->setBufferState(buffer, nvrhi::ResourceStates::UnorderedAccess);
            }
            commands->setBufferState(volume.counts, nvrhi::ResourceStates::UnorderedAccess);
            commands->setBufferState(volume.marks, nvrhi::ResourceStates::UnorderedAccess);
        };
        const auto run = [&](Pass pass, uint32_t groups) {
            after_the_last();
            passes_[pass].run_groups(commands, volume.bindings[volume.turn], groups, job);
        };
        const auto run_on = [&](Pass pass, nvrhi::IBuffer* groups) {
            after_the_last();
            passes_[pass].run_indirect(commands, volume.bindings[volume.turn], groups, job);
        };
        // Vulkan promises no more groups than this at once.
        constexpr uint32_t kMostGroups = 65535;
        for (job.option = 0; job.option < changed; job.option += kMostGroups) {
            run(kSolids, std::min(changed - job.option, kMostGroups));
        }
        for (int step = 0; step < steps; ++step) {
            job.step_number = step_number_ + static_cast<uint32_t>(step);
            job.option = 0;
            volume.owed.resize(scene.fluid_sources.size());
            for (size_t i = 0; i < scene.fluid_sources.size(); ++i) {
                const float liters = scene.fluid_sources[i].source.flow * job.dt;
                const float each = 1000.0f * volume.cell * volume.cell * volume.cell / kUsualCount;
                float& owed = volume.owed[i];
                owed = std::min(owed + liters / each, 1e6f);
                job.option = static_cast<uint32_t>(i);
                job.amount = static_cast<uint32_t>(owed);
                owed -= static_cast<float>(job.amount);
                if (job.amount > 0) run(kPour, (job.amount + kGroup - 1) / kGroup);
            }
            count(0);
            commands->clearBufferUInt(volume.marks, 0);
            run_on(kMark, volume.particle_groups);
            run(kList, (tiles + kGroup - 1) / kGroup);
            count(1);
            run_on(kGather, volume.particle_groups);
            run_on(kPull, volume.tile_groups);
            run_on(kBalance, volume.tile_groups);
            for (int round = 0; round < 2 * kPressRounds; ++round) {
                job.option = static_cast<uint32_t>(round & 1);
                run_on(kPress, volume.tile_groups);
            }
            run_on(kPush, volume.tile_groups);
            run_on(kMove, volume.particle_groups);
            count(2);
            volume.turn = 1 - volume.turn;
        }
    }
    step_number_ += static_cast<uint32_t>(steps);
}

}  // namespace kiln
