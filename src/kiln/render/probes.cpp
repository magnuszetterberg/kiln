#include "kiln/render/probes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <utility>

#include "kiln/render/shaders.h"

namespace kiln {
namespace {

// Must match probe_layout.glsl.
constexpr uint32_t kProbesPerRow = 128;
constexpr uint32_t kFaceSize = 12;
constexpr uint32_t kIrradianceTile = 8;
constexpr uint32_t kDetailTile = 16;

// Must match probe_blend.comp.
enum Kind : uint32_t { kIrradiance, kReflection, kDistance, kKindCount };

// Limits on the work in one frame, so that it stays short.
constexpr uint64_t kVerticesPerFrame = 500'000;
constexpr uint32_t kUpdatesPerFrame = 128;
// Checking what a probe sees takes time too, about as long as this many vertices.
constexpr uint64_t kVerticesPerCheck = 16;
// Times more work in a frame when nobody waits for the next one.
constexpr uint32_t kHurry = 32;
// And while some probes have no pictures at all.
constexpr uint32_t kFirstTime = 16;
// Share of the updates that goes to the probes near the eye, on top of their turn with the others.
constexpr float kNearShare = 0.5f;
// At this distance in meters, a probe gets half as many updates as next to the eye.
constexpr float kHalfAsOften = 4.0f;
// The first pictures are those of probes this many cells apart, so that all places soon have about
// the right light. Only the ones around the eye come before them.
constexpr uint32_t kCoarse = 4;
// Large enough to matter more than any distance.
constexpr float kFirst = 1e3f;
// How much of the old light stays when a probe gets new light.
constexpr float kKeep = 0.5f;
// Things that look smaller than this are left out: radius by distance. A pixel is 0.17 wide.
constexpr float kSmallest = 0.08f;
// Simpler meshes can always be wrong by this much in meters, such as the landscape under a house.
constexpr float kCloseError = 0.25f;
// While a game runs, pictures are only taken again after something that looks at least this large
// has moved this far, both by distance.
constexpr float kSmallestMover = 0.12f;
constexpr float kFarEnough = 0.08f;
// After this many bounces, the rest is too weak to see.
constexpr uint32_t kBounces = 24;
// While old light is kept, each update is only a part of a bounce.
constexpr uint32_t kSlowBounces = 60;
// Probes in something solid move after taking pictures, and take new ones. Few need more than two
// moves.
constexpr uint8_t kMostMoves = 3;
// Marks probes in the list whose old light is wrong. Must match probe_layout.glsl.
constexpr uint32_t kFresh = 0x80000000u;
// Frames until the GPU is done for certain.
constexpr uint64_t kReadDelay = 3;
// Light that changes by less than this share in an update has arrived. It is stored in steps of up
// to 0.001.
constexpr float kCalm = 0.002f;
// If more than this many things move past a grid at once, it is faster not to look at each.
constexpr size_t kManyChanges = 512;
// Boxes that are smaller than this share of the picture get no probes, such as a base on the moon
// while the camera is on Earth. That is about a thousandth of a pixel: nobody can see what is in
// them for a long time, so their light is there on arrival. A telescope makes them large enough.
constexpr float kSmallestBox = 1e-6f;
// A box takes the place of another one if its distance is less than this share of the other's.
// Otherwise, a camera that stands still between them could change them all the time.
constexpr float kClearlyCloser = 0.8f;
// A probe that is gone.
constexpr uint32_t kGone = std::numeric_limits<uint32_t>::max();

struct CaptureConstants {
    glm::vec2 target_size;
};
struct BlendConstants {
    uint32_t first;
    uint32_t kind;
    float keep;
};

}  // namespace

ProbeField::Grid ProbeField::make_grid(const RenderScene::ProbeVolume& volume) {
    Grid grid;
    grid.spacing = std::max(volume.spacing, 0.01f);
    for (;; grid.spacing *= 1.1f) {
        // Two probes in each direction are needed to have something in between.
        const glm::vec3 steps = glm::max(glm::ceil(volume.size / grid.spacing - 0.001f), 1.0f);
        if ((steps.x + 1.0f) * (steps.y + 1.0f) * (steps.z + 1.0f) >
            static_cast<float>(kMaxProbes)) {
            continue;
        }
        grid.counts = glm::uvec3(steps) + 1u;
        grid.origin = volume.center - steps * grid.spacing * 0.5f;
        return grid;
    }
}

ProbeField::Choice ProbeField::choose(const std::vector<RenderScene::ProbeVolume>& volumes,
                                      glm::vec3 eye, float picture_height,
                                      const std::vector<RenderScene::ProbeVolume>& used) {
    struct Candidate {
        float distance;
        float size;
        size_t volume;
    };
    std::vector<Candidate> found;
    for (size_t i = 0; i < volumes.size(); ++i) {
        const RenderScene::ProbeVolume& volume = volumes[i];
        const glm::vec3 half_size = volume.size * 0.5f;
        const float size = std::max({volume.size.x, volume.size.y, volume.size.z, volume.spacing});
        float distance = glm::distance(
            eye, glm::clamp(eye, volume.center - half_size, volume.center + half_size));
        const bool is_used = std::any_of(used.begin(), used.end(), [&](const auto& other) {
            return other.id == volume.id && (volume.id != 0 || other.center == volume.center);
        });
        if (is_used) distance *= kClearlyCloser;
        if (size < kSmallestBox * picture_height * distance) continue;
        found.push_back({distance, size, i});
    }
    const size_t count = std::min(found.size(), kMaxGrids);
    // Without a large box around others, the sky would shine into all that is between them.
    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.size > b.size;
    });
    Choice choice;
    choice.left_out = found.size() - count;
    found.resize(count);
    std::sort(found.begin(), found.end(),
              [](const Candidate& a, const Candidate& b) { return a.volume < b.volume; });
    for (const Candidate& one : found) choice.volumes.push_back(volumes[one.volume]);
    return choice;
}

