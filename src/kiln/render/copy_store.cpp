#include "kiln/render/copy_store.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/packing.hpp>
#include <utility>

#include "kiln/core/hash.h"
#include "kiln/render/gpu_device.h"
#include "kiln/render/shaders.h"

namespace kiln {
namespace {

constexpr uint64_t kPageBytes = uint64_t{CopyTiles::kPerPage} * sizeof(PackedCopy);
// So many pages at once take less than a millisecond.
constexpr size_t kPagesPerFrame = 512;
// While the camera moves on, there are fewer than this.
constexpr size_t kManyPages = 64;
// Copies that look smaller than this are thinned out. Nobody sees single ones any more.
constexpr float kThinnedPixels = 4.0f;
// Pages are loaded before the camera is close enough to see them.
constexpr float kAhead = 1.15f;
// The steps of distance limits in shadow maps, as a share of the limit. The camera is never farther
// from such a place than 0.87 steps, so the pages are there.
constexpr float kLimitStep = 0.125f;

// Must match copies.glsl.
struct GpuField {
    glm::mat4 world;
    glm::vec4 sphere;
    glm::uvec4 material;
    float errors[8];
    float least;
    float most;
    float full;
    float reach;
    float scale;
    float allowed_error;
    float fades;
    uint32_t ground;
    glm::vec4 least_eye;
    glm::vec4 most_eye;
};
static_assert(sizeof(GpuField) == 192);

nvrhi::BufferDesc structured(const char* name, size_t stride, uint64_t count) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.byteSize = std::max<uint64_t>(count, 1) * stride;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return desc;
}

// Shaders write what grows.
nvrhi::BufferDesc copies_desc(uint64_t count) {
    nvrhi::BufferDesc desc = structured("copies", sizeof(PackedCopy), count);
    desc.canHaveUAVs = true;
    return desc;
}

// Must match grow_copies.comp.
struct GrowConstants {
    uint32_t first_job;
    uint32_t ground;
    uint32_t across;
    uint32_t seed;
    float min_size;
    float max_size;
};

// Whether a lamp can reach something in the box that is no larger than this. A sphere around the
// box would be too large: the pages of a forest can be hundreds of meters wide.
bool light_reaches(const Sphere& light, glm::vec3 center, glm::vec3 half_size, float more) {
    const glm::vec3 outside = glm::max(glm::abs(light.center - center) - half_size, 0.0f);
    return glm::length(outside) <= light.radius + more;
}

// How much a copy grows at most, at any distance.
float most_growth_of(float full) {
    return Thinning::growth(Thinning::limit(INFINITY, full));
}

// Of a sphere that nothing in the box gets out of, when each thing in it has this radius.
Sphere around(glm::vec3 center, glm::vec3 half_size, float radius) {
    return {center, glm::length(half_size) + radius};
}

}  // namespace

CopyStore::CopyStore(nvrhi::IDevice* device, uint64_t limit)
    : device_(device),
      most_pages_(static_cast<uint32_t>(std::max<uint64_t>(limit / kPageBytes, 1))) {
    copies_ = create_buffer(device, copies_desc(1));
    using Layout = nvrhi::BindingLayoutItem;
    grow_ = ComputePass(device, shaders::grow_copies_comp(),
                        {Layout::StructuredBuffer_UAV(0), Layout::StructuredBuffer_SRV(0),
                         Layout::StructuredBuffer_SRV(1), Layout::StructuredBuffer_SRV(2),
                         Layout::PushConstants(0, sizeof(GrowConstants))});
    field_buffer_ = create_buffer(device, structured("copied meshes", sizeof(GpuField), 16));
}

