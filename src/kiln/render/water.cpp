#include "kiln/render/water.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace kiln {
namespace {

constexpr uint32_t kMaxWaters = Ripples::kMaxWaters;  // the ones after that are not drawn
constexpr uint32_t kImageSize = 256;
constexpr uint32_t kImageLevels = 9;
constexpr uint32_t kLaceSize = 512;
constexpr uint32_t kLaceLevels = 10;
// Foam stays behind waves of this many sizes. Smaller ones only have it on their tops.
constexpr uint32_t kFoamTrails = 2;
constexpr double kFoamSeconds = 0.4;  // between the moments at which foam is looked for
// The grid. Must match water.vert.
constexpr uint32_t kParts = 16;
constexpr uint32_t kPartLines = 33;

// Must match the structs in waves_rows.comp and water.glsl.
struct GpuTile {
    float width;
    float usual_push;
    float limit;
    float unused;
};
struct GpuWater {
    glm::mat4 place;
    glm::vec4 half_size;
    glm::vec4 color_clarity;
    glm::vec4 tiles;
    glm::vec4 grid;
    glm::vec4 past_place;
    glm::vec4 light;
    glm::vec4 sun;
    glm::vec4 breaking;
    glm::vec4 ripples;
    std::array<glm::vec4, kImageLevels> variance;
};
struct WaveJob {
    uint32_t now;
    uint32_t between;
    uint32_t foam;
    uint32_t unused;
};
struct InsideJob {
    uint32_t water;
    uint32_t adds;
};

nvrhi::BufferHandle make_list(nvrhi::IDevice* device, const char* name, size_t stride,
                              size_t count) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.byteSize = stride * count;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_buffer(device, desc);
}

nvrhi::TextureHandle make_wave_images(nvrhi::IDevice* device, const char* name,
                                      nvrhi::Format format, uint32_t size, uint32_t levels,
                                      uint32_t layers) {
    nvrhi::TextureDesc desc;
    desc.dimension = nvrhi::TextureDimension::Texture2DArray;
    desc.width = size;
    desc.height = size;
    desc.arraySize = layers;
    desc.mipLevels = levels;
    desc.format = format;
    desc.isUAV = true;
    desc.debugName = name;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_texture(device, desc);
}

// What is left of a wave in a level of an image where it repeats this often along a side. Each
// texel has the average of those of the first level that it covers.
float share_left(int repeats, uint32_t level) {
    const float texel = glm::pi<float>() * static_cast<float>(repeats) / kImageSize;
    const float covered = static_cast<float>(1u << level);
    return repeats == 0 ? 1.0f : std::sin(texel * covered) / (std::sin(texel) * covered);
}

// A time as a share of the time after which waves repeat. Going past the end starts again.
uint32_t wave_time(double time) {
    const double part = time / kWavePeriod - std::floor(time / kWavePeriod);
    return static_cast<uint32_t>(static_cast<uint64_t>(part * 4294967296.0));
}

// The share of the sea that has foam with wind of this speed (Monahan and O'Muircheartaigh 1980).
float foam_cover(const Water& water) {
    return std::clamp(3.84e-6f * std::pow(water.wind, 3.41f) * water.foam, 1e-9f, 0.4f);
}

// How many times the usual amount waves must push together to break, so that this much does.
float breaking_limit(float covered) {
    // Where the tail of a normal distribution has this size (Hastings 1955).
    const float t = std::sqrt(-2.0f * std::log(covered));
    return t - (2.30753f + 0.27061f * t) / (1.0f + 0.99229f * t + 0.04481f * t * t);
}

// How much lines move apart with every line, so that this many reach far enough.
float grid_growth(float between, float reach) {
    constexpr float kLines = 0.5f * static_cast<float>(kParts * (kPartLines - 1));
    float low = 0.0f;
    float high = 0.2f;
    for (int i = 0; i < 24; ++i) {
        const float middle = 0.5f * (low + high);
        const float reached = between * (std::exp(middle * kLines) - 1.0f) / middle;
        (reached < reach ? low : high) = middle;
    }
    return high;
}

float line_place(const glm::vec4& grid, int line) {
    const float number = std::abs(static_cast<float>(line));
    const float away = grid.w > 1e-4f ? (std::exp(grid.w * number) - 1.0f) / grid.w : number;
    return std::copysign(away * grid.z, static_cast<float>(line));
}

}  // namespace

