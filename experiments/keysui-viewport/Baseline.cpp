#include "Replay.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>

namespace
{
using namespace keys::viewport;
const auto startup = Clock::now();

constexpr int headerHeight = rulerHeight;
const auto ink = juce::Colour(0xffe3e6ec);
const auto secondary = juce::Colour(0xffaeb7c6);
const auto panel = juce::Colour(0xff2c3036);
const auto canvas = juce::Colour(0xff22252a);
const auto line = juce::Colour(0xff363c44);
const auto accent = juce::Colour(0xffa6bcf6);

class GridView final : public juce::Component
{
public:
    explicit GridView(const NoteIndex& indexIn) : index(indexIn)
    {
        setTitle("MIDI note grid");
        setDescription("Arrow keys scroll. Control wheel zooms time. Option wheel zooms pitches. Escape clears selection.");
        setWantsKeyboardFocus(true);
        setOpaque(true);
    }

    std::function<void(std::size_t)> onSelection;
    std::vector<PaintSample> samples;
    int paintCount = 0;

    void resized() override
    {
        viewport.width = std::max(0, getWidth() - pitchWidth);
        viewport.height = std::max(0, getHeight() - headerHeight);
        if (viewport.width > 0 && !initialised)
        {
            viewport.pixelsPerTick = viewport.width / (16 * ticksPerBeat);
            initialised = true;
        }
        viewport.constrain(index.endTick());
        rebuild();
    }

    void paint(juce::Graphics& g) override
    {
        const auto begin = Clock::now();
        const auto clip = g.getClipBounds();
        g.fillAll(canvas);
        drawRulers(g);

        {
            const juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(gridBounds());
            g.setOrigin(pitchWidth, headerHeight);
            g.setColour(juce::Colour(0xff272b31));
            g.fillRectList(shadedRows);
            g.setColour(line);
            g.fillRectList(minorLines);
            g.setColour(juce::Colour(0xff515b69));
            g.fillRectList(majorLines);
            g.setColour(juce::Colour(0xff7776a7));
            g.fillRectList(noteRects);
            g.setColour(accent);
            g.fillRectList(selectedRects);
            if (marqueePreview)
            {
                const auto box = noteRectangle(*marqueePreview);
                g.setColour(accent.withAlpha(0.17f));
                g.fillRect(box);
                g.setColour(accent);
                g.drawRect(box, 1.0f);
            }
            if (playheadX)
            {
                g.setColour(juce::Colour(0xffe8a577));
                g.fillRect(*playheadX, 0.0f, 1.0f, static_cast<float>(viewport.height));
            }
        }

        if (hasKeyboardFocus(false))
        {
            g.setColour(accent.withAlpha(0.8f));
            g.drawRect(getLocalBounds(), 1);
        }

        ++paintCount;
        const auto done = Clock::now();
        if (pending)
        {
            pending->paintMs = milliseconds(begin, done);
            pending->eventToPaintMs = milliseconds(pending->input, done);
            pending->dispatchToInvalidationMs = milliseconds(pending->input, pending->invalidated);
            pending->invalidationToRenderMs = milliseconds(pending->invalidated, begin);
            pending->visibleNotes = static_cast<int>(visible.size());
            pending->clipPixels = clip.getWidth() * clip.getHeight();
            samples.push_back(*pending);
            pending.reset();
        }

        if (paintCount == 1)
        {
            const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
            auto* peer = getPeer();
            const auto renderer = peer
                ? peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()]
                : juce::String("unknown");
            std::printf("first_cpu_paint_ms=%.3f logical_grid=%dx%d scale=%.2f renderer=%s\n",
                        milliseconds(startup, done), static_cast<int>(viewport.width),
                        static_cast<int>(viewport.height), scale, renderer.toRawUTF8());
            std::fflush(stdout);
        }
    }

    void scroll(Point delta)
    {
        viewport.scroll(delta, index.endTick());
        rebuild();
    }

    void zoom(Point at, double horizontal, double vertical)
    {
        viewport.zoom(at, horizontal, vertical, index.endTick());
        rebuild();
    }

    void select(std::optional<NoteId> hit, bool extend)
    {
        if (selection.click(hit, extend))
            selectionChanged();
        redraw();
    }

    void marquee(Rect area, bool extend)
    {
        if (selection.marquee(visible, area, extend))
            selectionChanged();
        redraw();
    }