ProbeField::ProbeField(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images)
    : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    const auto make_shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return device->createShader(desc, code.words, code.size);
    };
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.bindings = {
        Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(CaptureConstants)),
        Item::StructuredBuffer_SRV(0),   Item::StructuredBuffer_SRV(1),
        Item::StructuredBuffer_SRV(2),   Item::StructuredBuffer_SRV(6),
        Item::StructuredBuffer_SRV(7),   Item::StructuredBuffer_SRV(40),
        Item::StructuredBuffer_SRV(41),  Item::Texture_SRV(22),
        Item::StructuredBuffer_SRV(23),  Item::Sampler(0)};
    capture_layout_ = device->createBindingLayout(layout);
    nvrhi::GraphicsPipelineDesc capture;
    capture.VS = make_shader(shaders::probe_capture_vert(), nvrhi::ShaderType::Vertex);
    capture.PS = make_shader(shaders::probe_capture_frag(), nvrhi::ShaderType::Pixel);
    capture.bindingLayouts = {capture_layout_, material_images};
    capture.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    capture.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    const nvrhi::FramebufferInfo targets = nvrhi::FramebufferInfo()
                                               .addColorFormat(nvrhi::Format::RGBA8_UNORM)
                                               .addColorFormat(nvrhi::Format::RG16_SNORM)
                                               .addColorFormat(nvrhi::Format::R11G11B10_FLOAT)
                                               .addColorFormat(nvrhi::Format::R32_FLOAT)
                                               .setDepthFormat(nvrhi::Format::D32);
    capture_pipeline_ = device->createGraphicsPipeline(capture, targets);
    capture.VS = make_shader(shaders::probe_clear_vert(), nvrhi::ShaderType::Vertex);
    capture.PS = make_shader(shaders::probe_clear_frag(), nvrhi::ShaderType::Pixel);
    capture.bindingLayouts = {capture_layout_};
    capture.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Always;
    clear_pipeline_ = device->createGraphicsPipeline(capture, targets);

    std::vector<Item> relight = {
        Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
        Item::StructuredBuffer_SRV(3), Item::Texture_SRV(4), Item::StructuredBuffer_SRV(5)};
    for (uint32_t slot = 8; slot <= 17; ++slot) relight.push_back(Item::Texture_SRV(slot));
    relight.push_back(Item::Texture_SRV(22));
    relight.push_back(Item::Texture_SRV(29));
    relight.push_back(Item::StructuredBuffer_SRV(23));
    relight.push_back(Item::Sampler(1));
    relight.push_back(Item::Sampler(2));
    relight.push_back(Item::Texture_UAV(0));
    relight_ = ComputePass(device, shaders::probe_relight_comp(), relight);

    blend_ = ComputePass(
        device, shaders::probe_blend_comp(),
        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(BlendConstants)),
         Item::Texture_SRV(0), Item::Texture_SRV(1), Item::Texture_SRV(22),
         Item::StructuredBuffer_SRV(23), Item::Texture_UAV(0), Item::StructuredBuffer_UAV(1)});
    move_ = ComputePass(device, shaders::probe_move_comp(),
                        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
                         Item::Texture_SRV(0), Item::Texture_SRV(22),
                         Item::StructuredBuffer_SRV(23), Item::StructuredBuffer_UAV(0)});
    nvrhi::BufferDesc change;
    change.debugName = "probe change";
    change.byteSize = sizeof(float);
    change.structStride = sizeof(float);
    change.canHaveUAVs = true;
    change.initialState = nvrhi::ResourceStates::UnorderedAccess;
    change.keepInitialState = true;
    change_ = create_buffer(device, change);
    change.canHaveUAVs = false;
    change.cpuAccess = nvrhi::CpuAccessMode::Read;
    change.debugName = "probe change for the CPU";
    change.initialState = nvrhi::ResourceStates::CopyDest;
    static_assert(std::tuple_size_v<decltype(changes_)> > kReadDelay);
    for (Change& one : changes_) one.buffer = create_buffer(device, change);
}

bool ProbeField::ready() const {
    return capture_pipeline_ && clear_pipeline_ && relight_.ready() && blend_.ready() &&
           move_.ready();
}