// What only changes with the fields and the camera.
void CopyStore::measure() {
    for (Known& known : fields_) {
        const Field& field = known.field;
        const glm::mat3 axes(field.world);
        known.scale =
            std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]), 1e-6f});
        known.turned = {glm::abs(axes[0]), glm::abs(axes[1]), glm::abs(axes[2])};
        known.away = glm::length(glm::max(glm::abs(field.bounds.low), glm::abs(field.bounds.high)));
        known.radius = glm::length(field.bounds.high - field.bounds.low) * 0.5f;
        known.allowed_error = eye_.allowed_error / eye_.pixels_at_one_meter;
        const auto from = [&](float limit) {
            if (!eye_.in_steps) return eye_.place;
            // Without a limit, it must not change with the camera.
            return limit > 0.0f ? in_steps(eye_.place, limit * kLimitStep) : glm::vec3(0.0f);
        };
        // The same limit always has the same steps. So where one mesh ends and a simpler one
        // begins, each copy is in the map once.
        known.least_eye = from(field.least);
        known.most_eye = from(field.most);
        known.full = 0.0f;
        if (eye_.thins && field.tiles->layers().size() > 1) {
            const float size = 2.0f * known.radius * known.scale * field.tiles->mean_size();
            known.full = size * eye_.pixels_at_one_meter / kThinnedPixels * detail_;
        }
    }
}

CopyStore::Place CopyStore::place_of(const Known& known, const CopyTiles::Node& node) const {
    return place_of(known, node, from_camera());
}

CopyStore::Place CopyStore::place_of(const Known& known, const CopyTiles::Node& node,
                                     const CullView& view) const {
    Place place = box_of(known, node);
    add_distances(known, view, place);
    return place;
}

CopyStore::Place CopyStore::box_of(const Known& known, const CopyTiles::Node& node) {
    Place place{};
    place.center = known.field.world * glm::vec4((node.box.low + node.box.high) * 0.5f, 1.0f);
    // A little more, because of rounding.
    place.half_size = known.turned * ((node.box.high - node.box.low) * 0.5f) +
                      1e-6f * glm::abs(place.center) + 1e-5f;
    return place;
}

void CopyStore::add_distances(const Known& known, const CullView& view, Place& place) const {
    const auto measure = [&](glm::vec3 from, float& nearest, float& farthest) {
        const glm::vec3 offset = glm::abs(from - place.center);
        nearest = glm::length(glm::max(offset - place.half_size, 0.0f));
        farthest = glm::length(offset + place.half_size);
    };
    measure(view.eye, place.nearest_to_eye, place.farthest_to_eye);
    // The camera measures everything from the same place.
    if (view.is_shadow || view.eye != eye_.place) {
        measure(view.is_shadow ? known.most_eye : eye_.place, place.nearest, place.farthest);
        measure(view.is_shadow ? known.least_eye : eye_.place, place.nearest_to_least,
                place.farthest_to_least);
    } else {
        place.nearest = place.nearest_to_least = place.nearest_to_eye;
        place.farthest = place.farthest_to_least = place.farthest_to_eye;
    }
}

bool CopyStore::in_range(const Known& known, const Place& place, float more) const {
    const float margin = known.field.margin;
    return place.farthest_to_least * more >= known.field.least * (1.0f - margin) &&
           (known.field.most <= 0.0f || place.nearest < known.field.most * (1.0f + margin) * more);
}

// Pages in the order in which they matter: coarse layers first, and then what is near.
std::vector<CopyStore::Need> CopyStore::needs() const {
    std::vector<Need> needs;
    for (const Known& known : fields_) {
        const CopyTiles& tiles = *known.field.tiles;
        for (size_t i = 0; i < tiles.layers().size(); ++i) {
            const CopyTiles::Layer& layer = tiles.layers()[i];
            float nearest = 0.0f;
            const auto enter = [&](const CopyTiles::Node& node, int&) {
                const Place place = place_of(known, node);
                nearest = place.nearest;
                return in_range(known, place, kAhead) &&
                       layer.from < Thinning::limit(place.nearest / kAhead, known.full);
            };
            tiles.visit(layer, CopyTiles::Part::kPage, 0, enter,
                        [&](uint32_t index, const CopyTiles::Node&, int) {
                            // Farther than anything in a scene.
                            constexpr float kLayer = 1e12f;
                            needs.push_back({static_cast<float>(i) * kLayer + nearest,
                                             static_cast<uint32_t>(known.set),
                                             layer.first_copy / CopyTiles::kPerPage + index});
                        });
        }
    }
    return needs;
}

