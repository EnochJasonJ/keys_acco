#pragma once

#include "GpuScene.h"
#include <SDL3/SDL.h>

namespace keys::viewport::sdl
{
class GpuRenderer
{
public:
    GpuRenderer() = default;
    ~GpuRenderer();
    GpuRenderer(const GpuRenderer&) = delete;
    GpuRenderer& operator=(const GpuRenderer&) = delete;

    void initialise(SDL_Window* target);
    const char* driver() const;
    void updateText(int scale);
    const TextAtlas& glyphAtlas() const { return *textAtlas; }
    void rect(std::vector<Quad>& out, Rect bounds, std::uint32_t rgb, float alpha = 1) const;
    void text(std::vector<Quad>& out, Point origin, std::string_view label, std::uint32_t rgb) const;
    bool draw(std::span<const Quad> background, bool backgroundDirty,
              std::span<const Quad> selection, bool selectionDirty, std::span<const Quad> overlay,
              int width, int height, PaintSample& sample, bool fence, const std::string& capture,
              bool waitForDrawable = true, SDL_GPUFence** completion = nullptr);
    std::size_t geometryBufferCapacityBytes() const noexcept
    {
        return (base.capacity + selected.capacity + dynamic.capacity) * sizeof(Quad);
    }
    bool isComplete(SDL_GPUFence* fence) const { return SDL_QueryGPUFence(device, fence); }
    void releaseFence(SDL_GPUFence* fence) const { SDL_ReleaseGPUFence(device, fence); }

private:
    struct Batch
    {
        SDL_GPUBuffer* buffer = nullptr;
        SDL_GPUTransferBuffer* upload = nullptr;
        std::size_t capacity = 0;
    };

    void release(Batch& batch);
    void upload(SDL_GPUCommandBuffer* command, Batch& batch, std::span<const Quad> quads);
    SDL_Window* window = nullptr;
    SDL_GPUDevice* device = nullptr;
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    SDL_GPUTexture* atlas = nullptr;
    SDL_GPUSampler* sampler = nullptr;
    SDL_GPUTextureFormat format{};
    Batch base, selected, dynamic;
    std::optional<TextAtlas> textAtlas;
    int textScale = 0;
};
}