WaterPass::WaterPass(nvrhi::IDevice* device, nvrhi::ITexture* picture, nvrhi::ITexture* velocity,
                     nvrhi::ITexture* depth)
    : device_(device),
      picture_(picture),
      depth_(depth),
      shadow_tiles_(device, depth->getDesc().width, depth->getDesc().height,
                    ShadowTiles::Surface::kWater),
      ripples_(device) {
    using Item = nvrhi::BindingLayoutItem;
    add_rows_ = ComputePass(device, shaders::waves_rows_comp(),
                            {Item::PushConstants(0, sizeof(WaveJob)), Item::StructuredBuffer_SRV(0),
                             Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_UAV(0)});
    add_columns_ =
        ComputePass(device, shaders::waves_columns_comp(),
                    {Item::PushConstants(0, sizeof(WaveJob)), Item::StructuredBuffer_UAV(0),
                     Item::Texture_UAV(1), Item::Texture_UAV(2)});
    find_foam_ =
        ComputePass(device, shaders::waves_foam_comp(),
                    {Item::PushConstants(0, sizeof(WaveJob)), Item::StructuredBuffer_SRV(1),
                     Item::StructuredBuffer_UAV(0), Item::Texture_UAV(1)});
    shrink_ = ComputePass(device, shaders::waves_shrink_comp(),
                          {Item::Texture_SRV(0), Item::Texture_SRV(1), Item::Texture_SRV(2),
                           Item::Texture_UAV(0), Item::Texture_UAV(1), Item::Texture_UAV(2)});
    draw_lace_ = ComputePass(device, shaders::foam_lace_comp(), {Item::Texture_UAV(0)});
    lace_ = make_storage_texture(device, "foam lace", nvrhi::Format::R8_UNORM, kLaceSize, kLaceSize,
                                 kLaceLevels);
    const auto make_shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return device->createShader(desc, code.words, code.size);
    };
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.bindings = {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(3),
                       Item::Texture_SRV(4), Item::StructuredBuffer_SRV(5)};
    for (uint32_t slot = 8; slot <= 13; ++slot) layout.bindings.push_back(Item::Texture_SRV(slot));
    for (const uint32_t slot : {15u, 16u, 30u, 31u}) {
        layout.bindings.push_back(Item::StructuredBuffer_SRV(slot));
    }
    for (const uint32_t slot : {17u, 20u, 21u, 22u, 23u, 24u, 29u, 32u, 33u, 34u, 35u, 36u,
                                37u, 38u}) {
        layout.bindings.push_back(Item::Texture_SRV(slot));
    }
    for (uint32_t slot = 1; slot <= 3; ++slot) layout.bindings.push_back(Item::Sampler(slot));
    layout_ = device->createBindingLayout(layout);
    layout.bindings.push_back(Item::Texture_SRV(25));
    layout.bindings.push_back(Item::Texture_SRV(26));
    layout.bindings.push_back(Item::Texture_SRV(27));
    layout.bindings.push_back(Item::PushConstants(1, sizeof(InsideJob)));
    inside_layout_ = device->createBindingLayout(layout);

    surface_target_ = device->createFramebuffer(nvrhi::FramebufferDesc()
                                                    .addColorAttachment(picture)
                                                    .addColorAttachment(velocity)
                                                    .setDepthAttachment(depth));
    nvrhi::GraphicsPipelineDesc desc;
    desc.VS = make_shader(shaders::water_vert(), nvrhi::ShaderType::Vertex);
    desc.PS = make_shader(shaders::water_frag(), nvrhi::ShaderType::Pixel);
    desc.bindingLayouts = {layout_};
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.frontCounterClockwise = true;
    desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    // The depth comes first, because shadows are looked up before the surface is lit.
    depth_target_ = device->createFramebuffer(nvrhi::FramebufferDesc().setDepthAttachment(depth));
    nvrhi::GraphicsPipelineDesc only_depth = desc;
    only_depth.PS = nullptr;
    depth_pipeline_ =
        device->createGraphicsPipeline(only_depth, depth_target_->getFramebufferInfo());
    desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Equal;
    desc.renderState.depthStencilState.depthWriteEnable = false;
    surface_pipeline_ = device->createGraphicsPipeline(desc, surface_target_->getFramebufferInfo());

    inside_target_ =
        device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
    nvrhi::GraphicsPipelineDesc inside;
    inside.VS = make_shader(shaders::fullscreen_vert(), nvrhi::ShaderType::Vertex);
    inside.PS = make_shader(shaders::water_inside_frag(), nvrhi::ShaderType::Pixel);
    inside.bindingLayouts = {inside_layout_};
    inside.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    inside.renderState.depthStencilState.depthTestEnable = false;
    inside.renderState.depthStencilState.depthWriteEnable = false;
    nvrhi::BlendState::RenderTarget& blend = inside.renderState.blendState.targets[0];
    blend.blendEnable = true;
    blend.srcBlend = nvrhi::BlendFactor::Zero;
    blend.destBlend = nvrhi::BlendFactor::SrcColor;
    inside_pipelines_[0] =
        device->createGraphicsPipeline(inside, inside_target_->getFramebufferInfo());
    blend.srcBlend = nvrhi::BlendFactor::One;
    blend.destBlend = nvrhi::BlendFactor::One;
    inside_pipelines_[1] =
        device->createGraphicsPipeline(inside, inside_target_->getFramebufferInfo());

    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
    sampler.maxAnisotropy = 8.0f;
    sampler_ = device->createSampler(sampler);
}

