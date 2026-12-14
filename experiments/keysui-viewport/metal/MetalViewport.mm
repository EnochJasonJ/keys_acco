#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include "MetalRenderer.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>

using namespace keys::viewport;
using namespace keys::viewport::metal;
using ViewportPoint = keys::viewport::Point;
using ViewportRect = keys::viewport::Rect;

namespace
{
const double launchHost = CACurrentMediaTime();
constexpr short replayEventSubtype = 1;
constexpr double loopTicks = 4 * ticksPerBar;

struct Trace
{
    const char* action;
    double eventTime, receipt;
};

struct RecordedFrame
{
    double receipt, queued;
    std::shared_ptr<FrameTimes> times;
};

struct Workspace
{
    explicit Workspace(Options config) : options(std::move(config)),
        index(makeFixture(static_cast<std::size_t>(options.count), options.dense)) {}

    Options options;
    NoteIndex index;
    Viewport viewport;
    Selection selection;
    std::unique_ptr<Renderer> renderer;
    std::vector<VisibleNote> visible;
    std::vector<GridLine> grid;
    std::vector<Quad> base, highlights, overlay;
    std::optional<PaintSample> pending;
    std::optional<ViewportPoint> marqueeStart;
    std::optional<ViewportRect> marquee;
    std::optional<double> playhead;
    std::optional<Trace> nativeInput;
    std::shared_ptr<FrameTimes> firstFrame;
    std::vector<PaintSample> samples;
    std::vector<RecordedFrame> recorded;
    double receipt = 0, queued = 0, lastTick = 0, position = 0, scale = 1;
    double reportedSubmit = 0, finishDeadline = 0;
    int width = 0, height = 0, tempo = 120, step = 0, paints = 0, initialDrops = 0;
    bool draggingExtends = false, baseDirty = true, selectionDirty = true;
    bool dirty = true, playing = false, replayQueued = false, drawQueued = false, firstReported = false;
};

bool extendsSelection(NSEvent* event)
{
    return (event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagControl | NSEventModifierFlagCommand)) != 0;
}

double ms(double from, double to) { return (to - from) * 1e3; }

double interval(double from, double to)
{
    return from > 0 && to >= from ? ms(from, to) : -1;
}

void check(bool condition, const char* description)
{
    if (!condition)
        throw std::runtime_error(description);
}
}

@class ViewportController;

@interface ViewportSurface : NSView
@property(nonatomic, weak) ViewportController* owner;
@end

@interface ViewportApp : NSApplication
@property(nonatomic, weak) ViewportController* viewport;
@end

@interface ViewportController : NSObject <NSApplicationDelegate, NSWindowDelegate, NSTextFieldDelegate>
- (instancetype)initWithOptions:(Options)options traceInput:(bool)traceInput;
- (void)resizeScene;
- (void)replayEvent:(NSEvent*)event;
- (void)pointerDown:(NSEvent*)event;
- (void)pointerDrag:(NSEvent*)event;
- (void)pointerUp:(NSEvent*)event;
- (void)scrollEvent:(NSEvent*)event;
- (BOOL)handleKey:(NSEvent*)event;
- (NSString*)gridValue;
@property(nonatomic, readonly) int result;
@end

@implementation ViewportApp
- (void)sendEvent:(NSEvent*)event
{
    if (event.type == NSEventTypeApplicationDefined && event.subtype == replayEventSubtype)
        [self.viewport replayEvent:event];
    else
        [super sendEvent:event];
}
@end

@implementation ViewportSurface
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [self.owner resizeScene];
}
- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    [self.owner resizeScene];
}
- (void)mouseDown:(NSEvent*)event
{
    [self.window makeFirstResponder:self];
    [self.owner pointerDown:event];
}
- (void)mouseDragged:(NSEvent*)event { [self.owner pointerDrag:event]; }
- (void)mouseUp:(NSEvent*)event { [self.owner pointerUp:event]; }
- (void)scrollWheel:(NSEvent*)event { [self.owner scrollEvent:event]; }
- (void)keyDown:(NSEvent*)event
{
    if (![self.owner handleKey:event])
        [super keyDown:event];
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSString*)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString*)accessibilityLabel { return @"MIDI note grid"; }
- (id)accessibilityValue { return [self.owner gridValue]; }
@end

@implementation ViewportController
{
    std::unique_ptr<Workspace> scene;
    NSWindow* window;
    ViewportSurface* surface;
    NSButton *play, *stop;
    NSTextField *tempo, *position;
    NSTimer* timer;
    std::optional<RecordedFrame> tracedFrame;
    std::optional<Trace> tracedInput;
    int probeStep, probeTraces;
    ViewportPoint probeAnchor;
    std::optional<NoteId> probeNote;
    NSView* testChild;
    NSTextField* testEditor;
    bool tracing, finished;
    int _result;
}

