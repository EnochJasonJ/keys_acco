#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <QuartzCore/QuartzCore.h>

#include "Workspace.h"
#include "PianoRollView.h"
#include "ArrangementView.h"
#include "Composition.h"
#include "application/InstrumentCatalogue.h"
#include "sdl/GpuRenderer.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace vp = keys::viewport;
using namespace std::chrono_literals;

@interface KeysCaption : NSView
@property(nonatomic, copy) NSString* text;
@property(nonatomic) BOOL emphasized;
@end

@implementation KeysCaption
{
    CTLineRef line;
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSString*)accessibilityRole { return NSAccessibilityStaticTextRole; }
- (id)accessibilityValue { return _text; }

- (void)setText:(NSString*)value
{
    if ([_text isEqualToString:value])
        return;
    _text = [value copy];
    if (line)
        CFRelease(line);
    auto font = CTFontCreateUIFontForLanguage(_emphasized ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem,
                                              _emphasized ? 13 : 11, nullptr);
    NSColor* ink = [NSColor colorWithRed:0.82 green:0.86 blue:0.92 alpha:1];
    NSDictionary* attributes = @{(__bridge NSString*)kCTFontAttributeName: (__bridge id)font,
                                 (__bridge NSString*)kCTForegroundColorAttributeName: (__bridge id)ink.CGColor};
    auto* attributed = [[NSAttributedString alloc] initWithString:_text ?: @"" attributes:attributes];
    line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attributed);
    CFRelease(font);
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty
{
    if (!line)
        return;
    const auto context = NSGraphicsContext.currentContext.CGContext;
    CGContextSetTextMatrix(context, CGAffineTransformIdentity);
    CGFloat ascent = 0, descent = 0;
    CTLineGetTypographicBounds(line, &ascent, &descent, nullptr);
    CGContextSetTextPosition(context, 0, (self.bounds.size.height - ascent - descent) / 2 + descent);
    CTLineDraw(line, context);
}

- (void)dealloc
{
    if (line)
        CFRelease(line);
}
@end

@interface KeysGridField : NSTextField
@end

@implementation KeysGridField
- (BOOL)performKeyEquivalent:(NSEvent*)event
{
    if ((event.modifierFlags & NSEventModifierFlagCommand) && [self currentEditor])
    {
        id editor = [self currentEditor];
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        if ([key isEqualToString:@"v"]) { [editor paste:self]; return YES; }
        if ([key isEqualToString:@"c"]) { [editor copy:self]; return YES; }
        if ([key isEqualToString:@"x"]) { [editor cut:self]; return YES; }
        if ([key isEqualToString:@"a"]) { [editor selectAll:self]; return YES; }
    }
    return [super performKeyEquivalent:event];
}
@end

namespace keys::ui { class NativeRoll; }

@interface KeysRollSurface : NSView
@property(nonatomic, assign) keys::ui::NativeRoll* owner;
@end

@interface KeysRollActions : NSObject <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property(nonatomic, assign) keys::ui::NativeRoll* owner;
- (void)perform:(NSControl*)sender;
@end

namespace keys::ui
{
namespace
{
constexpr int minimumWidth = 900, minimumHeight = 480;
constexpr int trackRailWidth = 214;

enum class Action : NSInteger
{
    projectFile, clip, quantize, undo, redo, play, stop, instrument, react, snap, tool, remove, duplicate,
    copy, cut, paste, tracks, addTrack, changeInstrument, scanInstruments, instrumentChoice, retryInstrument, cancelInstrument,
    createClip, renameTrack, moveUp, moveDown, deleteTrack, arrangement, zoomIn, zoomOut,
    newPlacement, removePlacement, duplicatePlacement, playArrangement, stopArrangement, loopArrangement,
    seekArrangement, effects, effectRemove, effectBypass, effectUp, effectDown, effectRetry, effectSelection
};

NSString* nativeString(const juce::String& value)
{
    return [NSString stringWithUTF8String:value.toRawUTF8()];
}

template<typename ID>
juce::var idValue(ID id)
{
    return static_cast<juce::int64>(id);
}

juce::var fields(std::initializer_list<std::pair<const char*, juce::var>> items)
{
    juce::var result(new juce::DynamicObject());
    for (const auto& [name, value] : items)
        result.getDynamicObject()->setProperty(name, value);
    return result;
}

bool extending(NSEvent* event)
{
    return (event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagCommand)) != 0;
}

void sdlRequire(bool ok, const char* operation)
{
    if (!ok)
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}

// The JUCE run loop dispatches AppKit events. SDL is used for the window,
// display events and GPU ownership. Do not pump a second native event loop.
class Video
{
public:
    Video()
    {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
            throw std::runtime_error(SDL_GetError());
    }
    ~Video() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
};
}