bool WaterPass::ready() const {
    return add_rows_.ready() && add_columns_.ready() && find_foam_.ready() && shrink_.ready() &&
           draw_lace_.ready() && ripples_.ready() && shadow_tiles_.ready() && depth_pipeline_ && surface_pipeline_ &&
           inside_pipelines_[0] && inside_pipelines_[1];
}

void WaterPass::make_images(uint32_t waters) {
    room_ = waters;
    const uint32_t layers = waters * kWaveSizes;
    for (nvrhi::TextureHandle& images : offsets_) {
        images = make_wave_images(device_, "wave offsets", nvrhi::Format::RGBA16_FLOAT, kImageSize,
                                  kImageLevels, layers);
    }
    slopes_ = make_wave_images(device_, "wave slopes", nvrhi::Format::RGBA16_FLOAT, kImageSize,
                               kImageLevels, layers);
    foam_ = make_wave_images(device_, "wave foam", nvrhi::Format::R16_FLOAT, kImageSize,
                             kImageLevels, layers);
    nvrhi::BufferDesc rows;
    rows.debugName = "wave rows";
    rows.structStride = sizeof(glm::vec4);
    rows.byteSize = size_t{layers} * kCellsInRow * kImageSize * 2 * sizeof(glm::vec4);
    rows.canHaveUAVs = true;
    rows.initialState = nvrhi::ResourceStates::UnorderedAccess;
    rows.keepInitialState = true;
    rows_ = create_buffer(device_, rows);
    if (!cells_) {
        cells_ =
            make_list(device_, "waves", sizeof(WaveCell), kMaxWaters * kWaveSizes * kWaveCells);
        tiles_ = make_list(device_, "wave tiles", sizeof(GpuTile), kMaxWaters * kWaveSizes);
        waters_ = make_list(device_, "waters", sizeof(GpuWater), kMaxWaters);
        parts_ = make_list(device_, "water parts", sizeof(uint32_t), kMaxWaters * kParts * kParts);
        nvrhi::BufferDesc desc;
        desc.debugName = "water indices";
        desc.byteSize = size_t{kPartLines - 1} * (kPartLines - 1) * 6 * sizeof(uint32_t);
        desc.isIndexBuffer = true;
        desc.initialState = nvrhi::ResourceStates::IndexBuffer;
        desc.keepInitialState = true;
        indices_ = create_buffer(device_, desc);
        nvrhi::TextureDesc solid = depth_->getDesc();
        solid.debugName = "solid depth";
        solid.initialState = nvrhi::ResourceStates::ShaderResource;
        solid.keepInitialState = true;
        solid_depth_ = create_texture(device_, solid);
    }
    using Item = nvrhi::BindingSetItem;
    const auto level_at = [](uint32_t level) {
        return nvrhi::TextureSubresourceSet(level, 1, 0,
                                            nvrhi::TextureSubresourceSet::AllArraySlices);
    };
    const auto to = [&](uint32_t slot, nvrhi::ITexture* images, uint32_t level) {
        return Item::Texture_UAV(slot, images, nvrhi::Format::UNKNOWN, level_at(level),
                                 nvrhi::TextureDimension::Texture2DArray);
    };
    const auto from = [&](uint32_t slot, nvrhi::ITexture* images, uint32_t level) {
        return Item::Texture_SRV(slot, images, nvrhi::Format::UNKNOWN, level_at(level),
                                 nvrhi::TextureDimension::Texture2DArray);
    };
    row_bindings_ = add_rows_.bind(
        {Item::PushConstants(0, sizeof(WaveJob)), Item::StructuredBuffer_SRV(0, cells_),
         Item::StructuredBuffer_SRV(1, tiles_), Item::StructuredBuffer_UAV(0, rows_)});
    foam_bindings_ = find_foam_.bind({Item::PushConstants(0, sizeof(WaveJob)),
                                      Item::StructuredBuffer_SRV(1, tiles_),
                                      Item::StructuredBuffer_UAV(0, rows_), to(1, foam_, 0)});
    for (size_t turn = 0; turn < offsets_.size(); ++turn) {
        nvrhi::ITexture* offsets = offsets_[turn];
        column_bindings_[turn] = add_columns_.bind({Item::PushConstants(0, sizeof(WaveJob)),
                                                    Item::StructuredBuffer_UAV(0, rows_),
                                                    to(1, offsets, 0), to(2, slopes_, 0)});
        shrink_bindings_[turn].clear();
        for (uint32_t level = 1; level < kImageLevels; ++level) {
            shrink_bindings_[turn].push_back(
                shrink_.bind({from(0, offsets, level - 1), from(1, slopes_, level - 1),
                              from(2, foam_, level - 1), to(0, offsets, level),
                              to(1, slopes_, level), to(2, foam_, level)}));
        }
    }
}