void ProbeField::make_textures(nvrhi::ICommandList* commands) {
    const uint32_t total = std::max(total_, 1u);
    const uint32_t columns = std::min(total, kProbesPerRow);
    const uint32_t rows = (total + kProbesPerRow - 1) / kProbesPerRow;
    const auto make = [&](const char* name, nvrhi::Format format, uint32_t tile_width,
                          uint32_t tile_height, bool is_target) {
        const uint32_t width = columns * tile_width;
        const uint32_t height = rows * tile_height;
        if (!is_target) return make_storage_texture(device_, name, format, width, height);
        nvrhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = format;
        desc.debugName = name;
        desc.isRenderTarget = true;
        desc.initialState = format == nvrhi::Format::D32 ? nvrhi::ResourceStates::DepthWrite
                                                         : nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        return create_texture(device_, desc);
    };
    constexpr uint32_t kWidth = kFaceSize * 6;
    using nvrhi::Format;
    seen_color_ = make("probe color", Format::RGBA8_UNORM, kWidth, kFaceSize, true);
    seen_normal_ = make("probe normal", Format::RG16_SNORM, kWidth, kFaceSize, true);
    seen_emissive_ = make("probe emissive", Format::R11G11B10_FLOAT, kWidth, kFaceSize, true);
    seen_distance_ = make("probe distance", Format::R32_FLOAT, kWidth, kFaceSize, true);
    seen_depth_ = make("probe depth", Format::D32, kWidth, kFaceSize, true);
    framebuffer_ = device_->createFramebuffer(nvrhi::FramebufferDesc()
                                                  .addColorAttachment(seen_color_)
                                                  .addColorAttachment(seen_normal_)
                                                  .addColorAttachment(seen_emissive_)
                                                  .addColorAttachment(seen_distance_)
                                                  .setDepthAttachment(seen_depth_));
    radiance_ = make("probe radiance", Format::RGBA16_FLOAT, kWidth, kFaceSize, false);
    irradiance_ =
        make("probe light", Format::RGBA16_FLOAT, kIrradianceTile, kIrradianceTile, false);
    distance_ = make("probe view", Format::RGBA16_FLOAT, kDetailTile, kDetailTile, false);
    reflection_ = make("probe reflection", Format::RGBA16_FLOAT, kDetailTile, kDetailTile, false);
    nvrhi::TextureDesc places;
    places.width = kProbesPerRow;
    places.height = rows;
    places.format = Format::RGBA32_FLOAT;
    places.debugName = "probe places";
    places.initialState = nvrhi::ResourceStates::ShaderResource;
    places.keepInitialState = true;
    places_ = create_texture(device_, places);
    nvrhi::BufferDesc new_places;
    new_places.debugName = "new probe places";
    new_places.structStride = sizeof(glm::vec4);
    new_places.byteSize = total * sizeof(glm::vec4);
    new_places.canHaveUAVs = true;
    new_places.initialState = nvrhi::ResourceStates::UnorderedAccess;
    new_places.keepInitialState = true;
    new_places_ = create_buffer(device_, new_places);
    nvrhi::BufferDesc list = new_places;
    list.debugName = "probe list";
    list.structStride = sizeof(uint32_t);
    list.byteSize = 2 * total * sizeof(uint32_t);
    list.canHaveUAVs = false;
    list.initialState = nvrhi::ResourceStates::ShaderResource;
    list_ = create_buffer(device_, list);
    // New light is mixed with the old one, which must not be garbage.
    commands->clearTextureFloat(irradiance_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    commands->clearTextureFloat(reflection_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
}

void ProbeField::replace_grids(nvrhi::ICommandList* commands, std::vector<Grid> grids,
                               const std::vector<std::optional<size_t>>& before) {
    struct Kept {
        nvrhi::TextureHandle from;
        nvrhi::TextureHandle ProbeField::*to;
        uint32_t tile_width;
        uint32_t tile_height;
    };
    constexpr uint32_t kWidth = kFaceSize * 6;
    const Kept kept[] = {{seen_color_, &ProbeField::seen_color_, kWidth, kFaceSize},
                         {seen_normal_, &ProbeField::seen_normal_, kWidth, kFaceSize},
                         {seen_emissive_, &ProbeField::seen_emissive_, kWidth, kFaceSize},
                         {seen_distance_, &ProbeField::seen_distance_, kWidth, kFaceSize},
                         {irradiance_, &ProbeField::irradiance_, kIrradianceTile, kIrradianceTile},
                         {distance_, &ProbeField::distance_, kDetailTile, kDetailTile},
                         {reflection_, &ProbeField::reflection_, kDetailTile, kDetailTile}};
    std::vector<uint32_t> old_first;
    uint32_t old_total = 0;
    for (const Grid& grid : grids_) {
        old_first.push_back(old_total);
        old_total += grid.total();
    }
    grids_ = std::move(grids);
    total_ = 0;
    for (const Grid& grid : grids_) total_ += grid.total();
    make_textures(commands);
    // They were just cleared, and copies must come after that.
    for (nvrhi::ITexture* const texture : {irradiance_.Get(), reflection_.Get()}) {
        commands->setTextureState(texture, nvrhi::AllSubresources,
                                  nvrhi::ResourceStates::ShaderResource);
    }
    commands->commitBarriers();

    const std::vector<State> old_states = std::exchange(states_, std::vector<State>(total_));
    std::vector<uint32_t> new_number(old_total, kGone);
    uint32_t first = 0;
    for (size_t i = 0; i < grids_.size(); first += grids_[i].total(), ++i) {
        if (!before[i]) continue;
        const uint32_t old = old_first[*before[i]];
        const uint32_t total = grids_[i].total();
        for (uint32_t n = 0; n < total; ++n) {
            new_number[old + n] = first + n;
            states_[first + n] = old_states[old + n];
        }
        // As many at once as are next to each other in both.
        for (uint32_t n = 0; n < total;) {
            const glm::uvec2 from((old + n) % kProbesPerRow, (old + n) / kProbesPerRow);
            const glm::uvec2 to((first + n) % kProbesPerRow, (first + n) / kProbesPerRow);
            const uint32_t count = std::min(total - n, kProbesPerRow - std::max(from.x, to.x));
            for (const Kept& one : kept) {
                const auto slice = [&](glm::uvec2 tile) {
                    return nvrhi::TextureSlice()
                        .setOrigin(tile.x * one.tile_width, tile.y * one.tile_height)
                        .setSize(count * one.tile_width, one.tile_height);
                };
                commands->copyTexture(this->*one.to, slice(to), one.from, slice(from));
            }
            n += count;
        }
    }
    for (uint32_t& probe : again_) probe = new_number[probe];
    std::erase(again_, kGone);
    for (Move& move : moves_) {
        for (uint32_t& probe : move.probes) {
            if (probe != kGone) probe = new_number[probe];
        }
    }
    stale_count_ = 0;
    missing_count_ = 0;
    for (const State& state : states_) {
        if (state.stale) ++stale_count_;
        if (state.captured == 0) ++missing_count_;
    }
    places_changed_ = true;
    next_update_ = 0;
}

bool ProbeField::update(nvrhi::ICommandList* commands,
                        const std::vector<RenderScene::ProbeVolume>& volumes, Things things,
                        std::shared_ptr<const Things> copies, std::string light, bool hurry) {
    std::vector<std::pair<Grid, size_t>> sorted;
    for (size_t i = 0; i < volumes.size(); ++i) sorted.emplace_back(make_grid(volumes[i]), i);
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.first.spacing < b.first.spacing;
    });
    std::vector<Grid> wanted;
    std::vector<uint64_t> ids;
    volumes_.clear();
    for (const auto& [grid, volume] : sorted) {
        wanted.push_back(grid);
        ids.push_back(volumes[volume].id);
        volumes_.push_back(volume);
    }
    // Which of the grids until now each of them is. One in the same place is the same, even if its
    // entity is another one, as after a scene was loaded again. Others can have moved.
    std::vector<std::optional<size_t>> before(wanted.size());
    std::vector<bool> taken(grids_.size(), false);
    for (const bool can_move : {false, true}) {
        for (size_t i = 0; i < wanted.size(); ++i) {
            for (size_t k = 0; k < grids_.size() && !before[i]; ++k) {
                if (taken[k] || wanted[i].spacing != grids_[k].spacing ||
                    wanted[i].counts != grids_[k].counts) {
                    continue;
                }
                if (can_move ? ids[i] != ids_[k] : wanted[i].origin != grids_[k].origin) continue;
                before[i] = k;
                taken[k] = true;
            }
        }
    }
    bool replaced = !irradiance_ || wanted.size() != grids_.size();
    for (size_t i = 0; i < wanted.size(); ++i) replaced = replaced || before[i] != i;
    // Something in a hurry must not depend on what came before.
    if (replaced && hurry) std::fill(before.begin(), before.end(), std::nullopt);
    // A grid can move with all that is around it: a room in a ship, or everything, when a game
    // puts its origin somewhere else. Then the probes keep what they know.
    Moves moves(wanted.size());
    bool moved = false;
    bool any_stay = false;
    for (size_t i = 0; i < wanted.size(); ++i) {
        if (!before[i]) continue;
        any_stay = true;
        moves[i] = wanted[i].origin - grids_[*before[i]].origin;
        moved = moved || *moves[i] != glm::vec3(0.0f);
    }
    if (replaced) {
        replace_grids(commands, std::move(wanted), before);
    } else {
        grids_ = std::move(wanted);
    }
    ids_ = std::move(ids);
    ++frame_;
    if (total_ == 0) {
        updates_left_ = 0;
        things_.clear();
        copies_ = std::make_shared<Things>();
        return replaced;
    }
    // Something that is not in a hurry must not change what others get.
    const bool other_copies = copies != copies_ && *copies != *copies_;
    const bool changed = moved || other_copies || things != things_;
    if ((replaced && !any_stay) || (hurry && (missed_changes_ || changed))) {
        mark_all_stale();
    } else if (changed) {
        missed_changes_ = true;
        find_changes(things_, things, moves);
        if (moved || other_copies) find_changes(*copies_, *copies, moves);
    }
    if (replaced) {
        for (uint32_t probe = 0; probe < total_; ++probe) {
            if (states_[probe].captured == 0) mark_stale(probe);
        }
    }
    things_ = std::move(things);
    copies_ = std::move(copies);
    if (replaced || stale_count_ > 0 || light != light_) {
        updates_left_ = total_ * (hurry ? kBounces : kSlowBounces);
        updates_began_ = frame_;
        calm_ = 0;
    }
    light_ = std::move(light);
    read_moves();
    read_change();
    return replaced;
}