bool CopyStore::start_frame(nvrhi::ICommandList* commands, std::vector<Field> fields,
                            const Eye& eye, nvrhi::IBuffer* heights, bool hurry) {
    ++frame_;
    heights_ = heights;
    eye_ = eye;
    bool changed = fields.size() != fields_.size();
    for (size_t i = 0; i < fields.size() && !changed; ++i) {
        const Field& a = fields[i];
        const Field& b = fields_[i].field;
        changed =
            a.tiles != b.tiles || a.world != b.world || a.bounds != b.bounds ||
            a.material != b.material || a.decals != b.decals || a.see_through != b.see_through ||
            // Where the triangles are makes no difference.
            !std::ranges::equal(a.levels, b.levels, {}, &MeshLevel::error, &MeshLevel::error) ||
            a.reach != b.reach || a.least != b.least || a.most != b.most || a.fades != b.fades ||
            a.margin != b.margin;
    }
    if (changed) {
        ++version_;
        ++scene_version_;
        // Those that are gone make room, and the others keep their pages.
        std::vector<Set> before = std::exchange(sets_, {});
        std::vector<size_t> new_number(before.size(), kNone);
        fields_.clear();
        for (Field& field : fields) {
            const auto is_same = [&](const Set& set) { return set.tiles == field.tiles; };
            auto found = std::find_if(sets_.begin(), sets_.end(), is_same);
            if (found == sets_.end()) {
                const auto old = std::find_if(before.begin(), before.end(), is_same);
                if (old != before.end()) {
                    new_number[static_cast<size_t>(old - before.begin())] = sets_.size();
                    sets_.push_back(std::move(*old));
                    old->tiles = nullptr;
                } else {
                    const uint32_t count = field.tiles->page_count();
                    sets_.push_back({field.tiles,
                                     std::vector<uint32_t>(count, kNone),
                                     std::vector<uint64_t>(count, 0),
                                     {},
                                     0});
                    if (const Cover* cover = field.tiles->cover()) {
                        sets_.back().growth = create_buffer(
                            device_,
                            structured("growth", sizeof(uint32_t), (cover->growth.size() + 3) / 4));
                        std::vector<uint8_t> bytes = cover->growth;
                        bytes.resize((bytes.size() + 3) / 4 * 4);
                        commands->writeBuffer(sets_.back().growth, bytes.data(), bytes.size());
                    }
                }
                found = sets_.end() - 1;
            }
            Known known;
            known.set = static_cast<size_t>(found - sets_.begin());
            known.field = std::move(field);
            fields_.push_back(std::move(known));
        }
        free_.clear();
        for (size_t i = 0; i < slots_.size(); ++i) {
            Slot& slot = slots_[i];
            if (slot.taken) {
                slot.set = new_number[slot.set];
                slot.taken = slot.set != kNone;
            }
            if (!slot.taken) free_.push_back(static_cast<uint32_t>(i));
        }
    }
    // Another landscape can have moved it.
    for (size_t i = 0; i < fields.size(); ++i) sets_[fields_[i].set].ground = fields[i].ground;
    bool replaced = changed && resize(commands);

    if (detail_ < 1.0f) detail_ = std::min(detail_ * 1.01f, 1.0f);
    measure();
    std::vector<Need> wanted = needs();
    const auto is_too_much = [&] {
        // Several fields can need the same page.
        size_t count = 0;
        for (const Need& need : wanted) {
            uint64_t& used = sets_[need.set].used[need.page];
            count += used != frame_ ? 1 : 0;
            used = frame_;
        }
        return count > slots_.size();
    };
    while (is_too_much() && detail_ > 0.01f) {
        for (const Need& need : wanted) sets_[need.set].used[need.page] = 0;
        detail_ *= 0.8f;
        measure();
        wanted = needs();
    }
    std::erase_if(wanted,
                  [&](const Need& need) { return sets_[need.set].slots[need.page] != kNone; });
    const size_t now = hurry ? wanted.size() : std::min(wanted.size(), kPagesPerFrame);
    std::partial_sort(wanted.begin(), wanted.begin() + static_cast<std::ptrdiff_t>(now),
                      wanted.end());
    many_are_new_ = now >= kManyPages;
    for (size_t i = 0; i < now; ++i) {
        if (load(commands, wanted[i].set, wanted[i].page) == kNone) break;
    }
    grow(commands);

    std::vector<GpuField> data;
    for (const Known& known : fields_) {
        const Field& field = known.field;
        GpuField& gpu = data.emplace_back();
        gpu = {};
        gpu.world = field.world;
        gpu.sphere = glm::vec4((field.bounds.low + field.bounds.high) * 0.5f, known.radius);
        const size_t levels = std::min(field.levels.size(), std::size(gpu.errors));
        gpu.material = {field.material, 0,
                        (field.decals ? 0u : 1u) + 2 * first_error_code(field.levels), levels};
        for (size_t i = 0; i < levels; ++i) gpu.errors[i] = field.levels[i].error;
        gpu.least = field.least;
        gpu.most = field.most > 0.0f ? field.most : INFINITY;
        gpu.full = known.full;
        gpu.fades = field.most > 0.0f ? field.fades : 0.0f;
        gpu.ground = field.tiles->cover() != nullptr ? field.ground + 1 : 0;
        gpu.reach = field.reach;
        gpu.scale = known.scale;
        gpu.allowed_error = known.allowed_error;
        gpu.least_eye = glm::vec4(known.least_eye, field.margin);
        gpu.most_eye = glm::vec4(known.most_eye, 0.0f);
    }
    if (field_buffer_->getDesc().byteSize < data.size() * sizeof(GpuField)) {
        field_buffer_ =
            create_buffer(device_, structured("copied meshes", sizeof(GpuField), data.size() * 2));
        replaced = true;
    }
    if (!data.empty()) {
        commands->writeBuffer(field_buffer_, data.data(), data.size() * sizeof(GpuField));
    }
    return replaced;
}