void WaterPass::add_parts(const Known& known, const glm::mat4& place, const glm::vec4& grid,
                          uint32_t index, const CullView& eye, std::vector<uint32_t>& parts) const {
    const glm::vec2 half = 0.5f * glm::vec2(known.water.width, known.water.length);
    constexpr int kSide = static_cast<int>(kPartLines) - 1;
    const auto range = [&](uint32_t part, float middle, float edge) {
        const int first = static_cast<int>(part) * kSide - static_cast<int>(kParts) * kSide / 2;
        return glm::vec2(std::clamp(middle + line_place(grid, first), -edge, edge),
                         std::clamp(middle + line_place(grid, first + kSide), -edge, edge));
    };
    const float waves = 5.0f * known.waves.typical_height * (1.0f + known.waves.choppiness);
    for (uint32_t row = 0; row < kParts; ++row) {
        const glm::vec2 z = range(row, grid.y, half.y);
        if (z.x == z.y) continue;
        for (uint32_t column = 0; column < kParts; ++column) {
            const glm::vec2 x = range(column, grid.x, half.x);
            if (x.x == x.y) continue;
            const glm::vec3 middle(0.5f * (x.x + x.y), 0.0f, 0.5f * (z.x + z.y));
            const Sphere sphere{glm::vec3(place * glm::vec4(middle, 1.0f)),
                                0.5f * glm::length(glm::vec2(x.y - x.x, z.y - z.x)) + waves};
            if (can_see(eye, sphere)) parts.push_back(column | row << 8 | index << 16);
        }
    }
}

float WaterPass::reach(const RenderScene& scene) const {
    // With several, the camera may be in one and look at another.
    if (scene.waters.size() != 1 || known_.size() != 1) return INFINITY;
    const auto& [place, water] = scene.waters.front();
    const glm::vec3 camera(glm::inverse(place) * scene.camera_world[3]);
    if (std::abs(camera.x) > 0.5f * water.width || std::abs(camera.z) > 0.5f * water.length ||
        camera.y > -kHighestWave * known_.front().waves.typical_height) {
        return INFINITY;
    }
    // As in under_water.glsl, for the color that gets farthest.
    constexpr float kHidden = 0.004f;
    return -std::log(kHidden) * water.clarity / (3.0f * 0.6f);
}