void ProbeField::mark_stale(uint32_t probe) {
    if (!states_[probe].stale) ++stale_count_;
    states_[probe].stale = true;
}

void ProbeField::mark_all_stale() {
    for (uint32_t probe = 0; probe < total_; ++probe) {
        mark_stale(probe);
        states_[probe].tries = 0;
    }
    missed_changes_ = false;
}

ProbeField::Things ProbeField::near(const Things& all, const Bounds& around, glm::vec3 move) {
    Things found;
    for (const Thing& thing : all) {
        const glm::vec3 center = thing.sphere.center + move;
        const float away = glm::distance(center, glm::clamp(center, around.low, around.high));
        // Most things are too far away for all probes.
        if (away * kSmallest > thing.sphere.radius) continue;
        found.push_back(thing);
        found.back().sphere.center = center;
        found.back().world[3] += glm::vec4(move, 0.0f);
    }
    return found;
}

void ProbeField::find_changes(const Things& old, const Things& things, const Moves& moves) {
    constexpr float kEverything = std::numeric_limits<float>::infinity();
    // Things keep their order, unless some were added or removed.
    const bool same_things = things.size() == old.size();
    const bool any_moved = std::any_of(moves.begin(), moves.end(), [](const auto& move) {
        return move && *move != glm::vec3(0.0f);
    });
    std::vector<Thing> different;
    if (!same_things && !any_moved) {
        const auto less = [](const Thing& a, const Thing& b) {
            return std::memcmp(&a, &b, offsetof(Thing, sphere)) < 0;
        };
        std::vector<Thing> before = old;
        std::vector<Thing> now = things;
        std::sort(before.begin(), before.end(), less);
        std::sort(now.begin(), now.end(), less);
        std::set_symmetric_difference(before.begin(), before.end(), now.begin(), now.end(),
                                      std::back_inserter(different), less);
    }
    struct Moved {
        Sphere before;  // from where the grid is now
        Sphere now;
        float amount;  // in meters
    };
    std::vector<Moved> changes;
    uint32_t first = 0;
    for (size_t i = 0; i < grids_.size(); first += grids_[i].total(), ++i) {
        const Grid& grid = grids_[i];
        if (!moves[i]) continue;
        const glm::vec3 move = *moves[i];
        const bool moved = move != glm::vec3(0.0f);
        const Bounds around = reach_of(grid);
        changes.clear();
        // How far something has moved, seen from the grid.
        const auto amount_of = [&](const Thing& before, const Thing& now) {
            if (before.mesh != now.mesh || before.look != now.look) return kEverything;
            float turned = 0.0f;
            for (int axis = 0; axis < 3; ++axis) {
                const glm::vec3 side(now.world[axis]);
                turned = std::max(turned, glm::distance(glm::vec3(before.world[axis]), side) /
                                              std::max(glm::length(side), 1e-6f));
            }
            const float amount =
                glm::distance(before.sphere.center, now.sphere.center) + turned * now.sphere.radius;
            if (!moved) return amount;
            // Far from the origin, places are rounded.
            const glm::vec3 largest =
                glm::max(glm::max(glm::abs(before.sphere.center), glm::abs(now.sphere.center)),
                         glm::abs(move));
            const float step =
                std::numeric_limits<float>::epsilon() * std::max({largest.x, largest.y, largest.z});
            return amount <= 4.0f * step ? 0.0f : amount;
        };
        if (any_moved) {
            // Rounding also decides whether some of what is far away is there at all.
            const Things before = near(old, around, move);
            const Things now = near(things, around, glm::vec3(0.0f));
            const auto same = [&](size_t a, size_t b) {
                return a < before.size() && b < now.size() && amount_of(before[a], now[b]) == 0.0f;
            };
            constexpr size_t kAhead = 64;
            size_t a = 0;
            size_t b = 0;
            while ((a < before.size() || b < now.size()) && changes.size() <= kManyChanges) {
                size_t skipped = 0;
                while (skipped < kAhead && !same(a + skipped, b) && !same(a, b + skipped)) {
                    ++skipped;
                }
                if (skipped == kAhead) {
                    // It has moved on its own, or it is another one.
                    if (a < before.size() && b < now.size()) {
                        changes.push_back(
                            {before[a].sphere, now[b].sphere, amount_of(before[a], now[b])});
                    } else {
                        const Sphere& sphere = a < before.size() ? before[a].sphere : now[b].sphere;
                        changes.push_back({sphere, sphere, kEverything});
                    }
                    ++a;
                    ++b;
                    continue;
                }
                const bool removed = same(a + skipped, b);
                const Things& from = removed ? before : now;
                size_t& at = removed ? a : b;
                for (size_t k = 0; k < skipped; ++k, ++at) {
                    changes.push_back({from[at].sphere, from[at].sphere, kEverything});
                }
                ++a;
                ++b;
            }
        } else if (same_things) {
            for (size_t k = 0; k < things.size(); ++k) {
                if (old[k] == things[k]) continue;
                changes.push_back({old[k].sphere, things[k].sphere, amount_of(old[k], things[k])});
            }
        } else {
            for (const Thing& thing : different) {
                changes.push_back({thing.sphere, thing.sphere, kEverything});
            }
        }
        const auto mark = [&](uint32_t probe) {
            mark_stale(probe);
            // It may have to move again, but not each time.
            states_[probe].tries = std::min<uint8_t>(states_[probe].tries, kMostMoves - 1);
        };
        if (any_moved && changes.size() > kManyChanges) {
            for (uint32_t probe = first; probe < first + grid.total(); ++probe) mark(probe);
            continue;
        }
        for (const auto& [before, now, amount] : changes) {
            const float radius = std::max(before.radius, now.radius);
            // What is there, or looks different, can be small and bright, such as a lamp that is
            // switched on. So it matters to all that have it in their pictures.
            const float reach = radius / (amount == kEverything ? kSmallest : kSmallestMover);
            const glm::vec3 last = glm::vec3(grid.counts - 1u);
            const glm::vec3 low =
                (glm::min(before.center, now.center) - reach - grid.origin) / grid.spacing;
            const glm::vec3 high =
                (glm::max(before.center, now.center) + reach - grid.origin) / grid.spacing;
            const glm::uvec3 from(glm::clamp(glm::ceil(low), glm::vec3(0.0f), last + 1.0f));
            const glm::uvec3 to(glm::clamp(glm::floor(high) + 1.0f, glm::vec3(0.0f), last + 1.0f));
            for (uint32_t z = from.z; z < to.z; ++z) {
                for (uint32_t y = from.y; y < to.y; ++y) {
                    for (uint32_t x = from.x; x < to.x; ++x) {
                        const uint32_t probe = first + x + grid.counts.x * (y + grid.counts.y * z);
                        State& state = states_[probe];
                        if (state.stale) continue;
                        const glm::vec3 place = grid.origin + glm::vec3(x, y, z) * grid.spacing +
                                                glm::vec3(state.place);
                        const float away = std::min(glm::distance(before.center, place),
                                                    glm::distance(now.center, place));
                        if (away > reach) continue;
                        state.drift += amount / std::max(away - radius, 0.1f * grid.spacing);
                        if (state.drift > kFarEnough) mark(probe);
                    }
                }
            }
        }
    }
}