class NativeRoll : private juce::Timer
{
public:
    NativeRoll(Composition& project, std::function<void()> close, std::function<void()> fallback,
               std::function<AudioTelemetry()> measureAudio, WorkspaceOptions optionsIn)
        : composition(project), quit(std::move(close)), showReact(std::move(fallback)), audio(std::move(measureAudio)),
          options(std::move(optionsIn)), trace(options.metrics || options.replay),
          showingArrangement(options.replayArrangement || (options.arrangement && !options.replay))
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        const auto begin = vp::Clock::now();
        sdl.reset(SDL_CreateWindow("Keys — MIDI Project", vp::windowWidth, vp::windowHeight,
                                  SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
        sdlRequire(sdl != nullptr, "Create KeysUI window");
        sdlRequire(SDL_SetWindowMinimumSize(sdl.get(), minimumWidth, minimumHeight), "Set KeysUI minimum size");
        renderer.initialise(sdl.get());
        const auto properties = SDL_GetWindowProperties(sdl.get());
        native = (__bridge NSWindow*)SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
        if (!native || !native.contentView)
            throw std::runtime_error("Cocoa did not provide a KeysUI content view");
        try
        {
            configureControls(properties);
            resize();
            refresh();
            displayMode();
            [native makeKeyAndOrderFront:nil];
            if (options.replay)
            {
                native.level = NSFloatingWindowLevel;
                [native orderFrontRegardless];
            }
            [native makeFirstResponder:surface];
        }
        catch (...)
        {
            detachControls();
            throw;
        }
        if (trace)
            std::printf("keysui_window_ready_ms=%.4f\n", vp::milliseconds(begin, vp::Clock::now()));
        startTimerHz(60);
    }

    ~NativeRoll() override
    {
        stopTimer();
        detachControls();
        if (completion)
            renderer.releaseFence(completion);
        if (trace)
            std::printf("keysui_shutdown submitted=%zu deferred=%zu\n", submitted, deferred);
    }

    void instrumentSearchChanged() { refreshInstrumentPicker(); }

    void dispatch(Action action, NSControl* sender)
    {
        cancelDrag();
        markInput("command");
        switch (action)
        {
            case Action::projectFile:
            {
                const auto item = [(NSPopUpButton*)sender indexOfSelectedItem];
                [(NSPopUpButton*)sender selectItemAtIndex:0];
                switch (item)
                {
                    case 1: changeProject(Composition::ProjectChange::create); break;
                    case 2: changeProject(Composition::ProjectChange::open); break;
                    case 3: request("save"); break;
                    case 4: request("saveAs"); break;
                    default: break;
                }
                break;
            }
            case Action::arrangement:
                showingArrangement = !showingArrangement;
                displayMode();
                break;
            case Action::zoomIn:
            case Action::zoomOut:
                arrangementZoom(action == Action::zoomIn ? 1.25 : 0.8);
                break;
            case Action::playArrangement: playArrangement(); break;
            case Action::stopArrangement: composition.stopArrangement(); break;
            case Action::loopArrangement: updateButtons(); break;
            case Action::seekArrangement:
                if (const auto tick = readTicks(seekTick))
                    seekTo(*tick);
                else
                    setStatus("Enter a valid seek position in ticks");
                break;
            case Action::newPlacement:
                createPlacement();
                break;
            case Action::removePlacement:
                editSelectedPlacement(application::EditArrangementClip::Remove{});
                break;
            case Action::duplicatePlacement:
            {
                const auto item = [(NSPopUpButton*)sender indexOfSelectedItem];
                [(NSPopUpButton*)sender selectItemAtIndex:0];
                if (item > 0)
                    editSelectedPlacement(application::EditArrangementClip::Duplicate{item == 2});
                break;
            }
            case Action::clip:
            {
                const auto item = [(NSPopUpButton*)sender indexOfSelectedItem] - 1;
                if (item >= 0 && static_cast<std::size_t>(item) < snapshot.clips.size())
                    workspaceCommand("select-clip", application::SelectMidiTrackClip{snapshot.version.epoch,
                        snapshot.track, snapshot.clips[static_cast<std::size_t>(item)].id,
                        snapshot.clips[static_cast<std::size_t>(item)].placement});
                break;
            }
            case Action::tracks:
                tracksVisible = !tracksVisible;
                if (!tracksVisible)
                    [native makeFirstResponder:surface];
                layoutTrackRail();
                break;
            case Action::addTrack:
            case Action::changeInstrument:
                chooseInstrument(action == Action::addTrack);
                break;
            case Action::scanInstruments: refreshInstrumentPicker(true); break;
            case Action::instrumentChoice:
                pickerConfirm.enabled = instrumentPicker.selectedItem.representedObject != nil;
                break;
            case Action::effects: showEffects(); break;
            case Action::effectRemove: effectCommand("removeEffect"); break;
            case Action::effectBypass: effectCommand("bypassEffect"); break;
            case Action::effectUp: effectCommand("moveEffect", -1); break;
            case Action::effectDown: effectCommand("moveEffect", 1); break;
            case Action::effectRetry: effectCommand("retryEffect"); break;
            case Action::effectSelection: refreshEffectSheet(); break;
            case Action::retryInstrument:
                request("retryInstrument", {{"track", idValue(snapshot.track)},
                    {"generation", idValue(snapshot.instrumentGeneration)}});
                break;
            case Action::cancelInstrument:
                workspaceCommand("cancel-instrument", application::AssignMidiInstrument{
                    snapshot.version.epoch, snapshot.track, snapshot.instrumentGeneration, {}, {}, {}, true});
                break;
            case Action::createClip:
                workspaceCommand("create-clip", application::CreateMidiClip{snapshot.version.epoch, snapshot.track,
                    static_cast<std::uint32_t>(clipBars.selectedTag), {}});
                break;
            case Action::renameTrack:
            case Action::deleteTrack:
                confirmTrackEdit(action == Action::deleteTrack);
                break;
            case Action::moveUp:
            case Action::moveDown:
            {
                const auto index = selectedTrackIndex();
                const auto peer = index + (action == Action::moveUp ? -1 : 1);
                if (index >= 0 && peer >= 0 && peer < trackCount())
                    workspaceCommand("move-track", application::EditMidiTrack{snapshot.version, snapshot.track,
                        application::EditMidiTrack::Move{snapshot.tracks[static_cast<std::size_t>(peer)].id}});
                break;
            }
            case Action::quantize: quantize(); break;
            case Action::undo: request("undo"); break;
            case Action::redo: request("redo"); break;
            case Action::play: request("play"); break;
            case Action::stop: request("stop"); break;
            case Action::instrument:
                request("instrumentEditor", {{"track", idValue(snapshot.track)},
                                             {"generation", idValue(snapshot.instrumentGeneration)}});
                break;
            case Action::react: defer(showReact); break;
            case Action::snap:
            case Action::tool: [native makeFirstResponder:surface]; break;
            case Action::remove: editSelection(false); break;
            case Action::duplicate: editSelection(true); break;
            case Action::copy:
            case Action::cut:
            case Action::paste:
                noteClipboard(action);
                [native makeFirstResponder:surface];
                break;
        }
    }

    NSInteger trackCount() const { return static_cast<NSInteger>(snapshot.tracks.size()); }

    NSString* trackCell(NSTableColumn* column, NSInteger row) const
    {
        const auto& entry = snapshot.tracks[static_cast<std::size_t>(row)];
        return nativeString([column.identifier isEqualToString:@"Name"] ? entry.name : entry.instrument);
    }

    void trackSelected(NSInteger row)
    {
        if (syncingTrackList || snapshot.busy || row < 0 || row >= trackCount())
            return;
        const auto id = snapshot.tracks[static_cast<std::size_t>(row)].id;
        if (id != snapshot.track)
            workspaceCommand("select-track", application::SelectMidiTrackClip{snapshot.version.epoch, id, {}});
    }

    void mouseDown(NSEvent* event)
    {
        if (showingArrangement)
        {
            [native makeFirstResponder:surface];
            refresh();
            const auto at = arrangementPoint(event);
            cancelDrag();
            const auto* hit = arrangement.hit(at);
            const auto hitId = hit ? arrangement.lanes()[hit->lane].placements[hit->clip].id : project::PlacementId{};
            const auto hitBounds = hit ? hit->bounds : vp::Rect{};
            const bool hitStart = hit && hit->hasStart;
            if (at.y >= vp::toolbarHeight - vp::gridTop && arrangement.click(at))
            {
                markInput("arrangement-select");
                if (at.y >= 0 && arrangement.trackAt(at.y) != project::TrackId{})
                    selectTimelineTarget();
                else if (at.y < 0 && arrangement.cursor() <= UINT32_MAX)
                    seekTo(static_cast<std::uint32_t>(arrangement.cursor()));
                arrangementSelection();
            }
            if (hitId != project::PlacementId{} && !snapshot.busy)
            {
                if (event.clickCount > 1)
                {
                    openSelectedPlacement();
                    return;
                }
                if (auto target = composition.arrangementTarget(hitId))
                {
                    constexpr double handle = 6;
                    auto edge = PlacementDrag::Edge::body;
                    if (hitBounds.right - hitBounds.left > 2 * handle)
                    {
                        if (hitStart && at.x < hitBounds.left + handle)
                            edge = PlacementDrag::Edge::left;
                        else if (arrangement.toX(std::uint64_t{target->start} + target->length) <= arrangement.width()
                                 && at.x > hitBounds.right - handle)
                            edge = PlacementDrag::Edge::right;
                    }
                    placementDrag = PlacementDrag{*target, snapshot.version.epoch, at, hitBounds.top, edge, {}};
                }
            }
            return;
        }
        const auto at = point(event);
        const auto& view = roll.transform();
        const bool velocity = vp::Rect{0, view.height, view.width,
                                       view.height + PianoRollView::velocityHeight}.contains(at);
        if (!inside(at) && !velocity)
            return;
        refresh();
        if (snapshot.busy)
            return;
        [native makeFirstResponder:surface];
        markInput("pointer");
        cancelDrag();
        roll.setPasteTick(at.x, dragGrid());
        dirty = true;
        if (velocity)
        {
            if (roll.pressVelocity(at, extending(event)))
                selectionChanged();
            return;
        }
        const auto pencilLength = tools.selectedSegment == 1 ? std::optional(gridTicks().value_or(240)) : std::nullopt;
        if (!roll.pressNote(at, extending(event), dragGrid(), pencilLength))
        {
            dragStart = at;
            dragExtends = extending(event);
        }
        else if (roll.hasNoteCreation())
            dirty = true;
        else
            selectionChanged();
    }

    void mouseDragged(NSEvent* event)
    {
        if (showingArrangement)
        {
            updatePlacementDrag(arrangementPoint(event));
            return;
        }
        if (roll.hasNoteDrag() || roll.hasNoteCreation())
        {
            updateDraft(point(event));
            return;
        }
        if (!dragStart)
            return;
        const auto at = point(event);
        if (std::hypot(at.x - dragStart->x, at.y - dragStart->y) < 3 && !box)
            return;
        markInput("marquee");
        box = vp::between(*dragStart, clipped(at));
        dirty = true;
    }

    void mouseUp(NSEvent* event)
    {
        if (showingArrangement)
        {
            if (placementDrag && placementDrag->operation)
            {
                updatePlacementDrag(arrangementPoint(event));
                if (!placementDrag->operation)
                {
                    cancelDrag();
                    return;
                }
                application::EditArrangementClip command{placementDrag->epoch, placementDrag->target,
                    dragGrid(), *placementDrag->operation};
                cancelDrag();
                placementCommand(command);
            }
            else
                cancelDrag();
            return;
        }
        if (roll.hasNoteDrag() || roll.hasNoteCreation())
        {
            finishDraft(point(event));
            return;
        }
        if (!dragStart)
            return;
        markInput("selection");
        if (box)
            roll.marquee(vp::between(*dragStart, clipped(point(event))), dragExtends);
        else
            roll.click(clipped(point(event)), dragExtends);
        cancelDrag();
        selectionChanged();
    }

    void scroll(NSEvent* event)
    {
        cancelDrag();
        const auto at = clipped(point(event));
        const auto modifiers = event.modifierFlags;
        const double scale = event.hasPreciseScrollingDeltas ? 1 : 18;
        const double dx = event.scrollingDeltaX * scale;
        const double dy = event.scrollingDeltaY * scale;
        if (showingArrangement)
        {
            const auto position = [surface convertPoint:event.locationInWindow fromView:nil];
            if (modifiers & (NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagCommand))
            {
                markInput("arrangement-zoom");
                arrangement.zoom(position.x, std::exp(std::clamp(dy * 0.012, -1.0, 1.0)));
            }
            else
            {
                markInput("arrangement-scroll");
                if (modifiers & NSEventModifierFlagShift)
                    arrangement.scroll(-dx - dy, 0);
                else
                    arrangement.scroll(-dx, -dy);
            }
            paintArrangement();
            return;
        }
        markInput("wheel");
        if (modifiers & (NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagCommand))
        {
            const bool vertical = (modifiers & NSEventModifierFlagOption) != 0;
            const double factor = std::exp(std::clamp(dy * 0.012, -1.0, 1.0));
            roll.zoom(at, vertical ? 1 : factor, vertical ? factor : 1);
        }
        else if (modifiers & NSEventModifierFlagShift)
            roll.scroll({-dx - dy, 0});
        else
            roll.scroll({-dx, -dy});
        rebuild();
    }

    bool key(NSEvent* event)
    {
        const auto str = event.charactersIgnoringModifiers;
        if (str.length != 1)
            return false;
        const auto ch = [str.lowercaseString characterAtIndex:0];
        if (showingArrangement)
            return arrangementKey(ch, event);
        markInput("key");
        if (ch == 27 && cancelDrag())
            return true;
        cancelDrag();
        if (event.modifierFlags & NSEventModifierFlagCommand)
        {
            switch (ch)
            {
                case 'z': request(extendingWithShift(event) ? "redo" : "undo"); return true;
                case 'n': changeProject(Composition::ProjectChange::create); return true;
                case 'o': changeProject(Composition::ProjectChange::open); return true;
                case 's': request(extendingWithShift(event) ? "saveAs" : "save"); return true;
                case 'c': if (!event.isARepeat) noteClipboard(Action::copy); return true;
                case 'x': if (!event.isARepeat) noteClipboard(Action::cut); return true;
                case 'v': if (!event.isARepeat) noteClipboard(Action::paste); return true;
                case 'd': if (!event.isARepeat) editSelection(true); return true;
                default: return false;
            }
        }
        switch (ch)
        {
            case NSTabCharacter:
            case NSBackTabCharacter:
                if (extendingWithShift(event))
                    [native selectPreviousKeyView:surface];
                else
                    [native selectNextKeyView:surface];
                return true;
            case 27: roll.clear(); selectionChanged(); return true;
            case 'v': tools.selectedSegment = 0; return true;
            case 'p': tools.selectedSegment = 1; return true;
            case NSDeleteCharacter:
            case NSBackspaceCharacter:
            case NSDeleteFunctionKey: if (!event.isARepeat) editSelection(false); return true;
            case 'g': snap.state = snap.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
                      return true;
            case 'q': quantize(); return true;
            case ' ': if (!event.isARepeat) request(composition.workspacePlayback().playing ? "stop" : "play"); return true;
            case 'n': roll.adjacent(extendingWithShift(event) ? -1 : 1, (event.modifierFlags & NSEventModifierFlagOption) != 0);
                      selectionChanged(); return true;
            case NSLeftArrowFunctionKey: roll.scroll({-64, 0}); break;
            case NSRightArrowFunctionKey: roll.scroll({64, 0}); break;
            case NSUpArrowFunctionKey: roll.scroll({0, -33}); break;
            case NSDownArrowFunctionKey: roll.scroll({0, 33}); break;
            case '+':
            case '=':
            case '-':
            {
                const bool vertical = (event.modifierFlags & NSEventModifierFlagOption) != 0;
                const double factor = ch == '-' ? 0.8 : 1.25;
                const auto& v = roll.transform();
                roll.zoom({v.width / 2, v.height / 2}, vertical ? 1 : factor, vertical ? factor : 1);
                break;
            }
            default: return false;
        }
        rebuild();
        return true;
    }

    bool isArrangement() const noexcept { return showingArrangement; }

    NSArray* arrangementAccessibility()
    {
        if (arrangementAccessibilityItems)
            return arrangementAccessibilityItems;
        auto* items = [NSMutableArray array];
        for (NSView* control in surface.subviews)
            if (!control.hidden)
                [items addObject:control];
        const auto add = [&](NSString* name, NSString* role, vp::Rect bounds, bool selected = false)
        {
            const auto local = NSMakeRect(bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top);
            auto* element = [NSAccessibilityElement new];
            element.accessibilityElement = YES;
            element.accessibilityRole = role;
            element.accessibilityParent = surface;
            element.accessibilityFrameInParentSpace = local;
            element.accessibilityValue = selected ? [name stringByAppendingString:@", selected"] : name;
            [items addObject:element];
        };
        add(@"Musical ruler", NSAccessibilityStaticTextRole,
            {ArrangementView::headerWidth, vp::toolbarHeight, arrangement.width(), vp::gridTop});
        const auto toString = [](const std::string& name) { return [NSString stringWithUTF8String:name.c_str()]; };
        for (const auto& row : arrangement.visibleLanes())
        {
            const auto& lane = arrangement.lanes()[row.lane];
            auto* label = [NSString stringWithFormat:@"Track: %@", toString(lane.name)];
            if (lane.unavailable)
                label = [label stringByAppendingFormat:@", %zu unavailable placements", lane.unavailable];
            add(label, NSAccessibilityStaticTextRole, {0, vp::gridTop + std::max(0.0, row.top),
                ArrangementView::headerWidth, vp::gridTop + std::min(arrangement.height(), row.bottom)});
        }
        for (const auto& visual : arrangement.visibleClips())
        {
            const auto& place = arrangement.lanes()[visual.lane].placements[visual.clip];
            const auto& content = arrangement.contents()[place.content];
            auto* label = [NSString stringWithFormat:@"%@, bar %llu, %u ticks%@%@", toString(content.name),
                static_cast<unsigned long long>(place.start / ArrangementView::ticksPerBar + 1), place.length,
                place.linked ? @", linked" : @"", content.empty ? @", empty" : @""];
            auto bounds = visual.bounds;
            bounds.top += vp::gridTop;
            bounds.bottom += vp::gridTop;
            add(label, NSAccessibilityStaticTextRole, bounds, arrangement.selection() == &place);
        }
        arrangementAccessibilityItems = [items copy];
        return arrangementAccessibilityItems;
    }

    NSString* selectionText() const
    {
        if (showingArrangement)
        {
            const auto tick = arrangement.cursor();
            const auto bar = tick / ArrangementView::ticksPerBar + 1;
            const auto beat = tick / ArrangementView::ticksPerBeat % 4 + 1;
            const auto* place = arrangement.selection();
            const auto selected = place ? arrangement.contents()[place->content].name : "No placement selected";
            return [NSString stringWithFormat:@"%s, bar %llu beat %llu", selected.c_str(),
                    static_cast<unsigned long long>(bar), static_cast<unsigned long long>(beat)];
        }
        return [NSString stringWithFormat:@"%zu notes selected", roll.selection().size()];
    }

private:
    static bool extendingWithShift(NSEvent* event)
    {
        return (event.modifierFlags & NSEventModifierFlagShift) != 0;
    }

    static void defer(std::function<void()> callback)
    {
        juce::MessageManager::callAsync(std::move(callback));
    }

    void detachControls()
    {
        if (surface)
            surface.owner = nullptr;
        if (actions)
            actions.owner = nullptr;
        [surface removeFromSuperview];
    }

    void configureControls(SDL_PropertiesID properties)
    {
        native.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        auto* parent = native.contentView;
        const auto tag = SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_COCOA_METAL_VIEW_TAG_NUMBER, -1);
        auto* metalView = tag >= 0 ? [parent viewWithTag:tag] : nil;
        if (!metalView)
            throw std::runtime_error("SDL did not attach its Metal surface");
        surface = [[KeysRollSurface alloc] initWithFrame:parent.bounds];
        surface.owner = this;
        surface.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [parent addSubview:surface positioned:NSWindowAbove relativeTo:metalView];
        actions = [KeysRollActions new];
        actions.owner = this;
        title = makeCaption(NSMakeRect(12, 1, 218, 24), true);
        status = makeCaption(NSMakeRect(338, 1, 160, 24), false);
        arrangementButton = makeButton(@"Arrangement", Action::arrangement, 234, 1, 100);
        zoomIn = makeButton(@"Zoom In", Action::zoomIn, 558, 1, 75);
        zoomOut = makeButton(@"Zoom Out", Action::zoomOut, 635, 1, 83);
        newPlacement = makeButton(@"New Clip", Action::newPlacement, 240, 25, 74);
        arrangementDuplicate = makeMenu(@"Duplicate placement", Action::duplicatePlacement, 316, 25, 120);
        [arrangementDuplicate addItemsWithTitles:@[@"Duplicate", @"Duplicate Linked", @"Duplicate Independent"]];
        removePlacement = makeButton(@"Delete", Action::removePlacement, 438, 25, 52);
        location = makeCaption(NSMakeRect(505, 1, 50, 24), false);
        tools = [NSSegmentedControl segmentedControlWithLabels:@[@"Pointer", @"Pencil"]
            trackingMode:NSSegmentSwitchTrackingSelectOne target:actions action:@selector(perform:)];
        tools.controlSize = NSControlSizeSmall;
        tools.frame = NSMakeRect(558, 3, 122, 21);
        tools.tag = static_cast<NSInteger>(Action::tool);
        tools.selectedSegment = 0;
        [tools setWidth:60 forSegment:0];
        [tools setWidth:60 forSegment:1];
        [tools setAccessibilityLabel:@"MIDI note tool"];
        tools.toolTip = @"Pointer (V) selects; Pencil (P) draws in empty space";
        [surface addSubview:tools];
        duplicateButton = makeButton(@"Duplicate", Action::duplicate, 746, 1, 79);
        duplicateButton.toolTip = @"Duplicate selected notes (Command-D)";
        deleteButton = makeButton(@"Delete", Action::remove, 828, 1, 66);
        deleteButton.toolTip = @"Delete selected notes (Delete)";
        projectFile = makeMenu(@"Project file", Action::projectFile, 10, 25, 113);
        [projectFile addItemsWithTitles:@[@"Project", @"New", @"Open…", @"Save", @"Save As…"]];
        makeButton(@"Tracks", Action::tracks, 128, 25, 111);
        clip = makeMenu(@"MIDI clip", Action::clip, 240, 25, 123);
        quantizeButton = makeButton(@"Quantize", Action::quantize, 368, 25, 75);
        grid = [[KeysGridField alloc] initWithFrame:NSMakeRect(443, 27, 47, 21)];
        grid.stringValue = @"240";
        grid.alignment = NSTextAlignmentCenter;
        [grid setAccessibilityLabel:@"MIDI grid ticks"];
        grid.toolTip = @"Grid step in ticks for quantize and snapping";
        [surface addSubview:grid];
        snap = [NSButton checkboxWithTitle:@"Snap" target:actions action:@selector(perform:)];
        snap.frame = NSMakeRect(685, 3, 60, 21);
        snap.tag = static_cast<NSInteger>(Action::snap);
        snap.state = NSControlStateValueOn;
        snap.toolTip = @"Snap note edits to the grid (G)";
        [surface addSubview:snap];
        undo = makeButton(@"Undo", Action::undo, 496, 25, 56);
        redo = makeButton(@"Redo", Action::redo, 553, 25, 56);
        play = makeButton(@"Preview", Action::play, 613, 25, 69);
        stop = makeButton(@"Stop", Action::stop, 683, 25, 50);
        editor = makeButton(@"Open Editor", Action::instrument, 737, 25, 82);
        makeButton(@"React UI", Action::react, 821, 25, 73);
        copyButton = makeButton(@"Copy", Action::copy, 0, 0, 54);
        cutButton = makeButton(@"Cut", Action::cut, 0, 0, 54);
        pasteButton = makeButton(@"Paste", Action::paste, 0, 0, 56);
        configureArrangementTransport();
        configureTrackRail();
        native.initialFirstResponder = surface;
        [native recalculateKeyViewLoop];
    }

