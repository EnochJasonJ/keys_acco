#include "GpuRenderer.h"
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <utility>

namespace
{
using namespace keys::viewport;
using keys::viewport::sdl::GpuRenderer;
using namespace std::chrono_literals;
const auto startup = Clock::now();

constexpr Rect playButton{12, 10, 78, 40};
constexpr Rect stopButton{83, 10, 149, 40};
constexpr Rect tempoField{259, 10, 310, 40};
enum class Focus { play, stop, tempo, grid };

void startupStage(const char* label)
{
    std::printf("startup_%s_ms=%.3f\n", label, milliseconds(startup, Clock::now()));
}

class Workspace
{
public:
    Workspace(SDL_Window* windowIn, Options optionsIn)
        : window(windowIn), options(std::move(optionsIn)),
          index(makeFixture(static_cast<std::size_t>(options.count), options.dense))
    {
        const auto ready = Clock::now();
        std::printf("startup_scene_ready_ms=%.3f startup_fixture_build_ms=%.3f\n",
                    milliseconds(startup, ready), milliseconds(fixtureStart, ready));
        gpu.initialise(window);
        startupStage("pipeline_ready");
        resize();
        startupStage("first_projection_ready");
        if (options.replay)
            samples.reserve(static_cast<std::size_t>(options.frames) * replayPhases);
    }

    int run()
    {
        auto nextFrame = Clock::now();
        const auto stopAt = nextFrame + std::chrono::seconds(options.idleSeconds);
        if (!options.capture.empty())
        {
            if (const auto point = replayInput(ReplayPhase::select, 0, 1, viewport, visible).point;
                hitTest(visible, point))
                select(hitTest(visible, point), false);
            playhead = viewport.toMusic({viewport.width * 0.4, 0}).x;
            marqueePreview = between({viewport.width * 0.61, viewport.height * 0.28},
                                     {viewport.width * 0.73, viewport.height * 0.42});
            render();
            return 0;
        }
        if (options.probe)
        {
            probe();
            return 0;
        }
        render();

        while (!quitting)
        {
            SDL_Event event{};
            const auto now = Clock::now();
            if (options.idleSeconds && now >= stopAt)
                break;
            const bool recurring = options.replay || (playing && showing);
            int timeout = -1;
            if (dirty && showing)
                timeout = 1;
            else if (recurring)
                timeout = std::max(0, static_cast<int>(std::ceil(milliseconds(now, nextFrame))));
            else if (options.idleSeconds)
                timeout = std::max(0, static_cast<int>(std::ceil(milliseconds(now, stopAt))));
            if (SDL_WaitEventTimeout(&event, timeout))
            {
                handle(event);
                while (SDL_PollEvent(&event))
                    handle(event);
            }
            if (quitting)
                break;
            const auto frameAt = Clock::now();
            if (frameAt >= nextFrame && (options.replay || (playing && showing)))
            {
                if (options.replay && paintCount > 0 && !pending)
                {
                    if (step == options.frames * replayPhases)
                        break;
                    replay();
                }
                else if (!options.replay)
                {
                    const auto elapsed = milliseconds(lastTick, frameAt) / 1000.0;
                    position = std::fmod(position + elapsed * tempo * ticksPerBeat / 60.0, 16 * ticksPerBeat);
                    playhead = position;
                    lastTick = frameAt;
                    invalidate();
                }
                nextFrame = frameAt + 16ms;
            }
            if (showing && dirty)
                render();
            if (pending && milliseconds(pending->input, Clock::now()) > 2000)
                throw std::runtime_error("Replay could not observe an SDL swapchain frame");
        }
        if (options.replay)
        {
            writeSamples(samples);
            return samples.size() == static_cast<std::size_t>(options.frames) * replayPhases ? 0 : 2;
        }
        if (options.idleSeconds)
            std::printf("idle_grid_paints=%d\n", paintCount);
        return 0;
    }

private:
    void invalidate()
    {
        if (pending && pending->invalidated == Clock::time_point{})
            pending->invalidated = Clock::now();
        dirty = true;
    }

