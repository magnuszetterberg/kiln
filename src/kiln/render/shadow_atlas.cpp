#include "kiln/render/shadow_atlas.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace kiln {

ShadowAtlas::ShadowAtlas(uint32_t resolution) : resolution_(resolution) {}

uint32_t ShadowAtlas::level_of(uint32_t size) const {
    return static_cast<uint32_t>(std::countr_zero(std::max(resolution_ / size, 1u)));
}

std::optional<ShadowAtlas::Tile> ShadowAtlas::allocate(uint32_t level) {
    if (!free_[level].empty()) {
        return free_[level].extract(free_[level].begin()).value();
    }
    if (level == 0) {
        if (layers_ == kMaxShadowLayers) return std::nullopt;
        return Tile{layers_++, 0, 0, resolution_};
    }
    const std::optional<Tile> whole = allocate(level - 1);
    if (!whole) return std::nullopt;
    const uint32_t size = resolution_ >> level;
    for (const glm::uvec2 corner : {glm::uvec2(1, 0), glm::uvec2(0, 1), glm::uvec2(1, 1)}) {
        free_[level].insert(
            {whole->layer, whole->y + corner.y * size, whole->x + corner.x * size, size});
    }
    return Tile{whole->layer, whole->y, whole->x, size};
}

void ShadowAtlas::release(Tile tile) {
    const uint32_t level = level_of(tile.size);
    free_[level].insert(tile);
    if (level == 0) return;
    // Four free quarters become one large tile again.
    const uint32_t size = tile.size;
    const uint32_t x = tile.x / (2 * size) * 2 * size;
    const uint32_t y = tile.y / (2 * size) * 2 * size;
    const std::array<Tile, 4> quarters = {{{tile.layer, y, x, size},
                                           {tile.layer, y, x + size, size},
                                           {tile.layer, y + size, x, size},
                                           {tile.layer, y + size, x + size, size}}};
    if (!std::all_of(quarters.begin(), quarters.end(),
                     [&](const Tile& quarter) { return free_[level].contains(quarter); })) {
        return;
    }
    for (const Tile& quarter : quarters) free_[level].erase(quarter);
    release({tile.layer, y, x, 2 * size});
}

void ShadowAtlas::clear() {
    entries_.clear();
    by_view_.clear();
    used_.clear();
    for (std::set<Tile>& tiles : free_) tiles.clear();
    layers_ = 0;
}

void ShadowAtlas::forget_contents() {
    for (Entry& entry : entries_) {
        entry.nearby.reset();
        entry.resting.reset();
        entry.look.reset();
        entry.kept.reset();
        entry.drawn_still.reset();
        entry.keeps_swaying = false;
    }
}

bool ShadowAtlas::try_place(const ShadowPlan& plan) {
    for (Entry& entry : entries_) entry.in_use = false;
    constexpr size_t kNone = SIZE_MAX;
    used_.assign(plan.views.size(), kNone);
    std::vector<uint64_t> keys;
    for (size_t view = 0; view < plan.views.size(); ++view) {
        const glm::mat4& wanted = plan.views[view].view_projection;
        keys.push_back(hash_bytes(0, &wanted, sizeof(wanted)));
        const auto found = by_view_.find(keys.back());
        if (found == by_view_.end()) continue;
        Entry& entry = entries_[found->second];
        // Twice as large as needed is fine too, or a camera that moves back and forth would have
        // maps drawn all the time.
        const uint32_t size = plan.sizes[view];
        if (entry.tile.size != size && entry.tile.size != 2 * size) continue;
        entry.in_use = true;
        used_[view] = found->second;
    }
    std::vector<size_t> unused;
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].in_use) continue;
        if (entries_[i].tile.size > 0) {
            release(entries_[i].tile);
            by_view_.erase(entries_[i].key);
            entries_[i] = {};
        }
        unused.push_back(i);
    }
    // Large ones first, so that no space is left between them.
    std::vector<size_t> missing;
    for (size_t view = 0; view < used_.size(); ++view) {
        if (used_[view] == kNone) missing.push_back(view);
    }
    std::stable_sort(missing.begin(), missing.end(),
                     [&](size_t a, size_t b) { return plan.sizes[a] > plan.sizes[b]; });
    for (const size_t view : missing) {
        // Two lights in the same place share their maps.
        if (const auto found = by_view_.find(keys[view]); found != by_view_.end()) {
            used_[view] = found->second;
            continue;
        }
        const std::optional<Tile> tile = allocate(level_of(plan.sizes[view]));
        if (!tile) return false;
        size_t index = entries_.size();
        if (unused.empty()) {
            entries_.emplace_back();
        } else {
            index = unused.back();
            unused.pop_back();
        }
        entries_[index] = {};
        entries_[index].key = keys[view];
        entries_[index].tile = *tile;
        entries_[index].in_use = true;
        by_view_[keys[view]] = index;
        used_[view] = index;
    }
    return true;
}

void ShadowAtlas::place(ShadowPlan& plan) {
    if (!try_place(plan)) {
        // Too many tiles that are larger than needed, or gaps between them. All of them fit when
        // starting from nothing, because plan_shadows makes sure of that.
        clear();
        try_place(plan);
    }
    const float whole = static_cast<float>(resolution_);
    for (size_t view = 0; view < plan.views.size(); ++view) {
        const Tile& place = tile(view);
        const float size = static_cast<float>(place.size);
        plan.views[view].tile =
            glm::vec4(static_cast<float>(place.x) / whole, static_cast<float>(place.y) / whole,
                      size / whole, static_cast<float>(place.layer));
        plan.views[view].scale.x *= static_cast<float>(plan.sizes[view]) / size;
    }
}