// Makes the buffer as large as all pages of the scene, or as large as it may be.
bool CopyStore::resize(nvrhi::ICommandList* commands) {
    uint64_t all = 0;
    for (const Known& known : fields_) {
        const uint64_t pages = known.field.tiles->page_count();
        const Cover* const cover = known.field.tiles->cover();
        if (cover == nullptr || known.field.most <= 0.0f) {
            all += pages;
            continue;
        }
        // No more than there can be within its distance.
        const float reach = 2.0f * kAhead * known.field.most / std::max(known.scale, 1e-6f);
        uint64_t near = 0;
        for (const CopyTiles::Layer& layer : known.field.tiles->layers()) {
            const float side = std::ldexp(cover->side, -static_cast<int>(layer.splits));
            const auto across = static_cast<uint64_t>(std::ceil(std::min(reach / side, 1e5f))) + 1;
            near += std::min(across * across, uint64_t{1} << (2 * layer.splits));
        }
        all += std::min(near, pages);
    }
    const size_t count = static_cast<size_t>(std::min<uint64_t>(all, most_pages_));
    if (count <= slots_.size() && count * 2 >= slots_.size()) return false;
    nvrhi::BufferHandle larger =
        create_buffer(device_, copies_desc(uint64_t{count} * CopyTiles::kPerPage));
    std::vector<Slot> kept;
    for (size_t i = 0; i < slots_.size() && kept.size() < count; ++i) {
        if (!slots_[i].taken) continue;
        // Those that follow each other are copied at once.
        size_t end = i;
        const uint64_t target = kept.size() * kPageBytes;
        while (end < slots_.size() && slots_[end].taken && kept.size() < count) {
            const Slot& slot = slots_[end++];
            sets_[slot.set].slots[slot.page] = static_cast<uint32_t>(kept.size());
            kept.push_back(slot);
        }
        commands->copyBuffer(larger, target, copies_, i * kPageBytes, (end - i) * kPageBytes);
        i = end - 1;
    }
    copies_ = larger;
    slots_ = std::move(kept);
    slots_.resize(count);
    // The page of each slot that did not fit is gone.
    for (size_t s = 0; s < sets_.size(); ++s) {
        for (uint32_t page = 0; page < sets_[s].slots.size(); ++page) {
            uint32_t& slot = sets_[s].slots[page];
            if (slot == kNone) continue;
            const bool is_here = slot < count && slots_[slot].taken && slots_[slot].set == s &&
                                 slots_[slot].page == page;
            if (!is_here) slot = kNone;
        }
    }
    free_.clear();
    for (size_t i = 0; i < count; ++i) {
        if (!slots_[i].taken) free_.push_back(static_cast<uint32_t>(i));
    }
    return true;
}

