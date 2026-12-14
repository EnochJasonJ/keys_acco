#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include "GpuScene.h"

#include <atomic>
#include <memory>

namespace keys::viewport::metal
{
struct FrameTimes
{
    std::atomic<double> gpuStart{-1}, gpuEnd{-1}, presented{-1};
    std::atomic<bool> failed{false};
};

class Renderer
{
public:
    explicit Renderer(CAMetalLayer* layer);
    ~Renderer();
    bool available() const;
    void resize(CGSize pixels, double scale);
    const TextAtlas& atlas() const { return glyphs; }

    std::shared_ptr<FrameTimes> draw(std::span<const Quad> base, bool baseDirty,
                                     std::span<const Quad> selection, bool selectionDirty,
                                     std::span<const Quad> overlay, int width, int height,
                                     PaintSample& sample, const std::string& capture);

private:
    void update(id<MTLBuffer> __strong& buffer, std::span<const Quad> quads);
    CAMetalLayer* surface;
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipeline;
    id<MTLTexture> texture;
    id<MTLCommandBuffer> previous;
    id<MTLBuffer> baseBuffer, selectionBuffer, overlayBuffer;
    TextAtlas glyphs{};
};
}