- (instancetype)initWithOptions:(Options)options traceInput:(bool)traceInput
{
    self = [super init];
    if (self)
    {
        scene = std::make_unique<Workspace>(std::move(options));
        tracing = traceInput || scene->options.probe;
    }
    return self;
}

- (int)result { return _result; }

- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    try
    {
        const NSRect rect = NSMakeRect(0, 0, windowWidth, windowHeight);
        window = [[NSWindow alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskTitled
            | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
            backing:NSBackingStoreBuffered defer:NO];
        window.title = @"KeysUI Metal Viewport";
        window.contentMinSize = NSMakeSize(660, 430);
        window.releasedWhenClosed = NO;
        window.delegate = self;
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        auto* root = [[NSView alloc] initWithFrame:rect];
        window.contentView = root;
        surface = [[ViewportSurface alloc] initWithFrame:rect];
        surface.owner = self;
        surface.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        surface.wantsLayer = YES;
        [root addSubview:surface];
        play = [NSButton buttonWithTitle:@"Play" target:self action:@selector(startTransport:)];
        stop = [NSButton buttonWithTitle:@"Stop" target:self action:@selector(stopTransport:)];
        tempo = [NSTextField textFieldWithString:@"120"];
        position = [NSTextField labelWithString:@"01 . 1"];
        position.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular];
        tempo.delegate = self;
        tempo.alignment = NSTextAlignmentCenter;
        [play setAccessibilityElement:YES];
        [play setAccessibilityRole:NSAccessibilityButtonRole];
        [play setAccessibilityLabel:@"Play"];
        [stop setAccessibilityElement:YES];
        [stop setAccessibilityRole:NSAccessibilityButtonRole];
        [stop setAccessibilityLabel:@"Stop"];
        [tempo setAccessibilityElement:YES];
        [tempo setAccessibilityRole:NSAccessibilityTextFieldRole];
        [tempo setAccessibilityLabel:@"Tempo in beats per minute"];
        [position setAccessibilityLabel:@"Musical position"];
        for (NSControl* control in @[play, stop, position, tempo])
        {
            control.autoresizingMask = NSViewMinYMargin;
            [root addSubview:control];
        }
        play.frame = NSMakeRect(12, windowHeight - 38, 66, 25);
        stop.frame = NSMakeRect(83, windowHeight - 38, 66, 25);
        position.frame = NSMakeRect(174, windowHeight - 35, 76, 19);
        tempo.frame = NSMakeRect(259, windowHeight - 37, 51, 24);
        window.autorecalculatesKeyViewLoop = NO;
        surface.nextKeyView = play;
        play.nextKeyView = stop;
        stop.nextKeyView = tempo;
        tempo.nextKeyView = surface;
        window.initialFirstResponder = surface;
        [window center];
        [window makeKeyAndOrderFront:nil];
        [NSApp activate];
        std::printf("startup_window_ready_ms=%.3f\n", ms(launchHost, CACurrentMediaTime()));

        scene->renderer = std::make_unique<Renderer>((CAMetalLayer*)surface.layer);
        std::printf("startup_pipeline_ready_ms=%.3f\n", ms(launchHost, CACurrentMediaTime()));
        [self resizeScene];
        if (scene->options.replay || scene->options.probe)
        {
            scene->samples.reserve(static_cast<std::size_t>(scene->options.frames) * replayPhases);
            scene->recorded.reserve(scene->samples.capacity());
            [self startTimer];
        }
        if (scene->options.idleSeconds)
        {
            __weak auto weakSelf = self;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(scene->options.idleSeconds) * NSEC_PER_SEC),
                           dispatch_get_main_queue(), ^{
                ViewportController* owner = weakSelf;
                if (owner)
                {
                    std::printf("idle_grid_paints=%d\n", owner->scene->paints);
                    [owner finish:0];
                }
            });
        }
    }
    catch (const std::exception& error)
    {
        [self fail:error.what()];
    }
}

- (void)finish:(int)code
{
    if (finished)
        return;
    finished = true;
    _result = code;
    [timer invalidate];
    [NSApp stop:nil];
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
        modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:NO];
}

- (void)fail:(const char*)reason
{
    std::fprintf(stderr, "Metal viewport: %s\n", reason);
    [self finish:2];
}

- (void)windowWillClose:(NSNotification*)notification
{
    [self finish:scene->options.replay || scene->options.probe ? 2 : 0];
}

- (void)windowDidResignKey:(NSNotification*)notification
{
    scene->marqueeStart.reset();
    scene->marquee.reset();
    [self invalidate];
}

