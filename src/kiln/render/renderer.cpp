#include "kiln/render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

#include "kiln/core/text.h"
#include "kiln/render/geometry.h"
#include "kiln/render/shaders.h"

namespace kiln {
namespace {

struct FrameConstants {
    glm::mat4 view_projection;
    glm::mat4 inverse_view_projection;
    glm::vec4 camera_position;
    glm::vec4 environment;
    uint32_t light_count;
    float exposure;
    glm::vec2 target_size;
};
struct GpuInstance {
    glm::mat4 world;
    glm::uvec4 material;
};
struct GpuMaterial {
    glm::vec4 base_color_metallic;
    glm::vec4 emissive_roughness;
};
struct GpuLight {
    glm::vec4 position_range;
    glm::vec4 direction_type;
    glm::vec4 color;
    glm::vec4 cone;
};

struct MeshRange {
    uint32_t index_count;
    uint32_t first_index;
    int32_t first_vertex;
};

// A structured buffer that grows as needed.
struct GrowingBuffer {
    nvrhi::BufferDesc desc;
    nvrhi::BufferHandle handle;

    // Returns true if the buffer was replaced, so whatever refers to it must be rebuilt.
    template <typename T>
    bool upload(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const std::vector<T>& data) {
        const uint64_t needed = std::max<size_t>(data.size(), 1) * sizeof(T);
        const bool grow = !handle || handle->getDesc().byteSize < needed;
        if (grow) {
            desc.byteSize = needed + needed / 2;
            desc.byteSize -= desc.byteSize % sizeof(T);
            handle = device->createBuffer(desc);
        }
        if (!data.empty()) commands->writeBuffer(handle, data.data(), data.size() * sizeof(T));
        return grow;
    }
};

nvrhi::BufferDesc structured_buffer(const char* name, size_t stride) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return desc;
}

struct Pass {
    nvrhi::BindingLayoutHandle layout;
    nvrhi::BindingSetHandle bindings;
    nvrhi::GraphicsPipelineHandle pipeline;
    nvrhi::FramebufferHandle framebuffer;
    nvrhi::TimerQueryHandle timer;
};

enum PassIndex { kGbuffer, kLighting, kTonemap, kUi, kPassCount };
constexpr const char* kPassNames[kPassCount] = {"gbuffer", "lighting", "tonemap", "ui"};

}  // namespace

struct Renderer::Impl {
    Impl(GpuDevice& gpu_device, uint32_t target_width, uint32_t target_height)
        : gpu(gpu_device), rhi(gpu_device.rhi()), width(target_width), height(target_height) {}

    nvrhi::TextureHandle make_target(const char* name, nvrhi::Format format) const;
    nvrhi::ShaderHandle make_shader(const ShaderCode& code, nvrhi::ShaderType type) const;
    nvrhi::TextureHandle make_glyph_texture(uint32_t rows) const;
    void make_targets();
    void upload_meshes();
    void make_passes();
    void bind();
    FrameConstants frame_constants(const RenderScene& scene);
    void upload_scene(const RenderScene& scene);
    void draw_meshes();
    void draw_fullscreen(PassIndex index);
    void upload_glyphs(const GlyphAtlas& atlas);
    void draw_ui();
    nvrhi::GraphicsState pass_state(PassIndex index) const;

    GpuDevice& gpu;
    nvrhi::IDevice* rhi;
    uint32_t width;
    uint32_t height;
    nvrhi::CommandListHandle commands;

    nvrhi::TextureHandle albedo;
    nvrhi::TextureHandle normal;
    nvrhi::TextureHandle depth;
    nvrhi::TextureHandle hdr;
    nvrhi::TextureHandle final;

    nvrhi::BufferHandle frame_buffer;
    nvrhi::BufferHandle vertices;
    nvrhi::BufferHandle indices;
    std::vector<MeshRange> meshes;
    GrowingBuffer instances{structured_buffer("instances", sizeof(GpuInstance)), {}};
    GrowingBuffer materials{structured_buffer("materials", sizeof(GpuMaterial)), {}};
    GrowingBuffer lights{structured_buffer("lights", sizeof(GpuLight)), {}};
    GrowingBuffer draws;
    GrowingBuffer quads{structured_buffer("ui", sizeof(UiQuad)), {}};
    nvrhi::TextureHandle glyphs;
    uint64_t glyph_version = 0;  // of the uploaded atlas, plus one; 0 before the first upload
    uint32_t quad_count = 0;