    void setPlayhead(std::optional<double> tick)
    {
        const auto old = playheadX;
        playheadTick = tick;
        projectPlayhead();
        recordInvalidation();
        for (const auto x : {old, playheadX})
            if (x)
                repaint(juce::Rectangle<int>{pitchWidth + static_cast<int>(std::floor(*x)) - 1, headerHeight,
                                            4, gridBounds().getHeight()}.getIntersection(gridBounds()));
    }

    void runReplay(ReplayPhase phase, int frame, int frames)
    {
        const auto receipt = Clock::now();
        const auto input = replayInput(phase, frame, frames, viewport, visible);
        pending = PaintSample{phase, frame, receipt,
                              phase == ReplayPhase::playhead ? Point{input.tick, 0} : input.point};
        switch (phase)
        {
            case ReplayPhase::scroll: scroll(input.point); break;
            case ReplayPhase::zoom: zoom(input.point, input.horizontal, input.vertical); break;
            case ReplayPhase::select: select(hit(input.point), input.extend); break;
            case ReplayPhase::marquee:
                marqueePreview = between(input.point, input.end);
                marquee(*marqueePreview, input.extend);
                break;
            case ReplayPhase::playhead:
                if (marqueePreview)
                {
                    marqueePreview.reset();
                    redraw();
                }
                setPlayhead(input.tick);
                break;
        }
    }

    bool waitingForPaint() const noexcept { return pending.has_value(); }
    bool paintTimedOut() const
    {
        return pending && milliseconds(pending->input, Clock::now()) > 2000;
    }

    Point centre() const noexcept { return {viewport.width * 0.5, viewport.height * 0.5}; }
    std::optional<NoteId> hit(Point at) const noexcept { return keys::viewport::hitTest(visible, at); }

private:
    void recordInvalidation()
    {
        if (pending && pending->invalidated == Clock::time_point{})
            pending->invalidated = Clock::now();
    }

    void redraw()
    {
        recordInvalidation();
        repaint();
    }

    void selectionChanged()
    {
        rebuildSelection();
        if (onSelection)
            onSelection(selection.size());
    }

    juce::Rectangle<int> gridBounds() const { return getLocalBounds().withTrimmedLeft(pitchWidth).withTrimmedTop(headerHeight); }

    void projectPlayhead()
    {
        playheadX.reset();
        if (playheadTick)
        {
            const auto x = viewport.toScreen(*playheadTick, 0).x;
            if (0 <= x && x < viewport.width)
                playheadX = static_cast<float>(x);
        }
    }

    void rebuild()
    {
        const auto start = Clock::now();
        index.project(viewport, visible);
        projectGrid(viewport, timeGrid);
        minorLines.clear();
        majorLines.clear();
        shadedRows.clear();
        noteRects.clear();
        for (auto mark : timeGrid)
        {
            auto& list = mark.tick % ticksPerBeat == 0 ? majorLines : minorLines;
            list.addWithoutMerging({static_cast<float>(mark.x), 0, 1, static_cast<float>(viewport.height)});
        }
        const auto width = static_cast<float>(viewport.width);
        for (int pitch = 0; pitch < 128; ++pitch)
        {
            const auto y = static_cast<float>(viewport.toScreen(0, pitch).y);
            if (y + viewport.pixelsPerLane <= 0 || y >= viewport.height)
                continue;
            const auto pitchClass = pitch % 12;
            if (isBlackKey(pitch))
                shadedRows.addWithoutMerging({0, y, width, static_cast<float>(viewport.pixelsPerLane)});
            (pitchClass == 0 ? majorLines : minorLines).addWithoutMerging({0, y, width, 1});
        }
        for (const auto& note : visible)
            noteRects.addWithoutMerging(noteRectangle(noteInk(note.bounds)));
        rebuildSelection();
        projectPlayhead();
        if (pending)
        {
            ++pending->rebuilds;
            pending->projectionMs += milliseconds(start, Clock::now());
        }
        redraw();
    }

    static juce::Rectangle<float> noteRectangle(Rect box)
    {
        const auto w = static_cast<float>(box.right - box.left);
        const auto h = static_cast<float>(box.bottom - box.top);
        return {static_cast<float>(box.left), static_cast<float>(box.top), w, h};
    }

    void rebuildSelection()
    {
        selectedRects.clear();
        if (selection.size() > 0)
            for (const auto& note : visible)
                if (selection.contains(note.id))
                    selectedRects.addWithoutMerging(noteRectangle(noteInk(note.bounds)));
    }