    void resize()
    {
        SDL_GetWindowSize(window, &width, &height);
        if (width <= pitchWidth || height <= gridTop + footerHeight)
            return;
        viewport.width = width - pitchWidth;
        viewport.height = height - gridTop - footerHeight;
        if (!initialised)
        {
            viewport.pixelsPerTick = viewport.width / (16 * ticksPerBeat);
            initialised = true;
        }
        scale = SDL_GetWindowPixelDensity(window);
        gpu.updateText(std::clamp(static_cast<int>(std::ceil(scale)), 1, 4));
        viewport.constrain(index.endTick());
        project();
    }

    void project()
    {
        const auto start = Clock::now();
        index.project(viewport, visible);
        projectGrid(viewport, grid);
        rebuildBase();
        rebuildSelection();
        if (pending)
        {
            pending->projectionMs = milliseconds(start, Clock::now());
            ++pending->rebuilds;
        }
        invalidate();
    }

    void rebuildBase()
    {
        buildGrid(gpu.glyphAtlas(), background, viewport, grid, visible, width, height);
        baseDirty = true;
    }

    void outline(std::vector<Quad>& out, Rect box, std::uint32_t colour)
    {
        gpu.rect(out, {box.left, box.top, box.right, box.top + 1}, colour);
        gpu.rect(out, {box.left, box.bottom - 1, box.right, box.bottom}, colour);
        gpu.rect(out, {box.left, box.top, box.left + 1, box.bottom}, colour);
        gpu.rect(out, {box.right - 1, box.top, box.right, box.bottom}, colour);
    }

    void rebuildOverlay()
    {
        overlay.clear();
        gpu.rect(overlay, playButton, playing ? panel : 0x35495e);
        gpu.rect(overlay, stopButton, playing ? 0x35495e : 0x3b414b);
        gpu.rect(overlay, tempoField, canvas);
        gpu.text(overlay, {31, 13}, "Play", playing ? secondary : ink);
        gpu.text(overlay, {102, 13}, "Stop", playing ? ink : secondary);
        const auto beat = static_cast<Tick>(position) / ticksPerBeat;
        const auto bar = 1 + beat / 4;
        gpu.text(overlay, {174, 13}, (bar < 10 ? "0" : "") + std::to_string(bar) + " . " + std::to_string(1 + beat % 4), ink);
        gpu.text(overlay, {271, 13}, editingTempo ? tempoText : std::to_string(tempo), ink);
        gpu.text(overlay, {10, height - 27.0}, std::to_string(options.count) + " notes  |  "
                 + std::to_string(selection.size()) + " selected", secondary);
        if (marqueePreview)
        {
            const auto& area = *marqueePreview;
            const Rect clipped{std::max(0.0, area.left), std::max(0.0, area.top),
                               std::min(viewport.width, area.right), std::min(viewport.height, area.bottom)};
            if (clipped.left < clipped.right && clipped.top < clipped.bottom)
            {
                const auto box = gridToWindow(clipped);
                gpu.rect(overlay, box, accent, 0.17f);
                outline(overlay, box, accent);
            }
        }
        if (playhead)
        {
            const auto x = viewport.toScreen(*playhead, 0).x;
            if (0 <= x && x < viewport.width)
                gpu.rect(overlay, {pitchWidth + x, gridTop, pitchWidth + x + 1, gridTop + viewport.height}, 0xe8a577);
        }
        if (focused)
        {
            const auto box = focus == Focus::play ? playButton : focus == Focus::stop ? stopButton : focus == Focus::tempo
                             ? tempoField : Rect{0, toolbarHeight, static_cast<double>(width), gridTop + viewport.height};
            outline(overlay, box, accent);
        }
    }

    void rebuildSelection()
    {
        buildHighlights(gpu.glyphAtlas(), highlights, selection, visible);
        selectionDirty = true;
    }

    void select(std::optional<NoteId> id, bool extend)
    {
        if (selection.click(id, extend))
            rebuildSelection();
        invalidate();
    }

    void marquee(Rect area, bool extend)
    {
        if (selection.marquee(visible, area, extend))
            rebuildSelection();
        invalidate();
    }