- (void)windowDidDeminiaturize:(NSNotification*)notification { [self invalidate]; }
- (void)windowDidChangeOcclusionState:(NSNotification*)notification
{
    if (window.occlusionState & NSWindowOcclusionStateVisible)
        [self invalidate];
}

- (void)resizeScene
{
    if (!scene->renderer || finished)
        return;
    try
    {
        const auto bounds = surface.bounds;
        const auto backing = [surface convertRectToBacking:bounds];
        scene->width = static_cast<int>(bounds.size.width);
        scene->height = static_cast<int>(bounds.size.height);
        if (scene->width <= pitchWidth || scene->height <= gridTop + footerHeight)
            return;
        scene->scale = window.backingScaleFactor;
        scene->renderer->resize(backing.size, scene->scale);
        auto& view = scene->viewport;
        if (view.width == 0)
            view.pixelsPerTick = (scene->width - pitchWidth) / (16.0 * ticksPerBeat);
        view.width = scene->width - pitchWidth;
        view.height = scene->height - gridTop - footerHeight;
        view.constrain(scene->index.endTick());
        [self project];
    }
    catch (const std::exception& error)
    {
        [self fail:error.what()];
    }
}

- (void)invalidate
{
    if (scene->pending && scene->pending->invalidated == Clock::time_point{})
        scene->pending->invalidated = Clock::now();
    scene->dirty = true;
    [self queueDraw:0];
}

- (void)queueDraw:(int64_t)delay
{
    if (scene->drawQueued || finished || !scene->renderer || !window.visible || window.miniaturized)
        return;
    scene->drawQueued = true;
    __weak auto weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, delay), dispatch_get_main_queue(), ^{
        ViewportController* owner = weakSelf;
        if (!owner)
            return;
        owner->scene->drawQueued = false;
        if (!owner->finished && owner->window.visible && !owner->window.miniaturized)
            [owner render];
    });
}

- (void)project
{
    auto& w = *scene;
    const auto start = Clock::now();
    w.index.project(w.viewport, w.visible);
    projectGrid(w.viewport, w.grid);
    buildGrid(w.renderer->atlas(), w.base, w.viewport, w.grid, w.visible, w.width, w.height);
    [self updateSelection];
    w.baseDirty = true;
    if (w.pending)
    {
        w.pending->projectionMs = milliseconds(start, Clock::now());
        ++w.pending->rebuilds;
    }
    [self invalidate];
}

- (void)updateSelection
{
    auto& w = *scene;
    buildHighlights(w.renderer->atlas(), w.highlights, w.selection, w.visible);
    w.selectionDirty = true;
}

- (void)prepareOverlay
{
    auto& w = *scene;
    const auto& atlas = w.renderer->atlas();
    w.overlay.clear();
    appendText(atlas, w.overlay, {10, w.height - 27.0}, std::to_string(w.options.count) + " notes  |  "
               + std::to_string(w.selection.size()) + " selected", secondary);
    if (w.marquee)
    {
        const auto& r = *w.marquee;
        const auto box = gridToWindow({std::max(0.0, r.left), std::max(0.0, r.top),
                                       std::min(w.viewport.width, r.right), std::min(w.viewport.height, r.bottom)});
        if (box.left < box.right && box.top < box.bottom)
        {
            appendRect(atlas, w.overlay, box, accent, 0.17f);
            appendRect(atlas, w.overlay, {box.left, box.top, box.right, box.top + 1}, accent);
            appendRect(atlas, w.overlay, {box.left, box.bottom - 1, box.right, box.bottom}, accent);
            appendRect(atlas, w.overlay, {box.left, box.top, box.left + 1, box.bottom}, accent);
            appendRect(atlas, w.overlay, {box.right - 1, box.top, box.right, box.bottom}, accent);
        }
    }
    if (w.playhead)
    {
        const auto x = w.viewport.toScreen(*w.playhead, 0).x;
        if (0 <= x && x < w.viewport.width)
            appendRect(atlas, w.overlay, {pitchWidth + x, gridTop, pitchWidth + x + 1, gridTop + w.viewport.height}, 0xe8a577);
    }
}

