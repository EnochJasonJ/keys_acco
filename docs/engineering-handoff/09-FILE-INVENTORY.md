# Source and build inventory

**VERIFIED (source and target membership)** for the inspected tree. “Web” means compiled/used by the Web-enabled desktop target. “Legacy” means part of the legacy path of the desktop app, including native-only where applicable. “Headless” means exercised in a CMake test target. A file can belong to multiple categories.

## Native app and legacy model

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/Main.cpp` | `ArrangerApplication`, `MainWindow`, `MainView`; device ownership, MIDI Setup, callbacks/transport, style dialogs and take lifecycle, Web routing | JUCE, legacy headers, conditional WebTransport/Composition → desktop entry point |
| `src/Arranger.h` | `LiveControls`, `Arranger`; transport/tempo/chord ingress and audio callback interface | ChordDetector, MIDI/style types and JUCE devices → Main, preview checks, legacy test fixtures |
| `src/Arranger.cpp` | `replaceTimeline`, `enterSection`, `beginBar`, `audioDeviceIOCallbackWithContext`; scheduling, voice generation and epoch | Arranger, compiled playback events, style → Legacy and project/engine fixture comparisons |
| `src/ChordDetector.h` | `ChordDetector`; held keys and chord-quality/root IDs | Standard library → LiveControls and engine chord encoding |
| `src/StyleTimeline.h` | `StyleTimeline`, `StyleBar`, `StyleNote`, `BarRange`, lane/section constants and starter rhythms | Standard library → Legacy, adapter, engine drum mapping and tests |
| `src/StyleFile.h` | Inline `encodeStyle/decodeStyle` for schemas 1/2 | StyleTimeline, JUCE var → Legacy and LegacyStyleAdapter |
| `src/MidiEvent.h` | `MidiEvent` raw/timing record, `MidiTrigger` mapping and classification | JUCE/basic types → Main, LiveControls, MidiInput, MidiTake |
| `src/MidiInput.h` | `MidiInput`, `handleIncomingMidiMessage`, `drain`; device and bounded monitor FIFO | JUCE MIDI device and LiveControls → Legacy |
| `src/MidiTake.h` | `MidiTake::capture/apply/tickAt`; timestamp-to-tick and recorded-range replacement | MIDI/style types → Legacy recorder and headless recording/adapter tests |
| `src/MappingKeyboard.h` | `MappingKeyboard`, `midiNoteName`, colors; held/mapped notes and tooltips | JUCE + MIDI types → native MIDI Setup |
| `src/TimelineGrid.h` | `studio::Scale`, `paintTimeGrid`, `SyncedViewport`, `TimelineGrid` | JUCE, style data → Native Arrange and PianoRoll |
| `src/PianoRoll.h` | `PianoRoll`, `PianoRollKeys`, `PianoRollRuler`, read-only pitch and timing | TimelineGrid helpers, style data → native fallback |
| `src/WebTransport.h` | `WebTransport`, versioned request, resource provider, transport/legacy editor events | JUCE GUI extra, generated KeysWebAssets, native callbacks → Web |

## Composition and project subsystem

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/Composition.h` | `Composition`, state, request and event contracts, preview/file ownership | ProjectFile, MidiEditService, CompositionPreview, JUCE GUI → Web MainView |
| `src/Composition.cpp` | Project/clip creation and selection, file dialogs, `reply/state/edit/request`, preview lifecycle | Project APIs, TrackEdits, browser sink in MainView → Web |
| `src/CompositionPreview.h` | `CompositionPreview` JUCE callback, single-track plan, publication, atomic playhead | Legacy transport flags, AudioEngine, MidiRevisionPlayer → Web selected-clip playback |
| `src/project/ProjectDocument.h` | ID and document types, ClipLibrary, track/bus/plugin/asset/placement/slot schema | Style types, JUCE core → Web, project, engine and MIDI edit tests |
| `src/project/ProjectDocument.cpp` | `validate/snapshot`, clip/revision lookup, MIDI ID watermark, append/fork | ProjectDocument types → validation, editor, render prep and tests |
| `src/project/ProjectFile.h` | `ProjectLoadResult` and `loadProject/saveProject/importLegacyStyle` | Project types, JUCE files → Web project controller and relevant tests |
| `src/project/ProjectFile.cpp` | Schema encode/decode, strict field helpers, bounded read, temporary write/rename | ProjectDocument, LegacyStyleAdapter → Web and headless; explicit import API only test-used |
| `src/project/LegacyStyleAdapter.h` | Decode/reconstruct legacy timeline and serialize embedded pattern | Project types → ProjectFile, tests |
| `src/project/LegacyStyleAdapter.cpp` | Role/range mapping and compatibility reconstruction | Style decoder, project types → linked into Web for legacy payload support; conversion/reconstruction calls are test exercised |
| `src/project/MidiEditService.h` | Edit operations, targets, clipboard, status, undo API | ProjectDocument → Web controller and editor tests |
| `src/project/MidiEditService.cpp` | Atomic gesture, copying, fork/relink, history/stale logic | ClipLibrary and revision data → Web and headless |
| `src/project/TakeCommitter.h` | Take destination/status, native and legacy conversion API | Project types → MIDI edit test |
| `src/project/TakeCommitter.cpp` | Commit finalized source and placement, extract recorded legacy range | Project validation, style data → headless only |
| `src/editing/MidiRevisionPlayer.h` | `PreparedMidiClip`, `MidiRevisionPlayer`, `MidiBlock` | Project types and engine events/queue → Web preview, editor tests |
| `src/editing/MidiRevisionPlayer.cpp` | Compile, publish, adopt, quantized-loop sample mapping and release events | Immutable clip data, engine API → Web and headless |