void ProbeField::read_change() {
    for (Change& change : changes_) {
        if (change.probes == 0 || change.frame + kReadDelay > frame_) continue;
        const uint32_t probes = std::exchange(change.probes, 0);
        // Something else has changed since.
        if (change.frame < updates_began_) continue;
        const void* const mapped = device_->mapBuffer(change.buffer, nvrhi::CpuAccessMode::Read);
        if (mapped == nullptr) continue;
        float largest = 0.0f;
        std::memcpy(&largest, mapped, sizeof(largest));
        device_->unmapBuffer(change.buffer);
        calm_ = largest < kCalm ? calm_ + probes : 0;
    }
    // Once all have had their turn, more bounces would not change anything.
    if (calm_ >= total_) updates_left_ = 0;
}

void ProbeField::read_moves() {
    while (!moves_.empty() && moves_.front().frame + kReadDelay <= frame_) {
        const Move move = std::move(moves_.front());
        moves_.pop_front();
        move_buffers_.push_back(move.buffer);
        const void* const mapped = device_->mapBuffer(move.buffer, nvrhi::CpuAccessMode::Read);
        if (mapped == nullptr) continue;
        const glm::vec4* const places = static_cast<const glm::vec4*>(mapped);
        for (size_t i = 0; i < move.probes.size(); ++i) {
            if (move.probes[i] == kGone) continue;
            State& state = states_[move.probes[i]];
            // It may have moved since these pictures.
            if (state.waiting) continue;
            const bool moved = glm::vec3(places[i]) != glm::vec3(state.place);
            state.checked = !moved || state.tries >= kMostMoves;
            if (places[i] == state.place || (moved && state.checked)) continue;
            if (moved) state.old_place = state.place;
            state.place = places[i];
            // The GPU gets a new place together with the pictures from there.
            if (moved) {
                ++state.tries;
                state.waiting = true;
                again_.push_back(move.probes[i]);
            } else {
                places_changed_ = true;
            }
        }
        device_->unmapBuffer(move.buffer);
    }
}