- (void)render
{
    auto& w = *scene;
    if (!w.dirty)
        return;
    if (!w.renderer->available())
    {
        [self queueDraw:NSEC_PER_MSEC];
        return;
    }
    try
    {
        const auto start = Clock::now();
        PaintSample sample = w.pending.value_or(PaintSample{ReplayPhase::playhead, 0, start});
        if (!w.options.capture.empty() && w.paints == 0)
            [self stageCapture];
        [self prepareOverlay];
        sample.prepareMs = milliseconds(start, Clock::now());
        sample.paintMs = sample.eventToPaintMs = -1;
        auto times = w.renderer->draw(w.base, w.baseDirty, w.highlights, w.selectionDirty, w.overlay,
                                      w.width, w.height, sample, w.options.capture);
        if (!times)
        {
            [self queueDraw:8 * NSEC_PER_MSEC];
            return;
        }
        w.dirty = w.baseDirty = w.selectionDirty = false;
        ++w.paints;
        if (w.paints == 1)
            std::printf("first_submit_ms=%.3f logical_grid=%dx%d scale=%.2f renderer=AppKit+Metal\n",
                        ms(launchHost, CACurrentMediaTime()), static_cast<int>(w.viewport.width),
                        static_cast<int>(w.viewport.height), w.scale);
        if (!w.firstFrame && !w.firstReported && w.options.capture.empty())
        {
            w.firstFrame = times;
            w.reportedSubmit = CACurrentMediaTime();
            [self reportFirstFrame];
        }

        if (w.pending)
        {
            sample.eventToSubmitMs = milliseconds(sample.input, sample.submitted);
            sample.dispatchToInvalidationMs = milliseconds(sample.input, sample.invalidated);
            sample.invalidationToRenderMs = milliseconds(sample.invalidated, start);
            sample.visibleNotes = static_cast<int>(w.visible.size());
            sample.clipPixels = w.width * w.height;
            w.samples.push_back(sample);
            w.recorded.push_back({w.receipt, w.queued, times});
            w.pending.reset();
        }
        if (w.nativeInput && !tracedFrame)
        {
            tracedInput = *w.nativeInput;
            tracedFrame = RecordedFrame{tracedInput->receipt, tracedInput->eventTime, times};
            w.nativeInput.reset();
            [self reportNativeFrame];
        }
        if (!w.options.capture.empty())
            [self finish:0];
    }
    catch (const std::exception& error)
    {
        [self fail:error.what()];
    }
}

- (void)stageCapture
{
    auto& w = *scene;
    const auto point = replayInput(ReplayPhase::select, 0, 1, w.viewport, w.visible).point;
    w.selection.click(hitTest(w.visible, point), false);
    [self updateSelection];
    w.playhead = w.viewport.toMusic({w.viewport.width * 0.4, 0}).x;
    w.marquee = between({w.viewport.width * 0.61, w.viewport.height * 0.28},
                        {w.viewport.width * 0.73, w.viewport.height * 0.42});
}

- (void)reportFirstFrame
{
    auto& w = *scene;
    if (finished || w.firstReported || !w.firstFrame)
        return;
    const double end = w.firstFrame->gpuEnd.load(std::memory_order_acquire);
    const double presented = w.firstFrame->presented.load(std::memory_order_acquire);
    if (end >= 0 && (presented >= 0 || CACurrentMediaTime() - w.reportedSubmit > 1))
    {
        if (w.firstFrame->failed.load(std::memory_order_relaxed))
        {
            [self fail:"First Metal command buffer failed"];
            return;
        }
        if (presented <= 0 && w.initialDrops < 3 && window.visible && !window.miniaturized)
        {
            ++w.initialDrops;
            w.firstFrame.reset();
            [self invalidate];
            return;
        }
        std::printf("first_presented_submit_ms=%.3f first_gpu_complete_ms=%.3f first_presented_ms=%.3f initial_drawables_without_presentation=%d\n",
                    interval(launchHost, w.reportedSubmit), interval(launchHost, end),
                    interval(launchHost, presented), w.initialDrops);
        w.firstReported = true;
    }
    else
    {
        __weak auto weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            [weakSelf reportFirstFrame];
        });
    }
}

- (void)startTimer
{
    if (timer)
        return;
    timer = [NSTimer timerWithTimeInterval:0.016 target:self selector:@selector(tick:)
                                userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}

- (void)tick:(NSTimer*)unused
{
    try
    {
        auto& w = *scene;
        if (w.options.probe)
            [self advanceProbe];
        if (w.options.replay && w.firstReported)
        {
            if (w.pending && CACurrentMediaTime() - w.receipt > 2)
                throw std::runtime_error("Replay could not submit a Metal frame");
            if (w.step < w.options.frames * replayPhases)
            {
                if (!w.pending && !w.replayQueued)
                {
                    w.replayQueued = true;
                    w.queued = CACurrentMediaTime();
                    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
                        modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil
                        subtype:replayEventSubtype data1:w.step data2:0] atStart:NO];
                }
            }
            else if (!w.pending)
            {
                if (w.finishDeadline == 0)
                    w.finishDeadline = CACurrentMediaTime() + 1;
                if ((w.recorded.back().times->presented.load(std::memory_order_acquire) >= 0
                     && w.recorded.back().times->gpuEnd.load(std::memory_order_acquire) >= 0)
                    || CACurrentMediaTime() >= w.finishDeadline)
                    [self finishReplay];
            }
        }
        if (w.playing)
        {
            [self advanceClock:CACurrentMediaTime()];
            [self invalidate];
        }
    }
    catch (const std::exception& error)
    {
        [self fail:error.what()];
    }
}

