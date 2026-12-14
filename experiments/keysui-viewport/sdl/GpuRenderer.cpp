#include "GpuRenderer.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>

namespace keys::viewport::sdl
{
namespace
{
void require(bool okay, const char* operation)
{
    if (!okay)
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}

template<typename T>
T* require(T* handle, const char* operation)
{
    require(handle != nullptr, operation);
    return handle;
}

constexpr auto shaderSource = R"msl(
#include <metal_stdlib>
using namespace metal;

struct Instance {
    float4 bounds [[attribute(0)]];
    float4 uv [[attribute(1)]];
    float4 tint [[attribute(2)]];
};
struct FragmentInput {
    float4 position [[position]];
    float2 uv;
    float4 tint;
};
vertex FragmentInput viewportVertex(Instance item [[stage_in]], uint id [[vertex_id]],
                                    constant float4& logicalSize [[buffer(0)]])
{
    constexpr float2 corners[] = {
        float2(0,0), float2(0,1), float2(1,0), float2(1,0), float2(0,1), float2(1,1)
    };
    const float2 corner = corners[id];
    const float2 logical = item.bounds.xy + corner * item.bounds.zw;
    const float2 clip = logical / logicalSize.xy * float2(2,-2) + float2(-1,1);
    return {float4(clip, 0, 1), item.uv.xy + corner * item.uv.zw, item.tint};
}
fragment float4 viewportFragment(FragmentInput input [[stage_in]], texture2d<float> atlas [[texture(0)]],
                                sampler atlasSampler [[sampler(0)]])
{
    return float4(input.tint.rgb, input.tint.a * atlas.sample(atlasSampler, input.uv).a);
}
)msl";

SDL_GPUShader* createShader(SDL_GPUDevice* device, SDL_GPUShaderStage stage)
{
    SDL_GPUShaderCreateInfo info{};
    info.code = reinterpret_cast<const Uint8*>(shaderSource);
    info.code_size = std::strlen(shaderSource);
    info.format = SDL_GPU_SHADERFORMAT_MSL;
    info.stage = stage;
    info.entrypoint = stage == SDL_GPU_SHADERSTAGE_VERTEX ? "viewportVertex" : "viewportFragment";
    info.num_uniform_buffers = stage == SDL_GPU_SHADERSTAGE_VERTEX ? 1 : 0;
    info.num_samplers = stage == SDL_GPU_SHADERSTAGE_FRAGMENT ? 1 : 0;
    return require(SDL_CreateGPUShader(device, &info), "Compile viewport shader");
}

struct Commands
{
    explicit Commands(SDL_GPUDevice* device) : cmd(require(SDL_AcquireGPUCommandBuffer(device), "Acquire commands")) {}
    ~Commands()
    {
        if (cmd && swapchain)
            SDL_SubmitGPUCommandBuffer(cmd);
        else if (cmd)
            SDL_CancelGPUCommandBuffer(cmd);
    }

    SDL_GPUCommandBuffer* take() { return std::exchange(cmd, nullptr); }

    SDL_GPUCommandBuffer* cmd;
    bool swapchain = false;
};


}

