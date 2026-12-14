# Source and build inventory

**VERIFIED (source and target membership)** for the inspected tree. “Web” means compiled/used by the Web-enabled desktop target. “Legacy” means part of the legacy path of the desktop app, including native-only where applicable. “Headless” means exercised in a CMake test target. A file can belong to multiple categories.

## Native app and legacy model

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/Main.cpp` | `ArrangerApplication`, `MainWindow`, `MainView`; device ownership, MIDI Setup, callbacks/transport, style dialogs and take lifecycle, Web routing | JUCE, legacy headers, conditional WebTransport/Composition and plugin/style owners → desktop entry point |
| `src/Arranger.h` | `LiveControls`, `Arranger`; transport/tempo/chord ingress and audio callback interface | ChordDetector, MIDI/style types and JUCE devices → Main, preview checks, legacy test fixtures |
| `src/Arranger.cpp` | `replaceTimeline`, `enterSection`, `beginBar`, `audioDeviceIOCallbackWithContext`; scheduling, voice generation and epoch | Arranger, compiled playback events, style → Legacy and project/engine fixture comparisons |
| `src/ChordDetector.h` | `ChordDetector`; held keys and chord-quality/root IDs | Standard library → LiveControls and engine chord encoding |
| `src/StyleTimeline.h` | `StyleTimeline`, `StyleBar`, `StyleNote`, `BarRange`, lane/section constants and starter rhythms | Standard library → Legacy, adapter, engine drum mapping and tests |
| `src/StyleFile.h` | Inline `encodeStyle/decodeStyle` for schemas 1–3 | StyleTimeline, JUCE var → Legacy and LegacyStyleAdapter |
| `src/MidiEvent.h` | `MidiEvent` raw/timing record, `MidiTrigger` mapping and classification | JUCE/basic types → Main, LiveControls, MidiInput, MidiTake |
| `src/MidiInput.h` | `MidiInput`, `handleIncomingMidiMessage`, `drain`; device and bounded monitor FIFO | JUCE MIDI device and LiveControls → Legacy |
| `src/MidiTake.h` | `MidiTake::capture/apply/tickAt`; timestamp-to-tick and recorded-range replacement | MIDI/style types → Legacy recorder and headless recording/adapter tests |
| `src/MappingKeyboard.h` | `MappingKeyboard`, `midiNoteName`, colors; held/mapped notes and tooltips | JUCE + MIDI types → native MIDI Setup |
| `src/TimelineGrid.h` | `studio::Scale`, `paintTimeGrid`, `SyncedViewport`, `TimelineGrid` | JUCE, style data → Native Arrange and PianoRoll |
| `src/PianoRoll.h` | `PianoRoll`, `PianoRollKeys`, `PianoRollRuler`, read-only pitch and timing | TimelineGrid helpers, style data → native fallback |
| `src/WebTransport.h` | `WebTransport`, versioned request, resource provider, transport/legacy editor events | JUCE GUI extra, generated KeysWebAssets, native callbacks → Web |

## Device, parts and plugins

| Path | Purpose | Target membership or boundary |
|---|---|---|
| `src/DeviceRender.h` | Single device callback router, quiescent attachment and device epoch | Desktop native and Web, simulated fixtures |
| `src/ProjectQuit.h` | Native dirty-exit decision state machine | Composition and tests |
| `src/StyleParts.h`, `src/StylePartsFile.h` | Part/section state and schema-3 JSON validation | Standard-library model, JUCE core codec |
| `src/project/ArrangerPartEdits.h` | Copy project clip/preset into standalone style part and validate section/identity edits | Composition, MainView and fixtures |
| `src/project/ArrangerClipAssignment.h` | Earlier conversion directly to legacy lane | Maintained ProjectTests exercise the conversion. The current bridge works through ArrangerPartEdits |
| `src/StyleInstrumentOwner.h/.cpp` | Style instances/editors by Part ID, state capture and renderer attachment | macOS Web + hosting |
| `src/engine/ArrangerPartRenderer.h/.cpp` | Legacy clock/stems, per-section MIDI and prepared route renderer | macOS Web + hosting with runtime gate, ProjectPlaybackTests |
| `src/engine/LegacyArrangerMixer.h` | Legacy stem mix adapter and benchmark | Headless engine fixtures |
| `src/plugins/PluginIdentity.h`, `ScannerProtocol.h` | Stable format/identity and bounded metadata envelope | JUCE plugin description and core types |
| `src/plugins/ScannerMain.cpp`, `ScannerProcess.h/.cpp` | JUCE scanner helper and Darwin child-process supervision | macOS hosting |
| `src/plugins/PluginRegistry.h/.cpp` | Worker scan, catalogue cache and lookup | macOS hosting and scanner fixtures |
| `src/plugins/PluginLifecycle.h/.cpp`, `HostedInstrument.h` | Serialized creation, prepared processor, editor, scratch, MIDI/audio and cleanup | macOS hosting and fixture targets |

## Composition and project subsystem

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/Composition.h` | `Composition`, state, request and event contracts, preview/file ownership | ProjectFile, MidiEditService, CompositionPreview, JUCE GUI → Web MainView |
| `src/Composition.cpp` | Project/clip creation and selection, file dialogs, `reply/state/edit/request`, typed quantize execution and preview lifecycle | Project APIs, TrackEdits, browser sink in MainView → Web |
| `src/CompositionHosted.cpp` | Per-track processor/editor and pending-load state, restore and capture | macOS Web + hosting, HostedProjectTests |
| `src/CompositionPreview.h` | `CompositionPreview` JUCE callback, single-track plan, publication, atomic playhead | Legacy transport flags, AudioEngine, MidiRevisionPlayer → Web selected-clip playback with prepared hosted instrument or built-in plan |
| `src/project/ProjectDocument.h` | ID and document types, ClipLibrary, track/bus/plugin/asset/placement/slot schema | Style types, JUCE core → Web, project, engine and MIDI edit tests |
| `src/project/ProjectDocument.cpp` | `validate/snapshot`, clip/revision lookup, MIDI ID watermark, append/fork | ProjectDocument types → validation, editor, render prep and tests |
| `src/project/ProjectFile.h` | `ProjectLoadResult` and `loadProject/saveProject/importLegacyStyle` | Project types, JUCE files → Web project controller and relevant tests |
| `src/project/ProjectFile.cpp` | Schema encode/decode, strict field helpers, bounded read, temporary write/rename | ProjectDocument, LegacyStyleAdapter → Web and headless; explicit import API only test-used |
| `src/project/LegacyStyleAdapter.h` | Decode/reconstruct legacy timeline and serialize embedded pattern | Project types → ProjectFile, tests |
| `src/project/LegacyStyleAdapter.cpp` | Role/range mapping and compatibility reconstruction | Style decoder, project types → linked into Web for legacy payload support; conversion/reconstruction calls are test exercised |
| `src/application/QuantizeSelectedMidiNotes.h` | Standard C++ command values and project epoch | ClipIdentity → Composition control |
| `src/project/ClipIdentity.h` | Clip instance/content/revision and Note IDs, MIDI edit target | Standard C++ → commands and ProjectDocument |
| `src/project/MidiQuantize.h` | Pure swing and strength tick transform | Standard C++ → MidiEditService and arithmetic fixtures |
| `src/project/MidiEditService.h` | Edit operations, clipboard, status, undo API | ProjectDocument → Web controller and editor tests |
| `src/project/MidiEditService.cpp` | Atomic gesture, copying, fork/relink, history/stale logic | ClipLibrary and revision data → Web and headless |
| `src/project/TakeCommitter.h` | Take destination/status, native and legacy conversion API | Project types → MIDI edit test |
| `src/project/TakeCommitter.cpp` | Commit finalized source and placement, extract recorded legacy range | Project validation, style data → headless only |
| `src/editing/MidiRevisionPlayer.h` | `PreparedMidiClip`, `MidiRevisionPlayer`, `MidiBlock` | Project types and engine events/queue → Web preview, editor tests |
| `src/editing/MidiRevisionPlayer.cpp` | Compile, publish, adopt, quantized-loop sample mapping and release events | Immutable clip data, engine API → Web and headless |

