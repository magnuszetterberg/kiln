#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

#include "kiln/render/shadows.h"

namespace kiln {

// Where shadow maps are stored: square tiles of a few large textures. A map stays in its tile for
// as long as its light does not move, so that it is only drawn again when something in it changes.
class ShadowAtlas {
public:
    struct Tile {
        uint32_t layer = 0;
        uint32_t y = 0;  // of the top left corner, in pixels
        uint32_t x = 0;
        uint32_t size = 0;
        auto operator<=>(const Tile&) const = default;
    };

    // The largest tiles are as large as a layer.
    explicit ShadowAtlas(uint32_t resolution);

    // Gives every view of a plan a tile, and fills in what depends on it.
    void place(ShadowPlan& plan);
    const Tile& tile(size_t view) const { return entries_[used_[view]].tile; }
    // How many layers the texture needs.
    uint32_t layers() const { return layers_; }

    // The numbers stand for everything near the light, and for what is in the map. A map with the
    // same ones as before does not have to be drawn.
    bool same_nearby(size_t view, uint64_t nearby) const;
    bool same_contents(size_t view, uint64_t nearby, uint64_t contents);

    // The textures were replaced, so that all maps must be drawn again.
    void forget_contents();
    // Pictures that must not depend on what came before start from here.
    void clear();

private:
    struct Entry {
        uint64_t key = 0;  // stands for the view
        Tile tile;
        std::optional<uint64_t> nearby;
        std::optional<uint64_t> contents;
        bool in_use = false;
    };
    bool try_place(const ShadowPlan& plan);
    std::optional<Tile> allocate(uint32_t level);
    void release(Tile tile);
    uint32_t level_of(uint32_t size) const;

    uint32_t resolution_;
    uint32_t layers_ = 0;
    std::vector<Entry> entries_;
    std::unordered_map<uint64_t, size_t> by_view_;  // index into entries
    std::vector<size_t> used_;                      // index into entries for each view
    std::array<std::set<Tile>, kShadowSizes> free_;
};

}  // namespace kiln