bool ShadowAtlas::same_nearby(size_t view, uint64_t nearby) const {
    return entries_[used_[view]].nearby == nearby;
}

ShadowAtlas::Due ShadowAtlas::follow(size_t view, uint64_t resting, const Motion& motion,
                                     const Motion& limit) {
    Entry& entry = entries_[used_[view]];
    entry.moved.things += motion.things;
    entry.moved.swaying += motion.swaying;
    if (!entry.look || entry.resting != resting) return Due::kAll;
    // When everything has stopped, it gets its exact shadow at once.
    if (motion.things == 0.0f && motion.swaying == 0.0f) return Due::kAll;
    if (entry.moved.swaying >= limit.swaying) return Due::kAll;
    return entry.moved.things >= limit.things ? Due::kThings : Due::kNothing;
}

ShadowAtlas::Change ShadowAtlas::look_at(size_t view, const Nearby& nearby, const Look& look,
                                         bool can_wait) {
    Entry& entry = entries_[used_[view]];
    entry.things_nearby = nearby.things;
    Change change = Change::kThings;
    if (entry.look == look) {
        change = Change::kNone;
    } else if (entry.look && entry.look->things == look.things) {
        if (can_wait) {
            ++entry.waited;
            entry.waits_at = nearby.all;
            return Change::kWaits;
        }
        change = Change::kDetail;
    }
    entry.nearby = nearby.all;
    entry.resting = nearby.resting;
    entry.moved.things = 0.0f;
    entry.look = look;
    entry.sways_later = nearby.sways_later;
    if (nearby.sways_later) {
        // Nothing may look like this, or the rest would never follow.
        entry.nearby.reset();
        entry.look->things = ~look.things;
    } else {
        entry.moved.swaying = 0.0f;
    }
    entry.waited = 0;
    entry.waits_at.reset();
    return change;
}

ShadowAtlas::Refresh ShadowAtlas::refresh(size_t view, const Look& still, const Area& moving,
                                          bool sways) {
    Entry& entry = entries_[used_[view]];
    const bool same_still = entry.drawn_still == still;
    Refresh result;
    result.area = moving;
    if (entry.sways_later && entry.keeps_swaying && same_still) {
        result.start = Start::kKeptSwaying;
        result.area.add(entry.drawn_moving);
        entry.drawn_moving = moving;
        return result;
    }
    if (entry.kept == still) {
        result.start = Start::kKept;
        const bool is_anywhere = sways || entry.has_swaying || !same_still;
        result.area.add(is_anywhere ? Area{glm::uvec2(0), glm::uvec2(entry.tile.size)}
                                    : entry.drawn_moving);
    } else if (same_still && (sways || !moving.empty())) {
        // Not at once, because the maps of a lamp that moves are new in every frame.
        result.start = Start::kEmptyAndKeep;
        entry.kept = still;
    }
    result.keeps_swaying = sways && !moving.empty() && result.start != Start::kEmpty;
    entry.keeps_swaying = result.keeps_swaying;
    entry.has_swaying = sways;
    entry.drawn_still = still;
    entry.drawn_moving = moving;
    return result;
}

bool ShadowAtlas::waits_again(size_t view, uint64_t nearby) {
    Entry& entry = entries_[used_[view]];
    if (!entry.look || entry.waits_at != nearby) return false;
    ++entry.waited;
    return true;
}

bool ShadowAtlas::can_stay(size_t view, uint64_t things) {
    Entry& entry = entries_[used_[view]];
    if (!entry.look || entry.things_nearby != things) return false;
    // So it is among the first when it is seen again.
    ++entry.waited;
    return true;
}

ShadowAtlas::Area area_in_map(const ShadowView& view, const Sphere& sphere, uint32_t size) {
    const ShadowAtlas::Area whole{glm::uvec2(0), glm::uvec2(size)};
    const glm::vec4 clip = view.view_projection * glm::vec4(sphere.center, 1.0f);
    const float texels = static_cast<float>(size);
    const float radius = sphere.radius * 2.0f / (view.scale.x * texels);
    const bool is_perspective = view.scale.z > 0.0f;
    const float nearest = is_perspective ? clip.w - sphere.radius : 1.0f;
    const float farthest = is_perspective ? clip.w + sphere.radius : 1.0f;
    if (nearest <= view.scale.y && is_perspective) return whole;
    glm::vec2 low(INFINITY);
    glm::vec2 high(-INFINITY);
    for (const float depth : {nearest, farthest}) {
        // Rows count downward.
        const glm::vec2 center(clip.x, -clip.y);
        low = glm::min(low, (center - radius) / depth);
        high = glm::max(high, (center + radius) / depth);
    }
    const auto place = [&](glm::vec2 point) { return (point * 0.5f + 0.5f) * texels; };
    const glm::vec2 last(texels);
    return {glm::uvec2(glm::clamp(glm::floor(place(low)) - 2.0f, glm::vec2(0.0f), last)),
            glm::uvec2(glm::clamp(glm::ceil(place(high)) + 2.0f, glm::vec2(0.0f), last))};
}

}  // namespace kiln