void GpuRenderer::initialise(SDL_Window* target)
{
    window = target;
    device = require(SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL, false, "metal"), "Open SDL GPU Metal device");
    require(SDL_ClaimWindowForGPUDevice(device, window), "Claim SDL GPU window");
    require(SDL_SetGPUSwapchainParameters(device, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC),
            "Set vsync swapchain");
    format = SDL_GetGPUSwapchainTextureFormat(device, window);
    const auto freeShader = [this](SDL_GPUShader* shader) { SDL_ReleaseGPUShader(device, shader); };
    const std::unique_ptr<SDL_GPUShader, decltype(freeShader)> vertex(createShader(device, SDL_GPU_SHADERSTAGE_VERTEX), freeShader);
    const std::unique_ptr<SDL_GPUShader, decltype(freeShader)> fragment(createShader(device, SDL_GPU_SHADERSTAGE_FRAGMENT), freeShader);

    const SDL_GPUVertexBufferDescription instanceBuffer{0, sizeof(Quad), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
    const SDL_GPUVertexAttribute attributes[] {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Quad, bounds)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Quad, uv)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Quad, colour)}
    };
    SDL_GPUColorTargetDescription colour{};
    colour.format = format;
    colour.blend_state.enable_blend = true;
    colour.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    colour.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colour.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    colour.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    colour.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colour.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex.get();
    info.fragment_shader = fragment.get();
    info.vertex_input_state = {&instanceBuffer, 1, attributes, 3};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &colour;
    info.target_info.num_color_targets = 1;
    pipeline = require(SDL_CreateGPUGraphicsPipeline(device, &info), "Create viewport pipeline");

    SDL_GPUSamplerCreateInfo settings{};
    settings.min_filter = SDL_GPU_FILTER_LINEAR;
    settings.mag_filter = SDL_GPU_FILTER_LINEAR;
    settings.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    settings.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    settings.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    settings.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler = require(SDL_CreateGPUSampler(device, &settings), "Create glyph sampler");
}

GpuRenderer::~GpuRenderer()
{
    if (!device)
        return;
    SDL_WaitForGPUIdle(device);
    release(base);
    release(selected);
    release(dynamic);
    if (sampler) SDL_ReleaseGPUSampler(device, sampler);
    if (atlas) SDL_ReleaseGPUTexture(device, atlas);
    if (pipeline) SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
    if (window) SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyGPUDevice(device);
}

const char* GpuRenderer::driver() const { return SDL_GetGPUDeviceDriver(device); }

void GpuRenderer::updateText(int scale)
{
    if (textScale == scale)
        return;
    auto glyphs = makeTextAtlas(scale);
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = static_cast<Uint32>(glyphs.width);
    info.height = static_cast<Uint32>(glyphs.height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    const auto dropTexture = [this](SDL_GPUTexture* texture) { SDL_ReleaseGPUTexture(device, texture); };
    std::unique_ptr<SDL_GPUTexture, decltype(dropTexture)> next(
        require(SDL_CreateGPUTexture(device, &info), "Create glyph texture"), dropTexture);
    const SDL_GPUTransferBufferCreateInfo transport{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                     static_cast<Uint32>(glyphs.rgba.size()), 0};
    const auto dropUpload = [this](SDL_GPUTransferBuffer* upload) { SDL_ReleaseGPUTransferBuffer(device, upload); };
    const std::unique_ptr<SDL_GPUTransferBuffer, decltype(dropUpload)> upload(
        require(SDL_CreateGPUTransferBuffer(device, &transport), "Create glyph upload buffer"), dropUpload);
    auto* pixels = require(SDL_MapGPUTransferBuffer(device, upload.get(), false), "Map glyph upload");
    std::memcpy(pixels, glyphs.rgba.data(), glyphs.rgba.size());
    SDL_UnmapGPUTransferBuffer(device, upload.get());
    Commands command(device);
    auto* copy = SDL_BeginGPUCopyPass(command.cmd);
    const SDL_GPUTextureTransferInfo source{upload.get(), 0, info.width, info.height};
    SDL_GPUTextureRegion destination{};
    destination.texture = next.get();
    destination.w = info.width;
    destination.h = info.height;
    destination.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &destination, false);
    SDL_EndGPUCopyPass(copy);
    require(SDL_SubmitGPUCommandBuffer(command.take()), "Upload glyph atlas");
    if (atlas) SDL_ReleaseGPUTexture(device, atlas);
    atlas = next.release();
    glyphs.rgba.clear();
    glyphs.rgba.shrink_to_fit();
    textAtlas = std::move(glyphs);
    textScale = scale;
}

void GpuRenderer::rect(std::vector<Quad>& out, Rect bounds, std::uint32_t rgb, float alpha) const
{
    appendRect(*textAtlas, out, bounds, rgb, alpha);
}

void GpuRenderer::text(std::vector<Quad>& out, Point origin, std::string_view label, std::uint32_t rgb) const
{
    appendText(*textAtlas, out, origin, label, rgb);
}