glm::vec3 ProbeField::position(uint32_t probe) const {
    size_t i = 0;
    for (; probe >= grids_[i].total(); ++i) probe -= grids_[i].total();
    const Grid& grid = grids_[i];
    const glm::uvec3 cell(probe % grid.counts.x, probe / grid.counts.x % grid.counts.y,
                          probe / (grid.counts.x * grid.counts.y));
    return grid.origin + glm::vec3(cell) * grid.spacing;
}

float ProbeField::head_start(uint32_t probe, glm::vec3 eye) const {
    const float away = glm::distance(position(probe), eye);
    size_t i = 0;
    for (; probe >= grids_[i].total(); ++i) probe -= grids_[i].total();
    // The corners of the cell with the eye.
    if (away < 1.8f * grids_[i].spacing) return kFirst * kFirst;
    const glm::uvec3 counts = grids_[i].counts;
    // Not those at the sides, which are often outside of the walls.
    const bool is_coarse = probe % counts.x % kCoarse == 1 &&
                           probe / counts.x % counts.y % kCoarse == 1 &&
                           probe / (counts.x * counts.y) % kCoarse == 1;
    return is_coarse ? kFirst : 1.0f;
}

void ProbeField::lend_light(std::vector<glm::vec4>& places) const {
    // Spreads from the probes with light, one cell at a time.
    std::vector<uint32_t> source(total_, total_);
    std::vector<uint32_t> reached;
    reached.reserve(total_);
    uint32_t start = 0;
    for (const Grid& grid : grids_) {
        const uint32_t end = start + grid.total();
        // Probes in something solid are black, but that is only known a few frames after their
        // pictures. A new grid does not wait for that, because others can be in brighter rooms.
        const bool some_are_checked =
            std::any_of(states_.begin() + start, states_.begin() + end,
                        [](const State& state) { return state.checked && state.place.w != 0.0f; });
        for (uint32_t probe = start; probe < end; ++probe) {
            const State& state = states_[probe];
            if (state.lit == 0 || places[probe].w == 0.0f) continue;
            if (some_are_checked && !state.checked) continue;
            source[probe] = probe;
            reached.push_back(probe);
        }
        start = end;
    }
    if (reached.empty()) return;
    const uint32_t any = reached.front();
    for (size_t next = 0; next < reached.size(); ++next) {
        const uint32_t probe = reached[next];
        size_t i = 0;
        uint32_t first = 0;
        for (; probe - first >= grids_[i].total(); ++i) first += grids_[i].total();
        const glm::uvec3 counts = grids_[i].counts;
        const uint32_t steps[3] = {1, counts.x, counts.x * counts.y};
        for (int axis = 0; axis < 3; ++axis) {
            const uint32_t cell = (probe - first) / steps[axis] % counts[axis];
            const auto spread = [&](uint32_t to) {
                if (source[to] != total_) return;
                source[to] = source[probe];
                reached.push_back(to);
            };
            if (cell > 0) spread(probe - steps[axis]);
            if (cell + 1 < counts[axis]) spread(probe + steps[axis]);
        }
    }
    for (uint32_t probe = 0; probe < total_; ++probe) {
        if (states_[probe].lit != 0) continue;
        // A whole grid without light uses that of another one.
        const uint32_t from = source[probe] == total_ ? any : source[probe];
        places[probe].w = 2.0f + static_cast<float>(from);
    }
}

std::vector<Bounds> ProbeField::reach_of(const std::vector<RenderScene::ProbeVolume>& volumes) {
    std::vector<Bounds> reach;
    for (const RenderScene::ProbeVolume& volume : volumes) {
        reach.push_back(reach_of(make_grid(volume)));
    }
    return reach;
}

Bounds ProbeField::reach_of(const Grid& grid) {
    // Probes can move to the next one, but not farther.
    return {grid.origin - grid.spacing, grid.origin + glm::vec3(grid.counts) * grid.spacing};
}

size_t ProbeField::grid_of(uint32_t probe) const {
    size_t i = 0;
    for (; probe >= grids_[i].total(); ++i) probe -= grids_[i].total();
    return i;
}

bool ProbeField::needs_blocks(const std::vector<RenderScene::ProbeVolume>& volumes,
                              const Bounds& land, float error) {
    return std::any_of(volumes.begin(), volumes.end(), [&](const auto& volume) {
        const glm::vec3 half_size = volume.size * 0.5f;
        const glm::vec3 gap = glm::max(
            glm::max(land.low - (volume.center + half_size), volume.center - half_size - land.high),
            glm::vec3(0.0f));
        return error > std::max(kAllowedError * glm::length(gap), kCloseError);
    });
}

bool ProbeField::sees(const std::vector<Bounds>& reach, const Sphere& sphere, float largest) {
    return std::any_of(reach.begin(), reach.end(), [&](const Bounds& box) {
        const glm::vec3 nearest = glm::clamp(sphere.center, box.low, box.high);
        const float away = glm::distance(sphere.center, nearest) - sphere.radius;
        return away * kSmallest <= largest;
    });
}

