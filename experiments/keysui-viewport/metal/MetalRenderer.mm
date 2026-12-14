#include "MetalRenderer.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace keys::viewport::metal
{
namespace
{
NSString* const shader = @R"msl(
#include <metal_stdlib>
using namespace metal;

struct Quad { float4 bounds; float4 uv; float4 colour; };
struct Vertex { float4 position [[position]]; float2 uv; float4 colour; };

vertex Vertex viewportVertex(const device Quad* quads [[buffer(0)]],
                             constant float2& extent [[buffer(1)]],
                             uint vertexIndex [[vertex_id]], uint instanceIndex [[instance_id]])
{
    constexpr float2 corners[] = {{0,0}, {1,0}, {0,1}, {0,1}, {1,0}, {1,1}};
    const float2 corner = corners[vertexIndex];
    const Quad item = quads[instanceIndex];
    const float2 point = (item.bounds.xy + corner * item.bounds.zw) / extent;
    return {float4(2 * point.x - 1, 1 - 2 * point.y, 0, 1),
            item.uv.xy + corner * item.uv.zw, item.colour};
}

fragment float4 viewportFragment(Vertex input [[stage_in]], texture2d<float> atlas [[texture(0)]])
{
    constexpr sampler atlasSampler(coord::normalized, address::clamp_to_edge, filter::linear);
    return float4(input.colour.rgb, input.colour.a * atlas.sample(atlasSampler, input.uv).a);
}
)msl";

void require(bool condition, const char* fallback, NSError* error = nil)
{
    if (!condition)
        throw std::runtime_error(error ? error.localizedDescription.UTF8String : fallback);
}

void saveCapture(id<MTLTexture> image, const std::string& path)
{
    const auto width = image.width, height = image.height;
    auto* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:width pixelsHigh:height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:width * 4 bitsPerPixel:32];
    require(bitmap != nil, "Allocate capture image");
    [image getBytes:bitmap.bitmapData bytesPerRow:width * 4
         fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
    for (std::size_t i = 0; i < width * height * 4; i += 4)
        std::swap(bitmap.bitmapData[i], bitmap.bitmapData[i + 2]);
    auto* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    require([png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES], "Write capture PNG");
}
}

Renderer::Renderer(CAMetalLayer* layer) : surface(layer)
{
    device = MTLCreateSystemDefaultDevice();
    require(device != nil, "Metal device unavailable");
    surface.device = device;
    surface.pixelFormat = MTLPixelFormatBGRA8Unorm;
    surface.colorspace = NSColorSpace.sRGBColorSpace.CGColorSpace;
    surface.framebufferOnly = YES;
    surface.maximumDrawableCount = 3;
    surface.displaySyncEnabled = YES;
    queue = [device newCommandQueue];
    require(queue != nil, "Allocate Metal command queue");

    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:shader options:nil error:&error];
    require(library != nil, "Compile viewport shader", error);
    MTLRenderPipelineDescriptor* config = [MTLRenderPipelineDescriptor new];
    config.vertexFunction = [library newFunctionWithName:@"viewportVertex"];
    config.fragmentFunction = [library newFunctionWithName:@"viewportFragment"];
    auto* colour = config.colorAttachments[0];
    colour.pixelFormat = surface.pixelFormat;
    colour.blendingEnabled = YES;
    colour.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    colour.sourceAlphaBlendFactor = MTLBlendFactorOne;
    colour.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    colour.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pipeline = [device newRenderPipelineStateWithDescriptor:config error:&error];
    require(pipeline != nil, "Create Metal pipeline", error);
}

Renderer::~Renderer()
{
    [previous waitUntilCompleted];
}

bool Renderer::available() const
{
    return !previous || previous.status >= MTLCommandBufferStatusCompleted;
}

void Renderer::resize(CGSize pixels, double scale)
{
    surface.contentsScale = scale;
    surface.drawableSize = pixels;
    const int bucket = std::clamp(static_cast<int>(std::ceil(scale)), 1, 4);
    if (bucket == glyphs.scale)
        return;
    auto next = makeTextAtlas(bucket);
    auto* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
        width:next.width height:next.height mipmapped:NO];
    descriptor.usage = MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModeShared;
    id<MTLTexture> nextTexture = [device newTextureWithDescriptor:descriptor];
    require(nextTexture != nil, "Allocate Metal glyph texture");
    [nextTexture replaceRegion:MTLRegionMake2D(0, 0, next.width, next.height)
        mipmapLevel:0 withBytes:next.rgba.data() bytesPerRow:next.width * 4];
    texture = nextTexture;
    std::vector<std::uint8_t>().swap(next.rgba);
    glyphs = std::move(next);
}

