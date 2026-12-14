#pragma once

#include "ViewportModel.h"

#include <chrono>
#include <string>
#include <string_view>

namespace keys::viewport
{
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::time_point start, Clock::time_point end) noexcept;

inline constexpr int rulerHeight = 26, pitchWidth = 54, toolbarHeight = 50, footerHeight = 29;
inline constexpr int windowWidth = 1280, windowHeight = 800;

struct Options
{
    int count = 4096;
    int frames = 600;
    int idleSeconds = 0;
    bool dense = false;
    bool replay = false;
    bool fence = false;
    bool probe = false;
    std::string capture;
};

std::optional<Options> parseOptions(std::span<const std::string_view> args, bool gpuOptions);

enum class ReplayPhase { scroll, zoom, select, marquee, playhead };
inline constexpr int replayPhases = 5;
std::string_view phaseName(ReplayPhase phase);

struct ReplayInput
{
    Point point{};
    Point end{};
    double horizontal = 1, vertical = 1;
    double tick = 0;
    bool extend = false;
};

ReplayInput replayInput(ReplayPhase phase, int frame, int frames, const Viewport& view,
                       std::span<const VisibleNote> visible);

struct PaintSample
{
    ReplayPhase phase;
    int frame;
    Clock::time_point input;
    Point point{};
    Clock::time_point invalidated{};
    Clock::time_point submitted{};
    double projectionMs = 0, paintMs = 0, eventToPaintMs = 0;
    double dispatchToInvalidationMs = 0, invalidationToRenderMs = 0;
    double acquireMs = -1, encodeMs = -1, submitMs = -1, submitToFenceMs = -1;
    double prepareMs = -1, eventToSubmitMs = -1;
    int rebuilds = 0, visibleNotes = 0, clipPixels = 0;
    std::size_t uploadedBytes = 0, drawnQuads = 0;
};

struct PresentationSample
{
    double queuedToReceiptMs = -1, gpuMs = -1, receiptToGpuMs = -1;
    double receiptToPresentMs = -1, presentIntervalMs = -1;
    int status = -1; // -1 unavailable, 0 reported dropped, 1 presented.
};

void writeSamples(std::span<const PaintSample> samples,
                  std::span<const PresentationSample> presentation = {});
}