    void drawRulers(juce::Graphics& g) const
    {
        const auto clip = g.getClipBounds();
        if (clip.getY() < headerHeight)
        {
            g.setColour(panel);
            g.fillRect(0, 0, getWidth(), headerHeight);
            g.setColour(secondary);
            g.setFont(12.0f);
            g.drawText("Pitch", 9, 0, pitchWidth - 9, headerHeight, juce::Justification::centredLeft);
            for (const auto mark : timeGrid)
                if (mark.tick % ticksPerBeat == 0)
                {
                    const auto text = mark.tick % ticksPerBar == 0 ? juce::String(1 + mark.tick / ticksPerBar) + ".1"
                                                                 : juce::String(1 + (mark.tick / ticksPerBeat) % 4);
                    g.drawText(text, pitchWidth + static_cast<int>(mark.x) + 5,
                               0, 38, headerHeight, juce::Justification::centredLeft);
                }
            g.setColour(line);
            g.drawHorizontalLine(headerHeight - 1, 0, static_cast<float>(getWidth()));
        }
        if (clip.getX() < pitchWidth)
        {
            g.setColour(panel);
            g.fillRect(0, headerHeight, pitchWidth, getHeight() - headerHeight);
            g.setFont(12.0f);
            for (int pitch = 0; pitch < 128; ++pitch)
            {
                const auto row = viewport.toScreen(0, pitch).y;
                const auto y = headerHeight + static_cast<float>(std::max(0.0, row));
                const auto bottom = headerHeight + static_cast<float>(std::min(viewport.height, row + viewport.pixelsPerLane));
                if (y < bottom)
                {
                    const bool black = isBlackKey(pitch);
                    g.setColour(juce::Colour(black ? 0xff282d35 : 0xffbec5d0));
                    g.fillRect(0.0f, y, black ? 37.0f : static_cast<float>(pitchWidth), std::max(0.0f, bottom - y - 1));
                    if (pitch % 12 == 0 && row >= 0 && y + 12 <= getHeight())
                    {
                        g.setColour(canvas);
                        g.drawText("C" + juce::String(pitch / 12 - 1), 9, static_cast<int>(y),
                                   pitchWidth - 9, 12, juce::Justification::centredLeft);
                    }
                }
            }
            g.setColour(line);
            g.drawVerticalLine(pitchWidth - 1, static_cast<float>(headerHeight), static_cast<float>(getHeight()));
        }
    }

