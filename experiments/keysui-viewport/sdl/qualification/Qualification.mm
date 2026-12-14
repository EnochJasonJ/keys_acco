#import <AppKit/AppKit.h>
#import <AudioToolbox/AudioToolbox.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "plugins/HostedInstrument.h"
#include "plugins/PluginIdentity.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

using namespace std::chrono_literals;

@interface ProbeControl : NSButton
@property(nonatomic) NSUInteger activations;
@end

@implementation ProbeControl
- (NSString*)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString*)accessibilityLabel { return self.title; }
- (BOOL)isAccessibilityElement { return YES; }
- (BOOL)accessibilityPerformPress
{
    [self activateProbe:nil];
    return YES;
}
- (void)activateProbe:(id)sender { ++_activations; }
@end

namespace
{
constexpr auto rate = 48000;
constexpr auto frames = 256;

void check(bool condition, const char* reason)
{
    if (!condition)
        throw std::runtime_error(reason);
}

void sdlCheck(bool condition, const char* operation)
{
    if (!condition)
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}

template<typename Predicate, typename EventHandler>
bool waitFor(Predicate done, EventHandler consume, std::chrono::milliseconds timeout = 2500ms)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!done() && std::chrono::steady_clock::now() < deadline)
    {
        @autoreleasepool
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                consume(event);
            [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
        }
    }
    return done();
}

template<typename Predicate>
bool waitFor(Predicate done)
{
    return waitFor(done, [](const SDL_Event&) {});
}

struct Video
{
    Video()
    {
        sdlCheck(SDL_Init(SDL_INIT_VIDEO), "SDL video init");
    }
    ~Video() { SDL_Quit(); }
};

struct GPU
{
    explicit GPU(SDL_Window* window) : target(window) {}
    ~GPU()
    {
        if (device)
        {
            SDL_WaitForGPUIdle(device);
            if (claimed)
                SDL_ReleaseWindowFromGPUDevice(device, target);
            SDL_DestroyGPUDevice(device);
        }
    }
    void initialise()
    {
        device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL, false, "metal");
        sdlCheck(device != nullptr, "Open GPU device");
        sdlCheck(SDL_ClaimWindowForGPUDevice(device, target), "Claim GPU window");
        claimed = true;
    }
    void render()
    {
        SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device);
        sdlCheck(commands != nullptr, "Acquire GPU commands");
        SDL_GPUTexture* surface = nullptr;
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, target, &surface, nullptr, nullptr) || !surface)
        {
            SDL_CancelGPUCommandBuffer(commands);
            throw std::runtime_error("No SDL Metal drawable");
        }
        SDL_GPUColorTargetInfo colour{};
        colour.texture = surface;
        colour.clear_color = {0.125f, 0.15f, 0.19f, 1};
        colour.load_op = SDL_GPU_LOADOP_CLEAR;
        colour.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &colour, 1, nullptr);
        SDL_EndGPURenderPass(pass);
        sdlCheck(SDL_SubmitGPUCommandBuffer(commands), "Submit GPU clear");
    }

    SDL_Window* target;
    SDL_GPUDevice* device = nullptr;
    bool claimed = false;
};

class Clipboard
{
public:
    Clipboard() : board(NSPasteboard.generalPasteboard), original([NSMutableArray array]), expected(board.changeCount)
    {
        for (NSPasteboardItem* source in board.pasteboardItems)
        {
            auto* copy = [NSPasteboardItem new];
            for (NSPasteboardType type in source.types)
            {
                NSData* data = [source dataForType:type];
                check(data != nil && [copy setData:data forType:type], "Clipboard has an unrestorable promised item");
            }
            [original addObject:copy];
        }
        check(expected == board.changeCount, "Clipboard changed while capturing its snapshot");
    }

    ~Clipboard()
    {
        if (modified && board.changeCount == expected)
        {
            [board clearContents];
            if (original.count != 0)
                [board writeObjects:original];
        }
    }