    void configureArrangementTransport()
    {
        arrangementPlay = makeButton(@"Play Arrangement", Action::playArrangement, 0, 0, 116);
        arrangementStop = makeButton(@"Stop", Action::stopArrangement, 0, 0, 45);
        [arrangementStop setAccessibilityLabel:@"Stop Arrangement"];
        arrangementLoop = [NSButton checkboxWithTitle:@"Loop" target:actions action:@selector(perform:)];
        arrangementLoop.tag = static_cast<NSInteger>(Action::loopArrangement);
        arrangementLoop.toolTip = @"Enable the loop specified by start and end ticks";
        [surface addSubview:arrangementLoop];
        auto field = [&](NSString* label, NSString* value)
        {
            auto* control = [[KeysGridField alloc] initWithFrame:NSZeroRect];
            control.stringValue = value;
            control.alignment = NSTextAlignmentCenter;
            [control setAccessibilityLabel:label];
            control.toolTip = label;
            [surface addSubview:control];
            return control;
        };
        arrangementTempo = field(@"Arrangement tempo BPM", @"120");
        loopStart = field(@"Loop start tick", @"0");
        loopEnd = field(@"Loop end tick", @"3840");
        seekTick = field(@"Arrangement seek tick", @"0");
        seekTick.target = actions;
        seekTick.action = @selector(perform:);
        seekTick.tag = static_cast<NSInteger>(Action::seekArrangement);
        seekButton = makeButton(@"Seek", Action::seekArrangement, 0, 0, 51);
        [seekButton setAccessibilityLabel:@"Seek Arrangement"];
    }

    void configureTrackRail()
    {
        tracksVisible = !options.replay;
        trackRail = [[NSView alloc] initWithFrame:NSZeroRect];
        trackRail.wantsLayer = YES;
        trackRail.layer.backgroundColor = [NSColor colorWithWhite:0.15 alpha:1].CGColor;
        [surface addSubview:trackRail];

        trackList = [[NSTableView alloc] initWithFrame:NSZeroRect];
        trackList.dataSource = actions;
        trackList.delegate = actions;
        trackList.allowsEmptySelection = NO;
        trackList.usesAlternatingRowBackgroundColors = YES;
        trackList.allowsColumnReordering = NO;
        trackList.allowsColumnResizing = NO;
        [trackList setAccessibilityLabel:@"MIDI tracks"];
        for (NSString* label in @[@"Name", @"Instrument"])
        {
            auto* column = [[NSTableColumn alloc] initWithIdentifier:label];
            column.title = label;
            column.width = [label isEqualToString:@"Name"] ? 108 : 80;
            column.editable = NO;
            [trackList addTableColumn:column];
        }
        trackScroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
        trackScroll.hasVerticalScroller = YES;
        trackScroll.autohidesScrollers = YES;
        trackScroll.borderType = NSBezelBorder;
        trackScroll.documentView = trackList;
        [trackRail addSubview:trackScroll];

        addTrack = makeButton(@"Add Track", Action::addTrack, 8, 0, 198);
        changeInstrument = makeButton(@"Change Instrument", Action::changeInstrument, 8, 0, 198);
        effectButton = makeButton(@"Effects…", Action::effects, 8, 0, 198);
#if !KEYS_PLUGIN_HOSTING
        effectButton.hidden = YES;
#endif
        instrumentRecovery = makeButton(@"Retry Instrument", Action::retryInstrument, 8, 0, 198);
        instrumentStatus = makeCaption(NSZeroRect, false);
        createClipButton = makeButton(@"+ Clip", Action::createClip, 108, 0, 98);
        renameTrack = makeButton(@"Rename", Action::renameTrack, 8, 0, 94);
        deleteTrack = makeButton(@"Delete Track", Action::deleteTrack, 108, 0, 98);
        moveUp = makeButton(@"Move Up", Action::moveUp, 8, 0, 94);
        moveDown = makeButton(@"Move Down", Action::moveDown, 108, 0, 98);
        clipBars = makeMenu(@"New clip length", Action::createClip, 8, 0, 94);
        clipBars.action = nil;
        for (int bars = 1; bars <= 16; ++bars)
        {
            [clipBars addItemWithTitle:[NSString stringWithFormat:@"%d %@", bars, bars == 1 ? @"bar" : @"bars"]];
            clipBars.lastItem.tag = bars;
        }
        [clipBars selectItemWithTag:1];
        for (NSView* control in @[addTrack, changeInstrument, effectButton, instrumentRecovery, instrumentStatus,
                                createClipButton, clipBars, renameTrack, deleteTrack, moveUp, moveDown])
        {
            [control removeFromSuperview];
            [trackRail addSubview:control];
        }
    }

    void layoutTrackRail()
    {
        trackRail.hidden = !tracksVisible;
        const int bottom = height - vp::footerHeight;
        trackRail.frame = NSMakeRect(width - trackRailWidth, vp::gridTop, trackRailWidth, bottom - vp::gridTop);
        const auto railHeight = trackRail.bounds.size.height;
        addTrack.frameOrigin = NSMakePoint(8, railHeight - 27);
        changeInstrument.frameOrigin = NSMakePoint(8, railHeight - 52);
        effectButton.frameOrigin = NSMakePoint(8, railHeight - 77);
        const auto effectRow = effectButton.hidden ? 0 : 25;
        instrumentRecovery.frameOrigin = NSMakePoint(8, railHeight - 77 - effectRow);
        instrumentStatus.frame = NSMakeRect(10, railHeight - 98 - effectRow, trackRailWidth - 20, 20);
        trackScroll.frame = NSMakeRect(8, 85, trackRailWidth - 16, railHeight - 189 - effectRow);
        renameTrack.frameOrigin = NSMakePoint(8, 57);
        deleteTrack.frameOrigin = NSMakePoint(108, 57);
        moveUp.frameOrigin = NSMakePoint(8, 32);
        moveDown.frameOrigin = NSMakePoint(108, 32);
        clipBars.frameOrigin = NSMakePoint(8, 6);
        createClipButton.frameOrigin = NSMakePoint(108, 6);
        if (showingArrangement)
            arrangement.resize(rollWidth(), height - vp::gridTop - vp::footerHeight);
        else
            roll.resize(rollWidth() - vp::pitchWidth, height - vp::gridTop - vp::footerHeight - PianoRollView::velocityHeight);
        cancelDrag();
        rebuild();
        [native recalculateKeyViewLoop];
    }

    int rollWidth() const { return width - (tracksVisible ? trackRailWidth : 0); }

    NSInteger selectedTrackIndex() const
    {
        return selectedTrackRow;
    }

    void refreshInstrumentPicker(bool scan = false)
    {
        if (!instrumentPicker)
            return;
        const auto catalogue = composition.instrumentCatalogueStatus(scan);
        const bool available = catalogue.isObject();
        const bool running = bool(catalogue["running"]);
        const auto revision = static_cast<int>(catalogue["revision"]);
        const auto query = juce::String::fromUTF8(pickerSearch.stringValue.UTF8String).trim();
        if (!pickerPopulated || revision != pickerRevision || query != pickerQuery)
        {
            const auto began = trace ? vp::Clock::now() : vp::Clock::time_point{};
            const auto terms = juce::StringArray::fromTokens(query, true);
            id selection = instrumentPicker.selectedItem.representedObject;
            [instrumentPicker removeAllItems];
            auto add = [&](const juce::String& label, NSArray<NSString*>* identity)
            {
                if (!application::matchesInstrumentSearch(label, terms))
                    return;
                auto* item = [[NSMenuItem alloc] initWithTitle:nativeString(label) action:nil keyEquivalent:@""];
                item.representedObject = identity;
                [instrumentPicker.menu addItem:item];
                if ([identity isEqual:selection])
                    [instrumentPicker selectItem:item];
            };
            if (!pickingEffect)
            {
                add("Built-in Bass", @[@"bass", @""]);
                add("Built-in Drums", @[@"drums", @""]);
            }
            const auto entries = catalogue["items"];
            if (const auto* items = entries.getArray())
                for (const auto& item : *items)
                {
                    const auto format = item["format"].toString();
                    if (bool(item["instrument"]) == pickingEffect || (format != "AU" && format != "VST3"))
                        continue;
                    const auto vendor = item["vendor"].toString();
                    const auto identity = item["id"].toString();
                    if (identity.isEmpty())
                        continue;
                    add(item["name"].toString() + " · "
                        + (vendor.isEmpty() ? juce::String("Unknown vendor") : vendor) + " · " + format,
                        @[nativeString(format), nativeString(identity)]);
                }
            pickerMatches = instrumentPicker.numberOfItems;
            if (pickerMatches == 0)
                [instrumentPicker addItemWithTitle:pickingEffect ? @"No matching effects" : @"No matching instruments"];
            else if (instrumentPicker.indexOfSelectedItem < 0)
                [instrumentPicker selectItemAtIndex:0];
            instrumentPicker.enabled = pickerMatches != 0;
            pickerConfirm.enabled = instrumentPicker.selectedItem.representedObject != nil;
            pickerRevision = revision;
            pickerQuery = query;
            pickerPopulated = true;
            if (trace)
                std::printf("keysui_instrument_filter_ms=%.4f results=%ld catalogue=%d\n",
                            vp::milliseconds(began, vp::Clock::now()), static_cast<long>(pickerMatches), entries.size());
        }
        auto message = catalogue["cacheError"].toString();
        juce::String details;
        if (!available)
            message = "Hosted instruments are unavailable in this build.";
        else if (running)
            message = "Scanning plug-ins… " + catalogue["completed"].toString() + " / " + catalogue["total"].toString();
        if (const auto failures = catalogue["failures"]; failures.isArray() && failures.size() > 0)
        {
            if (message.isNotEmpty())
                message += " ";
            message += juce::String(failures.size()) + (failures.size() == 1 ? " scan failure." : " scan failures.");
            const auto first = (*failures.getArray())[0];
            auto candidate = first["candidate"].toString().fromLastOccurrenceOf("/", false, false);
            if (candidate.isEmpty())
                candidate = first["format"].toString();
            details = candidate + " · " + first["error"].toString();
        }
        if (message.isEmpty() && query.isEmpty() && pickerMatches == (pickingEffect ? 0 : 2))
            message = pickingEffect ? "No AU or VST3 effects found." : "No AU or VST3 instruments found.";
        if (message.isEmpty() && pickerMatches > 0)
            message = juce::String(pickerMatches) + (pickingEffect ? (pickerMatches == 1 ? " effect" : " effects")
                                                                 : (pickerMatches == 1 ? " instrument" : " instruments"));
        if (message.isEmpty())
            message = "Try a different name, vendor or format.";
        pickerStatus.stringValue = nativeString(message);
        pickerStatus.toolTip = nativeString(message);
        pickerDetails.stringValue = nativeString(details);
        pickerDetails.toolTip = nativeString(details);
        pickerScan.enabled = available && !running;
    }