- (void)replayEvent:(NSEvent*)event
{
    auto& w = *scene;
    if (!w.replayQueued || finished || event.data1 != w.step)
        return;
    try
    {
        w.receipt = CACurrentMediaTime();
        w.replayQueued = false;
        const auto phase = static_cast<ReplayPhase>(w.step / w.options.frames);
        const int frame = w.step++ % w.options.frames;
        const auto input = replayInput(phase, frame, w.options.frames, w.viewport, w.visible);
        const auto coordinate = phase == ReplayPhase::playhead ? ViewportPoint{input.tick, 0} : input.point;
        w.pending.emplace(PaintSample{phase, frame, Clock::now(), coordinate});
        switch (phase)
        {
            case ReplayPhase::scroll: [self scroll:input.point]; break;
            case ReplayPhase::zoom: [self zoom:input.point horizontal:input.horizontal vertical:input.vertical]; break;
            case ReplayPhase::select: [self select:hitTest(w.visible, input.point) extend:input.extend]; break;
            case ReplayPhase::marquee:
                w.marquee = between(input.point, input.end);
                if (w.selection.marquee(w.visible, *w.marquee, input.extend))
                    [self updateSelection];
                break;
            case ReplayPhase::playhead: w.marquee.reset(); w.playhead = input.tick; break;
        }
        [self invalidate];
    }
    catch (const std::exception& error)
    {
        [self fail:error.what()];
    }
}

- (void)finishReplay
{
    auto& w = *scene;
    std::vector<PresentationSample> completed;
    completed.reserve(w.recorded.size());
    double lastPresented = -1;
    for (const auto& frame : w.recorded)
    {
        const double gpuEnd = frame.times->gpuEnd.load(std::memory_order_acquire);
        const double presented = frame.times->presented.load(std::memory_order_acquire);
        if (frame.times->failed.load(std::memory_order_relaxed))
            throw std::runtime_error("Replay Metal command buffer failed");
        completed.push_back({interval(frame.queued, frame.receipt),
            interval(frame.times->gpuStart.load(std::memory_order_relaxed), gpuEnd),
            interval(frame.receipt, gpuEnd), interval(frame.receipt, presented),
            interval(lastPresented, presented), presented < 0 ? -1 : (presented > 0 ? 1 : 0)});
        if (presented > 0)
            lastPresented = presented;
    }
    writeSamples(w.samples, completed);
    [self finish:0];
}

- (void)scroll:(ViewportPoint)delta
{
    scene->viewport.scroll(delta, scene->index.endTick());
    [self project];
}

- (void)zoom:(ViewportPoint)anchor horizontal:(double)horizontal vertical:(double)vertical
{
    scene->viewport.zoom(anchor, horizontal, vertical, scene->index.endTick());
    [self project];
}

- (void)select:(std::optional<NoteId>)note extend:(bool)extend
{
    if (scene->selection.click(note, extend))
        [self updateSelection];
    [self invalidate];
}

- (ViewportPoint)gridPoint:(NSEvent*)event
{
    const NSPoint point = [surface convertPoint:event.locationInWindow fromView:nil];
    return {point.x - pitchWidth, point.y - gridTop};
}

- (void)markInput:(const char*)action event:(NSEvent*)event
{
    if (tracing && !tracedFrame)
        scene->nativeInput = Trace{action, event.timestamp, CACurrentMediaTime()};
}

- (void)pointerDown:(NSEvent*)event
{
    auto& w = *scene;
    const auto point = [self gridPoint:event];
    if (!ViewportRect{0, 0, w.viewport.width, w.viewport.height}.contains(point))
        return;
    [self markInput:"pointer-down" event:event];
    if (const auto note = hitTest(w.visible, point))
        [self select:note extend:extendsSelection(event)];
    else
    {
        w.marqueeStart = point;
        w.draggingExtends = extendsSelection(event);
        [self invalidate];
    }
}

- (void)pointerDrag:(NSEvent*)event
{
    auto& w = *scene;
    if (!w.marqueeStart)
        return;
    const auto point = [self gridPoint:event];
    if (std::hypot(point.x - w.marqueeStart->x, point.y - w.marqueeStart->y) >= 4)
    {
        [self markInput:"pointer-drag" event:event];
        w.marquee = between(*w.marqueeStart, point);
        [self invalidate];
    }
}