    Pass passes[kPassCount];
    nvrhi::GraphicsPipelineHandle mirrored_pipeline;
    uint32_t draw_count = 0;
    uint32_t mirrored_draw_count = 0;
    Camera camera;
};

nvrhi::TextureHandle Renderer::Impl::make_target(const char* name, nvrhi::Format format) const {
    nvrhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = format;
    desc.isRenderTarget = true;
    desc.debugName = name;
    desc.initialState = format == nvrhi::Format::D32 ? nvrhi::ResourceStates::DepthWrite
                                                     : nvrhi::ResourceStates::RenderTarget;
    desc.keepInitialState = true;
    return rhi->createTexture(desc);
}

nvrhi::ShaderHandle Renderer::Impl::make_shader(const ShaderCode& code,
                                                nvrhi::ShaderType type) const {
    nvrhi::ShaderDesc desc;
    desc.shaderType = type;
    desc.debugName = code.name;
    return rhi->createShader(desc, code.words, code.size);
}

nvrhi::TextureHandle Renderer::Impl::make_glyph_texture(uint32_t rows) const {
    nvrhi::TextureDesc desc;
    desc.width = GlyphAtlas::kWidth;
    desc.height = rows;
    desc.format = nvrhi::Format::R8_UNORM;
    desc.debugName = "glyphs";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return rhi->createTexture(desc);
}

void Renderer::Impl::make_targets() {
    glyphs = make_glyph_texture(1);
    albedo = make_target("albedo", nvrhi::Format::SRGBA8_UNORM);
    normal = make_target("normal", nvrhi::Format::RGBA16_SNORM);
    depth = make_target("depth", nvrhi::Format::D32);
    hdr = make_target("hdr", nvrhi::Format::RGBA16_FLOAT);
    final = make_target("final", nvrhi::Format::SRGBA8_UNORM);
}