bool WaterPass::update(nvrhi::ICommandList* commands, const RenderScene& scene, const CullView& eye,
                       bool has_past) {
    count_ = static_cast<uint32_t>(std::min<size_t>(scene.waters.size(), kMaxWaters));
    part_count_ = 0;
    inside_ = -1;
    far_below_ = false;
    around_.reset();
    has_past_ = has_past && known_.size() == count_;
    if (count_ == 0) {
        known_.clear();
        return false;
    }
    known_.resize(count_);
    ripples_.place(scene);
    std::vector<uint32_t> parts;
    std::vector<GpuWater> gpu_waters;
    std::vector<GpuTile> gpu_tiles;
    time_ = scene.time;
    glm::vec3 sunlight(0.0f);
    glm::vec4 sun(0.0f, 1.0f, 0.0f, 0.0f);
    for (const RenderScene::LightSource& source : scene.lights) {
        if (source.light.type != LightType::kDirectional) continue;
        const glm::vec3 color = source.light.color * source.light.intensity;
        sunlight += color * std::max(-source.direction.y, 0.0f) / glm::pi<float>();
        const float brightness = color.r + color.g + color.b;
        if (brightness > sun.w) sun = glm::vec4(-source.direction, brightness);
    }
    for (uint32_t i = 0; i < count_; ++i) {
        const auto& [place, water] = scene.waters[i];
        Known& known = known_[i];
        if (known.variance.empty() || !(known.water == water)) {
            known.water = water;
            known.waves = make_waves(water);
            known.uploaded = false;
            known.variance.assign(kImageLevels, glm::vec4(0.0f));
            known.usual_push = {};
            std::array<std::array<float, kMostRepeats + 1>, kImageLevels> left{};
            for (uint32_t level = 0; level < kImageLevels; ++level) {
                for (int repeats = 0; repeats <= kMostRepeats; ++repeats) {
                    left[level][static_cast<size_t>(repeats)] = share_left(repeats, level);
                }
            }
            const WaveCell* cell = known.waves.cells.data();
            for (uint32_t size = 0; size < kWaveSizes; ++size) {
                const float per_repeat = glm::two_pi<float>() / known.waves.tiles[size];
                for (int z = -kMostRepeats; z <= kMostRepeats; ++z) {
                    for (int x = -kMostRepeats; x <= kMostRepeats; ++x, ++cell) {
                        const float per_meter = per_repeat * glm::length(glm::vec2(x, z));
                        const float variance =
                            0.5f * glm::dot(cell->height, cell->height) * per_meter * per_meter;
                        if (variance == 0.0f) continue;
                        known.usual_push[size] += variance;
                        for (uint32_t level = 1; level < kImageLevels; ++level) {
                            const float share = left[level][static_cast<size_t>(std::abs(x))] *
                                                left[level][static_cast<size_t>(std::abs(z))];
                            known.variance[level][static_cast<int>(size)] +=
                                variance * (1.0f - share * share);
                        }
                    }
                }
            }
            for (float& push : known.usual_push) push = std::sqrt(push);
        }
        for (uint32_t size = 0; size < kWaveSizes; ++size) {
            gpu_tiles.push_back({known.waves.tiles[size],
                                 size < kFoamTrails ? known.usual_push[size] : 0.0f,
                                 breaking_limit(foam_cover(water)), 0.0f});
        }

        const glm::vec2 half = 0.5f * glm::vec2(water.width, water.length);
        const glm::vec3 camera(glm::inverse(place) * scene.camera_world[3]);
        const glm::vec2 closest = glm::clamp(glm::vec2(camera.x, camera.z), -half, half);
        const float away = glm::length(camera - glm::vec3(closest.x, 0.0f, closest.y));
        const float between = 0.05f * std::max(1.0f, away / 3.0f);
        const float reach =
            std::min(std::max(half.x + std::abs(closest.x), half.y + std::abs(closest.y)),
                     1.5f * scene.camera.far_plane);
        const glm::vec4 grid(closest, between, grid_growth(between, reach));
        add_parts(known, place, grid, i, eye, parts);
        const float highest =
            kHighestWave * known.waves.typical_height + 2.0f * scene.camera.near_plane;
        if (closest == glm::vec2(camera.x, camera.z) && camera.y < highest) {
            inside_ = static_cast<int>(i);
            around_ =
                Around{glm::vec4(water.color, water.clarity), glm::vec4(sunlight, place[3].y)};
            far_below_ = scene.waters.size() == 1 && camera.y < -highest;
        }

        GpuWater gpu{};
        gpu.place = place;
        gpu.half_size = {half, known.waves.typical_height, known.waves.choppiness};
        gpu.color_clarity = glm::vec4(water.color, water.clarity);
        for (uint32_t size = 0; size < kWaveSizes; ++size) {
            gpu.tiles[static_cast<int>(size)] = known.waves.tiles[size];
        }
        gpu.grid = grid;
        const glm::vec3 position(place[3]);
        gpu.past_place =
            glm::vec4(has_past_ ? position - known.position : glm::vec3(0.0f), water.foam);
        known.position = position;
        gpu.light = glm::vec4(sunlight, 0.0f);
        gpu.sun = sun;
        float push = 0.0f;
        for (const float usual : known.usual_push) push += usual * usual;
        const float covered = foam_cover(water);
        gpu.breaking = {breaking_limit(covered), 1.0f / std::max(std::sqrt(push), 1e-4f), covered,
                        0.0f};
        gpu.ripples = ripples_.map(i);
        std::copy(known.variance.begin(), known.variance.end(), gpu.variance.begin());
        gpu_waters.push_back(gpu);
    }
    part_count_ = static_cast<uint32_t>(parts.size());
    if (!shown()) {
        has_past_ = false;
        known_.clear();
        return false;
    }
    const bool replaced = room_ < count_;
    if (replaced) {
        const bool first = !indices_;
        make_images(count_);
        has_past_ = false;
        if (first) {
            std::vector<uint32_t> corners;
            for (uint32_t z = 0; z + 1 < kPartLines; ++z) {
                for (uint32_t x = 0; x + 1 < kPartLines; ++x) {
                    const uint32_t here = z * kPartLines + x;
                    const uint32_t below = here + kPartLines;
                    corners.insert(corners.end(),
                                   {here, below, here + 1, here + 1, below, below + 1});
                }
            }
            commands->writeBuffer(indices_, corners.data(), corners.size() * sizeof(uint32_t));
        }
    }
    const auto write = [&](nvrhi::IBuffer* buffer, const auto& values) {
        if (values.empty()) return;
        commands->writeBuffer(buffer, values.data(), values.size() * sizeof(values[0]));
    };
    for (uint32_t i = 0; i < count_; ++i) {
        const std::vector<WaveCell>& cells = known_[i].waves.cells;
        const size_t size = cells.size() * sizeof(WaveCell);
        if (!known_[i].uploaded) commands->writeBuffer(cells_, cells.data(), size, i * size);
        known_[i].uploaded = true;
    }
    write(tiles_, gpu_tiles);
    write(waters_, gpu_waters);
    write(parts_, parts);
    turn_ = 1 - turn_;
    return replaced;
}