void ProbeField::plan(const std::vector<Surface>& surfaces, const InstanceList& instances,
                      const std::vector<bool>& shown, glm::vec3 eye, bool hurry,
                      std::vector<Draw>& draws, std::vector<uint32_t>& visible) {
    planned_.clear();
    hurry_ = hurry;
    const uint64_t affordable =
        kVerticesPerFrame * (hurry ? kHurry : (missing_count_ > 0 ? kFirstTime : 1));
    first_draw_ = static_cast<uint32_t>(draws.size());
    SurroundingDraws pictures(surfaces, instances, shown, {kSmallest, kAllowedError, kCloseError});
    uint64_t cost = 0;
    // What the probes of each grid can see, found out when the first of them needs it.
    std::vector<std::optional<std::vector<SurroundingDraws::Seen>>> around(grids_.size());
    const auto add = [&](uint32_t probe) {
        State& state = states_[probe];
        if (state.captured == frame_) return;
        if (state.captured == 0) {
            --missing_count_;
            state.place.w = 1.0f;
            state.fresh = true;
        }
        if (state.stale) --stale_count_;
        state.stale = false;
        state.drift = 0.0f;
        state.captured = frame_;
        state.waiting = false;
        const size_t grid = grid_of(probe);
        if (!around[grid]) around[grid] = pictures.seen_from(reach_of(grids_[grid]));
        cost += pictures.add(position(probe) + glm::vec3(state.place), *around[grid], probe * 6) +
                around[grid]->size() * kVerticesPerCheck;
        planned_.push_back(probe);
    };
    // Those that moved first, because what is known about them is wrong.
    size_t done = 0;
    for (; done < again_.size() && cost < affordable; ++done) {
        State& state = states_[again_[done]];
        if (!state.waiting) continue;
        state.fresh = true;
        add(again_[done]);
    }
    again_.erase(again_.begin(), again_.begin() + static_cast<ptrdiff_t>(done));
    if (stale_count_ > 0 && cost < affordable) {
        std::vector<std::pair<float, uint32_t>> waiting;
        for (uint32_t probe = 0; probe < total_; ++probe) {
            if (!states_[probe].stale) continue;
            const uint64_t last = states_[probe].captured;
            waiting.emplace_back(
                urgency(last, probe, eye) * (last == 0 ? head_start(probe, eye) : 1.0f), probe);
        }
        std::make_heap(waiting.begin(), waiting.end());
        while (!waiting.empty() && cost < affordable) {
            add(waiting.front().second);
            std::pop_heap(waiting.begin(), waiting.end());
            waiting.pop_back();
        }
    }
    places_changed_ = places_changed_ || !planned_.empty();
    pictures.write(draws, visible);
    draw_count_ = static_cast<uint32_t>(draws.size()) - first_draw_;
    choose_lights(eye);
}

float ProbeField::urgency(uint64_t last, uint32_t probe, glm::vec3 eye) const {
    const float waited = last == 0 ? 1e9f : static_cast<float>(frame_ - last);
    return waited / (1.0f + glm::distance(position(probe), eye) / kHalfAsOften);
}

void ProbeField::choose_lights(glm::vec3 eye) {
    to_light_.clear();
    turns_ = 0;
    if (updates_left_ == 0) return;
    const auto add = [&](uint32_t probe) {
        State& state = states_[probe];
        if (state.lit == frame_ || state.captured == 0) return;
        state.lit = frame_;
        to_light_.push_back(state.fresh || hurry_ ? probe | kFresh : probe);
        state.fresh = false;
    };
    // New pictures are of no use without light.
    for (const uint32_t probe : planned_) add(probe);
    const uint32_t affordable = kUpdatesPerFrame * (hurry_ ? kHurry : 1);
    uint32_t near = 0;
    if (!hurry_ && affordable < total_) {
        near = static_cast<uint32_t>(kNearShare * static_cast<float>(affordable));
        std::vector<std::pair<float, uint32_t>> waiting;
        waiting.reserve(total_);
        for (uint32_t probe = 0; probe < total_; ++probe) {
            waiting.emplace_back(urgency(states_[probe].lit, probe, eye), probe);
        }
        std::nth_element(waiting.begin(), waiting.begin() + near, waiting.end(), std::greater<>());
        for (uint32_t i = 0; i < near; ++i) add(waiting[i].second);
    }
    const uint32_t count = std::min({affordable - near, updates_left_, total_});
    for (uint32_t i = 0; i < count; ++i) {
        add(next_update_);
        next_update_ = (next_update_ + 1) % total_;
    }
    // Until all pictures are up to date, light only follows along.
    if (stale_count_ == 0 && again_.empty() && moves_.empty() && planned_.empty()) {
        updates_left_ -= count;
        turns_ = count;
    }
}

void ProbeField::bind(const Resources& r) {
    using Item = nvrhi::BindingSetItem;
    indices_ = r.indices;
    nvrhi::BindingSetDesc capture;
    capture.bindings = {Item::ConstantBuffer(0, r.frame),
                        Item::PushConstants(1, sizeof(CaptureConstants)),
                        Item::StructuredBuffer_SRV(0, r.vertices),
                        Item::StructuredBuffer_SRV(1, r.instances),
                        Item::StructuredBuffer_SRV(2, r.materials),
                        Item::StructuredBuffer_SRV(6, r.visible),
                        Item::StructuredBuffer_SRV(7, r.heights),
                        Item::StructuredBuffer_SRV(40, r.copies),
                        Item::StructuredBuffer_SRV(41, r.copied_meshes),
                        Item::Texture_SRV(22, places_),
                        Item::StructuredBuffer_SRV(23, list_),
                        Item::Sampler(0, r.material_sampler)};
    capture_bindings_ = device_->createBindingSet(capture, capture_layout_);
    relight_bindings_ = relight_.bind({Item::ConstantBuffer(0, r.frame),
                                       Item::PushConstants(1, sizeof(uint32_t)),
                                       Item::StructuredBuffer_SRV(3, r.lights),
                                       Item::Texture_SRV(4, r.shadow_maps),
                                       Item::StructuredBuffer_SRV(5, r.shadow_views),
                                       Item::Texture_SRV(8, r.sky_background),
                                       Item::Texture_SRV(9, r.sky_reflection),
                                       Item::Texture_SRV(10, r.sky_diffuse),
                                       Item::Texture_SRV(11, irradiance_),
                                       Item::Texture_SRV(12, distance_),
                                       Item::Texture_SRV(13, reflection_),
                                       Item::Texture_SRV(14, seen_color_),
                                       Item::Texture_SRV(15, seen_normal_),
                                       Item::Texture_SRV(16, seen_emissive_),
                                       Item::Texture_SRV(17, seen_distance_),
                                       Item::Texture_SRV(22, places_),
                                       Item::Texture_SRV(29, r.cloud_shade),
                                       Item::StructuredBuffer_SRV(23, list_),
                                       Item::Sampler(1, r.shadow_sampler),
                                       Item::Sampler(2, r.sky_sampler),
                                       Item::Texture_UAV(0, radiance_)});
    nvrhi::ITexture* const results[kKindCount] = {irradiance_, reflection_, distance_};
    for (uint32_t kind = 0; kind < kKindCount; ++kind) {
        blend_bindings_[kind] = blend_.bind(
            {Item::ConstantBuffer(0, r.frame), Item::PushConstants(1, sizeof(BlendConstants)),
             Item::Texture_SRV(0, radiance_), Item::Texture_SRV(1, seen_distance_),
             Item::Texture_SRV(22, places_), Item::StructuredBuffer_SRV(23, list_),
             Item::Texture_UAV(0, results[kind]), Item::StructuredBuffer_UAV(1, change_)});
    }
    move_bindings_ = move_.bind(
        {Item::ConstantBuffer(0, r.frame), Item::PushConstants(1, sizeof(uint32_t)),
         Item::Texture_SRV(0, seen_distance_), Item::Texture_SRV(22, places_),
         Item::StructuredBuffer_SRV(23, list_), Item::StructuredBuffer_UAV(0, new_places_)});
}