void GpuRenderer::release(Batch& batch)
{
    if (batch.buffer) SDL_ReleaseGPUBuffer(device, batch.buffer);
    if (batch.upload) SDL_ReleaseGPUTransferBuffer(device, batch.upload);
    batch = {};
}

void GpuRenderer::upload(SDL_GPUCommandBuffer* command, Batch& batch, std::span<const Quad> quads)
{
    if (quads.empty())
        return;
    if (quads.size() > batch.capacity)
    {
        release(batch);
        batch.capacity = std::bit_ceil(std::max<std::size_t>(quads.size(), 256));
        const auto capacity = static_cast<Uint32>(batch.capacity * sizeof(Quad));
        const SDL_GPUBufferCreateInfo geometry{SDL_GPU_BUFFERUSAGE_VERTEX, capacity, 0};
        batch.buffer = require(SDL_CreateGPUBuffer(device, &geometry), "Create viewport instance buffer");
        const SDL_GPUTransferBufferCreateInfo upload{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, capacity, 0};
        batch.upload = require(SDL_CreateGPUTransferBuffer(device, &upload), "Create viewport transfer buffer");
    }
    auto* instanceData = require(SDL_MapGPUTransferBuffer(device, batch.upload, true), "Map viewport instances");
    std::memcpy(instanceData, quads.data(), quads.size_bytes());
    SDL_UnmapGPUTransferBuffer(device, batch.upload);
    auto* copy = SDL_BeginGPUCopyPass(command);
    const SDL_GPUTransferBufferLocation source{batch.upload, 0};
    const SDL_GPUBufferRegion destination{batch.buffer, 0, static_cast<Uint32>(quads.size_bytes())};
    SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    SDL_EndGPUCopyPass(copy);
}