- (void)pointerUp:(NSEvent*)event
{
    auto& w = *scene;
    if (!w.marqueeStart)
        return;
    [self markInput:"pointer-up" event:event];
    if (w.marquee)
    {
        if (w.selection.marquee(w.visible, *w.marquee, w.draggingExtends))
            [self updateSelection];
    }
    else
        [self select:{} extend:w.draggingExtends];
    w.marquee.reset();
    w.marqueeStart.reset();
    [self invalidate];
}

- (void)scrollEvent:(NSEvent*)event
{
    auto& view = scene->viewport;
    const auto modifiers = event.modifierFlags;
    const double scale = event.hasPreciseScrollingDeltas ? 1.0 : 17.0;
    const double dx = event.scrollingDeltaX * scale, dy = event.scrollingDeltaY * scale;
    if (modifiers & (NSEventModifierFlagControl | NSEventModifierFlagCommand | NSEventModifierFlagOption))
    {
        [self markInput:"wheel-zoom" event:event];
        auto anchor = [self gridPoint:event];
        anchor.x = std::clamp(anchor.x, 0.0, view.width);
        anchor.y = std::clamp(anchor.y, 0.0, view.height);
        const double factor = std::exp(std::clamp(dy * 0.01, -1.0, 1.0));
        const bool vertical = (modifiers & NSEventModifierFlagOption) != 0;
        [self zoom:anchor horizontal:(vertical ? 1 : factor) vertical:(vertical ? factor : 1)];
    }
    else
    {
        [self markInput:"wheel-scroll" event:event];
        const ViewportPoint delta = modifiers & NSEventModifierFlagShift ? ViewportPoint{-dx - dy, 0} : ViewportPoint{-dx, -dy};
        [self scroll:delta];
    }
}

- (BOOL)handleKey:(NSEvent*)event
{
    auto& w = *scene;
    NSString* characters = event.charactersIgnoringModifiers;
    if (characters.length != 1)
        return NO;
    const auto ch = [characters characterAtIndex:0];
    if (ch == NSTabCharacter || ch == NSBackTabCharacter)
    {
        if (event.modifierFlags & NSEventModifierFlagShift)
            [window selectPreviousKeyView:surface];
        else
            [window selectNextKeyView:surface];
    }
    else if (ch == ' ' && !event.isARepeat)
    {
        [self markInput:"key-transport" event:event];
        if (w.playing)
            [self stopTransport:nil];
        else
            [self startTransport:nil];
    }
    else if (ch == 0x1b)
    {
        w.marqueeStart.reset();
        w.marquee.reset();
        [self select:{} extend:false];
    }
    else if (ch == '+' || ch == '=' || ch == '-')
    {
        [self markInput:"key-zoom" event:event];
        const double factor = ch == '-' ? 0.8 : 1.25;
        const bool vertical = (event.modifierFlags & NSEventModifierFlagOption) != 0;
        const ViewportPoint anchor{w.viewport.width / 2, w.viewport.height / 2};
        [self zoom:anchor horizontal:(vertical ? 1 : factor) vertical:(vertical ? factor : 1)];
    }
    else
    {
        ViewportPoint delta;
        switch (ch)
        {
            case NSLeftArrowFunctionKey: delta = {-64, 0}; break;
            case NSRightArrowFunctionKey: delta = {64, 0}; break;
            case NSUpArrowFunctionKey: delta = {0, -33}; break;
            case NSDownArrowFunctionKey: delta = {0, 33}; break;
            default: return NO;
        }
        [self markInput:"key-scroll" event:event];
        [self scroll:delta];
    }
    return YES;
}

- (void)advanceClock:(double)now
{
    auto& w = *scene;
    w.position = std::fmod(w.position + (now - w.lastTick) * w.tempo * ticksPerBeat / 60, loopTicks);
    w.lastTick = now;
    w.playhead = w.position;
    const auto beat = static_cast<Tick>(w.position) / ticksPerBeat;
    auto* label = [NSString stringWithFormat:@"%02lld . %lld", 1 + beat / 4, 1 + beat % 4];
    if (![position.stringValue isEqualToString:label])
        position.stringValue = label;
}

- (void)startTransport:(id)sender
{
    if (!scene->playing)
    {
        scene->playing = true;
        scene->lastTick = CACurrentMediaTime();
        [self advanceClock:scene->lastTick];
        [self startTimer];
        [self invalidate];
    }
}

- (void)stopTransport:(id)sender
{
    scene->playing = false;
    scene->position = 0;
    scene->playhead.reset();
    position.stringValue = @"01 . 1";
    if (!scene->options.replay && !scene->options.probe)
    {
        [timer invalidate];
        timer = nil;
    }
    [self invalidate];
}