void Renderer::Impl::upload_meshes() {
    Geometry all;
    for (const std::string& name : builtin_meshes()) {
        const Geometry mesh = make_builtin_mesh(name);
        meshes.push_back({static_cast<uint32_t>(mesh.indices.size()),
                          static_cast<uint32_t>(all.indices.size()),
                          static_cast<int32_t>(all.vertices.size())});
        all.vertices.insert(all.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
        all.indices.insert(all.indices.end(), mesh.indices.begin(), mesh.indices.end());
    }
    nvrhi::BufferDesc vertex_desc = structured_buffer("vertices", sizeof(Vertex));
    vertex_desc.byteSize = all.vertices.size() * sizeof(Vertex);
    vertices = rhi->createBuffer(vertex_desc);
    nvrhi::BufferDesc index_desc;
    index_desc.debugName = "indices";
    index_desc.byteSize = all.indices.size() * sizeof(uint32_t);
    index_desc.isIndexBuffer = true;
    index_desc.initialState = nvrhi::ResourceStates::IndexBuffer;
    index_desc.keepInitialState = true;
    indices = rhi->createBuffer(index_desc);

    commands->open();
    commands->writeBuffer(vertices, all.vertices.data(), vertex_desc.byteSize);
    commands->writeBuffer(indices, all.indices.data(), index_desc.byteSize);
    commands->close();
    rhi->executeCommandList(commands);
}

void Renderer::Impl::make_passes() {
    nvrhi::BufferDesc constants;
    constants.debugName = "frame";
    constants.byteSize = sizeof(FrameConstants);
    constants.isConstantBuffer = true;
    constants.isVolatile = true;
    constants.maxVersions = 16;
    frame_buffer = rhi->createBuffer(constants);

    draws.desc.debugName = "draws";
    draws.desc.isDrawIndirectArgs = true;
    draws.desc.initialState = nvrhi::ResourceStates::IndirectArgument;
    draws.desc.keepInitialState = true;

    using Item = nvrhi::BindingLayoutItem;
    const std::vector<Item> inputs[kPassCount] = {
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0),
         Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2)},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2), Item::StructuredBuffer_SRV(3)},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0)},
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0), Item::Texture_SRV(1)},
    };
    const nvrhi::FramebufferDesc outputs[kPassCount] = {
        nvrhi::FramebufferDesc()
            .addColorAttachment(albedo)
            .addColorAttachment(normal)
            .addColorAttachment(hdr)
            .setDepthAttachment(depth),
        nvrhi::FramebufferDesc().addColorAttachment(hdr),
        nvrhi::FramebufferDesc().addColorAttachment(final),
        nvrhi::FramebufferDesc().addColorAttachment(final),
    };
    const ShaderCode vertex_code[kPassCount] = {shaders::gbuffer_vert(), shaders::fullscreen_vert(),
                                                shaders::fullscreen_vert(), shaders::ui_vert()};
    const ShaderCode pixel_code[kPassCount] = {shaders::gbuffer_frag(), shaders::lighting_frag(),
                                               shaders::tonemap_frag(), shaders::ui_frag()};

    for (int i = 0; i < kPassCount; ++i) {
        Pass& pass = passes[i];
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::AllGraphics;
        layout.bindings = inputs[i];
        pass.layout = rhi->createBindingLayout(layout);
        pass.framebuffer = rhi->createFramebuffer(outputs[i]);
        pass.timer = rhi->createTimerQuery();

        nvrhi::GraphicsPipelineDesc desc;
        desc.VS = make_shader(vertex_code[i], nvrhi::ShaderType::Vertex);
        desc.PS = make_shader(pixel_code[i], nvrhi::ShaderType::Pixel);
        desc.bindingLayouts = {pass.layout};
        nvrhi::RenderState& state = desc.renderState;
        state.rasterState.cullMode = nvrhi::RasterCullMode::None;
        state.depthStencilState.depthTestEnable = false;
        state.depthStencilState.depthWriteEnable = false;
        if (i == kGbuffer) {
            // Depth runs from 1 at the near plane to 0 at the far plane, which keeps float
            // precision even over distance.
            state.depthStencilState.depthTestEnable = true;
            state.depthStencilState.depthWriteEnable = true;
            state.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
            state.rasterState.cullMode = nvrhi::RasterCullMode::Back;
            state.rasterState.frontCounterClockwise = true;
        }
        if (i == kUi) {
            // Colors arrive multiplied by their opacity.
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::InvSrcAlpha;
            // Keeps the image opaque where the UI is see-through.
            state.blendState.targets[0].destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
        }
        if (i == kLighting) {
            // The G-buffer pass already wrote emitted light into this target.
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::One;
        }
        pass.pipeline = rhi->createGraphicsPipeline(desc, pass.framebuffer->getFramebufferInfo());
        if (i == kGbuffer) {
            state.rasterState.frontCounterClockwise = false;
            mirrored_pipeline =
                rhi->createGraphicsPipeline(desc, pass.framebuffer->getFramebufferInfo());
        }
    }
}

void Renderer::Impl::bind() {
    using Item = nvrhi::BindingSetItem;
    const std::vector<Item> resources[kPassCount] = {
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, vertices),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle)},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, albedo),
         Item::Texture_SRV(1, normal), Item::Texture_SRV(2, depth),
         Item::StructuredBuffer_SRV(3, lights.handle)},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, hdr)},
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, quads.handle),
         Item::Texture_SRV(1, glyphs)},
    };
    for (int i = 0; i < kPassCount; ++i) {
        nvrhi::BindingSetDesc desc;
        for (const Item& item : resources[i]) desc.addItem(item);
        passes[i].bindings = rhi->createBindingSet(desc, passes[i].layout);
    }
}

FrameConstants Renderer::Impl::frame_constants(const RenderScene& scene) {
    camera = scene.camera;
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    // Near and far are swapped on purpose: see the depth test in make_passes.
    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(camera.fov), aspect,
                                                       camera.far_plane, camera.near_plane);
    FrameConstants frame{};
    frame.view_projection = projection * glm::inverse(scene.camera_world);
    frame.inverse_view_projection = glm::inverse(frame.view_projection);
    frame.camera_position = scene.camera_world[3];
    frame.environment = glm::vec4(scene.environment, 0.0f);
    frame.light_count = static_cast<uint32_t>(scene.lights.size());
    frame.exposure = std::exp2(camera.exposure);
    frame.target_size = {static_cast<float>(width), static_cast<float>(height)};
    return frame;
}