void WaterPass::bind(const ProbeField& probes, const ProbeField::Resources& around,
                     const Resources& r) {
    if (room_ == 0) return;
    using Item = nvrhi::BindingSetItem;
    shadow_tiles_.bind({around.frame, depth_, solid_depth_, nullptr, around.lights, r.light_sets,
                        around.shadow_maps, around.shadow_views, around.cloud_shade,
                        around.shadow_sampler, around.sky_sampler});
    for (uint32_t turn = 0; turn < 2; ++turn) {
        nvrhi::BindingSetDesc desc;
        desc.bindings = {Item::ConstantBuffer(0, around.frame),
                         Item::StructuredBuffer_SRV(3, around.lights),
                         Item::Texture_SRV(4, around.shadow_maps),
                         Item::StructuredBuffer_SRV(5, around.shadow_views),
                         Item::Texture_SRV(8, around.sky_background),
                         Item::Texture_SRV(9, around.sky_reflection),
                         Item::Texture_SRV(10, around.sky_diffuse),
                         Item::Texture_SRV(11, probes.irradiance()),
                         Item::Texture_SRV(12, probes.distance()),
                         Item::Texture_SRV(13, probes.reflection()),
                         Item::StructuredBuffer_SRV(15, r.light_sets),
                         Item::StructuredBuffer_SRV(16, r.area_light_table),
                         Item::StructuredBuffer_SRV(30, waters_),
                         Item::StructuredBuffer_SRV(31, parts_),
                         Item::Texture_SRV(17, r.mirror),
                         Item::Texture_SRV(20, r.behind),
                         Item::Texture_SRV(21, solid_depth_),
                         Item::Texture_SRV(22, probes.places()),
                         Item::Texture_SRV(23, shadow_tiles_.tiles()),
                         Item::Texture_SRV(24, shadow_tiles_.edges()),
                         Item::Texture_SRV(29, around.cloud_shade),
                         Item::Texture_SRV(32, offsets_[turn]),
                         Item::Texture_SRV(33, slopes_),
                         Item::Texture_SRV(34, foam_),
                         Item::Texture_SRV(35, offsets_[1 - turn]),
                         Item::Texture_SRV(36, lace_),
                         Item::Texture_SRV(37, ripples_.slopes()),
                         Item::Texture_SRV(38, r.clouds),
                         Item::Sampler(1, around.shadow_sampler),
                         Item::Sampler(2, around.sky_sampler),
                         Item::Sampler(3, sampler_)};
        surface_bindings_[turn] = device_->createBindingSet(desc, layout_);
        for (Item& item : desc.bindings) {
            if (item.type == nvrhi::ResourceType::Texture_SRV && item.slot == 21) {
                item = Item::Texture_SRV(21, depth_);
            }
        }
        desc.bindings.push_back(Item::Texture_SRV(25, r.albedo));
        desc.bindings.push_back(Item::Texture_SRV(26, r.occlusion));
        desc.bindings.push_back(Item::Texture_SRV(27, r.normal));
        desc.bindings.push_back(Item::PushConstants(1, sizeof(InsideJob)));
        inside_bindings_[turn] = device_->createBindingSet(desc, inside_layout_);
    }
}