- (void)controlTextDidEndEditing:(NSNotification*)notification
{
    const std::string_view text(tempo.stringValue.UTF8String);
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (end == text.data() + text.size() && error == std::errc{} && value >= 40 && value <= 240)
    {
        if (scene->playing)
            [self advanceClock:CACurrentMediaTime()];
        scene->tempo = value;
    }
    tempo.integerValue = scene->tempo;
}

- (NSString*)gridValue
{
    return [NSString stringWithFormat:@"%zu selected", scene->selection.size()];
}

- (void)reportNativeFrame
{
    if (finished || !tracedFrame)
        return;
    const auto& frame = *tracedFrame;
    const double presented = frame.times->presented.load(std::memory_order_acquire);
    const double gpuEnd = frame.times->gpuEnd.load(std::memory_order_acquire);
    if ((presented >= 0 && gpuEnd >= 0) || CACurrentMediaTime() - frame.receipt > 1)
    {
        std::printf("native_input=%s event_to_receipt_ms=%.3f receipt_to_gpu_ms=%.3f receipt_to_present_ms=%.3f\n",
                    tracedInput->action, interval(frame.queued, frame.receipt),
                    interval(frame.receipt, gpuEnd), interval(frame.receipt, presented));
        if (presented > 0 && gpuEnd > 0)
            ++probeTraces;
        tracedFrame.reset();
        tracedInput.reset();
    }
    else
    {
        __weak auto weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            [weakSelf reportNativeFrame];
        });
    }
}

- (void)postKey:(unichar)key virtualCode:(unsigned short)code
{
    auto* string = [NSString stringWithCharacters:&key length:1];
    [NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
        timestamp:CACurrentMediaTime() windowNumber:window.windowNumber context:nil characters:string
        charactersIgnoringModifiers:string isARepeat:NO keyCode:code] atStart:NO];
}

- (void)editProbeTempo:(NSString*)value
{
    check([window makeFirstResponder:tempo], "Tempo field refused focus");
    NSTextView* editor = (NSTextView*)tempo.currentEditor;
    check(editor != nil, "Tempo field did not get a native field editor");
    [editor insertText:value replacementRange:NSMakeRange(0, editor.string.length)];
    check([window makeFirstResponder:surface], "Tempo edit did not return focus to the grid");
}