uint32_t CopyStore::load(nvrhi::ICommandList* commands, uint32_t set, uint32_t page) {
    sets_[set].used[page] = frame_;
    if (sets_[set].slots[page] != kNone) return sets_[set].slots[page];
    if (free_.empty()) {
        // Many at once, the oldest first, so that this is not done for every page.
        std::vector<std::pair<uint64_t, uint32_t>> old;
        for (size_t i = 0; i < slots_.size(); ++i) {
            const uint64_t used = sets_[slots_[i].set].used[slots_[i].page];
            if (used != frame_) old.emplace_back(used, static_cast<uint32_t>(i));
        }
        std::sort(old.begin(), old.end());
        if (old.size() > kPagesPerFrame) old.resize(kPagesPerFrame);
        for (const auto& [used, slot] : old) {
            sets_[slots_[slot].set].slots[slots_[slot].page] = kNone;
            slots_[slot].taken = false;
            free_.push_back(slot);
        }
        if (free_.empty()) return kNone;
    }
    const uint32_t slot = free_.back();
    free_.pop_back();
    slots_[slot] = {set, page, true};
    sets_[set].slots[page] = slot;
    ++version_;
    const CopyTiles& tiles = *sets_[set].tiles;
    const uint32_t first_in_file = page * CopyTiles::kPerPage;
    if (tiles.cover() == nullptr) {
        commands->writeBuffer(copies_, &tiles.copies()[first_in_file], kPageBytes,
                              slot * kPageBytes);
        return slot;
    }
    const auto layer =
        std::find_if(tiles.layers().rbegin(), tiles.layers().rend(),
                     [&](const CopyTiles::Layer& one) { return first_in_file >= one.first_copy; });
    // There are 32 copies along each side of a page.
    jobs_.push_back({set,
                     {slot * CopyTiles::kPerPage, first_in_file, first_in_file - layer->first_copy,
                      std::ldexp(tiles.cover()->side, -static_cast<int>(layer->splits + 5))}});
    return slot;
}