    void chooseInstrument(bool adding, bool effect = false)
    {
        if (snapshot.busy || native.attachedSheet || (!adding && selectedTrackIndex() < 0))
            return;
        const auto epoch = snapshot.version.epoch;
        const auto track = snapshot.track;
        const auto generation = snapshot.instrumentGeneration;
        pickingEffect = effect;
        auto* alert = [NSAlert new];
        alert.messageText = effect ? @"Add Effect" : adding ? @"Add Track" : @"Change Instrument";
        if (!adding)
            alert.informativeText = nativeString(snapshot.tracks[static_cast<std::size_t>(selectedTrackIndex())].name);
        pickerConfirm = [alert addButtonWithTitle:alert.messageText];
        [alert addButtonWithTitle:@"Cancel"];
        auto* accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 406, 132)];
        pickerSearch = [[NSSearchField alloc] initWithFrame:NSMakeRect(0, 104, 406, 24)];
        pickerSearch.delegate = actions;
        pickerSearch.placeholderString = @"Search name, vendor or format";
        [pickerSearch setAccessibilityLabel:effect ? @"Search effects" : @"Search instruments"];
        [accessory addSubview:pickerSearch];
        instrumentPicker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 73, 406, 25) pullsDown:NO];
        instrumentPicker.target = actions;
        instrumentPicker.action = @selector(perform:);
        instrumentPicker.tag = static_cast<NSInteger>(Action::instrumentChoice);
        [instrumentPicker setAccessibilityLabel:effect ? @"Audio effect" : @"Software instrument"];
        [accessory addSubview:instrumentPicker];
        pickerStatus = [NSTextField labelWithString:@""];
        pickerStatus.frame = NSMakeRect(0, 50, 406, 19);
        [pickerStatus setAccessibilityLabel:@"Instrument scan status"];
        [accessory addSubview:pickerStatus];
        pickerDetails = [NSTextField labelWithString:@""];
        pickerDetails.frame = NSMakeRect(0, 27, 406, 19);
        [pickerDetails setAccessibilityLabel:@"First scan failure"];
        [accessory addSubview:pickerDetails];
        pickerScan = [NSButton buttonWithTitle:effect ? @"Scan Plug-ins" : @"Scan Instruments"
                                      target:actions action:@selector(perform:)];
        pickerScan.frame = NSMakeRect(0, 0, 142, 24);
        pickerScan.tag = static_cast<NSInteger>(Action::scanInstruments);
        [accessory addSubview:pickerScan];
        alert.accessoryView = accessory;
        pickerPopulated = false;
        refreshInstrumentPicker();
        [alert.window setInitialFirstResponder:instrumentPicker];
        __weak KeysRollActions* bridge = actions;
        [alert beginSheetModalForWindow:native completionHandler:^(NSModalResponse response) {
            auto* owner = bridge.owner;
            if (!owner)
                return;
            NSArray<NSString*>* choice = owner->instrumentPicker.selectedItem.representedObject;
            owner->instrumentPicker = nil;
            owner->pickerSearch = nil;
            owner->pickerStatus = nil;
            owner->pickerDetails = nil;
            owner->pickerScan = nil;
            owner->pickerConfirm = nil;
            if (response != NSAlertFirstButtonReturn || choice.count != 2)
                return;
            const auto format = juce::String::fromUTF8(choice[0].UTF8String);
            const auto identifier = juce::String::fromUTF8(choice[1].UTF8String);
            if (effect)
            {
                if (owner->snapshot.version.epoch == epoch)
                    owner->request("addEffect", {{"track", idValue(track)}, {"format", format}, {"identifier", identifier}});
                return;
            }
            const auto instrument = format == "bass" ? project::Instrument::bass
                : format == "drums" ? project::Instrument::drums : project::Instrument::plugin;
            if (adding)
                owner->workspaceCommand("create-track", application::CreateMidiTrack{epoch, instrument, {}, format, identifier});
            else
                owner->workspaceCommand("assign-instrument", application::AssignMidiInstrument{
                    epoch, track, generation, instrument, format, identifier});
        }];
    }

    void showEffects()
    {
        if (snapshot.busy || native.attachedSheet || selectedTrackIndex() < 0)
            return;
        effectTrack = snapshot.track;
        auto* alert = [NSAlert new];
        alert.messageText = @"Track Effects";
        alert.informativeText = nativeString(snapshot.tracks[static_cast<std::size_t>(selectedTrackIndex())].name);
        [alert addButtonWithTitle:@"Close"];
        effectAdd = [alert addButtonWithTitle:@"Add Effect"];
        effectEditor = [alert addButtonWithTitle:@"Open Editor"];
        auto* accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 420, 86)];
        effectSlots = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 56, 420, 24) pullsDown:NO];
        effectSlots.target = actions;
        effectSlots.action = @selector(perform:);
        effectSlots.tag = static_cast<NSInteger>(Action::effectSelection);
        [effectSlots setAccessibilityLabel:@"Ordered track effects"];
        [accessory addSubview:effectSlots];
        const auto button = [&](NSString* title, Action action, double x, double w)
        {
            auto* item = [NSButton buttonWithTitle:title target:actions action:@selector(perform:)];
            item.frame = NSMakeRect(x, 28, w, 24);
            item.tag = static_cast<NSInteger>(action);
            [accessory addSubview:item];
            return item;
        };
        effectBypass = button(@"Bypass", Action::effectBypass, 0, 80);
        effectUp = button(@"Move Up", Action::effectUp, 84, 81);
        effectDown = button(@"Move Down", Action::effectDown, 170, 87);
        effectRemove = button(@"Remove", Action::effectRemove, 262, 72);
        effectRetry = button(@"Retry", Action::effectRetry, 339, 77);
        effectStatus = [NSTextField labelWithString:@""];
        effectStatus.frame = NSMakeRect(0, 4, 420, 21);
        [effectStatus setAccessibilityLabel:@"Effect status"];
        [accessory addSubview:effectStatus];
        alert.accessoryView = accessory;
        refreshEffectSheet();
        __weak KeysRollActions* bridge = actions;
        [alert beginSheetModalForWindow:native completionHandler:^(NSModalResponse response) {
            auto* owner = bridge.owner;
            if (!owner)
                return;
            NSNumber* slot = owner->effectSlots.selectedItem.representedObject;
            const auto track = owner->effectTrack;
            owner->effectSlots = nil;
            if (response == NSAlertSecondButtonReturn && track == owner->snapshot.track)
                defer([bridge, track]
                {
                    if (auto* workspace = bridge.owner; workspace && workspace->snapshot.track == track)
                        workspace->chooseInstrument(false, true);
                });
            else if (response == NSAlertThirdButtonReturn && slot)
                owner->request("effectEditor", {{"track", idValue(track)},
                    {"slot", static_cast<juce::int64>(slot.longLongValue)}});
        }];
    }

    void refreshEffectSheet()
    {
        if (!effectSlots || effectSlots.menu.highlightedItem)
            return;
        const auto reply = composition.request(fields({{"version", 1}, {"action", "effectState"},
            {"epoch", idValue(snapshot.version.epoch)}, {"track", idValue(effectTrack)}}), false);
        const auto slots = reply["effects"];
        const auto* rows = slots.getArray();
        NSNumber* selected = effectSlots.selectedItem.representedObject;
        [effectSlots removeAllItems];
        if (rows)
            for (int i = 0; i < rows->size(); ++i)
            {
                const auto& row = (*rows)[i];
                const auto number = static_cast<juce::int64>(row["id"]);
                [effectSlots addItemWithTitle:nativeString(juce::String(i + 1) + ". " + row["name"].toString())];
                effectSlots.lastItem.representedObject = @(number);
                if ([selected isEqualToNumber:@(number)])
                    [effectSlots selectItem:effectSlots.lastItem];
            }
        const auto index = effectSlots.indexOfSelectedItem;
        const auto row = index >= 0 && rows ? (*rows)[static_cast<int>(index)] : juce::var{};
        if (index < 0)
            [effectSlots addItemWithTitle:@"No track effects"];
        effectSlots.enabled = index >= 0;
        effectSlotBypassed = static_cast<bool>(row["bypass"]);
        effectBypass.title = effectSlotBypassed ? @"Enable" : @"Bypass";
        effectUp.enabled = index > 0;
        effectDown.enabled = index >= 0 && index + 1 < effectSlots.numberOfItems;
        effectBypass.enabled = effectRemove.enabled = index >= 0;
        const auto status = row["status"].toString();
        effectRetry.enabled = index >= 0 && !effectSlotBypassed && status != "Preparing effect";
        effectEditor.enabled = index >= 0 && (status == "Ready" || effectSlotBypassed);
        effectAdd.enabled = !static_cast<bool>(reply["effectPending"]) && slots.size() < 4;
        const auto error = reply["effectError"].toString();
        const auto message = error.isNotEmpty() ? error
            : static_cast<bool>(reply["effectPending"]) ? juce::String("Preparing effect…") : status;
        effectStatus.stringValue = nativeString(message);
        effectStatus.toolTip = nativeString(message);
    }

    void effectCommand(const char* action, int direction = 0)
    {
        NSNumber* slot = effectSlots.selectedItem.representedObject;
        if (!slot)
            return;
        request(action, {{"track", idValue(effectTrack)}, {"slot", static_cast<juce::int64>(slot.longLongValue)},
                         {"direction", direction}, {"bypass", !effectSlotBypassed}});
    }

    void confirmTrackEdit(bool deleting)
    {
        const auto index = selectedTrackIndex();
        if (index < 0 || snapshot.busy || native.attachedSheet)
            return;
        const auto& row = snapshot.tracks[static_cast<std::size_t>(index)];
        const auto version = snapshot.version;
        const auto track = row.id;
        auto* alert = [NSAlert new];
        KeysGridField* name = nil;
        if (deleting)
        {
            alert.messageText = [NSString stringWithFormat:@"Delete “%@”?", nativeString(row.name)];
            alert.informativeText = @"The track’s clip placements and scene slots will be removed. You can undo this.";
            alert.alertStyle = NSAlertStyleWarning;
            [[alert addButtonWithTitle:@"Cancel"] setKeyEquivalent:@"\r"];
            auto* confirm = [alert addButtonWithTitle:@"Delete Track"];
            confirm.hasDestructiveAction = YES;
        }
        else
        {
            alert.messageText = @"Rename Track";
            name = [[KeysGridField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)];
            [name setAccessibilityLabel:@"Track name"];
            name.stringValue = nativeString(row.name);
            alert.accessoryView = name;
            [alert addButtonWithTitle:@"Rename"];
            [alert addButtonWithTitle:@"Cancel"];
            [alert.window setInitialFirstResponder:name];
        }
        __weak KeysRollActions* bridge = actions;
        [alert beginSheetModalForWindow:native completionHandler:^(NSModalResponse response) {
            auto* owner = bridge.owner;
            if (!owner)
                return;
            if (deleting && response == NSAlertSecondButtonReturn)
                owner->workspaceCommand("delete-track", application::EditMidiTrack{version, track,
                    application::EditMidiTrack::Delete{}});
            else if (!deleting && response == NSAlertFirstButtonReturn)
                owner->workspaceCommand("rename-track", application::EditMidiTrack{version, track,
                    application::EditMidiTrack::Rename{juce::String::fromUTF8(name.stringValue.UTF8String)}});
        }];
    }

    void syncTracks(bool rowsChanged)
    {
        const juce::ScopedValueSetter guard(syncingTrackList, true);
        if (rowsChanged)
            [trackList reloadData];
        const auto selected = std::ranges::find(snapshot.tracks, snapshot.track, &application::MidiWorkspaceTrack::id);
        selectedTrackRow = selected == snapshot.tracks.end() ? -1 : static_cast<NSInteger>(selected - snapshot.tracks.begin());
        if (selected == snapshot.tracks.end())
            [trackList deselectAll:nil];
        else
        {
            const auto index = static_cast<NSInteger>(selected - snapshot.tracks.begin());
            [trackList selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
            [trackList scrollRowToVisible:index];
        }
    }

    KeysCaption* makeCaption(NSRect frame, bool strong)
    {
        auto* caption = [[KeysCaption alloc] initWithFrame:frame];
        caption.emphasized = strong;
        [surface addSubview:caption];
        return caption;
    }

    NSButton* makeButton(NSString* text, Action action, int x, int y, int width)
    {
        auto* button = [NSButton buttonWithTitle:text target:actions action:@selector(perform:)];
        button.frame = NSMakeRect(x, y, width, 24);
        button.tag = static_cast<NSInteger>(action);
        button.controlSize = NSControlSizeSmall;
        [button setAccessibilityLabel:text];
        [surface addSubview:button];
        return button;
    }

    NSPopUpButton* makeMenu(NSString* label, Action action, int x, int y, int width)
    {
        auto* button = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(x, y, width, 24) pullsDown:NO];
        button.target = actions;
        button.action = @selector(perform:);
        button.tag = static_cast<NSInteger>(action);
        button.controlSize = NSControlSizeSmall;
        [button setAccessibilityLabel:label];
        [surface addSubview:button];
        return button;
    }

    static void fillMenu(NSPopUpButton* menu, NSString* empty, const auto& entries, auto id)
    {
        [menu removeAllItems];
        [menu addItemWithTitle:empty];
        [menu itemAtIndex:0].enabled = NO;
        NSInteger selected = 0;
        for (const auto& entry : entries)
        {
            // NSPopUpButton coalesces identical titles. Insert each identity
            // independently, including two clips with the same display name.
            auto* item = [[NSMenuItem alloc] initWithTitle:nativeString(entry.name) action:nil keyEquivalent:@""];
            [menu.menu addItem:item];
            if (entry.placement == id)
                selected = menu.numberOfItems - 1;
        }
        [menu selectItemAtIndex:selected];
        menu.enabled = !entries.empty();
    }

    void refresh(const project::MidiEditResult* edit = nullptr)
    {
        if (showingArrangement)
            refreshArrangement();
        if (snapshot.version == composition.workspaceVersion())
            return;
        const auto begin = vp::Clock::now();
        const auto previous = snapshot.clip ? snapshot.clip->target : project::MidiEditTarget{};
        const auto previousEpoch = snapshot.version.epoch;
        const auto previousOffset = snapshot.offset;
        const auto previousLength = snapshot.playLength;
        const auto previousPlacement = snapshot.placement;
        auto next = composition.workspaceSnapshot();
        const bool rowsChanged = next.tracks != snapshot.tracks;
        const bool trackChanged = next.track != snapshot.track;
        const bool clipsChanged = next.clips != snapshot.clips;
        snapshot = std::move(next);
        if (showingArrangement && (previousPlacement != snapshot.placement || snapshot.placement == project::PlacementId{}))
            if (arrangement.focus(snapshot.placement))
                paintArrangement();
        const auto target = snapshot.clip ? snapshot.clip->target : project::MidiEditTarget{};
        if (snapshot.busy || trackChanged || snapshot.version.epoch != previousEpoch || snapshot.offset != previousOffset || snapshot.playLength != previousLength
            || target.instance != previous.instance || target.content != previous.content || target.revision != previous.revision)
            cancelDrag();
        std::optional<project::AllocatedMidiNoteIds> allocated;
        if (edit && edit->target && snapshot.version.epoch == previousEpoch
            && edit->target->instance == target.instance && edit->target->content == target.content
            && edit->target->revision == target.revision)
            allocated = edit->allocatedNotes;
        const auto bindAt = trace ? vp::Clock::now() : begin;
        const bool rebound = !showingArrangement && roll.bind(snapshot, allocated);
        const auto boundAt = trace ? vp::Clock::now() : begin;
        if (rebound)
            rebuild();
        const auto listAt = trace ? vp::Clock::now() : begin;
        if (rowsChanged || trackChanged)
            syncTracks(rowsChanged);
        if (clipsChanged || trackChanged || previousPlacement != snapshot.placement || snapshot.version.epoch != previousEpoch)
            fillMenu(clip, @"Choose clip", snapshot.clips, snapshot.placement);
        if (trace && (rowsChanged || trackChanged || previous.instance != target.instance))
            std::printf("keysui_track_refresh_ms=%.4f roll_bind_ms=%.4f rebound=%d rows=%zu\n",
                        vp::milliseconds(listAt, vp::Clock::now()), vp::milliseconds(bindAt, boundAt),
                        rebound, snapshot.tracks.size());
        title.text = nativeString(snapshot.title + (snapshot.dirty ? " •" : "") + "  |  MIDI Project");
        if (snapshot.version.epoch != previousEpoch)
        {
            transportCue.reset();
            seekTick.stringValue = @"0";
        }
        updateLocation();
        if (snapshot.fileError.isNotEmpty())
            setStatus(snapshot.fileError);
        else if (!snapshot.clip)
            setStatus(snapshot.track == project::TrackId{} ? "Add a MIDI track." : "Create or choose a clip.");
        if (trace)
        {
            const auto count = snapshot.clip
                ? std::get<project::MidiSource>(*snapshot.clip->revision->data).notes.size() : 0;
            std::printf("keysui_snapshot_ms=%.4f notes=%zu revision=%d\n",
                        vp::milliseconds(begin, vp::Clock::now()), count, snapshot.version.revision);
        }
        updateButtons();
        refreshEffectSheet();
        dirty = true;
    }

    void updateButtons()
    {
        const bool active = playback.playing;
        projectFile.enabled = !snapshot.busy;
        arrangementPlay.enabled = !snapshot.busy && !arrangementPlayback.playing && !snapshot.tracks.empty();
        arrangementStop.enabled = arrangementPlayback.playing;
        seekTick.enabled = seekButton.enabled = !snapshot.busy && !snapshot.tracks.empty();
        arrangementTempo.enabled = arrangementLoop.enabled = !snapshot.busy && !arrangementPlayback.playing;
        loopStart.enabled = loopEnd.enabled = arrangementLoop.enabled && arrangementLoop.state == NSControlStateValueOn;
        play.enabled = snapshot.clip.has_value() && !snapshot.busy && !active;
        stop.enabled = active;
        quantizeButton.enabled = !snapshot.busy && roll.selection().size() != 0;
        duplicateButton.enabled = deleteButton.enabled = quantizeButton.enabled;
        copyButton.enabled = cutButton.enabled = quantizeButton.enabled;
        pasteButton.enabled = !snapshot.busy && snapshot.clip.has_value() && snapshot.hasClipboard;
        newPlacement.enabled = !snapshot.busy && (arrangement.selectedTrack() != project::TrackId{}
                                                     || snapshot.track != project::TrackId{});
        removePlacement.enabled = arrangementDuplicate.enabled = !snapshot.busy && arrangement.selection() != nullptr;
        undo.enabled = snapshot.canUndo && !snapshot.busy;
        redo.enabled = snapshot.canRedo && !snapshot.busy;
        editor.enabled = snapshot.hasInstrument && !snapshot.busy;
        trackList.enabled = addTrack.enabled = !snapshot.busy;
        clip.enabled = !snapshot.busy && !snapshot.clips.empty();
        createClipButton.enabled = clipBars.enabled = !snapshot.busy && snapshot.track != project::TrackId{};
        const auto selected = selectedTrackIndex();
        renameTrack.enabled = !snapshot.busy && selected >= 0;
        deleteTrack.enabled = renameTrack.enabled && !active;
        moveUp.enabled = renameTrack.enabled && selected > 0;
        moveDown.enabled = renameTrack.enabled && selected + 1 < trackCount();
        changeInstrument.enabled = renameTrack.enabled && !active;
        effectButton.enabled = renameTrack.enabled;
        instrumentRecovery.hidden = !snapshot.canRetryInstrument && !snapshot.canCancelInstrument;
        instrumentRecovery.enabled = !snapshot.busy && !active;
        instrumentRecovery.title = snapshot.canCancelInstrument ? @"Cancel Replacement" : @"Retry Instrument";
        [instrumentRecovery setAccessibilityLabel:instrumentRecovery.title];
        instrumentRecovery.tag = static_cast<NSInteger>(
            snapshot.canCancelInstrument ? Action::cancelInstrument : Action::retryInstrument);
        auto message = snapshot.instrumentError;
        if (snapshot.instrumentLoading)
            message = snapshot.requestedInstrument.isEmpty() ? "Preparing instrument…" : "Preparing " + snapshot.requestedInstrument;
        instrumentStatus.text = nativeString(message);
        instrumentStatus.toolTip = nativeString(message);
    }

    void timerCallback() override
    {
        @autoreleasepool
        {
            if (failed)
                return;
            try { tick(); }
            catch (const std::exception& error)
            {
                failed = true;
                std::fprintf(stderr, "KeysUI rendering: %s\n", error.what());
                defer(showReact);
            }
        }
    }

    void tick()
    {
        if (instrumentPicker && vp::Clock::now() >= nextCataloguePoll)
        {
            nextCataloguePoll = vp::Clock::now() + 250ms;
            if (!instrumentPicker.menu.highlightedItem)
                refreshInstrumentPicker();
        }
        SDL_Event event;
        for (int i = 0; i < 128 && SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) == 1; ++i)
        {
            switch (event.type)
            {
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED: defer(quit); break;
                case SDL_EVENT_WINDOW_RESIZED:
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: resize(); break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: cancelDrag(); break;
                case SDL_EVENT_WINDOW_EXPOSED:
                case SDL_EVENT_WINDOW_RESTORED:
                case SDL_EVENT_WINDOW_FOCUS_GAINED: dirty = true; break;
                default: break;
            }
        }
        const bool key = native.keyWindow;
        if (key != wasKey)
        {
            if (!key)
                cancelDrag();
            wasKey = key;
            dirty = true;
        }
        const bool focus = native.firstResponder == surface;
        if (focus != gridFocused)
        {
            if (!focus)
                cancelDrag();
            gridFocused = focus;
            dirty = true;
        }
        refresh();
        const auto current = composition.workspacePlayback();
        if (current != playback)
        {
            if (trace && current.playing != playback.playing)
                std::printf("keysui_preview=%d tick=%u\n", current.playing, current.tick);
            const bool previousPlaying = playback.playing;
            playback = current;
            dirty = dirty || !showingArrangement || current.playing != previousPlaying;
            updateButtons();
            updateLocation();
        }
        const auto nextArrangement = composition.arrangementPlayback();
        if (nextArrangement != arrangementPlayback)
        {
            if (trace && nextArrangement.playing != arrangementPlayback.playing)
                std::printf("keysui_arrangement_playing=%d tick=%u\n", nextArrangement.playing, nextArrangement.tick);
            if (nextArrangement.status != arrangementPlayback.status)
                setStatus(nextArrangement.status);
            arrangementPlayback = nextArrangement;
            dirty = dirty || showingArrangement;
            updateLocation();
            updateButtons();
        }
        if (trace && (current.playing || arrangementPlayback.playing) && (++playSamples % 15) == 0)
        {
            const auto usage = audio();
            std::printf("keysui_play_tick=%u audio_cpu=%.5f rate=%u frames=%u\n",
                        arrangementPlayback.playing ? arrangementPlayback.tick : current.tick, usage.load, usage.rate, usage.frames);
        }
        if (completion && renderer.isComplete(completion))
        {
            std::printf("keysui_submit_to_observed_gpu_ms=%.4f\n", vp::milliseconds(fenceStart, vp::Clock::now()));
            renderer.releaseFence(completion);
            completion = nullptr;
        }
        if (options.replay && submitted != 0 && !baseDirty && !selectionDirty && inputAt == vp::Clock::time_point{})
            replayFrame();
        const bool visible = native.visible && !native.miniaturized
            && (native.occlusionState & NSWindowOcclusionStateVisible);
        if (options.replay && !reportedFirstFrameWait && submitted == 0 && vp::Clock::now() - createdAt > 2s)
        {
            reportedFirstFrameWait = true;
            std::printf("keysui_first_frame_wait visible=%d miniaturized=%d occlusion_visible=%d dirty=%d deferred=%zu\n",
                        native.visible, native.miniaturized, visible, dirty, deferred);
        }
        if (dirty && visible)
            render();
    }

    void replayFrame()
    {
        if (options.replayPlacements)
        {
            replayPlacementEdits();
            return;
        }
        if (options.replayArrangement)
        {
            replayArrangement();
            return;
        }
        constexpr int perPhase = 90;
        if (step == 0)
        {
            if (!snapshot.clip)
                throw std::runtime_error("The KeysUI replay requires a real MIDI clip");
            request("play");
            std::printf("keysui_replay_preview_started=%d\n", composition.workspacePlayback().playing);
        }
        if (options.replayEdits)
        {
            replayNoteEdits(perPhase);
            return;
        }
        if (step >= perPhase * vp::replayPhases)
        {
            request("stop");
            std::printf("keysui_replay_complete=%d preview_stopped=%d\n", step,
                        !composition.workspacePlayback().playing);
            stopTimer();
            defer(quit);
            return;
        }

        const auto phase = static_cast<vp::ReplayPhase>(step / perPhase);
        const auto input = vp::replayInput(phase, step % perPhase, perPhase, roll.transform(), roll.notes());
        ++step;
        markInput(vp::phaseName(phase).data());
        switch (phase)
        {
            case vp::ReplayPhase::scroll: roll.scroll(input.point); rebuild(); break;
            case vp::ReplayPhase::zoom: roll.zoom(input.point, input.horizontal, input.vertical); rebuild(); break;
            case vp::ReplayPhase::select: roll.click(input.point, input.extend); selectionChanged(); break;
            case vp::ReplayPhase::marquee:
                box = vp::between(input.point, input.end);
                roll.marquee(*box, input.extend);
                selectionChanged();
                break;
            case vp::ReplayPhase::playhead:
                box.reset();
                // The running production preview supplies position. This phase
                // submits the latest readback without substituting replay ticks.
                dirty = true;
                break;
        }
    }

    void replayNoteEdits(int perGesture)
    {
        const auto phase = step / (perGesture + 1);
        const auto frame = step % (perGesture + 1);
        if (phase == 2)
        {
            request("stop");
            const auto stopped = !composition.workspacePlayback().playing;
            request("new", {{"discard", true}});
            std::printf("keysui_edit_replay_complete=%d preview_stopped=%d discarded=%d\n", step, stopped, !snapshot.dirty);
            stopTimer();
            defer(quit);
            return;
        }
        if (frame == 0)
        {
            const auto& v = roll.transform();
            const auto& notes = roll.notes();
            const vp::VisibleNote* anchor = nullptr;
            for (const auto& note : notes)
                if (note.bounds.left > v.width * 0.3 && note.bounds.right < v.width * 0.7
                    && note.bounds.right - note.bounds.left > 5
                    && (anchor == nullptr || note.bounds.right > anchor->bounds.right))
                    anchor = &note;
            if (!anchor)
                throw std::runtime_error("Edit replay needs a visible note with both edges");
            const auto centre = (anchor->bounds.left + anchor->bounds.right) / 2;
            editReplayAnchor = {phase == 0 ? centre : anchor->bounds.right - 0.25,
                                (anchor->bounds.top + anchor->bounds.bottom) / 2};
            roll.marquee({v.width * 0.25, 0, v.width * 0.75, v.height}, false);
            if (!roll.pressNote(editReplayAnchor, false, 1) || !roll.hasNoteDrag())
                throw std::runtime_error("Edit replay could not arm a note gesture");
            selectionChanged();
        }
        const double dx = -6.0 - (frame % 13);
        const vp::Point next{editReplayAnchor.x + dx, editReplayAnchor.y};
        ++step;
        if (frame == perGesture)
        {
            finishDraft(next);
            return;
        }
        markInput(phase == 0 ? "move-draft" : "resize-draft");
        roll.updateNoteDrag(next);
        dirty = true;
    }

    void resize()
    {
        int w = 0, h = 0;
        sdlRequire(SDL_GetWindowSize(sdl.get(), &w, &h), "Read KeysUI window size");
        const auto scale = SDL_GetWindowPixelDensity(sdl.get());
        if (!std::isfinite(scale) || scale <= 0)
            return;
        const auto bucket = std::clamp(static_cast<int>(std::ceil(scale)), 1, 4);
        if (w <= vp::pitchWidth || h <= vp::gridTop + vp::footerHeight || (w == width && h == height && bucket == density))
            return;
        width = w;
        height = h;
        density = bucket;
        renderer.updateText(density);
        arrangementPlay.frame = NSMakeRect(width - 386, height - 28, 116, 24);
        arrangementStop.frame = NSMakeRect(width - 270, height - 28, 45, 24);
        arrangementTempo.frame = NSMakeRect(width - 221, height - 25, 43, 21);
        arrangementLoop.frame = NSMakeRect(width - 174, height - 27, 55, 23);
        loopStart.frame = NSMakeRect(width - 117, height - 25, 52, 21);
        loopEnd.frame = NSMakeRect(width - 62, height - 25, 54, 21);
        seekTick.frame = NSMakeRect(width - 515, height - 25, 71, 21);
        seekButton.frame = NSMakeRect(width - 441, height - 28, 51, 24);
        copyButton.frame = NSMakeRect(182, height - 28, 54, 24);
        cutButton.frame = NSMakeRect(241, height - 28, 54, 24);
        pasteButton.frame = NSMakeRect(300, height - 28, 56, 24);
        layoutTrackRail();
    }

    void displayMode()
    {
        arrangementButton.title = showingArrangement ? @"Piano Roll" : @"Arrangement";
        [arrangementButton setAccessibilityLabel:arrangementButton.title];
        arrangementAccessibilityItems = nil;
        for (NSView* control in @[tools, snap, duplicateButton, deleteButton, quantizeButton,
                                  grid, copyButton, cutButton, pasteButton, clip])
            control.hidden = showingArrangement;
        zoomIn.hidden = zoomOut.hidden = newPlacement.hidden = removePlacement.hidden =
            arrangementDuplicate.hidden = !showingArrangement;
        snap.hidden = grid.hidden = NO;
        snap.frameOrigin = showingArrangement ? NSMakePoint(723, 3) : NSMakePoint(685, 3);
        grid.frameOrigin = showingArrangement ? NSMakePoint(789, 3) : NSMakePoint(443, 27);
        [grid setAccessibilityLabel:showingArrangement ? @"Placement snap grid ticks" : @"MIDI grid ticks"];
        snap.toolTip = showingArrangement ? @"Snap placement edits to the grid (G)" : @"Snap note edits to the grid (G)";
        grid.toolTip = showingArrangement ? @"Placement grid step in ticks" : @"Grid step in ticks for quantize and snapping";
        if (showingArrangement)
            refreshArrangement();
        else
            roll.bind(snapshot);
        updateLocation();
        layoutTrackRail();
        [native makeFirstResponder:surface];
        NSAccessibilityPostNotification(surface, NSAccessibilityLayoutChangedNotification);
    }

    void refreshArrangement()
    {
        if (arrangement.version() == composition.arrangementVersion())
            return;
        const auto start = vp::Clock::now();
        auto next = composition.arrangementSnapshot();
        const auto projected = vp::Clock::now();
        arrangement.bind(std::move(next));
        const auto indexed = vp::Clock::now();
        paintArrangement();
        if (trace)
            std::printf("keysui_arrangement_projection_ms=%.4f index_ms=%.4f lanes=%zu visible=%zu\n",
                vp::milliseconds(start, projected), vp::milliseconds(projected, indexed),
                arrangement.lanes().size(), arrangement.visibleClips().size());
    }

    static std::optional<std::uint32_t> readTicks(NSTextField* field)
    {
        const std::string_view value(field.stringValue.UTF8String ?: "");
        std::uint32_t ticks = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), ticks);
        return error == std::errc{} && end == value.data() + value.size() ? std::optional{ticks} : std::nullopt;
    }

    std::uint64_t arrangementCue() const noexcept
    {
        if (transportCue)
            return *transportCue;
        return arrangement.version().epoch == snapshot.version.epoch ? arrangement.cursor() : 0;
    }

    void updateLocation()
    {
        const auto tick = arrangementPlayback.playing ? arrangementPlayback.tick
            : playback.playing && !showingArrangement ? playback.tick : arrangementCue();
        const auto beat = tick / ArrangementView::ticksPerBeat;
        location.text = [NSString stringWithFormat:@"%llu . %llu",
            static_cast<unsigned long long>(beat / 4 + 1), static_cast<unsigned long long>(beat % 4 + 1)];
    }

    void seekTo(std::uint32_t tick)
    {
        const auto result = composition.seekArrangement(snapshot.version.epoch, tick);
        if (result.wasOk())
        {
            transportCue = tick;
            seekTick.stringValue = [NSString stringWithFormat:@"%u", tick];
            updateLocation();
            dirty = true;
        }
        setStatus(result.getErrorMessage());
    }

    void playArrangement()
    {
        if (arrangementPlayback.playing)
            return;
        const auto tempo = readTicks(arrangementTempo);
        const auto cue = arrangementCue();
        if (!tempo || *tempo < 40 || *tempo > 240 || cue > UINT32_MAX)
        {
            setStatus("Choose a project tempo from 40 to 240 BPM and a valid cursor position");
            return;
        }
        application::PlayArrangement command{snapshot.version.epoch, static_cast<std::uint32_t>(cue), *tempo, {}};
        if (arrangementLoop.state == NSControlStateValueOn)
        {
            const auto begin = readTicks(loopStart), end = readTicks(loopEnd);
            if (!begin || !end || *begin >= *end)
            {
                setStatus("Enter the loop start and end in ticks");
                return;
            }
            command.loop = std::pair{*begin, *end};
        }
        application::ArrangementStartTimings timing;
        const auto result = composition.execute(command, trace ? &timing : nullptr);
        if (trace && result.wasOk())
            std::printf("keysui_arrangement_prepare_ms=%.4f attach_ms=%.4f\n", timing.preparationMs, timing.attachmentMs);
        if (result.failed())
            setStatus(result.getErrorMessage());
        [native makeFirstResponder:surface];
    }

    bool selectTimelineTarget()
    {
        if (snapshot.busy)
            return false;
        const auto result = arrangement.selection()
            ? composition.selectArrangementPlacement(snapshot.version.epoch, arrangement.selection()->id)
            : composition.execute(application::SelectMidiTrackClip{snapshot.version.epoch,
                arrangement.selectedTrack() == project::TrackId{} ? snapshot.track : arrangement.selectedTrack(), {}});
        if (result.failed())
        {
            setStatus(result.getErrorMessage());
            return false;
        }
        transportCue.reset();
        refresh();
        return true;
    }

    void openSelectedPlacement()
    {
        if (arrangement.selection() && selectTimelineTarget())
        {
            showingArrangement = false;
            displayMode();
        }
    }

    vp::Point arrangementPoint(NSEvent* event) const
    {
        const auto position = [surface convertPoint:event.locationInWindow fromView:nil];
        return {position.x, position.y - vp::gridTop};
    }

    bool placementCommand(const auto& command)
    {
        markInput("placement-command");
        const auto elapsed = vp::Clock::now();
        const auto result = composition.execute(command);
        const auto committed = vp::Clock::now();
        refresh();
        if (trace)
            std::printf("keysui_placement_owner_ms=%.4f refresh_ms=%.4f ok=%d\n",
                        vp::milliseconds(elapsed, committed), vp::milliseconds(committed, vp::Clock::now()), result.wasOk());
        setStatus(result.wasOk() ? "Placement updated." : result.getErrorMessage());
        [native makeFirstResponder:surface];
        return result.wasOk();
    }

    void createPlacement()
    {
        const auto lane = arrangement.selectedTrack() == project::TrackId{} ? snapshot.track : arrangement.selectedTrack();
        placementCommand(application::CreateArrangementClip{snapshot.version.epoch, lane, arrangement.cursor(),
            static_cast<std::uint32_t>(clipBars.selectedTag), dragGrid(), {}});
    }

    void editSelectedPlacement(decltype(application::EditArrangementClip::operation) operation)
    {
        if (const auto* placement = arrangement.selection())
            if (const auto target = composition.arrangementTarget(placement->id))
            {
                placementCommand(application::EditArrangementClip{snapshot.version.epoch, *target, dragGrid(), operation});
                return;
            }
        setStatus("Select a placement.");
    }

    void movePlacementWithKey(int time, int lane)
    {
        if (const auto* picked = arrangement.selection())
        {
            const auto track = lane == 0 ? arrangement.selectedTrack() : arrangement.adjacentMidiTrack(lane);
            const auto tick = std::int64_t{picked->start} + time * std::int64_t{dragGrid()};
            if (tick < 0 || track == project::TrackId{})
            {
                setStatus("Placement has reached the timeline boundary.");
                return;
            }
            editSelectedPlacement(application::EditArrangementClip::Move{track, static_cast<std::uint64_t>(tick)});
        }
    }

    void updatePlacementDrag(vp::Point at)
    {
        if (!placementDrag)
            return;
        auto& drag = *placementDrag;
        if (!drag.operation && std::hypot(at.x - drag.anchor.x, at.y - drag.anchor.y) < 3)
            return;
        markInput("arrangement-draft");
        dirty = true;
        const auto delta = static_cast<std::int64_t>(arrangement.toTick(std::clamp(at.x, ArrangementView::headerWidth, arrangement.width())))
                         - static_cast<std::int64_t>(arrangement.toTick(drag.anchor.x));
        auto tick = std::int64_t{drag.target.start} + delta;
        if (drag.edge == PlacementDrag::Edge::right)
            tick += drag.target.length;
        if (tick < 0)
            tick = 0;
        if (drag.edge != PlacementDrag::Edge::body)
            drag.operation = application::EditArrangementClip::Trim{drag.edge == PlacementDrag::Edge::left,
                static_cast<std::uint64_t>(tick)};
        else if (const auto track = arrangement.trackAt(at.y); track != project::TrackId{})
            drag.operation = application::EditArrangementClip::Move{track, static_cast<std::uint64_t>(tick)};
        else
            drag.operation.reset();
    }

    std::optional<vp::Rect> placementGhost() const
    {
        if (!placementDrag || !placementDrag->operation)
            return {};
        const auto& drag = *placementDrag;
        const auto gridStep = dragGrid();
        const auto snap = [gridStep](auto tick) { return (tick + gridStep / 2) / gridStep * gridStep; };
        auto start = std::uint64_t{drag.target.start};
        auto end = start + drag.target.length;
        auto y = drag.sourceTop;
        if (const auto* move = std::get_if<application::EditArrangementClip::Move>(&*drag.operation))
        {
            start = snap(move->tick);
            end = start + drag.target.length;
            if (move->track != drag.target.track)
                for (const auto& lane : arrangement.visibleLanes())
                    if (arrangement.lanes()[lane.lane].id == move->track)
                    {
                        y = lane.top + ArrangementView::laneHeader;
                        break;
                    }
        }
        else if (const auto* trim = std::get_if<application::EditArrangementClip::Trim>(&*drag.operation))
        {
            if (trim->left)
                start = snap(trim->tick);
            else
                end = snap(trim->tick);
        }
        const vp::Rect box{std::max(ArrangementView::headerWidth, arrangement.toX(start)),
            vp::gridTop + std::max(0.0, y), std::min(arrangement.width(), arrangement.toX(end)),
            vp::gridTop + std::min(arrangement.height(), y + ArrangementView::strip - 2)};
        return box.left < box.right && box.top < box.bottom ? std::optional{box} : std::nullopt;
    }

    void arrangementZoom(double factor)
    {
        markInput("arrangement-zoom");
        const auto x = arrangement.toX(arrangement.cursor());
        arrangement.zoom(x >= ArrangementView::headerWidth && x < arrangement.width()
                             ? x : (ArrangementView::headerWidth + arrangement.width()) / 2, factor);
        paintArrangement();
        [native makeFirstResponder:surface];
    }

    bool arrangementKey(unichar keyCode, NSEvent* event)
    {
        if (event.modifierFlags & NSEventModifierFlagCommand)
        {
            switch (keyCode)
            {
                case 'n': changeProject(Composition::ProjectChange::create); return true;
                case 'o': changeProject(Composition::ProjectChange::open); return true;
                case 's': request(extendingWithShift(event) ? "saveAs" : "save"); return true;
                case 'z': request(extendingWithShift(event) ? "redo" : "undo"); return true;
                case 'd': if (!event.isARepeat)
                    editSelectedPlacement(application::EditArrangementClip::Duplicate{extendingWithShift(event)});
                    return true;
                default: return false;
            }
        }
        if (event.modifierFlags & NSEventModifierFlagOption)
        {
            switch (keyCode)
            {
                case NSLeftArrowFunctionKey: movePlacementWithKey(-1, 0); return true;
                case NSRightArrowFunctionKey: movePlacementWithKey(1, 0); return true;
                case NSUpArrowFunctionKey: movePlacementWithKey(0, -1); return true;
                case NSDownArrowFunctionKey: movePlacementWithKey(0, 1); return true;
                default: break;
            }
        }
        switch (keyCode)
        {
            case NSTabCharacter:
            case NSBackTabCharacter:
                if (extendingWithShift(event))
                    [native selectPreviousKeyView:surface];
                else
                    [native selectNextKeyView:surface];
                return true;
            case 27:
                if (cancelDrag())
                    return true;
                markInput("arrangement-select");
                arrangement.clearSelection();
                selectTimelineTarget();
                arrangementSelection();
                return true;
            case ' ':
                if (!event.isARepeat)
                {
                    if (arrangementPlayback.playing)
                        composition.stopArrangement();
                    else
                        playArrangement();
                }
                return true;
            case NSCarriageReturnCharacter:
            case NSEnterCharacter: openSelectedPlacement(); return true;
            case 'c': if (!event.isARepeat) createPlacement(); return true;
            case 'g': snap.state = snap.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
                      return true;
            case NSDeleteCharacter:
            case NSBackspaceCharacter:
            case NSDeleteFunctionKey: if (!event.isARepeat) editSelectedPlacement(application::EditArrangementClip::Remove{});
                                      return true;
            case 'n':
                if (arrangement.adjacent(extendingWithShift(event) ? -1 : 1))
                {
                    markInput("arrangement-select");
                    selectTimelineTarget();
                    paintArrangement();
                }
                return true;
            case '+':
            case '=': arrangementZoom(1.25); return true;
            case '-': arrangementZoom(0.8); return true;
            case NSLeftArrowFunctionKey: arrangement.scroll(-96, 0); break;
            case NSRightArrowFunctionKey: arrangement.scroll(96, 0); break;
            case NSUpArrowFunctionKey: arrangement.scroll(0, -44); break;
            case NSDownArrowFunctionKey: arrangement.scroll(0, 44); break;
            case NSPageUpFunctionKey: arrangement.scroll(0, -arrangement.height()); break;
            case NSPageDownFunctionKey: arrangement.scroll(0, arrangement.height()); break;
            default: return false;
        }
        markInput("arrangement-scroll");
        paintArrangement();
        return true;
    }

    void replayPlacementEdits()
    {
        constexpr int drafts = 90, edits = 40;
        if (step == 0)
        {
            const auto visible = std::ranges::find_if(arrangement.visibleClips(), [&](const auto& item) {
                return item.lane == 1 && arrangement.lanes()[item.lane].placements[item.clip].length <= 192;
            });
            if (visible == arrangement.visibleClips().end())
                throw std::runtime_error("Placement replay requires the measured dense timeline fixture");
            const vp::Point at{(visible->bounds.left + visible->bounds.right) / 2,
                               (visible->bounds.top + visible->bounds.bottom) / 2};
            arrangement.click(at);
            const auto target = composition.arrangementTarget(arrangement.selection()->id);
            if (!target)
                throw std::runtime_error("Could not resolve replay placement");
            replayPlacement = target->placement;
            replayPlacementStart = target->start;
            placementDrag = PlacementDrag{*target, snapshot.version.epoch, at, visible->bounds.top,
                                          PlacementDrag::Edge::body, {}};
        }
        if (step < drafts)
        {
            const auto d = ++step % 11;
            const auto at = placementDrag->anchor;
            updatePlacementDrag({at.x + 4 + d * 2, at.y});
            return;
        }
        cancelDrag();
        if (step < drafts + edits)
        {
            const auto target = composition.arrangementTarget(replayPlacement);
            const auto dest = replayPlacementStart + (++step % 2 ? 48 : 0);
            if (!target || !placementCommand(application::EditArrangementClip{snapshot.version.epoch, *target, 1,
                    application::EditArrangementClip::Move{target->track, dest}}))
                throw std::runtime_error("Placement replay edit was rejected");
            return;
        }
        request("new", {{"discard", true}});
        std::printf("keysui_placement_replay_complete=%d discarded=%d\n", step, !snapshot.dirty);
        stopTimer();
        defer(quit);
    }

    void replayArrangement()
    {
        constexpr int samples = 90;
        if (step == 4 * samples)
        {
            std::printf("keysui_arrangement_replay_complete=%d dirty=%d peak_visible=%zu geometry_gpu_capacity_bytes=%zu\n",
                        step, snapshot.dirty, peakArrangementVisible, renderer.geometryBufferCapacityBytes());
            stopTimer();
            defer(quit);
            return;
        }
        const auto phase = step / samples;
        const auto direction = (step / 15) % 2 == 0 ? 1 : -1;
        ++step;
        if (phase == 3)
        {
            markInput("arrangement-select");
            const auto& visible = arrangement.visibleClips();
            if (!visible.empty())
            {
                const auto& bounds = visible[static_cast<std::size_t>(step) % visible.size()].bounds;
                arrangement.click({(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2});
            }
            arrangementSelection();
            return;
        }
        if (phase == 2)
        {
            markInput("arrangement-zoom");
            arrangement.zoom((ArrangementView::headerWidth + arrangement.width()) / 2, direction > 0 ? 1.06 : 1 / 1.06);
        }
        else
        {
            markInput(phase == 0 ? "arrangement-scroll-x" : "arrangement-scroll-y");
            arrangement.scroll(phase == 0 ? direction * 37 : 0, phase == 1 ? direction * 33 : 0);
        }
        paintArrangement();
    }

    void paintArrangement()
    {
        peakArrangementVisible = std::max(peakArrangementVisible, arrangement.visibleClips().size());
        const auto edge = ArrangementView::headerWidth;
        const auto right = arrangement.width();
        const auto bottom = vp::gridTop + arrangement.height();
        base.clear();
        const auto rect = [&](vp::Rect r, std::uint32_t rgb) { renderer.rect(base, r, rgb); };
        const auto text = [&](double x, double y, std::string_view label, double available, std::uint32_t rgb)
        {
            // Leave room for the atlas glyph quad at the right edge.
            const auto& atlas = renderer.glyphAtlas();
            double advance = vp::TextAtlas::cell;
            std::size_t length = 0;
            for (const unsigned char ch : label)
            {
                advance += atlas.glyphs[ch >= 32 && ch <= 126 ? ch - 32 : '?' - 32].advance;
                if (advance > available)
                    break;
                ++length;
            }
            renderer.text(base, {x, y}, label.substr(0, length), rgb);
        };
        rect({0, 0, double(width), vp::toolbarHeight}, vp::panel);
        rect({0, vp::toolbarHeight, right, vp::gridTop}, vp::panel);
        rect({0, vp::gridTop, right, bottom}, vp::canvas);
        rect({0, bottom, double(width), double(height)}, vp::panel);
        text(9, vp::toolbarHeight + 1, "Tracks", edge - 9, vp::secondary);

        for (const auto& row : arrangement.visibleLanes())
        {
            const auto& lane = arrangement.lanes()[row.lane];
            const auto top = std::max(vp::gridTop, vp::gridTop + row.top);
            const auto end = std::min(bottom, vp::gridTop + row.bottom);
            rect({0, top, right, end}, row.lane % 2 == 0 ? 0x24282d : 0x292d32);
            rect({0, top, edge, end}, 0x30343b);
            rect({0, end - 1, right, end}, vp::line);
            const auto y = vp::gridTop + row.top + 3;
            if (y >= vp::gridTop && y + vp::TextAtlas::cell <= bottom)
                text(10, y, lane.name.empty() ? "Untitled track" : lane.name, edge - 10, vp::ink);
            const auto detail = y + 16;
            if (lane.unavailable && detail >= vp::gridTop && detail + vp::TextAtlas::cell <= bottom)
                text(10, detail, std::to_string(lane.unavailable) + " unavailable", edge - 10, 0xe8a577);
        }
        const double barWidth = ArrangementView::ticksPerBar * arrangement.pixelsPerTick();
        std::uint64_t barStep = 1;
        while (barStep * barWidth < 42)
            barStep *= 2;
        const auto beatLines = barWidth >= 104;
        const auto interval = beatLines ? ArrangementView::ticksPerBeat : barStep * ArrangementView::ticksPerBar;
        const auto left = arrangement.toTick(edge);
        for (auto tick = left / interval * interval; ; tick += interval)
        {
            const auto x = arrangement.toX(tick);
            if (x >= right)
                break;
            if (x < edge)
                continue;
            const bool bar = tick % ArrangementView::ticksPerBar == 0;
            rect({x, bar ? double(vp::toolbarHeight) : double(vp::gridTop - 7), x + 1, bottom},
                 bar ? 0x48505b : vp::line);
            const auto label = bar ? std::to_string(tick / ArrangementView::ticksPerBar + 1)
                                   : "." + std::to_string(tick / ArrangementView::ticksPerBeat % 4 + 1);
            if (bar || barWidth >= 180)
                text(x + 4, vp::toolbarHeight + 1, label, std::min(right - x, interval * arrangement.pixelsPerTick()), vp::secondary);
        }
        for (const auto& visible : arrangement.visibleClips())
        {
            const auto& placement = arrangement.lanes()[visible.lane].placements[visible.clip];
            const auto& content = arrangement.contents()[placement.content];
            auto bounds = visible.bounds;
            bounds.top += vp::gridTop;
            bounds.bottom += vp::gridTop;
            rect(bounds, content.empty ? 0x3b495b : 0x405b78);
            rect({bounds.left, bounds.top, bounds.right, bounds.top + 1}, 0x8ca8c9);
            if (visible.hasStart)
                rect({bounds.left, bounds.top + 1, std::min(bounds.left + 1, bounds.right), bounds.bottom}, 0x8ca8c9);
            if (placement.linked)
                rect({bounds.left, bounds.bottom - 2, bounds.right, bounds.bottom}, 0x79bdaa);
            if (visible.hasStart && bounds.bottom - bounds.top >= ArrangementView::strip - 2)
                text(bounds.left + 5, bounds.top - 1, content.name, bounds.right - bounds.left - 6, vp::ink);
        }
        rect({edge - 1, vp::toolbarHeight, edge, bottom}, 0x50576a);
        if (arrangement.lanes().empty())
            text(edge + 14, vp::gridTop + 10, "Add a track to see it here.", right - edge - 14, vp::secondary);
        const auto unavailable = arrangement.unavailableCount();
        text(10, height - 27.0, unavailable ? std::to_string(unavailable) + " placements use unsupported media or timebase"
                                             : "Arrangement", width / 2 - 70, vp::secondary);
        baseDirty = true;
        arrangementSelection();
    }

    void arrangementSelection()
    {
        const auto* selected = arrangement.selection();
        removePlacement.enabled = arrangementDuplicate.enabled = selected != nullptr && !snapshot.busy;
        newPlacement.enabled = !snapshot.busy && (arrangement.selectedTrack() != project::TrackId{}
                                                     || snapshot.track != project::TrackId{});
        highlight.clear();
        if (selected)
            for (const auto& visual : arrangement.visibleClips())
                if (&arrangement.lanes()[visual.lane].placements[visual.clip] == selected)
                {
                    auto b = visual.bounds;
                    b.top += vp::gridTop;
                    b.bottom += vp::gridTop;
                    renderer.rect(highlight, b, vp::accent, 0.28f);
                    renderer.rect(highlight, {b.left, b.top, b.right, b.top + 2}, vp::accent);
                    break;
                }
        updateLocation();
        selectionDirty = dirty = true;
        arrangementAccessibilityItems = nil;
        NSAccessibilityPostNotification(surface, NSAccessibilityValueChangedNotification);
    }

    void rebuild()
    {
        if (showingArrangement)
        {
            paintArrangement();
            return;
        }
        vp::buildGrid(renderer.glyphAtlas(), base, roll.transform(), roll.lines(), roll.notes(), width, height, false);
        const auto top = velocityTop();
        renderer.rect(base, {0, top, double(rollWidth()), top + PianoRollView::velocityHeight}, 0x282b31);
        renderer.rect(base, {0, top, double(rollWidth()), top + 1}, 0x50576a);
        renderer.text(base, {7, top + 10}, "Velocity", vp::secondary);
        paintVelocities(base, false, {});
        baseDirty = true;
        selectionChanged();
    }

    void selectionChanged()
    {
        vp::buildHighlights(renderer.glyphAtlas(), highlight, roll.selection(), roll.notes());
        paintVelocities(highlight, true, {});
        selectionDirty = dirty = true;
        updateButtons();
        NSAccessibilityPostNotification(surface, NSAccessibilityValueChangedNotification);
    }

    void render()
    {
        if (width == 0 || height == 0)
            return;
        const auto start = vp::Clock::now();
        const auto& view = roll.transform();
        overlay.clear();
        const auto colour = vp::accent;
        const auto rect = [&](vp::Rect r, std::uint32_t rgb, float alpha = 1)
        {
            renderer.rect(overlay, r, rgb, alpha);
        };
        const auto outline = [&](vp::Rect r)
        {
            rect({r.left, r.top, r.right, r.top + 1}, colour);
            rect({r.left, r.bottom - 1, r.right, r.bottom}, colour);
            rect({r.left, r.top, r.left + 1, r.bottom}, colour);
            rect({r.right - 1, r.top, r.right, r.bottom}, colour);
        };
        if (showingArrangement)
        {
            const auto x = arrangement.toX(arrangementCue());
            if (x >= ArrangementView::headerWidth && x < arrangement.width())
                rect({x, vp::toolbarHeight, x + 1, vp::gridTop + arrangement.height()}, colour);
            if (arrangementPlayback.playing)
            {
                const auto playbackX = arrangement.toX(arrangementPlayback.tick);
                if (playbackX >= ArrangementView::headerWidth && playbackX < arrangement.width())
                    rect({playbackX, vp::toolbarHeight, playbackX + 2, vp::gridTop + arrangement.height()}, 0xe8a577);
            }
            if (gridFocused && wasKey)
                outline({0, vp::gridTop, arrangement.width(), vp::gridTop + arrangement.height()});
            if (const auto draft = placementGhost())
            {
                rect(*draft, colour, 0.26f);
                outline(*draft);
            }
        }
        else
        {
            if (gridFocused && wasKey)
                outline({0, vp::gridTop, static_cast<double>(width), vp::gridTop + view.height});
            if (box)
            {
                const auto r = vp::gridToWindow(*box);
                rect(r, colour, 0.16f);
                outline(r);
            }
            roll.draftNotes(draft);
            for (const auto& note : draft)
                rect(vp::gridToWindow(note), colour, 0.82f);
            if (const auto value = roll.draftVelocity())
            {
                paintVelocities(overlay, true, value);
                renderer.text(overlay, {8, velocityTop() + 28}, std::to_string(*value), colour);
            }
            if (snapshot.clip)
            {
                const auto sourceEnd = std::uint64_t{snapshot.offset} + snapshot.playLength;
                if (snapshot.offset || sourceEnd < snapshot.clip->revision->length)
                {
                    const auto first = std::clamp(vp::pitchWidth + view.toScreen(snapshot.offset, 0).x,
                                                  double(vp::pitchWidth), double(rollWidth()));
                    const auto end = std::clamp(vp::pitchWidth + view.toScreen(sourceEnd, 0).x,
                                                double(vp::pitchWidth), double(rollWidth()));
                    rect({first, vp::toolbarHeight, end, vp::toolbarHeight + 2}, 0x79bdaa);
                }
                const auto x = view.toScreen(roll.pasteTick(), 0).x;
                if (x >= 0 && x < view.width)
                    rect({vp::pitchWidth + x, velocityTop() + 1, vp::pitchWidth + x + 1, velocityTop() + 7}, colour);
            }
            if (playback.playing && snapshot.clip && playback.clip == snapshot.clip->target.instance)
            {
                const auto x = view.toScreen(playback.tick, 0).x;
                if (x >= 0 && x < view.width)
                    rect({vp::pitchWidth + x, vp::gridTop, vp::pitchWidth + x + 1, vp::gridTop + view.height}, 0xe8a577);
            }
            const auto count = snapshot.clip
                ? std::get<project::MidiSource>(*snapshot.clip->revision->data).notes.size() : 0;
            renderer.text(overlay, {10, height - 27.0}, std::to_string(count) + " notes  |  "
                          + std::to_string(roll.selection().size()) + " selected", vp::secondary);
        }

        vp::PaintSample sample{vp::ReplayPhase::playhead, 0, start};
        const bool trackCompletion = trace && !completion;
        if (!renderer.draw(base, baseDirty, highlight, selectionDirty, overlay, width, height, sample, false, {},
                           false, trackCompletion ? &completion : nullptr))
        {
            ++deferred;
            return;
        }
        if (trackCompletion)
            fenceStart = sample.submitted;
        ++submitted;
        if (trace)
        {
            const bool hadInput = inputAt != vp::Clock::time_point{};
            std::printf("keysui_frame=%zu action=%s receipt_to_submit_ms=%.4f acquire_ms=%.4f encode_ms=%.4f quads=%zu bytes=%zu\n",
                        submitted, hadInput ? inputAction : "update",
                        hadInput ? vp::milliseconds(inputAt, sample.submitted) : -1,
                        sample.acquireMs, sample.encodeMs, sample.drawnQuads, sample.uploadedBytes);
            if (submitted == 1)
                std::printf("keysui_first_frame_submitted_ms=%.4f\n", vp::milliseconds(createdAt, sample.submitted));
        }
        if (!options.capture.empty() && (showingArrangement || snapshot.clip) && (!options.replay || step == 200) && !captured)
        {
            vp::PaintSample captureSample{vp::ReplayPhase::playhead, 0, vp::Clock::now()};
            captured = renderer.draw(base, true, highlight, true, overlay, width, height,
                                     captureSample, false, options.capture);
        }
        inputAt = {};
        dirty = baseDirty = selectionDirty = false;
    }

    double velocityTop() const { return vp::gridTop + roll.transform().height; }

    void paintVelocities(std::vector<vp::Quad>& batch, bool selectedOnly, std::optional<int> draftValue)
    {
        const auto top = velocityTop();
        const auto& view = roll.transform();
        for (const auto& note : roll.visibleVelocities())
        {
            if (selectedOnly && !roll.selection().contains(note.id))
                continue;
            const auto x = view.toScreen(note.tick, 0).x + vp::pitchWidth;
            const auto y = top + PianoRollView::velocityY(draftValue.value_or(note.velocity));
            const auto right = std::min(double(rollWidth()), x + (selectedOnly ? 3 : 2));
            if (draftValue)
                renderer.rect(batch, {x, top + 8, right, top + PianoRollView::velocityHeight - 5}, 0x282b31);
            renderer.rect(batch, {x, y, right, top + PianoRollView::velocityHeight - 5},
                          selectedOnly ? vp::accent : 0x9690b8);
        }
    }

    bool cancelDrag()
    {
        const bool armedNote = roll.cancelNoteDrag();
        const bool armed = armedNote || dragStart.has_value() || placementDrag.has_value();
        if (box || armedNote || (placementDrag && placementDrag->operation))
            dirty = true;
        dragStart.reset();
        box.reset();
        placementDrag.reset();
        return armed;
    }

    void updateDraft(vp::Point point)
    {
        markInput(roll.hasVelocityDrag() ? "velocity-draft" : roll.hasNoteCreation() ? "create-draft" : "note-draft");
        if (roll.updateNoteDrag(point))
            dirty = true;
        else if (!dirty)
            inputAt = {};
    }

    void finishDraft(vp::Point point)
    {
        const auto start = trace ? vp::Clock::now() : vp::Clock::time_point{};
        const auto velocity = roll.hasVelocityDrag();
        dirty = true;
        if (auto command = roll.finishNoteCreation(point))
            applyNoteCommand(std::move(*command), "create", "Created note.", 1, start);
        else if (auto moved = roll.finishNoteDrag(point))
        {
            const auto count = moved->ids.size();
            applyNoteCommand(std::move(*moved), velocity ? "velocity" : "adjust",
                             velocity ? "Updated velocity." : "Updated selected notes.", count, start);
        }
    }

    void editSelection(bool duplicate)
    {
        const auto start = trace ? vp::Clock::now() : vp::Clock::time_point{};
        refresh();
        if (!snapshot.clip || snapshot.busy || roll.selection().size() == 0)
            return;
        const auto& selection = roll.selection().identities();
        std::vector<project::NoteId> ids(selection.begin(), selection.end());
        const auto count = ids.size();
        application::EditMidiNotes command{snapshot.version.epoch, snapshot.clip->target, {}};
        if (duplicate)
            command.operation = application::DuplicateMidiNotes{std::move(ids), dragGrid()};
        else
            command.operation = project::DeleteNotes{std::move(ids)};
        applyNoteCommand(std::move(command), duplicate ? "duplicate" : "delete",
                         duplicate ? "Duplicated selected notes." : "Deleted selected notes.", count, start);
    }

    void applyNoteCommand(auto command, const char* operation, const char* success,
                          std::size_t count, vp::Clock::time_point start)
    {
        const auto apply = [&]
        {
            const auto result = composition.execute(std::move(command));
            const auto finished = trace ? vp::Clock::now() : vp::Clock::time_point{};
            setStatus(result.error.isNotEmpty() ? result.error : juce::String(success));
            refresh(&result);
            if (trace)
            {
                std::printf("keysui_note_release_ms=%.4f selected=%zu applied=%d operation=%s\n",
                            vp::milliseconds(start, finished), count,
                            result.status == project::MidiEditStatus::applied, operation);
                std::printf("keysui_note_refresh_ms=%.4f\n", vp::milliseconds(finished, vp::Clock::now()));
            }
        };
        if (!trace)
        {
            apply();
            return;
        }
        editing::EditTimes times{};
        {
            const editing::CaptureEditTimes capture(times);
            apply();
        }
        std::printf("keysui_note_stages_us");
        for (std::size_t i = 0; i < times.size(); ++i)
            std::printf(" %s=%.3f", editing::editStageNames[i], times[i]);
        std::puts("");
    }

    bool inside(vp::Point p) const
    {
        return vp::Rect{0, 0, roll.transform().width, roll.transform().height}.contains(p);
    }

    vp::Point point(NSEvent* event) const
    {
        const auto p = [surface convertPoint:event.locationInWindow fromView:nil];
        return {p.x - vp::pitchWidth, p.y - vp::gridTop};
    }

    vp::Point clipped(vp::Point p) const
    {
        return {std::clamp(p.x, 0.0, roll.transform().width), std::clamp(p.y, 0.0, roll.transform().height)};
    }

    void markInput(const char* action)
    {
        if (trace)
        {
            inputAt = vp::Clock::now();
            inputAction = action;
        }
    }

    void setStatus(const juce::String& message)
    {
        status.text = nativeString(message.isEmpty() ? juce::String("Ready") : message);
        status.toolTip = nativeString(message);
    }

    void request(const char* action, std::initializer_list<std::pair<const char*, juce::var>> extra = {})
    {
        auto command = fields(extra);
        auto* object = command.getDynamicObject();
        object->setProperty("version", 1);
        object->setProperty("action", action);
        object->setProperty("epoch", idValue(snapshot.version.epoch));
        const auto reply = composition.request(command, false);
        setStatus(reply["error"].toString());
        refresh();
    }

    void changeProject(Composition::ProjectChange change)
    {
        cancelDrag();
        const auto result = composition.requestProjectChange(snapshot.version.epoch, change);
        setStatus(result.getErrorMessage());
        refresh();
    }

    void workspaceCommand(const char* action, const auto& command)
    {
        cancelDrag();
        markInput(action);
        const auto begin = inputAt;
        const auto result = composition.execute(command);
        if (trace)
            std::printf("keysui_track_owner_ms=%.4f action=%s ok=%d\n",
                        vp::milliseconds(begin, vp::Clock::now()), action, result.wasOk());
        setStatus(result.getErrorMessage());
        refresh();
        if (result.failed())
            syncTracks(false);
    }

    std::optional<std::uint32_t> gridTicks() const
    {
        const std::string_view text(grid.stringValue.UTF8String ?: "");
        std::uint32_t ticks = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), ticks);
        if (error != std::errc{} || end != text.data() + text.size() || ticks == 0)
            return {};
        return ticks;
    }

    std::uint32_t dragGrid() const
    {
        return snap.state == NSControlStateValueOn ? gridTicks().value_or(240) : 1;
    }

    void quantize()
    {
        if (!snapshot.clip || roll.selection().size() == 0)
        {
            setStatus("Select notes to quantize.");
            return;
        }
        const auto ticks = gridTicks();
        if (!ticks)
        {
            setStatus("Enter a positive grid in ticks.");
            return;
        }
        const auto& ids = roll.selection().identities();
        const auto result = composition.execute(application::QuantizeSelectedMidiNotes{
            snapshot.version.epoch, snapshot.clip->target, {ids.begin(), ids.end()}, *ticks});
        setStatus(result.error.isNotEmpty() ? result.error :
            result.status == project::MidiEditStatus::applied ? "Quantized selected notes." : "Notes already on grid.");
        refresh();
    }

    void noteClipboard(Action action)
    {
        const auto start = trace ? vp::Clock::now() : vp::Clock::time_point{};
        refresh();
        if (!snapshot.clip || snapshot.busy)
            return;
        application::EditMidiNotes command{snapshot.version.epoch, snapshot.clip->target, {}};
        if (action == Action::paste)
        {
            command.operation = application::PasteMidiNotes{roll.pasteTick()};
            applyNoteCommand(std::move(command), "paste", "Pasted notes.", 0, start);
            return;
        }
        const auto& selected = roll.selection().identities();
        if (action == Action::copy)
            command.operation = application::CopyMidiNotes{{selected.begin(), selected.end()}};
        else
            command.operation = application::CutMidiNotes{{selected.begin(), selected.end()}};
        applyNoteCommand(std::move(command), action == Action::copy ? "copy" : "cut",
                         action == Action::copy ? "Copied selected notes." : "Cut selected notes.", selected.size(), start);
    }

    Composition& composition;
    std::function<void()> quit, showReact;
    std::function<AudioTelemetry()> audio;
    const WorkspaceOptions options;
    const bool trace;
    const vp::Clock::time_point createdAt = vp::Clock::now();
    Video video;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> sdl{nullptr, SDL_DestroyWindow};
    vp::sdl::GpuRenderer renderer;
    NSWindow* native = nil;
    KeysRollSurface* surface = nil;
    KeysRollActions* actions = nil;
    NSArray* arrangementAccessibilityItems = nil;
    KeysCaption *title = nil, *status = nil, *location = nil;
    NSPopUpButton *clip = nil, *clipBars = nil;
    NSView* trackRail = nil;
    NSScrollView* trackScroll = nil;
    NSTableView* trackList = nil;
    NSButton *addTrack = nil, *changeInstrument = nil, *instrumentRecovery = nil, *createClipButton = nil;
    NSButton *effectButton = nil, *effectAdd = nil, *effectEditor = nil, *effectBypass = nil;
    NSButton *effectUp = nil, *effectDown = nil, *effectRemove = nil, *effectRetry = nil;
    NSPopUpButton* effectSlots = nil;
    NSTextField* effectStatus = nil;
    project::TrackId effectTrack{};
    bool effectSlotBypassed = false, pickingEffect = false;
    NSPopUpButton* instrumentPicker = nil;
    NSSearchField* pickerSearch = nil;
    NSTextField *pickerStatus = nil, *pickerDetails = nil;
    NSButton *pickerScan = nil, *pickerConfirm = nil;
    KeysCaption* instrumentStatus = nil;
    vp::Clock::time_point nextCataloguePoll{};
    juce::String pickerQuery;
    NSInteger pickerMatches = 0;
    int pickerRevision = 0;
    bool pickerPopulated = false;
    NSButton *renameTrack = nil, *deleteTrack = nil, *moveUp = nil, *moveDown = nil;
    NSSegmentedControl* tools = nil;
    NSButton *quantizeButton = nil, *undo = nil, *redo = nil, *play = nil, *stop = nil, *editor = nil;
    NSButton *duplicateButton = nil, *deleteButton = nil;
    NSButton *copyButton = nil, *cutButton = nil, *pasteButton = nil;
    NSButton *arrangementButton = nil, *zoomIn = nil, *zoomOut = nil;
    NSButton *newPlacement = nil, *removePlacement = nil;
    NSPopUpButton* arrangementDuplicate = nil;
    NSButton *arrangementPlay = nil, *arrangementStop = nil, *arrangementLoop = nil;
    NSPopUpButton* projectFile = nil;
    NSButton* seekButton = nil;
    KeysGridField *arrangementTempo = nil, *loopStart = nil, *loopEnd = nil, *seekTick = nil;
    std::optional<std::uint32_t> transportCue;
    application::ArrangementPlaybackState arrangementPlayback;
    KeysGridField* grid = nil;
    NSButton* snap = nil;
    application::MidiWorkspaceSnapshot snapshot;
    application::MidiWorkspacePlayback playback;
    PianoRollView roll;
    ArrangementView arrangement;
    struct PlacementDrag
    {
        enum class Edge { body, left, right };
        application::ArrangementTarget target;
        application::ProjectEpoch epoch;
        vp::Point anchor;
        double sourceTop;
        Edge edge;
        std::optional<decltype(application::EditArrangementClip::operation)> operation;
    };
    std::optional<PlacementDrag> placementDrag;
    project::PlacementId replayPlacement {};
    std::uint32_t replayPlacementStart = 0;
    std::vector<vp::Quad> base, highlight, overlay;
    std::vector<vp::Rect> draft;
    std::optional<vp::Point> dragStart;
    vp::Point editReplayAnchor{};
    std::optional<vp::Rect> box;
    SDL_GPUFence* completion = nullptr;
    vp::Clock::time_point inputAt{}, fenceStart{};
    const char* inputAction = "";
    std::size_t submitted = 0, deferred = 0, playSamples = 0, peakArrangementVisible = 0;
    int width = 0, height = 0, density = 0, step = 0;
    bool captured = false;
    bool showingArrangement = false;
    bool reportedFirstFrameWait = false;
    NSInteger selectedTrackRow = -1;
    bool tracksVisible = false, syncingTrackList = false;
    bool dirty = true, baseDirty = true, selectionDirty = true;
    bool dragExtends = false, wasKey = false, gridFocused = false, failed = false;
};

