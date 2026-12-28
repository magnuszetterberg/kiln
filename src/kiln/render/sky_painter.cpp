#include "kiln/render/sky_painter.h"

#include <cmath>
#include <glm/gtc/constants.hpp>

namespace kiln {
namespace {

// Must match air.glsl.
constexpr glm::uvec2 kThroughSize(256, 64);
constexpr glm::uvec2 kViewSize(192, 128);
constexpr uint32_t kBounceSize = 32;
constexpr uint32_t kLumpsSize = 64;
constexpr uint32_t kShadeSize = 256;
constexpr float kShadeReach = 5000.0f;  // in meters to each side of a camera on the ground
constexpr float kFarthestShade = 300'000.0f;

using Layout = nvrhi::BindingLayoutItem;
using Item = nvrhi::BindingSetItem;

}  // namespace

SkyPainter::SkyPainter(nvrhi::IDevice* device, uint32_t width, uint32_t height) {
    const Layout frame = Layout::VolatileConstantBuffer(0);
    const Layout result = Layout::Texture_UAV(0);
    const std::vector<Layout> with_clouds = {
        frame,  Layout::Texture_SRV(24), Layout::Texture_SRV(26), Layout::Texture_SRV(28),
        result, Layout::Sampler(0),      Layout::Sampler(1)};
    const auto also = [](std::vector<Layout> items, const Layout& added) {
        items.push_back(added);
        return items;
    };
    find_through_ = ComputePass(device, shaders::air_through_comp(), {frame, result});
    find_bounce_ = ComputePass(device, shaders::air_bounce_comp(),
                               {frame, Layout::Texture_SRV(26), Layout::Sampler(0), result});
    find_view_ = ComputePass(
        device, shaders::air_view_comp(),
        {frame, Layout::Texture_SRV(26), Layout::Texture_SRV(27), Layout::Sampler(0), result});
    make_lumps_ = ComputePass(device, shaders::cloud_noise_comp(), {result});
    draw_clouds_ =
        ComputePass(device, shaders::clouds_comp(),
                    also(also(with_clouds, Layout::Texture_SRV(21)), Layout::Texture_UAV(1)));
    blend_clouds_ =
        ComputePass(device, shaders::cloud_blend_comp(),
                    {frame, Layout::Texture_SRV(0), Layout::Texture_SRV(1), Layout::Texture_SRV(2),
                     Layout::Texture_SRV(3), Layout::Sampler(0), result, Layout::Texture_UAV(1)});
    draw_shade_ = ComputePass(device, shaders::cloud_shade_comp(), with_clouds);
    paint_ = ComputePass(device, shaders::sky_paint_comp(),
                         also(with_clouds, Layout::PushConstants(1, sizeof(uint32_t))));

    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler_ = device->createSampler(sampler);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
    lumps_sampler_ = device->createSampler(sampler);

    constexpr nvrhi::Format kLight = nvrhi::Format::RGBA16_FLOAT;
    through_ =
        make_storage_texture(device, "light through air", kLight, kThroughSize.x, kThroughSize.y);
    bounce_ =
        make_storage_texture(device, "light bounced by air", kLight, kBounceSize, kBounceSize);
    view_ = make_storage_texture(device, "sky view", kLight, kViewSize.x, kViewSize.y);
    const auto make_half = [&](const char* name, nvrhi::Format format) {
        return make_storage_texture(device, name, format, (width + 1) / 2, (height + 1) / 2);
    };
    drawn_clouds_ = make_half("drawn clouds", kLight);
    clouds_ = make_half("clouds", kLight);
    old_clouds_ = make_half("old clouds", kLight);
    cloud_distance_ = make_half("cloud distance", nvrhi::Format::R16_FLOAT);
    cloud_frames_ = make_half("cloud frames", nvrhi::Format::R16_FLOAT);
    old_cloud_frames_ = make_half("old cloud frames", nvrhi::Format::R16_FLOAT);
    shade_ = make_storage_texture(device, "cloud shade", nvrhi::Format::R16_FLOAT, kShadeSize,
                                  kShadeSize);
    nvrhi::TextureDesc lumps;
    lumps.dimension = nvrhi::TextureDimension::Texture3D;
    lumps.width = lumps.height = lumps.depth = kLumpsSize;
    lumps.format = nvrhi::Format::RGBA8_UNORM;
    lumps.isUAV = true;
    lumps.debugName = "cloud lumps";
    lumps.initialState = nvrhi::ResourceStates::ShaderResource;
    lumps.keepInitialState = true;
    lumps_ = create_texture(device, lumps);
}

bool SkyPainter::ready() const {
    return find_through_.ready() && find_bounce_.ready() && find_view_.ready() &&
           make_lumps_.ready() && draw_clouds_.ready() && blend_clouds_.ready() &&
           draw_shade_.ready() && paint_.ready();
}

SkyPainter::Constants SkyPainter::constants(const RenderScene& scene) {
    Constants result;
    if (!scene.air) return result;
    const auto& [air, light, sea_height] = *scene.air;
    result.sun = glm::vec4(light.to_sun, 1.0f);
    result.sunlight = glm::vec4(light.sunlight, air.haze);
    result.moon = glm::vec4(light.to_moon, air.stars);
    result.moonlight = glm::vec4(light.moonlight, 1.0f);
    constexpr float kThickest = 0.035f;  // the share of light that a meter takes away
    result.clouds = {air.clouds, sea_height + air.cloud_height, air.cloud_thickness,
                     kThickest * air.cloud_density};
    const float toward = glm::radians(air.wind_direction);
    const double moved = static_cast<double>(air.wind) * scene.time;
    result.cloud_move = {static_cast<float>(std::sin(toward) * moved),
                         static_cast<float>(std::cos(toward) * moved),
                         glm::two_pi<float>() * air.time / 24.0f, air.air_before_land};
    const glm::vec3 eye(scene.camera_world[3]);
    // In whole texels, so that edges do not crawl.
    const float reach = std::clamp(5.0f * (eye.y - sea_height), kShadeReach, kFarthestShade);
    const float texel = 2.0f * reach / static_cast<float>(kShadeSize);
    result.cloud_shade = {std::floor(eye.x / texel) * texel, std::floor(eye.z / texel) * texel,
                          reach, sea_height};
    result.cloud_step.z = sea_height;
    return result;
}

void SkyPainter::bind(nvrhi::IBuffer* frame, nvrhi::ITexture* depth) {
    frame_ = frame;
    canvas_ = nullptr;
    const Item constants = Item::ConstantBuffer(0, frame);
    const auto with_clouds = [&](nvrhi::ITexture* result) {
        return std::vector<Item>{constants,
                                 Item::Texture_SRV(24, view_),
                                 Item::Texture_SRV(26, through_),
                                 Item::Texture_SRV(28, lumps_),
                                 Item::Texture_UAV(0, result),
                                 Item::Sampler(0, sampler_),
                                 Item::Sampler(1, lumps_sampler_)};
    };
    through_bindings_ = find_through_.bind({constants, Item::Texture_UAV(0, through_)});
    bounce_bindings_ =
        find_bounce_.bind({constants, Item::Texture_SRV(26, through_), Item::Sampler(0, sampler_),
                           Item::Texture_UAV(0, bounce_)});
    view_bindings_ =
        find_view_.bind({constants, Item::Texture_SRV(26, through_), Item::Texture_SRV(27, bounce_),
                         Item::Sampler(0, sampler_), Item::Texture_UAV(0, view_)});
    lumps_bindings_ = make_lumps_.bind({Item::Texture_UAV(0, lumps_)});
    std::vector<Item> clouds = with_clouds(drawn_clouds_);
    clouds.push_back(Item::Texture_SRV(21, depth));
    clouds.push_back(Item::Texture_UAV(1, cloud_distance_));
    clouds_bindings_ = draw_clouds_.bind(clouds);
    blend_bindings_ = blend_clouds_.bind(
        {constants, Item::Texture_SRV(0, drawn_clouds_), Item::Texture_SRV(1, cloud_distance_),
         Item::Texture_SRV(2, old_clouds_), Item::Texture_SRV(3, old_cloud_frames_),
         Item::Sampler(0, sampler_), Item::Texture_UAV(0, clouds_),
         Item::Texture_UAV(1, cloud_frames_)});
    shade_bindings_ = draw_shade_.bind(with_clouds(shade_));
}

void SkyPainter::run(nvrhi::ICommandList* commands, const Constants& constants, SkyMaps& maps,
                     SkyMaps::Repaint amount) {
    if (haze_ != constants.sunlight.w) {
        find_through_.run(commands, through_bindings_, kThroughSize.x, kThroughSize.y);
        find_bounce_.run(commands, bounce_bindings_, kBounceSize, kBounceSize);
        haze_ = constants.sunlight.w;
    }
    const bool cloudy = constants.clouds.x > 0.0f;
    if (cloudy && !has_lumps_) {
        make_lumps_.run(commands, lumps_bindings_, kLumpsSize, kLumpsSize, kLumpsSize);
        has_lumps_ = true;
    }
    find_view_.run(commands, view_bindings_, kViewSize.x, kViewSize.y);
    const nvrhi::TextureDesc& size = clouds_->getDesc();
    if (cloudy) {
        draw_clouds_.run(commands, clouds_bindings_, size.width, size.height);
        blend_clouds_.run(commands, blend_bindings_, size.width, size.height);
        commands->copyTexture(old_clouds_, {}, clouds_, {});
        commands->copyTexture(old_cloud_frames_, {}, cloud_frames_, {});
        draw_shade_.run(commands, shade_bindings_, kShadeSize, kShadeSize);
    }
    maps.repaint(
        commands,
        [&](nvrhi::ITexture* canvas, uint32_t face) {
            if (canvas != canvas_) {
                canvas_ = canvas;
                paint_bindings_ =
                    paint_.bind({Item::ConstantBuffer(0, frame_), Item::Texture_SRV(24, view_),
                                 Item::Texture_SRV(26, through_), Item::Texture_SRV(28, lumps_),
                                 Item::Texture_UAV(0, canvas, nvrhi::Format::UNKNOWN,
                                                   nvrhi::TextureSubresourceSet(0, 1, 0, 6),
                                                   nvrhi::TextureDimension::Texture2DArray),
                                 Item::Sampler(0, sampler_), Item::Sampler(1, lumps_sampler_),
                                 Item::PushConstants(1, sizeof(uint32_t))});
            }
            const uint32_t width = canvas->getDesc().width;
            paint_.run(commands, paint_bindings_, width, width, 1, face);
        },
        amount);
}

}  // namespace kiln
