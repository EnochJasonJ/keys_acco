#include "Replay.h"

#include <charconv>
#include <cstdio>

namespace keys::viewport
{
double milliseconds(Clock::time_point start, Clock::time_point end) noexcept
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::optional<Options> parseOptions(std::span<const std::string_view> args, bool gpuOptions)
{
    Options options;
    for (auto arg : args)
    {
        if (arg == "--replay")
            options.replay = true;
        else if (arg == "--notes=dense")
        {
            options.count = 8192;
            options.dense = true;
        }
        else if (arg == "--notes=4096" || arg == "--notes=65536" || arg == "--notes=262144")
        {
            const auto value = arg.substr(8);
            std::from_chars(value.begin(), value.end(), options.count);
            options.dense = false;
        }
        else if (arg.starts_with("--frames=") || arg.starts_with("--idle-seconds="))
        {
            const auto value = arg.substr(arg.find('=') + 1);
            int number = 0;
            const auto [end, error] = std::from_chars(value.begin(), value.end(), number);
            if (error != std::errc{} || end != value.end() || number < 1 || number > 3600)
                return {};
            (arg.starts_with("--frames=") ? options.frames : options.idleSeconds) = number;
        }
        else if (gpuOptions && arg == "--fence")
            options.fence = true;
        else if (gpuOptions && arg == "--probe")
            options.probe = true;
        else if (gpuOptions && arg.starts_with("--capture=") && arg.size() > 10)
            options.capture = arg.substr(10);
        else
            return {};
    }
    if ((options.replay && (options.idleSeconds > 0 || !options.capture.empty()))
        || (options.fence && !options.replay) || (options.idleSeconds > 0 && !options.capture.empty())
        || (options.probe && (options.replay || options.idleSeconds > 0 || !options.capture.empty())))
        return {};
    return options;
}

std::string_view phaseName(ReplayPhase phase)
{
    constexpr std::array names{"scroll", "zoom", "select", "marquee", "playhead"};
    return names.at(static_cast<std::size_t>(phase));
}

ReplayInput replayInput(ReplayPhase phase, int frame, int frames, const Viewport& view,
                       std::span<const VisibleNote> visible)
{
    const Point centre{view.width * 0.5, view.height * 0.5};
    switch (phase)
    {
        case ReplayPhase::scroll:
        {
            const double sign = frame % 24 < 12 ? 1 : -1;
            return {{sign * 8, sign * 3}};
        }
        case ReplayPhase::zoom:
            return {centre, {}, frame % 2 == 0 ? 1.15 : 1 / 1.15, frame % 2 == 0 ? 1.1 : 1 / 1.1};
        case ReplayPhase::select:
        {
            auto point = centre;
            if (!visible.empty())
            {
                const auto& box = visible[static_cast<std::size_t>(frame * 37) % visible.size()].bounds;
                point = {(box.left + box.right) * 0.5, (box.top + box.bottom) * 0.5};
            }
            return {point, {}, 1, 1, 0, frame % 16 != 0};
        }
        case ReplayPhase::marquee:
        {
            const double offset = frame % 12;
            return {{centre.x - 80 + offset, centre.y - 40}, {centre.x + 80 + offset, centre.y + 40}};
        }
        case ReplayPhase::playhead:
            return {{}, {}, 1, 1, view.toMusic({view.width * ((frame + 0.5) / frames), 0}).x};
    }
    return {};
}

void writeSamples(std::span<const PaintSample> samples, std::span<const PresentationSample> presentation)
{
    std::fputs("phase,frame,input_x,input_y,projection_ms,cpu_paint_ms,event_to_cpu_paint_ms,"
              "visible_notes,clip_logical_pixels,projection_rebuilds,dispatch_to_invalidation_ms,"
              "invalidation_to_render_ms,swapchain_acquire_ms,command_encode_ms,submit_ms,"
              "submit_to_fence_ms,prepare_ms,event_to_submit_ms,uploaded_bytes,drawn_quads", stdout);
    const bool hasPresentation = !presentation.empty() && presentation.size() == samples.size();
    if (hasPresentation)
        std::fputs(",queued_to_receipt_ms,gpu_execution_ms,receipt_to_gpu_end_ms,"
                   "receipt_to_present_ms,present_interval_ms,presentation_status", stdout);
    std::putchar('\n');
    std::size_t index = 0;
    for (const auto& row : samples)
    {
        const auto name = phaseName(row.phase);
        std::printf("%.*s,%d,%.3f,%.3f,%.4f,%.4f,%.4f,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%zu,%zu",
                    static_cast<int>(name.size()), name.data(), row.frame, row.point.x, row.point.y,
                    row.projectionMs, row.paintMs, row.eventToPaintMs, row.visibleNotes, row.clipPixels, row.rebuilds,
                    row.dispatchToInvalidationMs, row.invalidationToRenderMs, row.acquireMs, row.encodeMs, row.submitMs,
                    row.submitToFenceMs, row.prepareMs, row.eventToSubmitMs, row.uploadedBytes, row.drawnQuads);
        if (hasPresentation)
        {
            const auto& complete = presentation[index++];
            std::printf(",%.4f,%.4f,%.4f,%.4f,%.4f,%d", complete.queuedToReceiptMs, complete.gpuMs,
                        complete.receiptToGpuMs, complete.receiptToPresentMs, complete.presentIntervalMs, complete.status);
        }
        std::putchar('\n');
    }
}
}