    Point gridPoint(const juce::MouseEvent& event) const
    {
        return {event.position.x - pitchWidth, event.position.y - headerHeight};
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        if (!event.mods.isLeftButtonDown() || !gridBounds().contains(event.getPosition()))
            return;
        const auto point = gridPoint(event);
        const auto extend = event.mods.isShiftDown() || event.mods.isCommandDown() || event.mods.isCtrlDown();
        if (const auto note = hit(point))
            select(note, extend);
        else
        {
            marqueeStart = point;
            marqueeExtends = extend;
        }
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (marqueeStart && event.mouseWasDraggedSinceMouseDown())
        {
            marqueePreview = between(*marqueeStart, gridPoint(event));
            redraw();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (!marqueeStart)
            return;
        marqueeStart.reset();
        const auto area = std::exchange(marqueePreview, {});
        if (area)
            marquee(*area, marqueeExtends);
        else
            select({}, marqueeExtends);
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (event.mods.isCommandDown() || event.mods.isCtrlDown() || event.mods.isAltDown())
        {
            const Point anchor{std::clamp<double>(event.position.x - pitchWidth, 0, viewport.width),
                               std::clamp<double>(event.position.y - headerHeight, 0, viewport.height)};
            const auto factor = std::exp(static_cast<double>(wheel.deltaY));
            zoom(anchor, event.mods.isAltDown() ? 1.0 : factor, event.mods.isAltDown() ? factor : 1.0);
        }
        else if (event.mods.isShiftDown())
            scroll({-120.0 * (wheel.deltaX + wheel.deltaY), 0});
        else
            scroll({-120.0 * wheel.deltaX, -120.0 * wheel.deltaY});
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        const std::pair<int, Point> scrollKeys[] {
            {juce::KeyPress::leftKey, {-64, 0}}, {juce::KeyPress::rightKey, {64, 0}},
            {juce::KeyPress::upKey, {0, -33}}, {juce::KeyPress::downKey, {0, 33}}
        };
        for (const auto& [scrollKey, delta] : scrollKeys)
            if (code == scrollKey)
            {
                scroll(delta);
                return true;
            }
        if (code == juce::KeyPress::escapeKey)
        {
            marqueeStart.reset();
            marqueePreview.reset();
            select({}, false);
            return true;
        }
        const auto text = key.getTextCharacter();
        if (text == '+' || text == '=' || text == '-')
        {
            const auto factor = text == '-' ? 0.8 : 1.25;
            zoom(centre(), key.getModifiers().isAltDown() ? 1.0 : factor,
                 key.getModifiers().isAltDown() ? factor : 1.0);
            return true;
        }
        return false;
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override
    {
        marqueeStart.reset();
        marqueePreview.reset();
        repaint();
    }

    const NoteIndex& index;
    Viewport viewport;
    Selection selection;
    std::vector<VisibleNote> visible;
    std::vector<GridLine> timeGrid;
    juce::RectangleList<float> shadedRows, minorLines, majorLines, noteRects, selectedRects;
    std::optional<double> playheadTick;
    std::optional<float> playheadX;
    std::optional<PaintSample> pending;
    std::optional<Point> marqueeStart;
    std::optional<Rect> marqueePreview;
    bool initialised = false, marqueeExtends = false;
};

class Workspace final : public juce::Component, private juce::Timer
{
public:
    explicit Workspace(Options optionsIn)
        : options(optionsIn), index(makeFixture(static_cast<std::size_t>(options.count), options.dense)), grid(index)
    {
        const auto ready = Clock::now();
        std::printf("startup_scene_ready_ms=%.3f startup_fixture_build_ms=%.3f\n",
                    milliseconds(startup, ready), milliseconds(fixtureStart, ready));
        addAndMakeVisible(play);
        addAndMakeVisible(stop);
        addAndMakeVisible(position);
        addAndMakeVisible(tempo);
        addAndMakeVisible(bpm);
        addAndMakeVisible(status);
        addAndMakeVisible(hint);
        addAndMakeVisible(grid);

        play.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff35495e));
        stop.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff3b414b));
        play.onClick = [this] { setPlaying(true); };
        stop.onClick = [this] { setPlaying(false); };
        play.setEnabled(!options.replay && options.idleSeconds == 0);
        stop.setEnabled(false);
        play.setTitle("Start visual playback");
        stop.setTitle("Stop visual playback");
        position.setTitle("Bar and beat");
        position.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain));
        position.setColour(juce::Label::textColourId, ink);
        tempo.setTitle("Tempo in beats per minute");
        tempo.setEditable(true);
        tempo.setJustificationType(juce::Justification::centred);
        tempo.setColour(juce::Label::backgroundColourId, canvas);
        tempo.setColour(juce::Label::outlineColourId, line);
        tempo.setColour(juce::Label::textColourId, ink);
        tempo.setText("120", juce::dontSendNotification);
        tempo.onTextChange = [this]
        {
            const auto text = tempo.getText().trim();
            const auto value = text.getIntValue();
            if (text.containsOnly("0123456789") && value >= 40 && value <= 240)
                beatsPerMinute = value;
            tempo.setText(juce::String(beatsPerMinute), juce::dontSendNotification);
        };
        bpm.setText("BPM", juce::dontSendNotification);
        status.setTitle("Note selection");
        hint.setText("Wheel scrolls  |  Control-wheel time zoom  |  Option-wheel pitch zoom", juce::dontSendNotification);
        hint.setJustificationType(juce::Justification::centredRight);
        for (auto* label : {&bpm, &status, &hint})
        {
            label->setColour(juce::Label::textColourId, secondary);
            label->setFont(juce::FontOptions(13.0f));
        }
        grid.onSelection = [this](std::size_t size) { updateSelection(size); };
        updateSelection(0);
        updatePosition();
        setSize(windowWidth, windowHeight);
        grid.samples.reserve(options.replay ? static_cast<std::size_t>(options.frames) * replayPhases : 0);
    }

    void startExperiment()
    {
        if (options.replay)
            startTimerHz(60);
        else if (options.idleSeconds > 0)
            startTimer(options.idleSeconds * 1000);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto tools = area.removeFromTop(toolbarHeight).reduced(12, 10);
        auto footer = area.removeFromBottom(footerHeight).reduced(10, 0);
        play.setBounds(tools.removeFromLeft(66));
        tools.removeFromLeft(5);
        stop.setBounds(tools.removeFromLeft(66));
        tools.removeFromLeft(18);
        position.setBounds(tools.removeFromLeft(92));
        tempo.setBounds(tools.removeFromLeft(51));
        bpm.setBounds(tools.removeFromLeft(45));
        status.setBounds(footer.removeFromLeft(190));
        hint.setBounds(footer);
        grid.setBounds(area);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey && !tempo.isBeingEdited())
        {
            setPlaying(!playing);
            return true;
        }
        return false;
    }

