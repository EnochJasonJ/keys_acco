# Current architecture and dependency boundaries

Phase 00 source inspection. See [project state](12-PROJECT-STATE.md) for the checkout, [audio engine](03-AUDIO-ENGINE.md) for callback contracts and [testing](06-TESTING-AND-BENCHMARKS.md) for runtime evidence. The [Phase 02 target and module map](architecture/target.md) describes future changes and the accepted preservation boundaries.

## Current KeysUI integration note

The historical data flow below predates Phase 05D. The opt-in desktop target now compiles `CompositionTransport.cpp`, `ProjectPlayback.cpp` and `ProjectTimeline.cpp`. Composition owns prepared Arrangement playback and attaches it through DeviceRender's exclusive project delegate slot. Selected-clip preview and the existing Live priority remain. Session is still headless. [Desktop playback ADR](adr/0004-desktop-arrangement-playback.md) · [Current source audit and production plan](architecture/keysui-production-integration.md)

## Desktop control and data flow

```mermaid
flowchart LR
    Web[React workspace] <-->|requests and snapshots| Bridge[WebTransport]
    KeysUI[KeysUI opt-in MIDI Project] <-->|typed projection and commands| Comp
    Bridge <--> Main[MainView]
    Main <--> Style[StyleTimeline]
    Main <--> Comp[Composition / ProjectDocument]
    Comp --> Preview[CompositionPreview]
    Style --> Legacy[Arranger]
    Style --> Parts[StyleInstrumentOwner / ArrangerPartRenderer]
    Legacy --> Parts
    Main <--> Catalog[PluginRegistry / scanner helper]
    Catalog --> Comp
    Catalog --> Parts
    Legacy --> Device[DeviceRender]
    Parts --> Device
    Preview --> Device
    Device --> Output[JUCE AudioDeviceManager / device]
```

- [Main.cpp](../../src/Main.cpp) creates `ArrangerApplication → MainWindow → MainView`. The view owns the JUCE audio manager, native controls, input and style, and the embedded Composition and WebTransport when compiled in. It opens default stereo output lazily. Both close and OS quit go through the native style and project dirty-state handlers. Switching out of React stops preview and destroys the browser. The Composition document stays owned by MainView.
- Opt-in macOS [KeysUI](architecture/keysui-phase-04f-implementation.md) shows a native piano roll backed by the same Composition owner. JUCE retains the AppKit pump, audio device and floating plugin editors. SDL GPU uses Metal for the roll and AppKit owns input and toolbar controls. The same project is available after returning to React.
- [WebTransport](../../src/WebTransport.h) serves generated assets, restricts navigation and checks the outer request version/object. `MainView::handleWebRequest` validates the active view and dispatches style, transport, plugin or composition intent. [Composition](../../src/Composition.cpp) validates document epoch and edit targets, delegates canonical transactions to [MidiEditService](../../src/project/MidiEditService.cpp) and returns state. Responses and independent transport, editor, arrangement and preview events update React projections. [05 Frontend and bridge](05-FRONTEND-AND-BRIDGE.md)
- [DeviceRender](../../src/DeviceRender.h) is the sole registered callback. It selects the current arranger endpoint or the preview while the arranger is idle. Legacy transport/recording interrupts preview. The default endpoint is the legacy [Arranger](../../src/Arranger.cpp). An eligible `--arranger-parts` run can use [ArrangerPartRenderer](../../src/engine/ArrangerPartRenderer.cpp), which obtains stems and section phase from that same arranger clock and mixes prepared parts. Composition preview runs a separate clip clock and borrows one prepared hosted processor or uses a built-in one-track RenderPlan.
- [PluginRegistry](../../src/plugins/PluginRegistry.cpp) reads a local catalogue and scans on a worker with helper subprocesses. [PluginLifecycle](../../src/plugins/PluginLifecycle.cpp) serializes creation on the message thread. [CompositionHosted](../../src/CompositionHosted.cpp) owns processor/editor instances by Track ID. [StyleInstrumentOwner](../../src/StyleInstrumentOwner.cpp) owns separate instances by Part ID. Both validate asynchronous completion and device configuration before attachment. Saving captures opaque state via the appropriate owner into a candidate document.
- [ProjectTimeline](../../src/editing/ProjectTimeline.cpp) compiles a separate fixed-tempo multitrack Arrangement clock. [ProjectPlayback](../../src/ProjectPlayback.cpp) feeds it into the engine and host fixtures and is built in the test target. [MusicalClock](../../src/session/MusicalClock.h), [LaunchScheduler](../../src/session/LaunchScheduler.cpp) and [SessionHandoff](../../src/engine/SessionHandoff.h) are a distinct headless Session prototype. CMake and the desktop dispatch confirm the absence of a production owner for either full-project playback route. [CMakeLists.txt](../../CMakeLists.txt)

## Thread ownership