void Renderer::Impl::upload_scene(const RenderScene& scene) {
    const auto mirrored = [](const RenderScene::Instance& instance) {
        return glm::determinant(glm::mat3(instance.world)) < 0.0f;
    };
    // Group by winding and mesh, so each group becomes one indirect draw.
    std::vector<RenderScene::Instance> sorted = scene.instances;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
        return std::pair(mirrored(a), a.mesh) < std::pair(mirrored(b), b.mesh);
    });

    std::vector<GpuInstance> gpu_instances;
    std::vector<nvrhi::DrawIndexedIndirectArguments> arguments;
    draw_count = 0;
    mirrored_draw_count = 0;
    for (size_t i = 0; i < sorted.size(); ++i) {
        const RenderScene::Instance& instance = sorted[i];
        const bool flip = mirrored(instance);
        if (i == 0 || sorted[i - 1].mesh != instance.mesh || mirrored(sorted[i - 1]) != flip) {
            const MeshRange& mesh = meshes[instance.mesh];
            nvrhi::DrawIndexedIndirectArguments draw;
            draw.indexCount = mesh.index_count;
            draw.instanceCount = 0;
            draw.startIndexLocation = mesh.first_index;
            draw.baseVertexLocation = mesh.first_vertex;
            draw.startInstanceLocation = static_cast<uint32_t>(i);
            arguments.push_back(draw);
            ++(flip ? mirrored_draw_count : draw_count);
        }
        ++arguments.back().instanceCount;
        gpu_instances.push_back({instance.world, glm::uvec4(instance.material, 0, 0, 0)});
    }

    std::vector<GpuMaterial> gpu_materials;
    for (const Material& material : scene.materials) {
        gpu_materials.push_back({glm::vec4(material.base_color, material.metallic),
                                 glm::vec4(material.emissive, material.roughness)});
    }
    std::vector<GpuLight> gpu_lights;
    for (const auto& [light, position, direction] : scene.lights) {
        gpu_lights.push_back({glm::vec4(position, light.range),
                              glm::vec4(direction, static_cast<float>(light.type)),
                              glm::vec4(light.color * light.intensity, 0.0f),
                              glm::vec4(std::cos(glm::radians(light.inner_angle)),
                                        std::cos(glm::radians(light.outer_angle)), 0.0f, 0.0f)});
    }

    draws.upload(rhi, commands, arguments);
    bool replaced = instances.upload(rhi, commands, gpu_instances);
    replaced = materials.upload(rhi, commands, gpu_materials) || replaced;
    replaced = lights.upload(rhi, commands, gpu_lights) || replaced;
    replaced = quads.upload(rhi, commands, scene.ui) || replaced;
    quad_count = static_cast<uint32_t>(scene.ui.size());
    const nvrhi::TextureHandle old_glyphs = glyphs;
    if (scene.glyphs != nullptr) upload_glyphs(*scene.glyphs);
    if (replaced || glyphs != old_glyphs) bind();
}

nvrhi::GraphicsState Renderer::Impl::pass_state(PassIndex index) const {
    const Pass& pass = passes[index];
    nvrhi::GraphicsState state;
    state.pipeline = pass.pipeline;
    state.framebuffer = pass.framebuffer;
    state.bindings = {pass.bindings};
    state.viewport.addViewportAndScissorRect(
        nvrhi::Viewport(static_cast<float>(width), static_cast<float>(height)));
    return state;
}

void Renderer::Impl::draw_meshes() {
    const nvrhi::Color zero(0.0f);
    commands->clearTextureFloat(albedo, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(normal, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(hdr, nvrhi::AllSubresources, zero);
    commands->clearDepthStencilTexture(depth, nvrhi::AllSubresources, true, 0.0f, false, 0);

    nvrhi::GraphicsState state = pass_state(kGbuffer);
    state.indexBuffer = {indices, nvrhi::Format::R32_UINT, 0};
    state.indirectParams = draws.handle;
    if (draw_count > 0) {
        commands->setGraphicsState(state);
        commands->drawIndexedIndirect(0, draw_count);
    }
    if (mirrored_draw_count > 0) {
        state.pipeline = mirrored_pipeline;
        commands->setGraphicsState(state);
        commands->drawIndexedIndirect(
            draw_count * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)),
            mirrored_draw_count);
    }
}

void Renderer::Impl::draw_fullscreen(PassIndex index) {
    commands->setGraphicsState(pass_state(index));
    nvrhi::DrawArguments triangle;
    triangle.vertexCount = 3;
    commands->draw(triangle);
}

