#pragma once

#include "kiln/render/compute_pass.h"

namespace kiln {

// Must match shadow_tiles.glsl.
inline constexpr uint32_t kShadowTileSize = 4;  // in pixels
inline constexpr uint32_t kTileLights = 64;     // that a tile can be sure about
inline constexpr uint32_t kMostNumberedLights =
    1023;  // those with higher numbers have hard shadows

// Finds out for small tiles of the picture which lamps light all of a tile, and which nothing of
// it, so that only pixels near the edge of a shadow have to look closely.
class ShadowTiles {
public:
    // What the shadows fall on: everything solid, or the water that is drawn over it.
    enum class Surface { kSolid, kWater };
    ShadowTiles(nvrhi::IDevice* device, uint32_t width, uint32_t height,
                Surface surface = Surface::kSolid);
    // Makes room for scenes in which many lamps can light a pixel. Lights is how many have shadows.
    // Returns whether the results have moved to other textures.
    bool make_room(uint32_t lights);

    struct Inputs {
        nvrhi::IBuffer* frame;
        nvrhi::ITexture* depth;
        nvrhi::ITexture* normal_roughness;  // for water, the depth of everything solid instead
        nvrhi::ITexture* surface_normals;   // not for water
        nvrhi::IBuffer* lights;
        nvrhi::IBuffer* light_sets;
        nvrhi::ITexture* shadow_maps;
        nvrhi::IBuffer* shadow_views;
        nvrhi::ITexture* cloud_shade;
        nvrhi::ISampler* shadow_sampler;
        nvrhi::ISampler* sampler;
        nvrhi::ITexture* finishes = nullptr;  // not for water, and a single pixel if there are none
    };
    void bind(const Inputs& inputs);
    void run(nvrhi::ICommandList* commands);
    // Two bits for each light, in the order of their numbers.
    nvrhi::ITexture* tiles() const { return tiles_; }
    // How much light arrives at pixels in tiles that are not sure.
    nvrhi::ITexture* edges() const { return edges_; }
    bool ready() const { return look_.ready() && agree_.ready() && search_.ready(); }

private:
    ComputePass look_;
    ComputePass agree_;
    ComputePass search_;
    nvrhi::IDevice* device_;
    uint32_t width_;
    uint32_t height_;
    Surface surface_;
    uint32_t lights_ = 0;
    nvrhi::TextureHandle seen_;
    nvrhi::TextureHandle tiles_;
    nvrhi::TextureHandle edges_;
    nvrhi::BufferHandle groups_;  // how many, in each direction, and the number of tiles in them
    nvrhi::BufferHandle unsure_;  // tiles
    nvrhi::BindingSetHandle look_bindings_;
    nvrhi::BindingSetHandle agree_bindings_;
    nvrhi::BindingSetHandle search_bindings_;
};

}  // namespace kiln