    void exercise()
    {
        check(expected == board.changeCount, "Clipboard changed before the probe");
        const bool written = SDL_SetClipboardText("KeysUI SDL → Cocoa — café");
        modified = true;
        expected = board.changeCount;
        sdlCheck(written, "Set SDL clipboard");
        check([[board stringForType:NSPasteboardTypeString] isEqualToString:@"KeysUI SDL → Cocoa — café"],
              "Cocoa did not read the SDL clipboard bytes");
        check(expected == board.changeCount, "Clipboard changed during the probe");
        expected = [board clearContents];
        const bool native = [board setString:@"KeysUI Cocoa → SDL — 仮名" forType:NSPasteboardTypeString];
        expected = board.changeCount;
        check(native, "Set Cocoa clipboard");
        const std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
        check(text && std::string_view(text.get()) == "KeysUI Cocoa → SDL — 仮名", "SDL did not read the Cocoa clipboard bytes");
    }

private:
    NSPasteboard* board;
    NSMutableArray<NSPasteboardItem*>* original;
    NSInteger expected;
    bool modified = false;
};

void probePointer(SDL_Window* target, NSWindow* native)
{
    [native makeKeyAndOrderFront:nil];
    SDL_RaiseWindow(target);
    const SDL_WindowID id = SDL_GetWindowID(target);
    int width = 0, height = 0;
    sdlCheck(SDL_GetWindowSize(target, &width, &height), "Read capture window size");
    bool dragging = false, grabbed = false, outside = false, released = false, failed = false;
    int downs = 0, motions = 0;
    const auto track = [&](const SDL_Event& event)
    {
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.windowID == id && event.button.button == SDL_BUTTON_LEFT)
        {
            ++downs;
            dragging = true;
            grabbed = SDL_CaptureMouse(true) && (SDL_GetWindowFlags(target) & SDL_WINDOW_MOUSE_CAPTURE);
        }
        if (dragging && event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id)
        {
            ++motions;
            outside |= event.motion.x < 0 || event.motion.y < 0 || event.motion.x >= width || event.motion.y >= height;
        }
        if (dragging && event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.windowID == id && event.button.button == SDL_BUTTON_LEFT)
        {
            dragging = false;
            released = SDL_CaptureMouse(false) && !(SDL_GetWindowFlags(target) & SDL_WINDOW_MOUSE_CAPTURE);
        }
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || event.type == SDL_EVENT_QUIT)
            failed = true;
    };
    std::puts("pointer_ready: drag from the canvas beyond the window edge and release");
    std::fflush(stdout);
    waitFor([&] { return (outside && released) || failed; }, track, 45000ms);
    SDL_CaptureMouse(false);
    std::printf("pointer_downs=%d motions=%d pointer_drag_capture=%d outside_motion=%d released=%d\n",
                downs, motions, grabbed, outside, released);
    check(grabbed && outside && released, "Pointer drag did not confirm capture beyond the window edge");
}

void probeIME(SDL_Window* target, NSWindow* native)
{
    const SDL_Rect area{24, 32, 100, 24};
    sdlCheck(SDL_SetTextInputArea(target, &area, 5), "Set SDL composition area");
    sdlCheck(SDL_StartTextInput(target), "Start SDL Unicode text input");
    auto* cocoa = native.firstResponder;
    check([cocoa conformsToProtocol:@protocol(NSTextInputClient)], "SDL window lacks its text-input responder");
    id<NSTextInputClient> responder = (id<NSTextInputClient>)cocoa;
    bool editing = false, committed = false, cleared = false;
    int selectionStart = -1, selectionLength = -1;
    const auto inspect = [&](const SDL_Event& event)
    {
        if (event.type == SDL_EVENT_TEXT_EDITING && event.edit.windowID == SDL_GetWindowID(target) && event.edit.text)
        {
            if (std::string_view(event.edit.text) == "かな")
            {
                editing = true;
                selectionStart = event.edit.start;
                selectionLength = event.edit.length;
            }
            else if (editing && event.edit.text[0] == 0)
                cleared = true;
        }
        if (event.type == SDL_EVENT_TEXT_INPUT && event.text.windowID == SDL_GetWindowID(target)
            && event.text.text && std::string_view(event.text.text) == "仮名 café")
            committed = true;
    };
    [responder setMarkedText:@"かな" selectedRange:NSMakeRange(1, 1) replacementRange:NSMakeRange(NSNotFound, 0)];
    check([responder hasMarkedText] && waitFor([&] { return editing; }, inspect),
          "Marked text did not reach SDL's editing event");
    check(selectionStart == 1 && selectionLength == 1, "SDL composition selection offsets differ");
    const auto caret = [responder firstRectForCharacterRange:NSMakeRange(1, 0) actualRange:nullptr];
    check(caret.size.width > 0 && NSIntersectsRect(native.frame, caret), "IME rectangle is outside the SDL window");
    [responder insertText:@"仮名 café" replacementRange:NSMakeRange(NSNotFound, 0)];
    check(waitFor([&] { return committed && cleared; }, inspect) && ![responder hasMarkedText],
          "Marked text did not clear and commit Unicode");
    sdlCheck(SDL_StopTextInput(target), "Stop SDL Unicode text input");
}