void Renderer::Impl::upload_glyphs(const GlyphAtlas& atlas) {
    if (glyphs->getDesc().height != atlas.height()) {
        glyphs = make_glyph_texture(atlas.height());
        glyph_version = 0;
    }
    if (glyph_version == atlas.version() + 1) return;
    commands->writeTexture(glyphs, 0, 0, atlas.pixels().data(), GlyphAtlas::kWidth);
    glyph_version = atlas.version() + 1;
}

void Renderer::Impl::draw_ui() {
    if (quad_count == 0) return;
    commands->setGraphicsState(pass_state(kUi));
    nvrhi::DrawArguments arguments;
    arguments.vertexCount = 6;
    arguments.instanceCount = quad_count;
    commands->draw(arguments);
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Renderer::~Renderer() {
    impl_->rhi->waitForIdle();
}

Result<std::unique_ptr<Renderer>> Renderer::create(GpuDevice& device, uint32_t width,
                                                   uint32_t height) {
    constexpr uint32_t kMaxSize = 16384;
    if (width == 0 || height == 0 || width > kMaxSize || height > kMaxSize) {
        return Error{"cannot render at " + std::to_string(width) + "x" + std::to_string(height),
                     "use a width and height from 1 to " + std::to_string(kMaxSize)};
    }
    auto impl = std::make_unique<Impl>(device, width, height);
    impl->commands = impl->rhi->createCommandList();
    impl->make_targets();
    impl->upload_meshes();
    impl->make_passes();
    for (const Pass& pass : impl->passes) {
        if (!pass.pipeline) {
            return Error{"cannot create a render pipeline on " + device.info().name,
                         "update the GPU driver"};
        }
    }
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

void Renderer::render(const RenderScene& scene) {
    Impl& r = *impl_;
    r.commands->open();
    const FrameConstants frame = r.frame_constants(scene);
    r.commands->writeBuffer(r.frame_buffer, &frame, sizeof(frame));
    r.upload_scene(scene);
    for (int i = 0; i < kPassCount; ++i) {
        const PassIndex index = static_cast<PassIndex>(i);
        r.rhi->resetTimerQuery(r.passes[i].timer);
        r.commands->beginMarker(kPassNames[i]);
        r.commands->beginTimerQuery(r.passes[i].timer);
        if (index == kGbuffer) {
            r.draw_meshes();
        } else if (index == kUi) {
            r.draw_ui();
        } else {
            r.draw_fullscreen(index);
        }
        r.commands->endTimerQuery(r.passes[i].timer);
        r.commands->endMarker();
    }
    r.commands->close();
    r.rhi->executeCommandList(r.commands);
    r.rhi->runGarbageCollection();
}

nvrhi::ITexture* Renderer::final_image() const {
    return impl_->final;
}

std::vector<std::string> Renderer::target_names() {
    return {"final", "hdr", "albedo", "normal", "depth"};
}

Result<Image> Renderer::capture(const std::string& target) {
    Impl& r = *impl_;
    if (target == "final") return r.gpu.read_texture(r.final);
    if (target == "hdr") return r.gpu.read_texture(r.hdr);
    if (target == "albedo") return r.gpu.read_texture(r.albedo);
    if (target == "normal") return r.gpu.read_texture(r.normal);
    if (target != "depth") {
        return Error{"there is no render target \"" + target + "\"",
                     suggest(target, target_names())};
    }
    Result<Image> image = r.gpu.read_texture(r.depth);
    if (!image.ok()) return image;
    image.value().format = nvrhi::Format::R32_FLOAT;
    std::vector<std::byte>& pixels = image.value().pixels;
    const float near_plane = r.camera.near_plane;
    const float far_plane = r.camera.far_plane;
    for (size_t offset = 0; offset < pixels.size(); offset += sizeof(float)) {
        float value = 0.0f;
        std::memcpy(&value, &pixels[offset], sizeof(value));
        if (value > 0.0f) {
            value = near_plane * far_plane / (near_plane + value * (far_plane - near_plane));
        }
        std::memcpy(&pixels[offset], &value, sizeof(value));
    }
    return image;
}

std::vector<PassTiming> Renderer::timings() {
    impl_->rhi->waitForIdle();
    std::vector<PassTiming> list;
    for (int i = 0; i < kPassCount; ++i) {
        const float seconds = impl_->rhi->getTimerQueryTime(impl_->passes[i].timer);
        list.push_back({kPassNames[i], seconds * 1000.0f});
    }
    return list;
}

}  // namespace kiln