bool GpuRenderer::draw(std::span<const Quad> background, bool backgroundDirty,
                       std::span<const Quad> selection, bool selectionDirty, std::span<const Quad> overlay,
                       int width, int height, PaintSample& sample, bool fence, const std::string& capture,
                       bool waitForDrawable, SDL_GPUFence** asyncCompletion)
{
    const auto start = Clock::now();
    Uint32 pixelWidth = 0, pixelHeight = 0, pitch = 0;
    SDL_GPUTexture* texture = nullptr;
    const auto freeTexture = [this](SDL_GPUTexture* item) { SDL_ReleaseGPUTexture(device, item); };
    const auto freeTransfer = [this](SDL_GPUTransferBuffer* item) { SDL_ReleaseGPUTransferBuffer(device, item); };
    std::unique_ptr<SDL_GPUTexture, decltype(freeTexture)> image(nullptr, freeTexture);
    std::unique_ptr<SDL_GPUTransferBuffer, decltype(freeTransfer)> download(nullptr, freeTransfer);
    Commands command(device);
    if (capture.empty())
    {
        const bool acquired = waitForDrawable
            ? SDL_WaitAndAcquireGPUSwapchainTexture(command.cmd, window, &texture, &pixelWidth, &pixelHeight)
            : SDL_AcquireGPUSwapchainTexture(command.cmd, window, &texture, &pixelWidth, &pixelHeight);
        require(acquired, "Acquire viewport swapchain image");
        command.swapchain = texture != nullptr;
        if (!texture)
            return false;
    }
    else
    {
        require(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                "Unsupported viewport capture format");
        int physicalWidth = 0, physicalHeight = 0;
        require(SDL_GetWindowSizeInPixels(window, &physicalWidth, &physicalHeight), "Read capture dimensions");
        require(physicalWidth > 0 && physicalHeight > 0, "Invalid capture dimensions");
        pixelWidth = static_cast<Uint32>(physicalWidth);
        pixelHeight = static_cast<Uint32>(physicalHeight);
        pitch = (pixelWidth * 4 + 255) & ~255u;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = pixelWidth;
        info.height = pixelHeight;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        image.reset(require(SDL_CreateGPUTexture(device, &info), "Create framebuffer capture texture"));
        const SDL_GPUTransferBufferCreateInfo downloadInfo{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, pitch * pixelHeight, 0};
        download.reset(require(SDL_CreateGPUTransferBuffer(device, &downloadInfo), "Create framebuffer readback buffer"));
        texture = image.get();
    }
    const auto acquired = Clock::now();
    sample.acquireMs = milliseconds(start, acquired);
    if (backgroundDirty)
        upload(command.cmd, base, background);
    if (selectionDirty)
        upload(command.cmd, selected, selection);
    upload(command.cmd, dynamic, overlay);
    sample.uploadedBytes = (backgroundDirty ? background.size_bytes() : 0)
                           + (selectionDirty ? selection.size_bytes() : 0) + overlay.size_bytes();
    sample.drawnQuads = background.size() + selection.size() + overlay.size();

    SDL_GPUColorTargetInfo target{};
    target.texture = texture;
    target.clear_color = {0.1333f, 0.1451f, 0.1647f, 1};
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    auto* pass = SDL_BeginGPURenderPass(command.cmd, &target, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    const SDL_GPUTextureSamplerBinding glyphs{atlas, sampler};
    SDL_BindGPUFragmentSamplers(pass, 0, &glyphs, 1);
    const float logicalSize[4]{static_cast<float>(width), static_cast<float>(height), 0, 0};
    SDL_PushGPUVertexUniformData(command.cmd, 0, logicalSize, sizeof(logicalSize));
    for (const auto& [batch, size] : {std::pair{&base, background.size()}, std::pair{&selected, selection.size()},
                                      std::pair{&dynamic, overlay.size()}})
        if (size != 0)
        {
            const SDL_GPUBufferBinding binding{batch->buffer, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
            SDL_DrawGPUPrimitives(pass, 6, static_cast<Uint32>(size), 0, 0);
        }
    SDL_EndGPURenderPass(pass);

    if (download)
    {
        auto* copy = SDL_BeginGPUCopyPass(command.cmd);
        SDL_GPUTextureRegion source{};
        source.texture = texture;
        source.w = pixelWidth;
        source.h = pixelHeight;
        source.d = 1;
        const SDL_GPUTextureTransferInfo destination{download.get(), 0, pitch / 4, pixelHeight};
        SDL_DownloadFromGPUTexture(copy, &source, &destination);
        SDL_EndGPUCopyPass(copy);
    }

    const auto encodingDone = Clock::now();
    sample.encodeMs = milliseconds(acquired, encodingDone);
    if (fence || download)
    {
        auto* completion = require(SDL_SubmitGPUCommandBufferAndAcquireFence(command.take()), "Submit viewport fence");
        sample.submitted = Clock::now();
        sample.submitMs = milliseconds(encodingDone, sample.submitted);
        const bool signalled = SDL_WaitForGPUFences(device, true, &completion, 1);
        SDL_ReleaseGPUFence(device, completion);
        require(signalled, "Observe GPU fence");
        sample.submitToFenceMs = milliseconds(sample.submitted, Clock::now());
    }
    else
    {
        if (asyncCompletion)
            *asyncCompletion = require(SDL_SubmitGPUCommandBufferAndAcquireFence(command.take()), "Submit viewport telemetry fence");
        else
            require(SDL_SubmitGPUCommandBuffer(command.take()), "Submit viewport frame");
        sample.submitted = Clock::now();
        sample.submitMs = milliseconds(encodingDone, sample.submitted);
    }

    if (download)
    {
        auto* data = require(SDL_MapGPUTransferBuffer(device, download.get(), false), "Map framebuffer readback");
        const auto pixelFormat = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ? SDL_PIXELFORMAT_BGRA32 : SDL_PIXELFORMAT_RGBA32;
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
            SDL_CreateSurfaceFrom(static_cast<int>(pixelWidth), static_cast<int>(pixelHeight), pixelFormat, data, static_cast<int>(pitch)),
            SDL_DestroySurface);
        const bool saved = surface && SDL_SaveBMP(surface.get(), capture.c_str());
        SDL_UnmapGPUTransferBuffer(device, download.get());
        require(saved, "Save framebuffer capture");
    }
    return true;
}
}