## Scheduler and engine

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `src/session/MusicalClock.h` | Fixed-tempo sample/bar/tick conversion | Standard library → headless scheduler |
| `src/session/LaunchScheduler.h` | Fixed project fixture, slots, request/status/snapshot API | MusicalClock → headless suites and handoff |
| `src/session/LaunchScheduler.cpp` | Inheritance resolution, bounded pending and deterministic commit/override | Scheduler types → headless only |
| `src/engine/SessionHandoff.h` | Snapshot diff and activation/generation events | Scheduler and engine event types → engine test only |
| `src/engine/AudioEngine.h` | Timed events, device-independent spans, SPSC queues and public engine API | RenderPlan, atomics → Web preview and headless |
| `src/engine/AudioEngine.cpp` | Plan ownership, activation, voice mixing, external owner aggregation and meters | RenderPlan, chord/legacy drum constants → Web one-track preview and headless multi-track tests |
| `src/engine/RenderPlan.h` | Prepared graph, latency specs, buffers, channel/track/bus limits | ProjectDocument → AudioEngine, callers preparing tracks and tests |
| `src/engine/RenderPlan.cpp` | Route validation, bus sort, gain/pan, scratch and compensation delays | Project types, math → Web preview and headless |
| `src/engine/TrackEdits.h` | Native project track transaction API | ProjectDocument → Web and tests |
| `src/engine/TrackEdits.cpp` | Create/duplicate/erase/reorder, link preservation and stable ID counters | Project validation → Web uses create; remaining operations exercised by tests |

## Frontend and build

