#include "render/gpu_device.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <vector>

#include <SDL3/SDL.h>

#include "render/gpu_canvas.h"
#include "render/gpu_shaders.h"

namespace ae {
namespace {

[[noreturn]] void fail(const char* what) { throw GpuError(std::string("The graphics card failed while ") + what + ": " + SDL_GetError()); }

template <typename T>
T* need(T* made, const char* what) {
    if (!made) fail(what);
    return made;
}

template <typename T>
std::uint32_t bytes_of(std::size_t count) {
    const std::size_t bytes = count * sizeof(T);
    if (bytes > 0x40000000u) throw GpuError("The frame has too many shapes for the graphics card.");
    return static_cast<std::uint32_t>(bytes);
}

struct Texture {
    SDL_GPUTexture* handle = nullptr;
    int width = 0;
    int height = 0;
};

struct Buffer {
    SDL_GPUBuffer* handle = nullptr;
    std::uint32_t size = 0;
};

struct Transfer {
    SDL_GPUTransferBuffer* handle = nullptr;
    std::uint32_t size = 0;
};

// What one frame needs while the GPU works on it. Kept for the next one.
struct Slot {
    Texture target;
    Texture filtered[2];
    std::vector<Texture> mask_pages;
    std::vector<std::vector<Texture>> layer_pages;
    std::vector<Texture> soft;
    Buffer edges;
    Buffer quads;
    Transfer upload;
    Transfer download;
    bool busy = false;
};

}  // namespace

struct GpuDevice::State {
    static constexpr std::size_t kSlots = 3;  // Frames in work at the same time, so the GPU need not wait for the CPU.
    static constexpr SDL_GPUTextureFormat kColor = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;

    bool video = false;
    SDL_GPUDevice* device = nullptr;
    SDL_GPUTextureFormat mask_format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
    SDL_GPUGraphicsPipeline* mask_pipeline = nullptr;
    SDL_GPUGraphicsPipeline* paint_pipeline = nullptr;
    SDL_GPUGraphicsPipeline* filter_pipelines[2][2] = {};  // The two steps of every Filter.
    SDL_GPUSampler* sampler = nullptr;
    SDL_GPUTexture* nothing = nullptr;  // Bound where a draw uses no mask or image.
    std::mutex mutex;
    // Held from making a frame's textures until its commands are submitted. While submitting, SDL's Vulkan code may
    // move textures of other threads to tidy up memory, and it only leaves alone what is in submitted commands.
    std::mutex recording;
    std::condition_variable freed;
    Slot slots[kSlots];

    ~State() {
        if (device) {
            SDL_WaitForGPUIdle(device);
            for (Slot& slot : slots) {
                release(slot.target);
                for (Texture& each : slot.filtered) release(each);
                for (Texture& each : slot.mask_pages) release(each);
                for (auto& pages : slot.layer_pages)
                    for (Texture& each : pages) release(each);
                for (Texture& each : slot.soft) release(each);
                SDL_ReleaseGPUBuffer(device, slot.edges.handle);
                SDL_ReleaseGPUBuffer(device, slot.quads.handle);
                SDL_ReleaseGPUTransferBuffer(device, slot.upload.handle);
                SDL_ReleaseGPUTransferBuffer(device, slot.download.handle);
            }
            SDL_ReleaseGPUTexture(device, nothing);
            SDL_ReleaseGPUSampler(device, sampler);
            SDL_ReleaseGPUGraphicsPipeline(device, mask_pipeline);
            SDL_ReleaseGPUGraphicsPipeline(device, paint_pipeline);
            for (const auto& steps : filter_pipelines)
                for (SDL_GPUGraphicsPipeline* step : steps) SDL_ReleaseGPUGraphicsPipeline(device, step);
            SDL_DestroyGPUDevice(device);
        }
        if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    void release(Texture& texture) { SDL_ReleaseGPUTexture(device, texture.handle); }

    SDL_GPUTexture* make_texture(SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, int width, int height) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = usage;
        info.width = static_cast<Uint32>(width);
        info.height = static_cast<Uint32>(height);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        return need(SDL_CreateGPUTexture(device, &info), "reserving memory");
    }