class Workspace::Impl : public NativeRoll
{
public:
    using NativeRoll::NativeRoll;
};

Workspace::Workspace(Composition& composition, std::function<void()> quit, std::function<void()> showReact,
                     std::function<AudioTelemetry()> audio, WorkspaceOptions options)
    : impl(std::make_unique<Impl>(composition, std::move(quit), std::move(showReact),
                                  std::move(audio), std::move(options))) {}

Workspace::~Workspace() = default;
}

@implementation KeysRollSurface
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSString*)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString*)accessibilityLabel { return _owner && _owner->isArrangement() ? @"Arrangement timeline" : @"MIDI note grid"; }
- (NSArray*)accessibilityChildren
{
    return _owner && _owner->isArrangement() ? _owner->arrangementAccessibility() : [super accessibilityChildren];
}
- (NSString*)accessibilityHelp
{
    if (_owner && _owner->isArrangement())
        return @"Arrow keys scroll. Plus and Minus zoom. N and Shift-N select clips. C creates a clip. "
               @"Enter opens the selected placement in the piano roll. Option-Arrow moves the selection. "
               @"Command-D duplicates linked, Shift-Command-D duplicates independently. "
               @"Delete removes the placement. Escape cancels or clears selection.";
    return @"Arrow keys scroll. N selects a note. V selects Pointer and P selects Pencil. "
           @"G toggles Snap, Q quantizes, and Space previews. Delete removes selected notes and Command-D duplicates.";
}
- (id)accessibilityValue { return _owner ? _owner->selectionText() : @""; }
- (void)mouseDown:(NSEvent*)event { if (_owner) _owner->mouseDown(event); }
- (void)mouseDragged:(NSEvent*)event { if (_owner) _owner->mouseDragged(event); }
- (void)mouseUp:(NSEvent*)event { if (_owner) _owner->mouseUp(event); }
- (void)scrollWheel:(NSEvent*)event { if (_owner) _owner->scroll(event); }
- (void)keyDown:(NSEvent*)event { if (!_owner || !_owner->key(event)) [super keyDown:event]; }
@end

@implementation KeysRollActions
- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    return _owner ? _owner->trackCount() : 0;
}
- (id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    return _owner && row >= 0 && row < _owner->trackCount() ? _owner->trackCell(column, row) : nil;
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification
{
    if (_owner)
        _owner->trackSelected([(NSTableView*)notification.object selectedRow]);
}
- (void)controlTextDidChange:(NSNotification*)notification
{
    if (_owner)
        _owner->instrumentSearchChanged();
}
- (void)perform:(NSControl*)sender
{
    if (_owner)
        _owner->dispatch(static_cast<keys::ui::Action>(sender.tag), sender);
}
@end