| Path | Purpose and symbols | Dependencies → users/status |
|---|---|---|
| `frontend/index.html` | React mount and module entry | Vite → embedded HTML |
| `frontend/src/main.tsx` | `App`, tempo buttons, mode switch and legacy keyboard routing | React, bridge, Arrange, CompositionView → Web |
| `frontend/src/Arrange.tsx` | Legacy multi-lane style timeline, section editing, range and recording | bridge, React, MidiNoteCanvas/Icon → Web |
| `frontend/src/MidiNoteCanvas.tsx` | Read-only note previews and pitch grid drawing layer | React Canvas 2D and legacy note tuples → Arrange |
| `frontend/src/bridge.ts` | Legacy native request client, enum/types and event guards | JUCE native JS → App and Arrange |
| `frontend/src/CompositionView.tsx` | Project actions/sidebar, editing controls, shortcuts, state adoption | compositionBridge, PianoEditor, Icon → Web |
| `frontend/src/PianoEditor.tsx` | Viewport Canvas 2D, snap and pointer gesture state, pitch/velocity/playhead drawing | React and composition types/events → CompositionView |
| `frontend/src/compositionBridge.ts` | Composition action types, promise API and event subscriptions | JUCE native JS → composition UI |
| `frontend/src/Icon.tsx` | Shared SVG icon dictionary and labeled control graphics | React → legacy and compose views |
| `frontend/src/juce.d.ts` | Declares `@juce-native` and optional WebView backend | TypeScript → bridge clients |
| `frontend/src/transport.css` | Shared graphite system and legacy Arrange styles | Vite bundler → Web |
| `frontend/src/composition.css` | Composition workspace grid, canvas and controls | Shared CSS tokens → Web MIDI Project |
| `frontend/package.json` | Pinned direct dependencies and build script | Node/npm → frontend build |
| `frontend/package-lock.json` | Resolved dependency tree for `npm ci` | npm → frontend build |
| `frontend/tsconfig.json` | TS/JSX strict type checking | TypeScript → frontend build |
| `frontend/vite.config.mjs` | JUCE alias, deterministic output filenames and Safari target | `KEYS_JUCE_FRONTEND`, Vite → native bundle |
| `frontend/embed.mjs` | Converts production assets to the native header | Node, Vite dist → CMake/WebTransport |
| `CMakeLists.txt` | Build targets, options, pinned JUCE, web embedding and CTest registration | CMake, platform toolchain, conditional Node/npm → all builds |
| `.gitignore` | Build/artifact exclusions | Git → working-tree hygiene |
| `README.md`, `done.md`, `DESIGN.md` | Legacy usage, historical feature notes and visual language | Documentation → engineers; README coverage gaps in [Stage history](02-STAGE-HISTORY.md) |

## Repository tests and benchmark entry points

| Path | Purpose and entry points | Dependencies → target/status |
|---|---|---|
| `tests/LaunchSchedulerTests.cpp` | Clock, routing fixture, request and allocation tests | LaunchScheduler → KeysSchedulerTests |
| `tests/ProjectTests.cpp` | Fixture, validation, round-trip, legacy trace, voice cleanup and `--measure-small/large` | Project/legacy/Arranger → KeysProjectTests |
| `tests/ProjectSchedulerFixture.h` | Stage 2 test-only mapping interface | Project + scheduler IDs → KeysProjectTests |
| `tests/ProjectSchedulerFixture.cpp` | `compileFixture` for two selected Main scenes and tracks | Adapter types → KeysProjectTests |
| `tests/EngineTests.cpp` | Track/mixer/latency/ownership tests, concurrent transfer and benchmark dispatch | Project/render/session adapter → KeysEngineTests |
| `tests/EngineBenchmark.cpp` | `runEngineBenchmark`, paced baseline/multitrack synthetic timing | AudioEngine/Arranger and timing/RSS utilities → KeysEngineTests benchmark mode |
| `tests/MidiEditTests.cpp` | Edit/take/revision/handoff tests and combined `--bench` | Project editor, TakeCommitter, player and engine → KeysMidiEditTests |

Several test paths are currently untracked by Git, as explained in [Stage history](02-STAGE-HISTORY.md). None of the external desktop harness files is listed as a repository path.

## Isolated and parallel modules

The observed link/call graph isolates `LaunchScheduler`, `SessionHandoff` and `TakeCommitter` from desktop runtime. `LegacyStyleAdapter` is linked in Web builds through project serialization, while explicit conversion/inverse cases are tested outside production UI. Verified parallel implementations include legacy vs project scheduling/rendering, legacy read-only piano rolls vs composition editor, and distinct legacy vs project bridge clients. These separations support existing users and the staged architecture. No dead-code determination is made.