    void fit(Texture& texture, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, int width, int height) {
        if (texture.handle && texture.width == width && texture.height == height) return;
        release(texture);
        texture = {};
        texture = {make_texture(format, usage, width, height), width, height};
    }

    // Pages grow to the size a project needs and stay so. Most need a small part of the largest size.
    void fit_pages(std::vector<Texture>& pages, SDL_GPUTextureFormat format, const std::vector<int>& heights) {
        if (pages.size() < heights.size()) pages.resize(heights.size());
        for (std::size_t i = 0; i < heights.size(); ++i) {
            int height = 512;
            while (height < std::max(heights[i], pages[i].height)) height *= 2;
            fit(pages[i], format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, kGpuPageSize, height);
        }
    }

    void fit(Buffer& buffer, std::uint32_t size) {
        if (buffer.size >= size) return;
        SDL_ReleaseGPUBuffer(device, buffer.handle);
        buffer = {};
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        info.size = std::max(size + size / 2, 65536u);
        buffer = {need(SDL_CreateGPUBuffer(device, &info), "reserving memory"), info.size};
    }

    void fit(Transfer& transfer, SDL_GPUTransferBufferUsage usage, std::uint32_t size) {
        if (transfer.size >= size) return;
        SDL_ReleaseGPUTransferBuffer(device, transfer.handle);
        transfer = {};
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = usage;
        info.size = std::max(size + size / 2, 65536u);
        transfer = {need(SDL_CreateGPUTransferBuffer(device, &info), "reserving memory"), info.size};
    }

    template <std::size_t DxilSize, std::size_t SpirvSize>
    SDL_GPUShader* make_shader(const char* entry, const unsigned char (&dxil)[DxilSize], const unsigned char (&spirv)[SpirvSize], SDL_GPUShaderStage stage, Uint32 samplers, Uint32 uniforms) {
        const bool direct3d = (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_DXIL) != 0;
        SDL_GPUShaderCreateInfo info{};
        info.code = direct3d ? dxil : spirv;
        info.code_size = direct3d ? DxilSize : SpirvSize;
        info.entrypoint = entry;
        info.format = direct3d ? SDL_GPU_SHADERFORMAT_DXIL : SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = stage;
        info.num_samplers = samplers;
        info.num_uniform_buffers = uniforms;
        return need(SDL_CreateGPUShader(device, &info), "loading its programs");
    }