void probeMenu(NSWindow* window, ProbeControl* control)
{
    auto* original = NSApp.mainMenu;
    auto* bar = [[NSMenu alloc] initWithTitle:@"Qualification"];
    auto* heading = [[NSMenuItem alloc] initWithTitle:@"Qualification" action:nil keyEquivalent:@""];
    auto* menu = [[NSMenu alloc] initWithTitle:@"Qualification"];
    auto* item = [[NSMenuItem alloc] initWithTitle:@"Run fixture action"
            action:@selector(activateProbe:) keyEquivalent:@""];
    item.target = control;
    [menu addItem:item];
    heading.submenu = menu;
    [bar addItem:heading];
    NSApp.mainMenu = bar;
    const auto before = control.activations;
    [menu performActionForItemAtIndex:0];
    const bool performed = window.visible && control.activations == before + 1;
    NSApp.mainMenu = original;
    check(performed, "Native menu did not invoke the fixture action");
}

struct DialogResult
{
    bool done = false;
    bool cancelled = false;
};

void SDLCALL fileResponse(void* context, const char* const* files, int)
{
    auto& callback = *static_cast<DialogResult*>(context);
    callback.cancelled = files && files[0] == nullptr;
    callback.done = true;
}

void probeDialog(SDL_Window* target, NSWindow* native, DialogResult& result)
{
    SDL_ShowOpenFileDialog(fileResponse, &result, target, nullptr, 0, nullptr, false);
    check(waitFor([&] { return result.done || native.attachedSheet != nil; }), "SDL file dialog did not attach a sheet");
    if (native.attachedSheet)
        [(NSSavePanel*)native.attachedSheet cancel:nil];
    check(waitFor([&] { return result.done; }) && result.cancelled, "Native file dialog did not return cancellation");
}

class FloatingWindow final : public juce::DocumentWindow
{
public:
    explicit FloatingWindow(keys::plugins::HostedInstrument::Editor item)
        : DocumentWindow("KeysUI fixture editor", juce::Colours::darkgrey, closeButton), editor(std::move(item))
    {
        setUsingNativeTitleBar(true);
        setContentNonOwned(editor.get(), true);
    }
    ~FloatingWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible(false); }

private:
    keys::plugins::HostedInstrument::Editor editor;
};