## Scheduler and engine

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/editing/ProjectTimeline.h/.cpp` | Fixed-tempo scheduler over MIDI Project placements | KeysMidiEditTests and KeysProjectPlaybackTests |
| `src/ProjectPlayback.h/.cpp` | Detached Arrangement device delegate, routing and hosted playhead | KeysProjectPlaybackTests only |
| `src/session/MusicalClock.h` | Fixed-tempo sample/bar/tick conversion | Standard library → headless scheduler |
| `src/session/LaunchScheduler.h` | Fixed project fixture, slots, request/status/snapshot API | MusicalClock → headless suites and handoff |
| `src/session/LaunchScheduler.cpp` | Inheritance resolution, bounded pending and deterministic commit/override | Scheduler types → headless only |
| `src/engine/SessionHandoff.h` | Snapshot diff and activation/generation events | Scheduler and engine event types → engine test only |
| `src/engine/AudioEngine.h` | Timed events, device-independent spans, SPSC queues and public engine API | RenderPlan, atomics → Web preview and headless |
| `src/engine/AudioEngine.cpp` | Plan ownership, activation, voice mixing, external owner aggregation and meters | RenderPlan, chord/legacy drum constants → Web preview, gated arranger parts and headless multitrack tests |
| `src/engine/RenderPlan.h` | Prepared graph, latency specs, buffers, channel/track/bus limits | ProjectDocument → AudioEngine, callers preparing tracks and tests |
| `src/engine/RenderPlan.cpp` | Route validation, bus sort, gain/pan, scratch and compensation delays | Project types, math → Web preview and headless |
| `src/engine/TrackEdits.h` | Native project track transaction API | ProjectDocument → Web and tests |
| `src/engine/TrackEdits.cpp` | Create/duplicate/erase/reorder, link preservation and stable ID counters | Project validation → Web uses create and hosted erase; other operations exercised by tests |

## Frontend and build

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `frontend/index.html` | React mount and module entry | Vite → embedded HTML |
| `frontend/src/main.tsx` | `App`, tempo buttons, mode switch and legacy keyboard routing | React, bridge, Arrange, CompositionView → Web |
| `frontend/src/Arrange.tsx` | Legacy multi-lane style timeline, section editing, range and recording | bridge, React, MidiNoteCanvas/Icon → Web |
| `frontend/src/MidiNoteCanvas.tsx` | Read-only note previews and pitch grid drawing layer | React Canvas 2D and legacy note tuples → Arrange |
| `frontend/src/ArrangerPartInspector.tsx`, `arrangerSelection.ts` | Section part status and selected-row projection | React and native Part ID/epoch contracts. Selection helper is in the inspected local changes |
| `frontend/src/PluginBrowser.tsx`, `plugins.css` | Catalogue UI, instrument choice and status | React native bridge |
| `frontend/src/bridge.ts` | Legacy native request client, enum/types and event guards | JUCE native JS → App and Arrange |
| `frontend/src/CompositionView.tsx` | Project actions/sidebar, editing controls, shortcuts, state adoption | compositionBridge, PianoEditor, Icon → Web |
| `frontend/src/PianoEditor.tsx` | Viewport Canvas 2D, snap and pointer gesture state, pitch/velocity/playhead drawing | React and composition types/events → CompositionView |
| `frontend/src/compositionBridge.ts` | Composition action types, promise API and event subscriptions | JUCE native JS → composition UI |
| `frontend/src/Icon.tsx` | Shared SVG icon dictionary and labeled control graphics | React → legacy and compose views |
| `frontend/src/juce.d.ts` | Declares `@juce-native` and optional WebView backend | TypeScript → bridge clients |
| `frontend/src/transport.css` | Shared graphite system and legacy Arrange styles | Vite bundler → Web |
| `frontend/src/composition.css` | Composition workspace grid, canvas and controls | Shared CSS tokens → Web MIDI Project |
| `frontend/package.json` | Pinned direct dependencies and build script | Node/npm → frontend build and test entry points |
| `frontend/package-lock.json` | Resolved dependency tree for `npm ci` | npm → frontend build |
| `frontend/tsconfig.json` | TS/JSX strict type checking | TypeScript → frontend build |
| `frontend/vite.config.mjs` | JUCE alias, deterministic output filenames and Safari target | `KEYS_JUCE_FRONTEND`, Vite → native bundle |
| `frontend/embed.mjs` | Converts production assets to the native header | Node, Vite dist → CMake/WebTransport |
| `CMakeLists.txt` | Build targets, options, pinned JUCE, web embedding and CTest registration | CMake, platform toolchain, conditional Node/npm → all builds |
| `.gitignore` | Build/artifact exclusions | Git → working-tree hygiene |
| `README.md`, `done.md`, `DESIGN.md` | Legacy usage, historical feature notes and visual language | Documentation → engineers; current engineering map in [Start here](00-START-HERE.md) |

## Opt-in production KeysUI workspace

| Path | Responsibility |
|---|---|
| `src/keysui/Workspace.mm`, `Workspace.h` | SDL window and GPU lifetime, AppKit controls and event dispatch, focused text, semantic roll summary, invalidation, preview playhead and React handoff |
| `src/keysui/PianoRollView.cpp`, `PianoRollView.h` | Framework-independent MIDI projection, transforms, hit, marquee and stable-ID selection |
| `src/application/MidiWorkspace.h`, `src/Composition.cpp` | Typed immutable snapshot and actual preview readback from the existing project/device owners |
| `cmake/KeysSDL.cmake`, `src/keysui/CMakeLists.txt` | Shared SDL 3.4.22 pin and opt-in production target integration |
| `tests/HostedProjectTests.cpp`, `experiments/keysui-viewport/ViewportTests.cpp` | Owner command/save/preview tests, editor lifecycle trials and viewport oracle |

[Production entry and verification](architecture/keysui-phase-04f-implementation.md) · [Phase 05 adjustment gestures and typed command](architecture/keysui-phase-05.md)

## Isolated KeysUI experiment

| Path | Responsibility |
|---|---|
| [Viewport build](../../experiments/keysui-viewport/CMakeLists.txt) | Opt-in shared model, JUCE, SDL GPU and AppKit + Metal profiles and standalone CTest |
| [Viewport model](../../experiments/keysui-viewport/ViewportModel.h) | Transform, immutable synthetic note index, projection, hit testing, selection and fixtures |
| [JUCE baseline](../../experiments/keysui-viewport/Baseline.cpp) | Native window, transport-style UI, input, paint batches and replay timing |
| [Shared replay](../../experiments/keysui-viewport/Replay.cpp) | Identical input traces, normalized options and metric names for both profiles |
| [SDL window and input](../../experiments/keysui-viewport/sdl/SdlViewport.cpp) | Logical resize, native event dispatch, transport, focus and tempo, render batch updates and runtime probe |
| [SDL GPU renderer](../../experiments/keysui-viewport/sdl/GpuRenderer.cpp) | SDL Metal window claim, MSL, persistent instanced batches, submission, fences and framebuffer capture |
| [GPU scene](../../experiments/keysui-viewport/GpuScene.cpp) and [glyph atlas](../../experiments/keysui-viewport/TextAtlas.cpp) | Shared SDL/Metal grid, note and selection quads plus CoreText/CoreGraphics atlas |
| [AppKit window](../../experiments/keysui-viewport/metal/MetalViewport.mm) | Native input/transport, resize, replay, timestamp correlation and platform probes |
| [Metal renderer](../../experiments/keysui-viewport/metal/MetalRenderer.mm) | Direct CAMetalLayer/Metal rendering, persistent batches, completion and presentation feedback |
| [Matched runner](../../experiments/keysui-viewport/measure.py) | Paired replay, startup, idle, exact signature comparison and staged timing distributions |
| [SDL qualification probe](../../experiments/keysui-viewport/sdl/qualification/Qualification.mm) | Separate optional Cocoa/GPU/IME/clipboard/dialog probe and real JUCE hosted editor lifecycle |
| [VST3 editor fixture](../../experiments/keysui-viewport/sdl/qualification/EditorFixture.cpp) | Local test-bundle editor for JUCE plugin format loading, native peer attachment and sizing |
| [Viewport tests](../../experiments/keysui-viewport/ViewportTests.cpp) | Full-scan visibility and hit oracle, transform and selection fixtures |

[Phase 04A baseline](architecture/viewport-baseline.md) · [Phase 04B build and comparison](architecture/sdl-gpu-viewport.md) · [Phase 04C native reference](architecture/appkit-metal-viewport.md)

## Repository tests and benchmark entry points

| Path | Purpose and entry points | Dependencies → target/status |
|---|---|---|
| `tests/LaunchSchedulerTests.cpp` | Clock, routing fixture, request and allocation tests | LaunchScheduler → KeysSchedulerTests |
| `tests/ProjectTests.cpp` | Fixture, validation, round-trip, legacy trace, voice cleanup and `--measure-small/large` | Project/legacy/Arranger → KeysProjectTests |
| `tests/ProjectSchedulerFixture.h` | Stage 2 test-only mapping interface | Project + scheduler IDs → KeysProjectTests |
| `tests/ProjectSchedulerFixture.cpp` | `compileFixture` for two selected Main scenes and tracks | Adapter types → KeysProjectTests |
| `tests/EngineTests.cpp` | Track/mixer/latency/ownership tests, concurrent transfer and benchmark dispatch | Project/render/session adapter → KeysEngineTests |
| `tests/EngineBenchmark.cpp` | `runEngineBenchmark`, paced baseline/multitrack synthetic timing | AudioEngine/Arranger and timing/RSS utilities → KeysEngineTests benchmark mode |
| `tests/MidiEditTests.cpp` | Edit/take/revision/handoff tests and `--bench` / `--bench-quantize` | Project editor, TakeCommitter, player and engine → KeysMidiEditTests |

| `tests/PluginScannerTests.cpp`, `tests/PluginLifecycleTests.cpp` | Helper protocol/catalogue and processor/editor lifecycle | macOS hosting tests |
| `tests/ProjectPlaybackTests.cpp` | Detached multitrack playback and gated arranger render plus benchmarks | macOS hosting tests |
| `tests/HostedProjectTests.cpp` | Composition commands, per-track host state and audition | macOS hosting tests |
| `frontend/tests/arranger-selection.test.mjs` | Projection, stale selection and restore/remove identity | Node test runner. Present as a local file at Phase 00 entry |

See [Project state](12-PROJECT-STATE.md) for Git presence and [Testing and benchmarks](06-TESTING-AND-BENCHMARKS.md) for target configuration and executed evidence.