private:
    void updateSelection(std::size_t count)
    {
        status.setText(juce::String(options.count) + " notes  ·  " + juce::String(count) + " selected",
                       juce::dontSendNotification);
    }

    void updatePosition()
    {
        const auto beat = static_cast<int>(positionTick) / ticksPerBeat;
        position.setText(juce::String(1 + beat / 4).paddedLeft('0', 2) + " . " + juce::String(1 + beat % 4),
                         juce::dontSendNotification);
    }

    void setPlaying(bool value)
    {
        if (options.replay || options.idleSeconds > 0 || playing == value)
            return;
        playing = value;
        play.setEnabled(!playing);
        stop.setEnabled(playing);
        if (playing)
        {
            lastTimer = Clock::now();
            startTimerHz(60);
        }
        else
        {
            stopTimer();
            grid.setPlayhead({});
            positionTick = 0;
            updatePosition();
        }
    }

    void timerCallback() override
    {
        if (options.replay)
        {
            replayFrame();
            return;
        }
        if (options.idleSeconds > 0)
        {
            std::printf("idle_grid_paints=%d\n", grid.paintCount);
            juce::JUCEApplicationBase::quit();
            return;
        }
        if (grid.isShowing())
        {
            const auto now = Clock::now();
            const auto elapsed = milliseconds(lastTimer, now) / 1000.0;
            positionTick = std::fmod(positionTick + elapsed * beatsPerMinute * ticksPerBeat / 60.0, 16 * ticksPerBeat);
            grid.setPlayhead(positionTick);
            updatePosition();
        }
        lastTimer = Clock::now();
    }

    void replayFrame()
    {
        if (grid.paintCount == 0)
            return;
        if (grid.waitingForPaint())
        {
            if (grid.paintTimedOut())
            {
                std::fprintf(stderr, "Replay could not observe a native paint. Keep the viewport visible.\n");
                juce::JUCEApplicationBase::getInstance()->setApplicationReturnValue(2);
                juce::JUCEApplicationBase::quit();
            }
            return;
        }
        const int phase = replayStep / options.frames;
        const int frame = replayStep % options.frames;
        if (phase == replayPhases)
        {
            writeSamples(grid.samples);
            juce::JUCEApplicationBase::quit();
            return;
        }
        grid.runReplay(static_cast<ReplayPhase>(phase), frame, options.frames);
        ++replayStep;
    }

    Options options;
    Clock::time_point fixtureStart = Clock::now();
    NoteIndex index;
    GridView grid;
    juce::TextButton play{"Play"}, stop{"Stop"};
    juce::Label position, tempo, bpm, status, hint;
    Clock::time_point lastTimer{};
    double positionTick = 0;
    int beatsPerMinute = 120;
    int replayStep = 0;
    bool playing = false;
};

class Window final : public juce::DocumentWindow
{
public:
    explicit Window(Options options)
        : DocumentWindow("KeysUI Viewport Baseline", panel, allButtons)
    {
        setUsingNativeTitleBar(true);
        auto workspace = std::make_unique<Workspace>(options);
        auto& content = *workspace;
        setContentOwned(workspace.release(), true);
        setResizable(true, false);
        setResizeLimits(660, 430, 5120, 2880);
        centreWithSize(windowWidth, windowHeight);
        std::printf("startup_window_show_requested_ms=%.3f\n", milliseconds(startup, Clock::now()));
        setVisible(true);
        content.startExperiment();
    }

    void closeButtonPressed() override { juce::JUCEApplicationBase::quit(); }
};

class Application final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "KeysUI Viewport Baseline"; }
    const juce::String getApplicationVersion() override { return "0.1"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override
    {
        std::printf("startup_application_entry_ms=%.3f\n", milliseconds(startup, Clock::now()));
        const auto tokens = juce::StringArray::fromTokens(commandLine, true);
        std::vector<std::string_view> args;
        for (const auto& token : tokens)
            args.emplace_back(token.toRawUTF8());
        if (const auto options = parseOptions(args, false))
            window = std::make_unique<Window>(*options);
        else
        {
            std::fputs("Use --notes=4096|65536|262144|dense with --replay [--frames=N] or --idle-seconds=N.\n", stderr);
            setApplicationReturnValue(2);
            quit();
        }
    }

    void shutdown() override { window.reset(); }

private:
    std::unique_ptr<Window> window;
};
}

START_JUCE_APPLICATION(Application)