void probeEditor(const char* label, juce::PluginDescription description, NSView* parent, NSWindow* native)
{
    using namespace keys::plugins;
    auto result = std::make_shared<std::optional<PluginLoadResult>>();
    const auto format = description.pluginFormatName == "VST3" ? "VST3" : "AU";
    loadPlugin({{format, stableIdentifier(description)}, description, rate, frames, true, {}},
               [result](PluginLoadResult loaded) { result->emplace(std::move(loaded)); });
    check(waitFor([&] { return result->has_value(); }), "JUCE hosted plugin load callback timed out");
    if (!result->value().lease)
        throw std::runtime_error(result->value().error.toStdString());

    HostedInstrument instrument(std::move(result->value().lease), rate, frames);
    const auto hasNative = instrument.processor().hasEditor();
    auto embedded = instrument.createEditor();
    const bool generic = dynamic_cast<juce::GenericAudioProcessorEditor*>(embedded.get()) != nullptr;
    embedded->setTopLeftPosition(12, 62);
    embedded->addToDesktop(0, (__bridge void*)parent);
    embedded->setVisible(true);
    auto* peer = embedded->getPeer();
    check(peer != nullptr, "JUCE could not create an attached component peer");
    NSView* view = (__bridge NSView*)peer->getNativeHandle();
    check(view.superview == parent && view.window == native, "JUCE peer is not inside the SDL Cocoa content view");

    [native makeKeyAndOrderFront:nil];
    embedded->setWantsKeyboardFocus(true);
    embedded->grabKeyboardFocus();
    const bool focus = waitFor([&] { return embedded->hasKeyboardFocus(true); });
    check(focus, "Embedded JUCE peer did not take keyboard focus");

    bool resized = false;
    if (embedded->isResizable())
    {
        const auto old = embedded->getWidth();
        embedded->setSize(old + 40, embedded->getHeight() + 24);
        resized = waitFor([&] { return embedded->getWidth() != old && view.frame.size.width == embedded->getWidth(); });
        check(resized, "Embedded JUCE resize did not reach the peer");
    }

    embedded->removeFromDesktop();
    check(!embedded->getPeer() && !view.superview, "Embedded JUCE peer did not detach cleanly");
    embedded.reset();
    check(instrument.processor().getActiveEditor() == nullptr, "Hosted processor still retained the destroyed editor");

    {
        FloatingWindow floating(instrument.createEditor());
        floating.centreWithSize(floating.getWidth(), floating.getHeight());
        floating.setVisible(true);
        floating.toFront(true);
        auto* floatingPeer = floating.getPeer();
        check(floatingPeer != nullptr, "Could not create floating JUCE editor");
        NSView* floatingView = (__bridge NSView*)floatingPeer->getNativeHandle();
        check(floatingView.window && floatingView.window != native, "Floating JUCE editor lacks a separate native window");
        floating.closeButtonPressed();
        check(!floating.isVisible(), "Floating JUCE window did not hide on close");
        floating.setVisible(true);
        check(floating.isVisible(), "Floating JUCE editor did not reopen");
    }
    check(instrument.processor().getActiveEditor() == nullptr, "Floating JUCE editor outlived its window");
    std::printf("editor=%s native_editor=%d generic=%d embedded=1 focus=1 host_resize=%d floating_hide_reopen=1 teardown=1\n",
                label, hasNative, generic, resized);
}

juce::PluginDescription describe(juce::AudioPluginFormat& format, const juce::String& path, const char* expected)
{
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile(types, path);
    check(!types.isEmpty(), "Could not describe the requested fixture");
    for (auto* description : types)
        if (!expected || description->name == expected)
            return *description;
    throw std::runtime_error("Requested fixture name was absent");
}