| Execution context | Owned work and boundary |
|---|---|
| JUCE message thread | Native documents, UI, file operations, preparation and retirement, plugin creation/state/editors, bridge serialization and device lifecycle. Detach fences precede retirement of borrowed render objects |
| MIDI input callback | Raw MIDI and physical key/chord state in MidiInput/LiveControls. Atomic commands and bounded FIFO cross into the renderer and message-thread monitor/recorder |
| Audio device callback | Exactly one selected domain renders. Reads prepared objects, consumes bounded commands and publishes status/position. JUCE holds its outer callback lock. Device epoch tracks configuration including same-format restarts |
| Registry worker and helper processes | Enumeration, vendor scan and cache updates. Mutex protects control-side catalogue state, with pipe protocol, limits, timeouts and cancellation at the subprocess boundary |
| WebView JavaScript | React selection, viewport, and transient gesture state plus native projections. The message thread owns durable edits and admission checks |

## Framework dependency assessment

| Dependency | Representative modules and evidence | Implication |
|---|---|---|
| Standard C++ | [MusicalClock](../../src/session/MusicalClock.h), [LaunchScheduler](../../src/session/LaunchScheduler.h), [ChordDetector](../../src/ChordDetector.h), [StyleTimeline](../../src/StyleTimeline.h), [StyleParts](../../src/StyleParts.h), [ProjectQuit](../../src/ProjectQuit.h) | Strong candidates for reuse without a framework adapter. Scheduler data is a bounded prototype |
| JUCE core utilities | [ProjectDocument](../../src/project/ProjectDocument.h), [ProjectFile](../../src/project/ProjectFile.cpp), [MidiEditService](../../src/project/MidiEditService.h), style codecs, [PluginRegistry](../../src/plugins/PluginRegistry.h) | Domain signatures expose String, Result, File, var and MemoryBlock. Core decoupling would change contracts as well as includes |
| Device-independent render API with transitive JUCE core | [RenderPlan](../../src/engine/RenderPlan.h), [AudioEngine](../../src/engine/AudioEngine.h), [MidiRevisionPlayer](../../src/editing/MidiRevisionPlayer.h), ProjectTimeline and TrackEdits | AudioEngine processes spans and typed events with no JUCE device or GUI dependency in its render API. Its headers reach ProjectDocument through RenderPlan. Schedulers/event consumers share engine types |
| JUCE audio infrastructure | MidiInput, Arranger, DeviceRender, CompositionPreview, ProjectPlayback, ArrangerPartRenderer, HostedInstrument and PluginLifecycle | AudioDeviceManager and callback types, MIDI buffers, processor and host/playhead contracts. Host/editor modules also span JUCE UI |
| JUCE UI infrastructure | MainView, MappingKeyboard, TimelineGrid, PianoRoll, Composition file dialogs, native hosted editor windows, WebTransport | Native fallback and vendor editors need a distinct lifecycle and UI migration strategy |
| React and WebView bridge | [frontend/src](../../frontend/src/), WebTransport and Main/Composition request adapters | Node/npm and Vite build embedded assets. JS depends on JUCE native integration for commands. The core render entry points operate independently of browser execution |
| Platform-specific integration | [ScannerProcess](../../src/plugins/ScannerProcess.cpp) uses POSIX process/pipe APIs and Darwin `_NSGetEnviron`. [Arranger](../../src/Arranger.cpp#L399) has a macOS host timestamp branch. CMake gates AU/VST3 hosting on Apple and links CoreAudioKit. The embedded Apple build uses JUCE's WebKit path | A platform adapter boundary is needed before portable hosting or device replacement. See the tested configurations in [06 Testing](06-TESTING-AND-BENCHMARKS.md) |

## Coupling and duplicated representations

- A first-party quoted-include scan of 64 C++ files in `src/` resolved 96 local include edges and found zero cycles. This is a file-include check. The apparent interaction loop between MainView and Composition uses an injected assignment callback. Track/preset data flows one way into a style snapshot, with separate validation and save ownership.
- [Main.cpp](../../src/Main.cpp) concentrates device lifetime, legacy UI, persistence prompts, bridge routing, plugin lookup and part coordination. [Composition.h](../../src/Composition.h) combines JUCE dialogs, document service and audio delegation. A UI replacement has to recover these service boundaries. [HostedInstrument](../../src/plugins/HostedInstrument.h) combines MIDI packaging, audio processing and editor creation, tightening the UI/host boundary.
- [ProjectDocument](../../src/project/ProjectDocument.h) includes legacy StyleTimeline for compatibility. RenderPlan's dependency on ProjectDocument places persistence-facing types in otherwise device-independent rendering interfaces. [ArrangerPartRenderer](../../src/engine/ArrangerPartRenderer.cpp) includes the style codec header for shared limits/validation.
- Style and project are intentionally separate authorities. A copied part and preset are durable snapshots. React also holds lightweight arrangement part rows and a separate inspector status snapshot. The current local projection checks style epoch, revision and Part ID. Changes should preserve one canonical native identity, distinguish recording arm from edit selection and avoid stale-action drift. The legacy and project readouts have separate bridge state because their documents and clocks differ.
- Legacy accompaniment, selected-clip preview, detached Arrangement and headless Session have distinct scheduling and ownership. Sharing event/timing utilities may be worthwhile after parity is established. The stable boundaries for such work are documented in [03 Audio engine](03-AUDIO-ENGINE.md) and the risks in [07 Known issues](07-KNOWN-ISSUES.md).