void Renderer::update(id<MTLBuffer> __strong& buffer, std::span<const Quad> quads)
{
    if (quads.empty())
        return;
    if (!buffer || buffer.length < quads.size_bytes())
    {
        buffer = [device newBufferWithLength:std::bit_ceil(quads.size_bytes()) options:MTLResourceStorageModeShared];
        require(buffer != nil, "Allocate Metal quad batch");
    }
    std::memcpy(buffer.contents, quads.data(), quads.size_bytes());
}

std::shared_ptr<FrameTimes> Renderer::draw(std::span<const Quad> base, bool baseDirty,
                                           std::span<const Quad> selection, bool selectionDirty,
                                           std::span<const Quad> overlay, int width, int height,
                                           PaintSample& sample, const std::string& capture)
{
    const auto start = Clock::now();
    id<CAMetalDrawable> drawable;
    id<MTLTexture> target;
    if (capture.empty())
    {
        drawable = [surface nextDrawable];
        if (!drawable)
            return {};
        target = drawable.texture;
    }
    else
    {
        const auto size = surface.drawableSize;
        auto* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:surface.pixelFormat
            width:static_cast<NSUInteger>(size.width) height:static_cast<NSUInteger>(size.height) mipmapped:NO];
        descriptor.storageMode = MTLStorageModeShared;
        descriptor.usage = MTLTextureUsageRenderTarget;
        target = [device newTextureWithDescriptor:descriptor];
        require(target != nil, "Allocate Metal capture target");
    }
    const auto acquired = Clock::now();
    sample.acquireMs = milliseconds(start, acquired);

    if (baseDirty)
        update(baseBuffer, base);
    if (selectionDirty)
        update(selectionBuffer, selection);
    update(overlayBuffer, overlay);
    sample.uploadedBytes = (baseDirty ? base.size_bytes() : 0) + (selectionDirty ? selection.size_bytes() : 0)
                           + overlay.size_bytes();
    sample.drawnQuads = base.size() + selection.size() + overlay.size();

    id<MTLCommandBuffer> command = [queue commandBuffer];
    require(command != nil, "Allocate Metal command buffer");
    auto* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.1333, 0.1451, 0.1647, 1);
    id<MTLRenderCommandEncoder> encoder = [command renderCommandEncoderWithDescriptor:pass];
    require(encoder != nil, "Encode Metal viewport pass");
    [encoder setRenderPipelineState:pipeline];
    [encoder setFragmentTexture:texture atIndex:0];
    const float extent[] = {static_cast<float>(width), static_cast<float>(height)};
    [encoder setVertexBytes:extent length:sizeof(extent) atIndex:1];
    const id<MTLBuffer> buffers[] = {baseBuffer, selectionBuffer, overlayBuffer};
    const std::size_t counts[] = {base.size(), selection.size(), overlay.size()};
    for (int i = 0; i < 3; ++i)
        if (counts[i] != 0)
        {
            [encoder setVertexBuffer:buffers[i] offset:0 atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:counts[i]];
        }
    [encoder endEncoding];

    const auto times = std::make_shared<FrameTimes>();
    [command addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        times->gpuStart.store(completed.GPUStartTime, std::memory_order_relaxed);
        times->failed.store(completed.status == MTLCommandBufferStatusError, std::memory_order_relaxed);
        times->gpuEnd.store(completed.GPUEndTime, std::memory_order_release);
    }];
    if (drawable)
    {
        [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
            times->presented.store(presented.presentedTime, std::memory_order_release);
        }];
        [command presentDrawable:drawable];
    }
    const auto encoded = Clock::now();
    sample.encodeMs = milliseconds(acquired, encoded);
    [command commit];
    sample.submitted = Clock::now();
    sample.submitMs = milliseconds(encoded, sample.submitted);
    previous = command;
    if (!capture.empty())
    {
        [command waitUntilCompleted];
        require(command.status == MTLCommandBufferStatusCompleted, "Render capture", command.error);
        saveCapture(target, capture);
    }
    return times;
}
}