- (void)advanceProbe
{
    auto& w = *scene;
    check(CACurrentMediaTime() - launchHost < 6, "Unfinished AppKit probe");
    if (!w.firstReported || tracedFrame || w.nativeInput)
        return;
    switch (probeStep)
    {
        case 0:
            check(w.firstFrame->presented.load(std::memory_order_acquire) > 0, "First frame was not presented");
            check([window makeFirstResponder:surface], "Grid refused keyboard focus");
            [self postKey:NSRightArrowFunctionKey virtualCode:124];
            break;
        case 1:
            if (probeTraces < 1)
                return;
            check(w.viewport.leftTick > 0, "Native Right arrow did not scroll");
            probeAnchor = w.viewport.toMusic({w.viewport.width / 2, w.viewport.height / 2});
            [self postKey:'=' virtualCode:24];
            break;
        case 2:
        {
            if (probeTraces < 2)
                return;
            const auto anchored = w.viewport.toScreen(probeAnchor.x, probeAnchor.y);
            check(std::abs(anchored.x - w.viewport.width / 2) < 0.5, "Native zoom lost its anchor");
            // AppKit can quantize a posted mouse location. Use a note interior whose
            // hit ID also survives one logical point of rounding in either direction.
            check(!w.visible.empty(), "Probe has no visible notes");
            const auto& row = w.visible[w.visible.size() / 2].bounds;
            ViewportPoint p{0, std::round((row.top + row.bottom) / 2)};
            for (int x = 10; x < static_cast<int>(w.viewport.width) - 1; ++x)
            {
                p.x = x;
                const auto id = hitTest(w.visible, p);
                if (id && hitTest(w.visible, {p.x - 1, p.y - 1}) == id
                       && hitTest(w.visible, {p.x + 1, p.y + 1}) == id)
                {
                    probeNote = id;
                    break;
                }
            }
            check(probeNote.has_value(), "Probe did not find a stable note interior");
            const auto location = [surface convertPoint:NSMakePoint(p.x + pitchWidth, p.y + gridTop) toView:nil];
            [NSApp postEvent:[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:location modifierFlags:0
                timestamp:CACurrentMediaTime() windowNumber:window.windowNumber context:nil eventNumber:1
                clickCount:1 pressure:1] atStart:NO];
            [NSApp postEvent:[NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:location modifierFlags:0
                timestamp:CACurrentMediaTime() windowNumber:window.windowNumber context:nil eventNumber:2
                clickCount:1 pressure:0] atStart:NO];
            break;
        }
        case 3:
        {
            if (probeTraces < 3)
                return;
            check(w.selection.contains(*probeNote), "Native click failed to select the expected stable ID");
            std::printf("local_accessibility play_role=%s tempo_role=%s grid_role=%s grid_value=%s\n",
                        play.accessibilityRole.UTF8String ?: "unavailable", tempo.accessibilityRole.UTF8String ?: "unavailable",
                        surface.accessibilityRole.UTF8String, [[self gridValue] UTF8String]);
            check([play.accessibilityRole isEqualToString:NSAccessibilityButtonRole], "Play accessibility role unavailable");
            check([tempo.accessibilityRole isEqualToString:NSAccessibilityTextFieldRole], "Tempo accessibility role unavailable");
            check([surface.accessibilityLabel isEqualToString:@"MIDI note grid"]
                  && [[self gridValue] isEqualToString:@"1 selected"], "Grid accessibility values unavailable");
            testChild = [[NSView alloc] initWithFrame:NSMakeRect(w.width - 260, w.height - 41, 250, 30)];
            testChild.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
            testEditor = [NSTextField textFieldWithString:@""];
            testEditor.frame = testChild.bounds;
            testEditor.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            [testChild addSubview:testEditor];
            [window.contentView addSubview:testChild];
            check([window makeFirstResponder:testEditor], "Child text control refused focus");
            NSTextView* editor = (NSTextView*)testEditor.currentEditor;
            check(editor != nil, "Child control did not get a native field editor");
            [editor setMarkedText:@"かな" selectedRange:NSMakeRange(2, 0) replacementRange:NSMakeRange(0, 0)];
            check(editor.hasMarkedText, "Native field editor did not store marked text");
            [editor insertText:@"仮名" replacementRange:editor.markedRange];
            check(!editor.hasMarkedText && [editor.string isEqualToString:@"仮名"], "Native field editor did not commit text");
            [window setContentSize:NSMakeSize(1000, 650)];
            break;
        }
        case 4:
        {
            check(w.width == 1000 && w.height == 650, "Metal viewport did not resize to requested logical bounds");
            const auto size = ((CAMetalLayer*)surface.layer).drawableSize;
            check(std::abs(size.width - 1000 * w.scale) < 1 && std::abs(size.height - 650 * w.scale) < 1,
                  "Metal drawable did not resize to backing dimensions");
            check(testChild.superview == window.contentView && std::abs(NSMaxX(testChild.frame) - 990) < 1,
                  "Child view did not stay attached through resize");
            [window makeFirstResponder:surface];
            [testChild removeFromSuperview];
            check(!testChild.superview && window.firstResponder == surface, "Child detach did not restore grid focus");
            [self postKey:' ' virtualCode:49];
            break;
        }
        case 5:
            if (probeTraces < 4)
                return;
            check(w.playing && w.playhead.has_value(), "Space did not start visual transport");
            [self editProbeTempo:@"200"];
            check(w.playing && w.tempo == 200, "Live tempo did not reach 200");
            [self editProbeTempo:@"50"];
            check(w.playing && w.tempo == 50, "Live tempo did not reach 50");
            w.position = loopTicks - 1;
            [self advanceClock:w.lastTick + 60.0 / (w.tempo * ticksPerBeat) * 2];
            check(w.position < 2 && [position.stringValue isEqualToString:@"01 . 1"], "Visual transport did not wrap at bar 5");
            [self postKey:' ' virtualCode:49];
            break;
        case 6:
            if (probeTraces < 5)
                return;
            check(!w.playing && !w.playhead, "Space did not stop visual transport");
            std::printf("probe_passed logical=%dx%d scale=%.2f presented_native_inputs=%d local_ax=passed marked_text=passed child_view=passed\n",
                        w.width, w.height, w.scale, probeTraces);
            [self finish:0];
            break;
    }
    ++probeStep;
}
@end

int main(int argc, char* argv[])
{
    @autoreleasepool
    {
        std::vector<std::string_view> arguments;
        bool trace = false;
        for (int i = 1; i < argc; ++i)
            if (std::string_view(argv[i]) == "--trace-input")
                trace = true;
            else
                arguments.emplace_back(argv[i]);
        const auto options = parseOptions(arguments, true);
        if (!options || options->fence)
        {
            std::fputs("Use --notes=4096|65536|262144|dense and --replay [--frames=N], "
                       "--idle-seconds=N, --probe, --capture=path.png or --trace-input.\n", stderr);
            return 2;
        }
        auto* app = (ViewportApp*)[ViewportApp sharedApplication];
        auto* controller = [[ViewportController alloc] initWithOptions:*options traceInput:trace];
        app.viewport = controller;
        app.delegate = controller;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app run];
        const int result = controller.result;
        app.delegate = nil;
        app.viewport = nil;
        return result;
    }
}