    // Every rectangle is one instance made of `fields` groups of four floats.
    SDL_GPUGraphicsPipeline* make_pipeline(SDL_GPUShader* vertex, SDL_GPUShader* fragment, Uint32 fields, SDL_GPUTextureFormat format, SDL_GPUBlendFactor keep) {
        const SDL_GPUVertexBufferDescription buffer{0, fields * 16, SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
        std::vector<SDL_GPUVertexAttribute> attributes;
        for (Uint32 i = 0; i < fields; ++i) attributes.push_back({i, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, i * 16});
        SDL_GPUColorTargetDescription target{};
        target.format = format;
        target.blend_state.enable_blend = true;
        target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        target.blend_state.dst_color_blendfactor = target.blend_state.dst_alpha_blendfactor = keep;
        target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        if (fields > 0) info.vertex_input_state = {&buffer, 1, attributes.data(), fields};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
        info.rasterizer_state.enable_depth_clip = true;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
        SDL_ReleaseGPUShader(device, vertex);
        SDL_ReleaseGPUShader(device, fragment);
        return need(pipeline, "loading its programs");
    }

    void prepare() {
        constexpr SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        if (!SDL_GPUTextureSupportsFormat(device, mask_format, SDL_GPU_TEXTURETYPE_2D, usage)) mask_format = SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
        mask_pipeline = make_pipeline(make_shader("mask_vertex", shaders::mask_vertex_dxil, shaders::mask_vertex_spirv, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1),
                                      make_shader("mask_fragment", shaders::mask_fragment_dxil, shaders::mask_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0), 2, mask_format,
                                      SDL_GPU_BLENDFACTOR_ONE);
        paint_pipeline = make_pipeline(make_shader("paint_vertex", shaders::paint_vertex_dxil, shaders::paint_vertex_spirv, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1),
                                       make_shader("paint_fragment", shaders::paint_fragment_dxil, shaders::paint_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0), 7, kColor,
                                       SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
        const auto step = [&](SDL_GPUShader* fragment) {
            return make_pipeline(make_shader("filter_vertex", shaders::filter_vertex_dxil, shaders::filter_vertex_spirv, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0), fragment, 0, kColor, SDL_GPU_BLENDFACTOR_ZERO);
        };
        auto& drawn = filter_pipelines[static_cast<int>(Filter::hand_drawn)];
        drawn[0] = step(make_shader("drawn_first_fragment", shaders::drawn_first_fragment_dxil, shaders::drawn_first_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1));
        drawn[1] = step(make_shader("drawn_fragment", shaders::drawn_fragment_dxil, shaders::drawn_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1));
        auto& dots = filter_pipelines[static_cast<int>(Filter::dots)];
        dots[0] = step(make_shader("dots_first_fragment", shaders::dots_first_fragment_dxil, shaders::dots_first_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1));
        dots[1] = step(make_shader("dots_fragment", shaders::dots_fragment_dxil, shaders::dots_fragment_spirv, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1));
        SDL_GPUSamplerCreateInfo nearest{};
        nearest.address_mode_u = nearest.address_mode_v = nearest.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler = need(SDL_CreateGPUSampler(device, &nearest), "starting");
        nothing = make_texture(kColor, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    }

    Slot& take_slot() {
        std::unique_lock lock(mutex);
        for (;;) {
            for (Slot& slot : slots)
                if (!slot.busy) {
                    slot.busy = true;
                    return slot;
                }
            freed.wait(lock);
        }
    }

    void give_back(Slot& slot) {
        {
            const std::scoped_lock lock(mutex);
            slot.busy = false;
        }
        freed.notify_one();
    }
};

GpuDevice::GpuDevice() : state_(std::make_unique<State>()) {}
GpuDevice::~GpuDevice() = default;

std::shared_ptr<GpuDevice> GpuDevice::open(bool allow_software, std::string& why_not) {
    std::shared_ptr<GpuDevice> out(new GpuDevice);
    State& state = *out->state_;
    state.video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    if (!state.video) {
        // A computer without a screen, such as a server.
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        state.video = SDL_InitSubSystem(SDL_INIT_VIDEO);
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    }
    if (!state.video) {
        why_not = SDL_GetError();
        return nullptr;
    }

    const auto create = [&](const char* api, bool hardware_only) {
        const SDL_PropertiesID wish = SDL_CreateProperties();
        SDL_SetBooleanProperty(wish, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
        SDL_SetBooleanProperty(wish, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
        SDL_SetBooleanProperty(wish, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
        SDL_SetBooleanProperty(wish, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, hardware_only);
        SDL_SetStringProperty(wish, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, api);
        state.device = SDL_CreateGPUDeviceWithProperties(wish);
        SDL_DestroyProperties(wish);
        if (!state.device) {
            why_not = SDL_GetError();
            return false;
        }
        const SDL_PropertiesID found = SDL_GetGPUDeviceProperties(state.device);
        out->name_ = SDL_GetStringProperty(found, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown");
        out->driver_ = SDL_GetStringProperty(found, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "");
        out->api_ = api;
        // Windows offers its own imitation of a GPU under this name.
        out->software_ = !hardware_only || out->name_.find("Microsoft Basic Render") != std::string::npos;
        if (!out->software_ || !hardware_only) return true;
        why_not = "The only graphics driver is \"" + out->name_ + "\", which runs on the CPU.";
        SDL_DestroyGPUDevice(state.device);
        state.device = nullptr;
        return false;
    };
    // Direct3D is part of Windows. Vulkan is the way in everywhere else, and the second choice there.
    std::vector<const char*> interfaces;
    for (const char* api : {"direct3d12", "vulkan"})
        for (int i = 0; i < SDL_GetNumGPUDrivers(); ++i)
            if (std::string_view(SDL_GetGPUDriver(i)) == api) interfaces.push_back(api);
    bool found = false;
    for (const bool hardware_only : {true, false}) {
        if (!hardware_only && !allow_software) break;
        for (const char* api : interfaces)
            if (!found) found = create(api, hardware_only);
    }
    if (!found) {
        if (!out->software_) why_not = "There is no Direct3D 12 or Vulkan driver for a graphics card (" + why_not + ").";
        return nullptr;
    }
    try {
        state.prepare();
    } catch (const GpuError& error) {
        why_not = error.what();
        return nullptr;
    }
    return out;
}

GraphicsThread::~GraphicsThread() { SDL_CleanupTLS(); }

GpuSession::~GpuSession() {
    const std::scoped_lock lock(device_->state_->recording);
    for (const auto& [image, texture] : textures_) SDL_ReleaseGPUTexture(device_->state_->device, static_cast<SDL_GPUTexture*>(texture));
}

namespace {

void copy_rows(std::byte* to, const BLImage& image) {
    BLImageData data;
    image.get_data(&data);
    const std::size_t row = static_cast<std::size_t>(data.size.w) * 4;
    for (int y = 0; y < data.size.h; ++y) std::memcpy(to + static_cast<std::size_t>(y) * row, static_cast<const std::byte*>(data.pixel_data) + y * data.stride, row);
}

std::uint32_t bytes_of(const BLImage& image) { return bytes_of<std::uint32_t>(static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height())); }

void upload_texture(SDL_GPUCopyPass* pass, SDL_GPUTransferBuffer* from, std::uint32_t offset, SDL_GPUTexture* to, const BLImage& image) {
    const SDL_GPUTextureTransferInfo source{from, offset, static_cast<Uint32>(image.width()), static_cast<Uint32>(image.height())};
    SDL_GPUTextureRegion region{};
    region.texture = to;
    region.w = static_cast<Uint32>(image.width());
    region.h = static_cast<Uint32>(image.height());
    region.d = 1;
    SDL_UploadToGPUTexture(pass, &source, &region, false);
}

}  // namespace

BLImage GpuSession::draw(const GpuFrame& frame) {
    GpuDevice::State& state = *device_->state_;
    SDL_GPUDevice* const gpu = state.device;

    // Artwork the project has not used before.
    std::map<const BLImage*, SDL_GPUTexture*> library;
    {
        const std::scoped_lock lock(mutex_, state.recording);
        for (const GpuLayer& layer : frame.layers)
            for (const GpuDraw& draw : layer.draws) {
                if (draw.source != GpuDraw::Source::library || library.contains(draw.image)) continue;
                void*& texture = textures_[draw.image];
                if (!texture) {
                    SDL_GPUTexture* made = state.make_texture(GpuDevice::State::kColor, SDL_GPU_TEXTUREUSAGE_SAMPLER, draw.image->width(), draw.image->height());
                    texture = made;
                    Transfer transfer;
                    state.fit(transfer, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes_of(*draw.image));
                    copy_rows(static_cast<std::byte*>(need(SDL_MapGPUTransferBuffer(gpu, transfer.handle, false), "loading artwork")), *draw.image);
                    SDL_UnmapGPUTransferBuffer(gpu, transfer.handle);
                    SDL_GPUCommandBuffer* commands = need(SDL_AcquireGPUCommandBuffer(gpu), "loading artwork");
                    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
                    upload_texture(copy, transfer.handle, 0, made, *draw.image);
                    SDL_EndGPUCopyPass(copy);
                    SDL_ReleaseGPUTransferBuffer(gpu, transfer.handle);  // Freed once the GPU is done with it.
                    if (!SDL_SubmitGPUCommandBuffer(commands)) fail("loading artwork");
                }
                library[draw.image] = static_cast<SDL_GPUTexture*>(texture);
            }
    }

    Slot& slot = state.take_slot();
    const struct Return {
        GpuDevice::State& state;
        Slot& slot;
        ~Return() { state.give_back(slot); }
    } give_back{state, slot};

    std::unique_lock recording(state.recording);

    // Room for everything.
    state.fit(slot.target, GpuDevice::State::kColor, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, frame.width, frame.height);
    if (!frame.filters.empty())
        for (Texture& each : slot.filtered) state.fit(each, GpuDevice::State::kColor, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, frame.width, frame.height);
    state.fit_pages(slot.mask_pages, state.mask_format, frame.mask_heights);
    if (slot.layer_pages.size() < frame.layer_heights.size()) slot.layer_pages.resize(frame.layer_heights.size());
    for (std::size_t depth = 0; depth < frame.layer_heights.size(); ++depth) state.fit_pages(slot.layer_pages[depth], GpuDevice::State::kColor, frame.layer_heights[depth]);
    if (slot.soft.size() < frame.soft.size()) slot.soft.resize(frame.soft.size());
    for (std::size_t i = 0; i < frame.soft.size(); ++i) state.fit(slot.soft[i], GpuDevice::State::kColor, SDL_GPU_TEXTUREUSAGE_SAMPLER, frame.soft[i].width(), frame.soft[i].height());

    std::size_t edge_count = 0;
    std::size_t quad_count = 0;
    for (const auto& page : frame.mask_pages) edge_count += page.size();
    for (const GpuLayer& layer : frame.layers) quad_count += layer.draws.size();
    const std::uint32_t edge_bytes = bytes_of<GpuEdge>(edge_count);
    const std::uint32_t quad_bytes = bytes_of<GpuQuad>(quad_count);
    state.fit(slot.edges, edge_bytes);
    state.fit(slot.quads, quad_bytes);

    // Pictures start at multiples of 512 bytes, as Direct3D 12 wants.
    const auto round_up = [](std::uint32_t offset) { return (offset + 511u) / 512u * 512u; };
    std::vector<std::uint32_t> soft_at;
    std::uint32_t upload_bytes = edge_bytes + quad_bytes;
    for (const BLImage& image : frame.soft) {
        soft_at.push_back(round_up(upload_bytes));
        upload_bytes = soft_at.back() + bytes_of(image);
    }
    state.fit(slot.upload, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, upload_bytes);
    state.fit(slot.download, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes_of<std::uint32_t>(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height)));

    auto* staging = static_cast<std::byte*>(need(SDL_MapGPUTransferBuffer(gpu, slot.upload.handle, false), "receiving a frame"));
    std::byte* next = staging;
    for (const auto& page : frame.mask_pages) {
        if (!page.empty()) std::memcpy(next, page.data(), page.size() * sizeof(GpuEdge));
        next += page.size() * sizeof(GpuEdge);
    }
    for (const GpuLayer& layer : frame.layers)
        for (const GpuDraw& draw : layer.draws) {
            std::memcpy(next, &draw.quad, sizeof(GpuQuad));
            next += sizeof(GpuQuad);
        }
    for (std::size_t i = 0; i < frame.soft.size(); ++i) copy_rows(staging + soft_at[i], frame.soft[i]);
    SDL_UnmapGPUTransferBuffer(gpu, slot.upload.handle);

    SDL_GPUCommandBuffer* commands = need(SDL_AcquireGPUCommandBuffer(gpu), "drawing a frame");
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    const auto upload_buffer = [&](std::uint32_t offset, const Buffer& to, std::uint32_t size) {
        if (size == 0) return;
        const SDL_GPUTransferBufferLocation source{slot.upload.handle, offset};
        const SDL_GPUBufferRegion region{to.handle, 0, size};
        SDL_UploadToGPUBuffer(copy, &source, &region, false);
    };
    upload_buffer(0, slot.edges, edge_bytes);
    upload_buffer(edge_bytes, slot.quads, quad_bytes);
    for (std::size_t i = 0; i < frame.soft.size(); ++i) upload_texture(copy, slot.upload.handle, soft_at[i], slot.soft[i].handle, frame.soft[i]);
    SDL_EndGPUCopyPass(copy);

    const auto begin = [&](const Texture& target, SDL_FColor clear, SDL_GPUGraphicsPipeline* pipeline, const Buffer& instances) {
        SDL_GPUColorTargetInfo info{};
        info.texture = target.handle;
        info.clear_color = clear;
        info.load_op = SDL_GPU_LOADOP_CLEAR;
        info.store_op = SDL_GPU_STOREOP_STORE;
        const float size[4] = {static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 0.0f};
        SDL_PushGPUVertexUniformData(commands, 0, size, sizeof size);
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &info, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(pass, pipeline);
        const SDL_GPUBufferBinding binding{instances.handle, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
        return pass;
    };

    Uint32 first = 0;
    for (std::size_t i = 0; i < frame.mask_pages.size(); ++i) {
        const auto count = static_cast<Uint32>(frame.mask_pages[i].size());
        SDL_GPURenderPass* pass = begin(slot.mask_pages[i], {0.0f, 0.0f, 0.0f, 0.0f}, state.mask_pipeline, slot.edges);
        if (count > 0) SDL_DrawGPUPrimitives(pass, 4, count, 0, first);
        SDL_EndGPURenderPass(pass);
        first += count;
    }

    std::vector<Uint32> first_quad;
    first = 0;
    for (const GpuLayer& layer : frame.layers) {
        first_quad.push_back(first);
        first += static_cast<Uint32>(layer.draws.size());
    }
    const auto paint = [&](SDL_GPURenderPass* pass, std::size_t index) {
        const std::vector<GpuDraw>& draws = frame.layers[index].draws;
        const auto image_of = [&](const GpuDraw& draw) -> SDL_GPUTexture* {
            switch (draw.source) {
                case GpuDraw::Source::library: return library.at(draw.image);
                case GpuDraw::Source::soft: return slot.soft[draw.index].handle;
                case GpuDraw::Source::layer: {
                    const GpuLayer& used = frame.layers[draw.index];
                    return slot.layer_pages[static_cast<std::size_t>(used.depth) - 1][static_cast<std::size_t>(used.place.page)].handle;
                }
                default: return nullptr;
            }
        };
        // Neighbours that need the same mask page and image go in one call. A draw that needs neither fits anywhere.
        for (std::size_t start = 0; start < draws.size();) {
            int page = -1;
            SDL_GPUTexture* image = nullptr;
            std::size_t end = start;
            for (; end < draws.size(); ++end) {
                const GpuDraw& draw = draws[end];
                SDL_GPUTexture* const wanted = image_of(draw);
                if ((draw.mask_page >= 0 && page >= 0 && draw.mask_page != page) || (wanted && image && wanted != image)) break;
                if (draw.mask_page >= 0) page = draw.mask_page;
                if (wanted) image = wanted;
            }
            const SDL_GPUTextureSamplerBinding textures[2] = {{page >= 0 ? slot.mask_pages[static_cast<std::size_t>(page)].handle : state.nothing, state.sampler},
                                                              {image ? image : state.nothing, state.sampler}};
            SDL_BindGPUFragmentSamplers(pass, 0, textures, 2);
            SDL_DrawGPUPrimitives(pass, 4, static_cast<Uint32>(end - start), 0, first_quad[index] + static_cast<Uint32>(start));
            start = end;
        }
    };
    for (std::size_t depth = frame.layer_heights.size(); depth > 0; --depth)
        for (std::size_t page = 0; page < frame.layer_heights[depth - 1].size(); ++page) {
            SDL_GPURenderPass* pass = begin(slot.layer_pages[depth - 1][page], {0.0f, 0.0f, 0.0f, 0.0f}, state.paint_pipeline, slot.quads);
            for (std::size_t i = 1; i < frame.layers.size(); ++i)
                if (frame.layers[i].depth == static_cast<int>(depth) && frame.layers[i].place.page == static_cast<int>(page) && !frame.layers[i].draws.empty()) paint(pass, i);
            SDL_EndGPURenderPass(pass);
        }
    const auto channel = [](std::uint32_t value) { return static_cast<float>(value) / 255.0f; };
    SDL_GPURenderPass* pass = begin(slot.target, {channel(frame.background.r()), channel(frame.background.g()), channel(frame.background.b()), 1.0f}, state.paint_pipeline, slot.quads);
    paint(pass, 0);
    SDL_EndGPURenderPass(pass);

    // Every step reads what the one before it made.
    const Texture* finished_picture = &slot.target;
    std::size_t steps = 0;
    for (const Filter filter : frame.filters)
        for (SDL_GPUGraphicsPipeline* step : state.filter_pipelines[static_cast<int>(filter)]) {
            const Texture& to = slot.filtered[steps++ % 2];
            SDL_GPUColorTargetInfo info{};
            info.texture = to.handle;
            info.load_op = SDL_GPU_LOADOP_DONT_CARE;
            info.store_op = SDL_GPU_STOREOP_STORE;
            float about[12] = {static_cast<float>(frame.width), static_cast<float>(frame.height), frame.scale, frame.beat};
            SDL_GPUTexture* subjects = state.nothing;
            if (frame.subjects) {
                const GpuLayer& layer = frame.layers[frame.subjects->index];
                subjects = slot.layer_pages[static_cast<std::size_t>(layer.depth) - 1][static_cast<std::size_t>(layer.place.page)].handle;
                std::copy_n(frame.subjects->quad.offset, 2, about + 4);
                std::copy_n(frame.subjects->quad.area, 4, about + 8);
            }
            SDL_PushGPUFragmentUniformData(commands, 0, about, sizeof about);
            pass = SDL_BeginGPURenderPass(commands, &info, 1, nullptr);
            SDL_BindGPUGraphicsPipeline(pass, step);
            const SDL_GPUTextureSamplerBinding from[2] = {{finished_picture->handle, state.sampler}, {subjects, state.sampler}};
            SDL_BindGPUFragmentSamplers(pass, 0, from, 2);
            SDL_DrawGPUPrimitives(pass, 4, 1, 0, 0);
            SDL_EndGPURenderPass(pass);
            finished_picture = &to;
        }

    copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion whole{};
    whole.texture = finished_picture->handle;
    whole.w = static_cast<Uint32>(frame.width);
    whole.h = static_cast<Uint32>(frame.height);
    whole.d = 1;
    const SDL_GPUTextureTransferInfo destination{slot.download.handle, 0, whole.w, whole.h};
    SDL_DownloadFromGPUTexture(copy, &whole, &destination);
    SDL_EndGPUCopyPass(copy);

    SDL_GPUFence* fence = need(SDL_SubmitGPUCommandBufferAndAcquireFence(commands), "drawing a frame");
    recording.unlock();
    const bool finished = SDL_WaitForGPUFences(gpu, true, &fence, 1);
    SDL_ReleaseGPUFence(gpu, fence);
    if (!finished) fail("drawing a frame");

    BLImage out(frame.width, frame.height, BL_FORMAT_XRGB32);
    BLImageData data;
    if (out.make_mutable(&data) != BL_SUCCESS) throw std::runtime_error("Not enough memory for a frame.");
    const auto* pixels = static_cast<const std::byte*>(need(SDL_MapGPUTransferBuffer(gpu, slot.download.handle, false), "returning a frame"));
    const std::size_t row = static_cast<std::size_t>(frame.width) * 4;
    for (int y = 0; y < frame.height; ++y) std::memcpy(static_cast<std::byte*>(data.pixel_data) + y * data.stride, pixels + static_cast<std::size_t>(y) * row, row);
    SDL_UnmapGPUTransferBuffer(gpu, slot.download.handle);
    return out;
}

}  // namespace ae