void WaterPass::render(nvrhi::ICommandList* commands, const nvrhi::Rect& area) {
    if (!shown()) return;
    if (!lace_drawn_) {
        for (uint32_t level = 0; level < kLaceLevels; ++level) {
            const nvrhi::TextureSubresourceSet part(level, 1, 0, 1);
            const nvrhi::BindingSetHandle bindings = draw_lace_.bind(
                {nvrhi::BindingSetItem::Texture_UAV(0, lace_, nvrhi::Format::UNKNOWN, part)});
            draw_lace_.run(commands, bindings, kLaceSize >> level, kLaceSize >> level);
        }
        lace_drawn_ = true;
    }
    const uint32_t layers = count_ * kWaveSizes;
    WaveJob job{wave_time(time_), wave_time(kFoamSeconds), 1, 0};
    add_rows_.run_grid(commands, row_bindings_, kCellsInRow, layers, job);
    find_foam_.run_grid(commands, foam_bindings_, kImageSize, layers, job);
    job.foam = 0;
    add_rows_.run_grid(commands, row_bindings_, kCellsInRow, layers, job);
    // Without a picture before this one, the waves were where they are.
    for (const uint32_t turn : {1 - turn_, turn_}) {
        if (turn != turn_ && has_past_) continue;
        add_columns_.run_grid(commands, column_bindings_[turn], kImageSize, layers, job);
        for (uint32_t level = 1; level < kImageLevels; ++level) {
            const uint32_t size = kImageSize >> level;
            shrink_.run(commands, shrink_bindings_[turn][level - 1], size, size, layers);
        }
    }
    nvrhi::ViewportState viewport;
    viewport.addViewport(nvrhi::Viewport(static_cast<float>(picture_->getDesc().width),
                                         static_cast<float>(picture_->getDesc().height)));
    viewport.addScissorRect(area);
    if (part_count_ > 0) {
        commands->copyTexture(solid_depth_, nvrhi::TextureSlice(), depth_, nvrhi::TextureSlice());
        const auto draw = [&](nvrhi::IGraphicsPipeline* pipeline, nvrhi::IFramebuffer* target) {
            nvrhi::GraphicsState state;
            state.pipeline = pipeline;
            state.framebuffer = target;
            state.bindings = {surface_bindings_[turn_]};
            state.indexBuffer = {indices_, nvrhi::Format::R32_UINT, 0};
            state.viewport = viewport;
            commands->setGraphicsState(state);
            commands->drawIndexed(nvrhi::DrawArguments()
                                      .setVertexCount((kPartLines - 1) * (kPartLines - 1) * 6)
                                      .setInstanceCount(part_count_));
        };
        draw(depth_pipeline_, depth_target_);
        // From far below, only the back of the surface can be seen, which has no shadows.
        if (!far_below_) shadow_tiles_.run(commands);
        draw(surface_pipeline_, surface_target_);
    }
    if (inside_ < 0) return;
    for (uint32_t adds = 0; adds < 2; ++adds) {
        nvrhi::GraphicsState state;
        state.pipeline = inside_pipelines_[adds];
        state.framebuffer = inside_target_;
        state.bindings = {inside_bindings_[turn_]};
        state.viewport = viewport;
        commands->setGraphicsState(state);
        const InsideJob inside{static_cast<uint32_t>(inside_), adds};
        commands->setPushConstants(&inside, sizeof(inside));
        commands->draw(nvrhi::DrawArguments().setVertexCount(3));
    }
}

}  // namespace kiln