void CopyStore::grow(nvrhi::ICommandList* commands) {
    if (jobs_.empty()) return;
    std::stable_sort(jobs_.begin(), jobs_.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Job> all;
    for (const auto& [set, job] : jobs_) all.push_back(job);
    if (!job_buffer_ || job_buffer_->getDesc().byteSize < all.size() * sizeof(Job)) {
        job_buffer_ =
            create_buffer(device_, structured("pages that grow", sizeof(Job), all.size() * 2));
    }
    commands->writeBuffer(job_buffer_, all.data(), all.size() * sizeof(Job));
    for (size_t start = 0; start < jobs_.size();) {
        const uint32_t number = jobs_[start].first;
        size_t end = start;
        while (end < jobs_.size() && jobs_[end].first == number) ++end;
        const Set& set = sets_[number];
        const Cover& cover = *set.tiles->cover();
        using Item = nvrhi::BindingSetItem;
        const nvrhi::BindingSetHandle bindings = grow_.bind(
            {Item::StructuredBuffer_UAV(0, copies_), Item::StructuredBuffer_SRV(0, job_buffer_),
             Item::StructuredBuffer_SRV(1, heights_), Item::StructuredBuffer_SRV(2, set.growth),
             Item::PushConstants(0, sizeof(GrowConstants))});
        const GrowConstants constants{static_cast<uint32_t>(start),
                                      set.ground,
                                      cover.across,
                                      cover.settings.seed,
                                      cover.settings.min_size,
                                      cover.settings.max_size};
        constexpr uint32_t kGroups = CopyTiles::kPerPage / CopyTiles::kPerCluster;
        grow_.run_groups(commands, bindings, static_cast<uint32_t>(end - start) * kGroups,
                         constants);
        start = end;
    }
    jobs_.clear();
}

bool CopyStore::bounds(size_t field, Bounds& bounds, float& nearest) const {
    const Known& known = fields_[field];
    bounds = {glm::vec3(INFINITY), glm::vec3(-INFINITY)};
    nearest = INFINITY;
    const CopyTiles& tiles = *known.field.tiles;
    const Field& field_of = known.field;
    for (const CopyTiles::Layer& layer : tiles.layers()) {
        const auto add = [&](const CopyTiles::Node& node, const Place& place) {
            const float more = known.away * known.scale * node.largest + field_of.reach;
            bounds.low = glm::min(bounds.low, place.center - place.half_size - more);
            bounds.high = glm::max(bounds.high, place.center + place.half_size + more);
            return std::max(place.nearest - more, 0.0f);
        };
        const auto enter = [&](const CopyTiles::Node& node, int&) {
            const Place place = place_of(known, node);
            if (!in_range(known, place, 1.0f)) return false;
            const bool all_in_range = place.nearest >= field_of.least * (1.0f - field_of.margin) &&
                                      (field_of.most <= 0.0f ||
                                       place.farthest < field_of.most * (1.0f + field_of.margin));
            // Then only what is nearer than everything so far is still of interest.
            return !all_in_range || add(node, place) < nearest;
        };
        tiles.visit(layer, CopyTiles::Part::kPage, 0, enter,
                    [&](uint32_t, const CopyTiles::Node& node, int) {
                        nearest = std::min(nearest, add(node, place_of(known, node)));
                    });
    }
    return nearest < INFINITY;
}

uint64_t CopyStore::limits_look(size_t field) const {
    const Known& known = fields_[field];
    // In steps of about 4%, because it grows a little in every frame after there was no room.
    const float left_out = std::round(16.0f * std::log2(detail_));
    const glm::vec4 parts[] = {glm::vec4(known.least_eye, left_out),
                               glm::vec4(known.most_eye, eye_.pixels_at_one_meter)};
    return hash_bytes(scene_version_, parts, sizeof(parts));
}

uint64_t CopyStore::shadow_look(size_t field, const CullView& view) const {
    const Known& known = fields_[field];
    const CopyTiles& tiles = *known.field.tiles;
    const uint64_t limits = limits_look(field);
    if (std::isinf(view.light.radius)) return mix_hash(limits, version_);
    uint64_t look = 0;
    const float most_growth = most_growth_of(known.full);
    const auto more_for = [&](float size) {
        return (known.away + known.radius) * size + 2.0f * known.field.reach;
    };
    for (const CopyTiles::Layer& layer : tiles.layers()) {
        const auto enter = [&](const CopyTiles::Node& node, int&) {
            Place place = box_of(known, node);
            const float size = known.scale * node.largest;
            // Most lamps are far from most copies. This is the quickest way to find out.
            if (!light_reaches(view.light, place.center, place.half_size,
                               more_for(size * most_growth))) {
                return false;
            }
            add_distances(known, view, place);
            const float growth =
                Thinning::growth(Thinning::limit(place.farthest_to_eye, known.full));
            return in_range(known, place, 1.0f) &&
                   light_reaches(view.light, place.center, place.half_size,
                                 more_for(size * growth));
        };
        tiles.visit(layer, CopyTiles::Part::kPage, 0, enter,
                    [&](uint32_t index, const CopyTiles::Node&, int) {
                        const uint32_t page = layer.first_copy / CopyTiles::kPerPage + index;
                        const bool is_here = sets_[known.set].slots[page] != kNone;
                        look = mix_hash(mix_hash(look, limits), page * 2 + (is_here ? 1 : 0));
                    });
    }
    return look;
}

CopyStore::Part CopyStore::part_of(size_t field, const CopyTiles::Layer& layer, uint32_t cluster,
                                   uint32_t slot, const CopyTiles::Node& node, const Place& place,
                                   bool thins, float eye_error) const {
    const Known& known = fields_[field];
    const CopyTiles::Cluster range = known.field.tiles->cluster(layer, cluster);
    const float full = thins ? known.full : 0.0f;
    const float smallest_growth = Thinning::growth(Thinning::limit(place.nearest_to_eye, full));
    const float largest_growth = Thinning::growth(Thinning::limit(place.farthest_to_eye, full));
    const float size = known.scale * node.largest * largest_growth;
    Part part;
    part.field = static_cast<uint32_t>(field);
    part.first_in_file = range.first;
    part.first = slot * CopyTiles::kPerPage + range.first % CopyTiles::kPerPage;
    part.count = range.count;
    part.layer = &layer;
    part.sphere = around(place.center, place.half_size, known.away * size + known.field.reach);
    part.largest = known.radius * size + known.field.reach;
    // The distance to the surface of the sphere around the mesh, whose middle can be away from its
    // origin.
    const float more = known.away * size + part.largest;
    const float least =
        (std::max(place.nearest_to_eye - more, 0.0f) + eye_error) * known.allowed_error / size;
    const float most = (place.farthest_to_eye + known.away * size + eye_error) *
                       known.allowed_error / (known.scale * node.smallest * smallest_growth);
    part.finest = static_cast<uint8_t>(level_for(known.field.levels, least * 0.999f));
    part.coarsest = static_cast<uint8_t>(level_for(known.field.levels, most * 1.001f));
    part.varies =
        place.nearest_to_least < known.field.least * (1.0f + known.field.margin) ||
        (known.field.most > 0.0f &&
         place.farthest >= known.field.most * (1.0f - known.field.margin) - known.field.fades);
    const bool slides =
        known.field.slides && level_for(known.field.levels, most / kSlideStart) > part.finest;
    part.varies_with_eye = part.finest != part.coarsest || largest_growth > 1.0f || slides;
    return part;
}

void CopyStore::find(size_t field, const CullView& view, const Test* test,
                     std::vector<Part>& parts) const {
    const Known& known = fields_[field];
    const CopyTiles& tiles = *known.field.tiles;
    const std::vector<uint32_t>& slots = sets_[known.set].slots;
    const float most_growth = most_growth_of(known.full);
    for (const CopyTiles::Layer& layer : tiles.layers()) {
        // One bit for each plane of the view that can still cut something off. What is inside of
        // one is inside for all children too (Sykora and Jelinek 2002).
        uint32_t all_planes = (1u << view.planes.size()) - 1;
        Place place{};
        const auto enter = [&](const CopyTiles::Node& node, uint32_t& planes) {
            place = box_of(known, node);
            // Whether something is outside of the view, or not, for children too.
            const auto is_outside = [&](float away) {
                for (uint32_t i = 0; i < view.planes.size(); ++i) {
                    if ((planes >> i & 1u) == 0) continue;
                    const glm::vec3 normal(view.planes[i]);
                    const float distance = glm::dot(normal, place.center) + view.planes[i].w;
                    const float reach = glm::dot(glm::abs(normal), place.half_size) + away;
                    if (distance < -reach) return true;
                    if (distance > reach) planes &= ~(1u << i);
                }
                return false;
            };
            // Most of a forest is outside of the view. Distances take longer to find out, so what
            // is outside at any size goes first.
            const float most_size = known.scale * node.largest * most_growth;
            if (is_outside(known.away * most_size + known.field.reach)) return false;
            add_distances(known, view, place);
            if (!in_range(known, place, 1.0f)) return false;
            if (layer.from >= Thinning::limit(place.nearest_to_eye, known.full)) return false;
            const float size = known.scale * node.largest *
                               Thinning::growth(Thinning::limit(place.farthest_to_eye, known.full));
            const float away = known.away * size + known.field.reach;
            const float radius = known.radius * size + known.field.reach;
            if (2.0f * radius < view.smallest) return false;
            if (std::max(place.nearest - away, 0.0f) * view.smallest_by_distance > 2.0f * radius) {
                return false;
            }
            if (!light_reaches(view.light, place.center, place.half_size, away + radius))
                return false;
            if (is_outside(away)) return false;
            return test == nullptr || (*test)(around(place.center, place.half_size, away), radius);
        };
        tiles.visit(layer, CopyTiles::Part::kCluster, all_planes, enter,
                    [&](uint32_t cluster, const CopyTiles::Node& node, uint32_t) {
                        const uint32_t first = tiles.cluster(layer, cluster).first;
                        const uint32_t slot = slots[first / CopyTiles::kPerPage];
                        if (slot == kNone) return;
                        parts.push_back(part_of(field, layer, cluster, slot, node, place, true,
                                                view.eye_error));
                    });
    }
}

std::vector<CopyStore::Part> CopyStore::find_all(size_t field, const Test& test) const {
    std::vector<Part> parts;
    const Known& known = fields_[field];
    const CopyTiles& tiles = *known.field.tiles;
    for (const CopyTiles::Layer& layer : tiles.layers()) {
        Place place{};
        const auto enter = [&](const CopyTiles::Node& node, int&) {
            place = place_of(known, node);
            const float size = known.scale * node.largest;
            return test(
                around(place.center, place.half_size, known.away * size + known.field.reach),
                known.radius * size + known.field.reach);
        };
        tiles.visit(
            layer, CopyTiles::Part::kCluster, 0, enter,
            [&](uint32_t cluster, const CopyTiles::Node& node, int) {
                parts.push_back(part_of(field, layer, cluster, 0, node, place, false, 0.0f));
            });
    }
    return parts;
}

bool CopyStore::hold(nvrhi::ICommandList* commands, std::vector<Part>& parts) {
    bool moved = false;
    for (Part& part : parts) {
        const uint32_t slot = load(commands, static_cast<uint32_t>(fields_[part.field].set),
                                   part.first_in_file / CopyTiles::kPerPage);
        // Without room, others are drawn in their place, which is better than nothing at all.
        if (slot == kNone) continue;
        const uint32_t first =
            slot * CopyTiles::kPerPage + part.first_in_file % CopyTiles::kPerPage;
        moved = moved || first != part.first;
        part.first = first;
    }
    grow(commands);
    return moved;
}

// The same as in cull_copies.comp. A distance that is not that of the camera also means that all
// copies are shown.
bool CopyStore::look_at(const Part& part, uint32_t number, const Distance* distance,
                        const CullView& view, Shown& shown) const {
    const Known& known = fields_[part.field];
    const Field& field = known.field;
    const uint32_t in_file = part.first_in_file + number;
    const Copy copy = field.tiles->copy(in_file);
    if (copy.size <= 0.0f) return false;
    const glm::vec3 place(field.world * glm::vec4(copy.position, 1.0f));
    const auto away_from = [&](glm::vec3 limit_eye) {
        if (distance != nullptr) return (*distance)(place);
        return glm::distance(place, view.is_shadow ? limit_eye : eye_.place);
    };
    const float away = away_from(known.most_eye);
    const float margin = distance == nullptr && !view.is_shadow ? field.margin : 0.0f;
    if (away_from(known.least_eye) < field.least * (1.0f - margin)) return false;
    if (field.most > 0.0f && away >= field.most * (1.0f + margin)) return false;
    const float limit =
        Thinning::limit(glm::distance(place, view.eye), distance == nullptr ? known.full : 0.0f);
    float fade =
        Thinning::fade(limit, Thinning::rank(*part.layer, in_file - part.layer->first_copy));
    if (field.fades > 0.0f && field.most > 0.0f) {
        fade *= std::min((field.most - away) / field.fades, 1.0f);
    }
    if (fade <= 0.0f) return false;
    const float growth = Thinning::growth(limit);
    Copy grown = copy;
    grown.size *= growth;
    shown.scale = known.scale * grown.size;
    const glm::vec4 middle((field.bounds.low + field.bounds.high) * 0.5f, 1.0f);
    shown.sphere = {field.world * (grown.matrix() * middle),
                    known.radius * shown.scale + field.reach};
    const float to_surface =
        glm::distance(shown.sphere.center, view.eye) + view.eye_error - shown.sphere.radius;
    shown.level = static_cast<uint8_t>(
        level_for(field.levels, known.allowed_error * to_surface / shown.scale));
    shown.entry = {part.first + number,
                   (part.field + 1) | uint32_t{glm::packHalf1x16(growth * fade)} << 16};
    shown.id = in_file;
    return true;
}

glm::mat4 CopyStore::world(const Shown& copy) const {
    const Field& field = fields_[(copy.entry.field & 0xFFFF) - 1].field;
    Copy grown = field.tiles->copy(static_cast<uint32_t>(copy.id));
    grown.size *= glm::unpackHalf1x16(static_cast<uint16_t>(copy.entry.field >> 16));
    return field.world * grown.matrix();
}

CopyStore::Work CopyStore::work(const Part& part, uint32_t first_draw, uint32_t view) const {
    return {glm::vec4(part.sphere.center, part.sphere.radius),
            part.first,
            part.count,
            part.field,
            part.first_in_file - part.layer->first_copy,
            first_draw,
            part.finest | uint32_t{part.coarsest} << 8 |
                (fields_[part.field].field.see_through ? 1u << 16 : 0u) | view << 17,
            part.layer->from,
            part.layer->to};
}

}  // namespace kiln