    void render()
    {
        if (!initialised)
            return;
        const auto start = Clock::now();
        PaintSample sample = pending.value_or(PaintSample{ReplayPhase::playhead, 0, start});
        rebuildOverlay();
        sample.prepareMs = milliseconds(start, Clock::now());
        sample.paintMs = -1;
        sample.eventToPaintMs = -1;
        if (!gpu.draw(background, baseDirty, highlights, selectionDirty, overlay, width, height, sample,
                      options.fence || paintCount == 0, options.capture))
            return;
        dirty = baseDirty = selectionDirty = false;
        ++paintCount;
        if (paintCount == 1)
        {
            const auto elapsed = milliseconds(startup, Clock::now());
            std::printf("first_gpu_complete_ms=%.3f first_submit_ms=%.3f logical_grid=%dx%d scale=%.2f renderer=%s sdl=%d\n",
                        elapsed, milliseconds(startup, sample.submitted), static_cast<int>(viewport.width),
                        static_cast<int>(viewport.height), scale, gpu.driver(), SDL_GetVersion());
        }
        if (pending)
        {
            sample.eventToSubmitMs = milliseconds(sample.input, sample.submitted);
            sample.dispatchToInvalidationMs = milliseconds(sample.input, sample.invalidated);
            sample.invalidationToRenderMs = milliseconds(sample.invalidated, start);
            sample.visibleNotes = static_cast<int>(visible.size());
            sample.clipPixels = width * height;
            samples.push_back(sample);
            pending.reset();
        }
    }

    void scroll(Point delta) { viewport.scroll(delta, index.endTick()); project(); }
    void zoom(Point anchor, double horizontal, double vertical)
    {
        viewport.zoom(anchor, horizontal, vertical, index.endTick());
        project();
    }

    void replay()
    {
        const auto receipt = Clock::now();
        const auto phase = static_cast<ReplayPhase>(step / options.frames);
        const auto frame = step % options.frames;
        const auto input = replayInput(phase, frame, options.frames, viewport, visible);
        pending = PaintSample{phase, frame, receipt,
                              phase == ReplayPhase::playhead ? Point{input.tick, 0} : input.point};
        switch (phase)
        {
            case ReplayPhase::scroll: scroll(input.point); break;
            case ReplayPhase::zoom: zoom(input.point, input.horizontal, input.vertical); break;
            case ReplayPhase::select: select(hitTest(visible, input.point), input.extend); break;
            case ReplayPhase::marquee:
                marqueePreview = between(input.point, input.end);
                marquee(*marqueePreview, input.extend);
                break;
            case ReplayPhase::playhead:
                marqueePreview.reset();
                playhead = input.tick;
                break;
        }
        invalidate();
        ++step;
    }

    void setPlaying(bool value)
    {
        playing = value;
        lastTick = Clock::now();
        if (!playing)
        {
            position = 0;
            playhead.reset();
        }
        invalidate();
    }

    void editTempo()
    {
        focus = Focus::tempo;
        editingTempo = SDL_StartTextInput(window);
        tempoText.clear();
        invalidate();
    }

    void finishTempo(bool apply)
    {
        if (!editingTempo)
            return;
        if (apply)
        {
            int value = 0;
            const auto [end, conversion] = std::from_chars(tempoText.data(), tempoText.data() + tempoText.size(), value);
            if (conversion == std::errc{} && end == tempoText.data() + tempoText.size() && value >= 40 && value <= 240)
                tempo = value;
        }
        SDL_StopTextInput(window);
        editingTempo = false;
        invalidate();
    }

    void cancelMarquee()
    {
        if (marqueeStart)
            SDL_CaptureMouse(false);
        marqueeStart.reset();
        marqueePreview.reset();
        invalidate();
    }

    void key(const SDL_KeyboardEvent& event)
    {
        const auto code = event.key;
        if (editingTempo)
        {
            if (code == SDLK_RETURN || code == SDLK_KP_ENTER) finishTempo(true);
            else if (code == SDLK_ESCAPE) finishTempo(false);
            else if (code == SDLK_BACKSPACE && !tempoText.empty()) { tempoText.pop_back(); invalidate(); }
            return;
        }
        if (code == SDLK_TAB)
        {
            focus = static_cast<Focus>((static_cast<int>(focus) + ((event.mod & SDL_KMOD_SHIFT) ? 3 : 1)) % 4);
            invalidate();
        }
        else if ((code == SDLK_SPACE || code == SDLK_RETURN) && !event.repeat)
        {
            if (focus == Focus::tempo) editTempo();
            else setPlaying(focus == Focus::play || (focus == Focus::grid && !playing));
        }
        else if (code == SDLK_ESCAPE)
        {
            cancelMarquee();
            select({}, false);
        }
        else if (focus == Focus::grid)
        {
            if (code == SDLK_LEFT) scroll({-64, 0});
            else if (code == SDLK_RIGHT) scroll({64, 0});
            else if (code == SDLK_UP) scroll({0, -33});
            else if (code == SDLK_DOWN) scroll({0, 33});
            else if (code == SDLK_EQUALS || code == SDLK_PLUS || code == SDLK_MINUS)
            {
                const double factor = code == SDLK_MINUS ? 0.8 : 1.25;
                const bool vertical = (event.mod & SDL_KMOD_ALT) != 0;
                zoom({viewport.width * 0.5, viewport.height * 0.5}, vertical ? 1.0 : factor, vertical ? factor : 1.0);
            }
        }
    }