void run(const char* vstPath, bool appleUnit, bool pointer, DialogResult& dialog)
{
    Video video;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> target(
        SDL_CreateWindow("Keys SDL Qualification", 820, 540, SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE),
        SDL_DestroyWindow);
    sdlCheck(target != nullptr, "Create SDL window");
    juce::ScopedJuceInitialiser_GUI juceEvents;
    GPU gpu(target.get());
    gpu.initialise();
    const auto properties = SDL_GetWindowProperties(target.get());
    NSWindow* native = (__bridge NSWindow*)SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
    check(native != nil && native.contentView != nil, "SDL did not expose a Cocoa window/content view");
    NSView* content = native.contentView;
    const auto metalTag = SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_COCOA_METAL_VIEW_TAG_NUMBER, -1);
    NSView* drawableView = metalTag >= 0 ? [content viewWithTag:metalTag] : nil;
    check(drawableView != nil, "SDL did not expose the Metal view attached to this window");
    [NSApp activate];
    [native makeKeyAndOrderFront:nil];
    check(waitFor([&] { return native.keyWindow && SDL_GetKeyboardFocus() == target.get(); }),
          "SDL window did not acquire keyboard focus");
    gpu.render();

    auto* control = [[ProbeControl alloc] initWithFrame:NSMakeRect(12, 12, 190, 30)];
    control.title = @"Qualification control";
    [content addSubview:control positioned:NSWindowAbove relativeTo:drawableView];
    check(control.superview == content && control.window == native && [control accessibilityPerformPress]
        && control.activations == 1 && [control.accessibilityRole isEqualToString:NSAccessibilityButtonRole],
          "Native child, semantic role or action did not work");
    probeMenu(native, control);

    int width = 0, height = 0, pixelsWide = 0, pixelsHigh = 0;
    sdlCheck(SDL_SetWindowSize(target.get(), 900, 600) && SDL_SyncWindow(target.get()), "Resize SDL window");
    sdlCheck(SDL_GetWindowSize(target.get(), &width, &height)
        && SDL_GetWindowSizeInPixels(target.get(), &pixelsWide, &pixelsHigh), "Read SDL logical and backing sizes");
    const auto backing = [content convertRectToBacking:content.bounds];
    check(width == 900 && height == 600 && pixelsWide == static_cast<int>(backing.size.width)
        && pixelsHigh == static_cast<int>(backing.size.height) && control.window == native,
        "SDL window or native child did not track the backing resize");
    gpu.render();
    std::printf("native_window=1 metal_child=1 appkit_child_action=1 native_menu_action=1 resize=%dx%d backing=%dx%d scale=%.2f\n",
                width, height, pixelsWide, pixelsHigh, SDL_GetWindowPixelDensity(target.get()));

    const bool mouseFocus = SDL_GetMouseFocus() == target.get();
    sdlCheck(SDL_CaptureMouse(true), "Enable SDL mouse capture");
    const bool captured = (SDL_GetWindowFlags(target.get()) & SDL_WINDOW_MOUSE_CAPTURE) != 0;
    sdlCheck(SDL_CaptureMouse(false), "Release SDL mouse capture");
    check(!mouseFocus || (captured && (SDL_GetWindowFlags(target.get()) & SDL_WINDOW_MOUSE_CAPTURE) == 0),
          "SDL mouse capture state did not toggle while the pointer was focused");
    std::printf("mouse_focus=%d mouse_capture_toggle=%d\n", mouseFocus, captured);
    {
        Clipboard clipboard;
        clipboard.exercise();
    }
    probeIME(target.get(), native);
    std::puts("clipboard_unicode_two_way=1 sdl_text_edit=1 sdl_text_commit=1 ime_area=1");
    probeDialog(target.get(), native, dialog);
    std::puts("sdl_open_file_sheet_cancel=1");

    if (pointer)
        probePointer(target.get(), native);

    if (vstPath)
    {
        juce::VST3PluginFormat format;
        probeEditor("local-vst3", describe(format, vstPath, "KeysUI Editor Fixture"), content, native);
    }
    if (appleUnit)
    {
        const AudioComponentDescription component{kAudioUnitType_MusicDevice, kAudioUnitSubType_DLSSynth,
                                                   kAudioUnitManufacturer_Apple, 0, 0};
        check(AudioComponentFindNext(nullptr, &component) != nullptr, "Apple DLS Music Device unavailable");
        juce::AudioUnitPluginFormat format;
        probeEditor("apple-dls-au", describe(format, "AudioUnit:Synths/aumu,dls ,appl", nullptr), content, native);
    }
    [control removeFromSuperview];
    check(control.superview == nil, "Native child remained attached");
    gpu.render();
    std::puts("qualification_passed");
}
}

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        const char* vst = nullptr;
        bool au = false, pointer = false;
        DialogResult dialog;
        try
        {
            for (int i = 1; i < argc; ++i)
            {
                const std::string_view option(argv[i]);
                if (option.starts_with("--vst3=") && option.size() > 7)
                    vst = argv[i] + 7;
                else if (option == "--apple-au")
                    au = true;
                else if (option == "--pointer")
                    pointer = true;
                else
                    throw std::runtime_error("Use [--vst3=/path/to/KeysUI Editor Fixture.vst3] [--apple-au] [--pointer]");
            }
            run(vst, au, pointer, dialog);
            return 0;
        }
        catch (const std::exception& error)
        {
            std::fprintf(stderr, "SDL qualification: %s\n", error.what());
            return 2;
        }
    }
}