void ProbeField::blend(nvrhi::ICommandList* commands, uint32_t kind, uint32_t first, uint32_t count,
                       float keep) {
    const uint32_t size = kind == kIrradiance ? kIrradianceTile : kDetailTile;
    blend_.run(commands, blend_bindings_[kind], size, size, count,
               BlendConstants{first, kind, keep});
}

void ProbeField::render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                        nvrhi::IBuffer* draws) {
    if (places_changed_) {
        std::vector<glm::vec4> places;
        places.reserve(states_.size());
        for (const State& state : states_) places.push_back(state.place);
        // Those that wait for new pictures still have the old ones.
        for (const uint32_t probe : again_) {
            if (states_[probe].waiting) places[probe] = states_[probe].old_place;
        }
        if (missing_count_ > 0) lend_light(places);
        if (!places.empty()) {
            places.resize(size_t{places_->getDesc().height} * kProbesPerRow);
            commands->writeTexture(places_, 0, 0, places.data(), kProbesPerRow * sizeof(glm::vec4));
        }
        places_changed_ = false;
    }
    if (planned_.empty() && to_light_.empty()) return;
    std::vector<uint32_t> list = planned_;
    list.insert(list.end(), to_light_.begin(), to_light_.end());
    commands->writeBuffer(list_, list.data(), list.size() * sizeof(uint32_t));
    const uint32_t captures = static_cast<uint32_t>(planned_.size());
    if (captures > 0) {
        capture(commands, material_images, draws);
        blend(commands, kDistance, 0, captures, 0.0f);
        move_.run_groups(commands, move_bindings_, captures, captures);
        Move move;
        move.probes = std::move(planned_);
        move.frame = frame_;
        const uint64_t size = captures * sizeof(glm::vec4);
        const auto fits =
            std::find_if(move_buffers_.begin(), move_buffers_.end(),
                         [&](const auto& buffer) { return buffer->getDesc().byteSize >= size; });
        if (fits != move_buffers_.end()) {
            move.buffer = *fits;
            move_buffers_.erase(fits);
        } else {
            // The others are too small, and would only pile up.
            move_buffers_.clear();
            nvrhi::BufferDesc desc;
            desc.debugName = "probe moves";
            desc.byteSize = std::max(std::bit_ceil(size), uint64_t{1024});
            desc.cpuAccess = nvrhi::CpuAccessMode::Read;
            desc.initialState = nvrhi::ResourceStates::CopyDest;
            desc.keepInitialState = true;
            move.buffer = create_buffer(device_, desc);
        }
        commands->copyBuffer(move.buffer, 0, new_places_, 0, size);
        moves_.push_back(std::move(move));
    }
    const uint32_t lights = static_cast<uint32_t>(to_light_.size());
    if (lights == 0) return;
    relight_.run(commands, relight_bindings_, kFaceSize * 6, kFaceSize, lights, captures);
    // Still pictures get the same number of bounces each time.
    Change& change = changes_[frame_ % changes_.size()];
    change.frame = frame_;
    change.probes = hurry_ ? 0 : turns_;
    if (change.probes > 0) commands->clearBufferUInt(change_, 0);
    blend(commands, kIrradiance, captures, lights, kKeep);
    if (change.probes > 0) commands->copyBuffer(change.buffer, 0, change_, 0, sizeof(float));
    blend(commands, kReflection, captures, lights, kKeep);
}

void ProbeField::capture(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                         nvrhi::IBuffer* draws) {
    const nvrhi::TextureDesc& target = seen_color_->getDesc();
    const float width = static_cast<float>(target.width);
    const float height = static_cast<float>(target.height);
    const CaptureConstants constants{{width, height}};
    nvrhi::GraphicsState state;
    state.pipeline = clear_pipeline_;
    state.framebuffer = framebuffer_;
    state.bindings = {capture_bindings_};
    state.viewport.addViewportAndScissorRect(nvrhi::Viewport(width, height));
    commands->setGraphicsState(state);
    commands->setPushConstants(&constants, sizeof(constants));
    commands->draw(nvrhi::DrawArguments().setVertexCount(6).setInstanceCount(
        static_cast<uint32_t>(planned_.size())));
    if (draw_count_ == 0) return;
    state.pipeline = capture_pipeline_;
    state.bindings = {capture_bindings_, material_images};
    state.indexBuffer = {indices_, nvrhi::Format::R32_UINT, 0};
    state.indirectParams = draws;
    commands->setGraphicsState(state);
    commands->setPushConstants(&constants, sizeof(constants));
    commands->drawIndexedIndirect(first_draw_ * static_cast<uint32_t>(sizeof(Draw)), draw_count_);
}

}  // namespace kiln