    void pointerDown(Point windowPoint)
    {
        if (tempoField.contains(windowPoint))
        {
            if (!editingTempo)
                editTempo();
            return;
        }
        finishTempo(true);
        if (playButton.contains(windowPoint))
        {
            focus = Focus::play;
            setPlaying(true);
        }
        else if (stopButton.contains(windowPoint))
        {
            focus = Focus::stop;
            setPlaying(false);
        }
        else if (Rect{pitchWidth, gridTop, static_cast<double>(width), gridTop + viewport.height}.contains(windowPoint))
        {
            focus = Focus::grid;
            const Point point{windowPoint.x - pitchWidth, windowPoint.y - gridTop};
            const bool extend = (SDL_GetModState() & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
            if (const auto note = hitTest(visible, point))
                select(note, extend);
            else
            {
                marqueeStart = point;
                marqueeExtends = extend;
                SDL_CaptureMouse(true);
            }
            invalidate();
        }
    }

    void handle(const SDL_Event& event)
    {
        switch (event.type)
        {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                quitting = true;
                break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                resize();
                break;
            case SDL_EVENT_WINDOW_SHOWN:
            case SDL_EVENT_WINDOW_RESTORED:
                showing = true;
                lastTick = Clock::now();
                invalidate();
                break;
            case SDL_EVENT_WINDOW_HIDDEN:
            case SDL_EVENT_WINDOW_MINIMIZED:
                showing = false;
                break;
            case SDL_EVENT_WINDOW_EXPOSED: invalidate(); break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: focused = true; invalidate(); break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                focused = false;
                finishTempo(false);
                cancelMarquee();
                break;
            default: break;
        }
        if (options.replay || options.idleSeconds)
            return;
        switch (event.type)
        {
            case SDL_EVENT_KEY_DOWN: key(event.key); break;
            case SDL_EVENT_TEXT_INPUT:
                if (editingTempo)
                    for (const char ch : std::string_view(event.text.text))
                        if (ch >= '0' && ch <= '9' && tempoText.size() < 3)
                        {
                            tempoText += ch;
                            invalidate();
                        }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (event.button.button == SDL_BUTTON_LEFT) pointerDown({event.button.x, event.button.y});
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (marqueeStart)
                {
                    const Point end{event.motion.x - pitchWidth, event.motion.y - gridTop};
                    if (std::hypot(end.x - marqueeStart->x, end.y - marqueeStart->y) >= 4)
                    {
                        marqueePreview = between(*marqueeStart, end);
                        invalidate();
                    }
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (event.button.button == SDL_BUTTON_LEFT && marqueeStart)
                {
                    if (marqueePreview)
                        marquee(*marqueePreview, marqueeExtends);
                    else
                        select({}, marqueeExtends);
                    cancelMarquee();
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
            {
                const auto modifiers = SDL_GetModState();
                const auto& wheel = event.wheel;
                if (modifiers & (SDL_KMOD_CTRL | SDL_KMOD_GUI | SDL_KMOD_ALT))
                {
                    const Point point{std::clamp<double>(wheel.mouse_x - pitchWidth, 0, viewport.width),
                                      std::clamp<double>(wheel.mouse_y - gridTop, 0, viewport.height)};
                    const auto factor = std::exp(wheel.y * 0.15);
                    const bool vertical = (modifiers & SDL_KMOD_ALT) != 0;
                    zoom(point, vertical ? 1.0 : factor, vertical ? factor : 1.0);
                }
                else if (modifiers & SDL_KMOD_SHIFT)
                    scroll({-33.0 * (wheel.x + wheel.y), 0});
                else
                    scroll({-33.0 * wheel.x, -33.0 * wheel.y});
                break;
            }
            default: break;
        }
    }

    void probe()
    {
        const auto check = [](bool condition, const char* message)
        {
            if (!condition)
                throw std::runtime_error(message);
        };
        render();
        check(SDL_SetWindowSize(window, 1000, 650) && SDL_SyncWindow(window), "Could not resize the SDL probe window");
        SDL_Event resized{};
        resized.type = SDL_EVENT_WINDOW_RESIZED;
        handle(resized);
        int backingWidth = 0, backingHeight = 0;
        check(width == 1000 && height == 650 && SDL_GetWindowSizeInPixels(window, &backingWidth, &backingHeight)
              && backingWidth >= width && backingHeight >= height, "Unexpected probe resize or backing size");
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_RIGHT;
        handle(event);
        check(viewport.leftTick > 0, "Right arrow did not scroll the viewport");
        const Point centre{viewport.width / 2, viewport.height / 2};
        const auto anchor = viewport.toMusic(centre);
        event.key.key = SDLK_EQUALS;
        handle(event);
        check(std::abs(viewport.toScreen(anchor.x, anchor.y).x - centre.x) < 0.5, "Zoom lost its anchor");
        const auto point = replayInput(ReplayPhase::select, 0, 1, viewport, visible).point;
        const auto id = hitTest(visible, point);
        check(id.has_value(), "Probe fixture did not expose a note");
        event = {};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = static_cast<float>(point.x + pitchWidth);
        event.button.y = static_cast<float>(point.y + gridTop);
        handle(event);
        check(selection.contains(*id), "Logical pointer did not select the expected stable ID");
        select({}, false);
        marqueeStart = Point{0, 0};
        marqueePreview = between(*marqueeStart, {point.x + 4, point.y + 4});
        event.type = SDL_EVENT_MOUSE_BUTTON_UP;
        handle(event);
        check(selection.contains(*id) && !marqueePreview, "Marquee release did not select the expected ID");
        event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_SPACE;
        handle(event);
        check(playing, "Space did not start visual transport");
        playhead = point.x / viewport.pixelsPerTick + viewport.leftTick;
        render();
        handle(event);
        check(!playing && !playhead, "Space did not stop visual transport");
        render();
        check(paintCount >= 3, "Probe did not complete all native swapchain frames");
        std::printf("probe_passed logical=%dx%d pixels=%dx%d paints=%d\n", width, height, backingWidth, backingHeight, paintCount);
    }

    SDL_Window* window;
    Options options;
    Clock::time_point fixtureStart = Clock::now();
    NoteIndex index;
    Viewport viewport;
    Selection selection;
    GpuRenderer gpu;
    std::vector<VisibleNote> visible;
    std::vector<GridLine> grid;
    std::vector<Quad> background, highlights, overlay;
    std::vector<PaintSample> samples;
    std::optional<PaintSample> pending;
    std::optional<Point> marqueeStart;
    std::optional<Rect> marqueePreview;
    std::optional<double> playhead;
    Clock::time_point lastTick{};
    std::string tempoText;
    double position = 0;
    float scale = 1;
    int width = 0, height = 0, step = 0, paintCount = 0, tempo = 120;
    Focus focus = Focus::grid;
    bool marqueeExtends = false, playing = false, editingTempo = false, initialised = false;
    bool showing = true, focused = false, dirty = true, baseDirty = true, selectionDirty = true, quitting = false;
};
}

int main(int argc, char* argv[])
{
    std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = parseOptions(args, true);
    if (!options)
    {
        std::fputs("Use --notes=4096|65536|262144|dense and optionally --replay [--frames=N] [--fence], "
                   "--idle-seconds=N, --probe or --capture=path.bmp.\n", stderr);
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "SDL video init: %s\n", SDL_GetError());
        return 2;
    }
    int result = 2;
    try
    {
        startupStage("video_ready");
        const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("KeysUI SDL GPU Viewport", windowWidth, windowHeight,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY), SDL_DestroyWindow);
        if (!window)
            throw std::runtime_error(SDL_GetError());
        SDL_SetWindowMinimumSize(window.get(), 660, 430);
        startupStage("window_ready");
        Workspace workspace(window.get(), *options);
        result = workspace.run();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Viewport: %s\n", error.what());
    }
    SDL_Quit();
    return result;
}
