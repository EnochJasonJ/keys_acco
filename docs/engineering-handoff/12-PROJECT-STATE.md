# Project state · Keys Next

Phase 00 runtime snapshot dated 2026-12-06, with Phase 01 and Phase 02 handoffs below. Evidence is for the inspected working tree of app version 0.7.0. [Architecture](01-ARCHITECTURE.md) covers runtime wiring, [testing](06-TESTING-AND-BENCHMARKS.md) records run settings and numbers, and [next steps](13-NEXT-STEPS.md) records pending decisions.

## Platform and KeysUI design integration status

The macOS UI-08 showcase is owner-accepted at `611f4c1`. WIN-01 is **CROSS-BUILD-PASSED / RUNTIME-DEFERRED**. Physical Windows tests and WIN-02 are deferred until hardware is available. The x64 cross-build remains a regression gate where applicable. The current production app still has the opt-in KeysUI window with React and legacy JUCE fallbacks. The owner approved the production integration direction. ADR 0006 is approved for disconnected implementation. Production attachment and 05F.2 acceptance remain blocked. Downstream phases remain gated in order. [Source audit and incremental plan](architecture/keysui-production-integration.md)

## Phase 05F plugin catalogue and effect processing

The native instrument chooser supports search and scan failure details. Phase 05F.1 is human-accepted for the owner-reported integrated workflow at `8221961`. [Coverage and remaining checks](06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1) Prepared effect processing remains in a blocked candidate following a signed VST3 initialization stall. The owner declined the residual risk of in-process loading as the final architecture. An isolated transport fixture completed, with four late route blocks in the grouped 64-frame case. The approved disconnected persistent JUCE worker has real AU/VST3 and injected-fault evidence. Missed/dropped blocks and worker resource usage block production attachment. [Disconnected qualification](architecture/disconnected-insert-worker-05f2.md) [05F.2 evidence](architecture/prepared-track-inserts-05f2.md) · [Isolation feasibility](architecture/isolated-plugin-hosting-05f2.md)

## Phase 05E global transport and project workflow

Opt-in KeysUI shares Arrangement transport across views and exposes native New, Open, Save and Save As through Composition. The owner accepted the integrated transport and ordinary save/reopen workflow. [Implementation and evidence](architecture/global-transport-project-05e.md)

## Phase 05C.3 software instrument tracks

KeysUI has unified Add Track and Change Instrument controls with built-ins, AU and VST3. React v1 and KeysUI share hosted assignment and history. Composition now opens a populated MIDI clip when available. Signed desktop and automated reopen evidence is recorded. The owner accepted the corrected build on 2026-12-11. Phase 05C is preserved locally at `checkpoint/keys-05c3` (`6e1b843`). The Phase 05D specification and plan are approved. Phase 05D.1–05D.5 are human-accepted for the reported integrated workflow. [Owner coverage](06-TESTING-AND-BENCHMARKS.md#owner-acceptance-on-integrated-05f1) [Integrated qualification](architecture/arrangement-qualification-05d5.md) Opt-in KeysUI now includes prepared MIDI Arrangement playback through DeviceRender’s exclusive project slot. [Playback results](architecture/arrangement-playback-05d4.md) [Viewport results](architecture/arrangement-viewport-05d1.md) [Implementation and build](architecture/software-instrument-tracks-05c3.md)

## Phase 05C.2 native track editing

The opt-in desktop workspace renames and reorders tracks by stable ID and confirms deletion against the captured workspace version. Native and React history can restore placements, scene associations and saved instrument state. Undo schedules a new hosted processor with a distinct load generation. The owner accepted Phase 05C.2. [Track editing](architecture/native-track-management-05c.md#05c2-implementation-and-history)

## Phase 05C.1 native MIDI tracks and clips

The opt-in workspace has a scrollable track list, built-in Bass and Drums creation and selected-track clip creation and selection. Native and v1 React routes share typed Composition commands. The owner accepted the signed desktop and automated qualification evidence. [Phase 05C.1 evidence](architecture/native-track-management-05c.md#05c1-qualification)

## Phase 05B.4 native velocity and MIDI clipboard

KeysUI's velocity lane applies grouped absolute values using the shared adjustment transaction. Native and React Copy/Cut/Paste use one Composition-owned clipboard. Release, focused sanitizer, native replay and signed desktop checks passed within the recorded scope. Preview was verified visually and with the hosted fixture. Acoustic listening and physical qualification remain open. KeysUI remains opt-in and React remains the default. [Implementation and evidence](architecture/midi-velocity-clipboard-05b4.md)

## Phase 05B.3 native note lifecycle

The opt-in workspace implements Pencil creation, selected-note deletion and duplication through shared Composition transactions with unchanged file, preview and React contracts. The focused automated and sanitizer suites are green. Interactive desktop acceptance passed on the signed Release build. Acoustic listening remains open. [Behavior, measurements and scope](architecture/midi-note-lifecycle-05b3.md)

## Phase 05B.2 MIDI edit performance

The shared control-side edit path now validates ordered IDs without per-ID allocations and applies adjustments with a combined selection and mutation pass. Exact validation and history remain authoritative. Largest-clip editing improved substantially. Synchronous playback preparation and UI projection remain a separate large-clip tail. The follow-on Phase 05B.3 implemented note creation, deletion and duplication. [Phase 05B.2 evidence](architecture/midi-edit-performance-05b2.md)

## Phase 05A and 05B.1 KeysUI

The opt-in macOS workspace supports single/group note movement and edge resizing through the same typed Composition command as React. Latest automated, sanitizer, desktop, plug-in and measurement evidence is recorded in the Phase 05 report. Physical/device and accessibility qualification and large-clip release timing remain open. [Phase 05](architecture/keysui-phase-05.md) · [Next steps](13-NEXT-STEPS.md)

## Phase 04F production KeysUI

ADR 0003 approved SDL3 + SDL GPU through Metal for the first opt-in macOS KeysUI workspace. The default-off build adds a native MIDI Project piano roll to the existing application. Desktop verification on disposable data covered stable selection, editing, preview and actual position, save/reopen, dirty shutdown and React handoff. Release passed 9/9 enabled suites, 8/8 disabled embedded suites and 4/4 frontend tests. Native-only Release built. Focused ASan/UBSan and production host fixture/DLS editor checks passed. Acoustic output, the native Instrument button with a catalogued desktop project, vendor focus behavior, VoiceOver, live IME, display-scale transfer and physical latency have open evidence. [Implementation and launch](architecture/keysui-phase-04f-implementation.md) · [Next steps](13-NEXT-STEPS.md)

## Phases 04D and 04E qualification and backend proposal

The three renderer profiles have a consolidated evidence record. A default-off SDL qualification probe exercised Cocoa services and hosted an actual local VST3 module and Apple DLS AU using the existing JUCE plugin loader and editor owner conventions. The JUCE desktop launch and keyboard route were checked. Pointer capture, live IME/DPI, VoiceOver, presentation comparability and representative installed vendor editors retain separate evidence gates. The recommendation led to the limited Phase 04F approval above. [Qualifications and risks](architecture/keysui-backend-qualification.md) · [Accepted decision](adr/0003-keysui-sdl-backend-proposed.md) · [Next steps](13-NEXT-STEPS.md)

## Phase 04C native reference

`KeysUIViewportMetal` adds a default-off AppKit + direct Metal profile using the shared viewport, replay, glyph atlas and CPU grid/selection geometry. It records AppKit event dispatch, CPU submission, Metal execution and drawable presentation separately. The matched 7,200-frame run includes 2,400 AppKit presentations. Release desktop interaction covered selection, marquee, visual playback and tempo edits. Local control metadata, programmatic marked text, attached child-view lifecycle, and 2× resize have probe coverage. VoiceOver, actual IME, live display transfers, physical-device timing and vendor editor embedding remain unqualified. [Build and readout](architecture/appkit-metal-viewport.md) · [Next steps](13-NEXT-STEPS.md)

## Phase 04B viewport comparison

The experimental `KeysUIViewportSDL` target adds a default-off SDL 3.4.22 and Metal profile. It shares the viewport index, transforms, selection, marquee and replay with the JUCE CoreGraphics baseline. Release and sanitized tests passed, and both production build flavors and regression suites passed with the experiments disabled. The matched run studies viewport costs and software completion. A later owner-run fresh Release build verified SDL launch, scroll, zoom, dense selection and visual playback with live tempo changes to 200 and 50 BPM. The four-bar wrap follows the synthetic clock. Responsiveness observations are subjective. The original sanitizer crash remains undiagnosed, and Phase 04A hands-on checks, SDL accessibility/IME and physical-device and vendor-editor qualification remain open. [Results and qualification scope](architecture/sdl-gpu-viewport.md) · [Next steps](13-NEXT-STEPS.md)

## Phase 04A viewport baseline

The Phase 03 desktop workflow prerequisite was exercised on the disposable Bass project. Phase 04A adds an opt-in, audio-free JUCE viewport application and a framework-independent model/test target. It has its own launch identity and uses synthetic notes and a visual transport clock. Its build and measurements are documented separately from production Keys. [Phase 03 desktop evidence](06-TESTING-AND-BENCHMARKS.md#desktop-acceptance) · [Viewport baseline](architecture/viewport-baseline.md)

## Phase 03A/03B implementation handoff

The MIDI Project quantize request now enters the typed `Composition::execute(QuantizeSelectedMidiNotes)` command. Phase 03A preserved its existing wire contract and straight-grid behavior. Phase 03B added explicit 0–100% swing and strength on selected note starts. The original Quantize button and Q still use the original defaults. Existing immutable revisions, undo/redo, prepared preview and schema-1 project data carry the change. [Command contract](architecture/application-core.md#implemented-quantize-command) · [Pilot](architecture/midi-quantize-pilot.md)

Release and ASan/UBSan passed 8/8 each in both stages. All four frontend tests and both desktop build configurations passed in both stages. Matched control-thread benchmarks met the approved gates. The branch, HEAD and index matched entry. All 83 pre-existing changed paths outside the scoped edits matched their entry hashes. The [verification record](06-TESTING-AND-BENCHMARKS.md#phase-03a-and-03b-verification) distinguishes desktop observations, automated preview and existing device/vendor gaps. [Next steps](13-NEXT-STEPS.md)

## Phase 02 architecture handoff

Phase 02 completed on 2026-12-06 from the same Keys branch and HEAD. It synthesized source evidence and documented proposed target modules, application and realtime contracts, native UI and POC, the React migration, and the selected-note quantize pilot. [Target and reconciliation](architecture/target.md) · [Migration](architecture/migration.md) · [Next steps](13-NEXT-STEPS.md)

[ADR 0002](adr/0002-keys-next-preservation-boundaries.md) records the preservation direction explicitly supplied for Phase 02. Contracts, choices, thresholds and code changes remain proposals. The measured Keys baseline and qualification gaps below still apply. Phase 02 verified handoff links, the proposed arithmetic against a temporary specification oracle, and protected working-tree hashes. The application, device and vendor baselines remain the Phase 00 and Phase 01 runs.

## Phase 01 research handoff

Phase 01 was recorded on 2026-12-06 from the same Keys branch and HEAD and its existing local source. The Phase 00 execution evidence still defines the measured Keys baseline. Phase 01 touched eight Markdown files. The entry index was empty, and Phase 00 documentation was present as local work. Entry hashes matched for all 82 pre-existing changed paths outside the five updated documents.

The independent reference is SoundCraft `bebeea7bf9a167f884734209b27eb93403320be3` plus the shared Craft libraries revision `8fa4db64a9bb943520259ea95331a303ba788f21`. Source traces and constrained test evidence support a small MIDI quantization candidate. The original SoundCraft native test discovery run reached installed vendor code and aborted. This is a recorded qualification limitation of the reference path. Keep Keys' detached render preparation, scanner subprocess and stable identity/clock boundaries. [Research and comparison](research/soundcraft-phase-01.md) · [Qualification](research/soundcraft-qualification.md)

Phase 01 recommended the selected-note pilot that was implemented in Phase 03. The gated arranger workflow and its manual/device acceptance remain separate. [Next steps](13-NEXT-STEPS.md)

## Git baseline

- Branch `handoff/keys-stage5-complete`, HEAD `1503e47062eac429e1483455b34fbda3239378d8` (multitrack arranger part assignment and management). Local `main` and the local `origin/main` ref both pointed to `515fbf8`. No remote synchronization was performed. The separate Stage 1–5 preservation commit is `34016048312eb2b877e3fcba66ce852ff1d1f4ec`.
- At entry, the index was empty. There were 21 unstaged tracked files and 45 non-ignored untracked files. Commands used were `git status --porcelain=v1 --untracked-files=all`, `git rev-parse --verify HEAD`, `git diff --stat`, `git diff --cached --stat`, `git log -22 --oneline` and `git for-each-ref`.
- Unstaged frontend files were `package.json` and, inside `frontend/src/`, `Arrange.tsx`, `ArrangerPartInspector.tsx`, `CompositionView.tsx`, `PluginBrowser.tsx`, `bridge.ts`, `compositionBridge.ts` and `transport.css`.
- Unstaged native files were `src/Composition.cpp`, `Composition.h`, `CompositionHosted.cpp`, `Main.cpp`, `StyleInstrumentOwner.cpp`, `engine/ArrangerPartRenderer.cpp`, `plugins/HostedInstrument.h`, `plugins/PluginLifecycle.cpp`, `plugins/PluginLifecycle.h` and `project/ArrangerPartEdits.h`. Unstaged tests were `HostedProjectTests.cpp`, `ProjectPlaybackTests.cpp` and `ProjectTests.cpp`.
- Untracked context included 11 repository skills under `.agents/`, 21 non-ignored Spec Kit files under `.specify/`, the two Arranger DAW Experience spec/checklist files, two audits, two designs, the feature handoff, two SDD reports, the root integration-design copy, `frontend/src/arrangerSelection.ts`, `frontend/tests/arranger-selection.test.mjs` and `keys-6b-au-final.keysproject`.
- Recent history from oldest to newest includes discovery `a630c0e`, first hosted preview `85a010f`, restore/editor fixes `adba931` and `c183f65`, Arrangement scheduler `fde412c`, detached renderer `e32e1e1`, per-track owners `0bab450`, standalone parts `3110f0a`, clock/stems `413d1d9`, gated renderer `e07704c`, and assignment/inspector `1503e47`. [Stage history](02-STAGE-HISTORY.md)

The existing local changes include instrument-picker creation and assignment, AU MIDI-output and auxiliary-bus compatibility, and explicit section/Part ID selection and Restore/Remove validation. The local feature specification was clarified and awaits technical-plan authorization. Full desktop selection/part playback and physical-device qualification are outstanding. These paths influence the baseline independently of the Phase 00 documentation. The builds used the local source, including the untracked frontend helper and test. A clean HEAD build would exercise a different feature set. [Local selection audit](../audits/arranger-part-selection-baseline.md), [feature handoff](../handoffs/arranger-daw-experience-clarification.md)

Phase 00 changed repository documentation only. The index and HEAD were left as found. The 66 pre-existing modified/untracked files were checked against their entry content hashes.

## Capability inventory

“Verified” indicates a fresh automated run of the named scope. Manual claims are expressly marked historical. “Partial” indicates limitations in the user-facing workflow or a detached implementation. “Placeholder” indicates persisted model capacity awaiting operational use. “Planned” points to explicit requirements or direction. “Missing” means no maintained runtime implementation was found. “Blocked” identifies a concrete entry-point restriction or failed verification. [Exact test evidence](06-TESTING-AND-BENCHMARKS.md)

| Capability | State | Inspectable evidence and boundary |
|---|---|---|
| Legacy section playback, chord-aware accompaniment and style timeline | **Implemented and verified** in native fixtures | [Arranger](../../src/Arranger.cpp), [ProjectTests](../../tests/ProjectTests.cpp), [EngineTests](../../tests/EngineTests.cpp). Section transition, original audio parity, chord/pitch behavior and recorded patterns. Historical hardware evidence is recorded in [done.md](../../done.md) |
| MIDI input and Learn, laptop shortcuts, monitor and native fallback | **Implemented but unverified** as a current desktop workflow | [MainView](../../src/Main.cpp), [MidiInput](../../src/MidiInput.h), [MappingKeyboard](../../src/MappingKeyboard.h). Native-only bundle built. Historical physical and virtual MIDI reports have their own context. No fresh key, cable or focus test |
| Legacy MIDI recording, count-in and style compatibility | **Implemented and verified** in fixtures | [Arranger](../../src/Arranger.cpp), [MidiTake](../../src/MidiTake.h), [StyleFile](../../src/StyleFile.h), [ProjectTests](../../tests/ProjectTests.cpp). Count-in/epoch, take application, save/reopen and legacy audio exercised. Current audio/MIDI hardware and chooser interaction remain unverified |
| MIDI Project document, editable piano roll, linked clips and undo/redo | **Implemented and verified** at command/model scope | [Composition](../../src/Composition.cpp), [MidiEditService](../../src/project/MidiEditService.cpp), [PianoEditor](../../frontend/src/PianoEditor.tsx), [MidiEditTests](../../tests/MidiEditTests.cpp), [HostedProjectTests](../../tests/HostedProjectTests.cpp). Stale targets, history, save/reopen and note data covered. Current mouse/keyboard/chooser acceptance has historical Stage 5 evidence only |
| MIDI Project single-clip preview and hosted per-track state | **Implemented and verified** in fixtures | [CompositionPreview](../../src/CompositionPreview.h), [CompositionHosted](../../src/CompositionHosted.cpp), [HostedProjectTests](../../tests/HostedProjectTests.cpp). Fixture audio, editor lifetime, two independent instances, missing state, stale loads and restore. Current vendor audio and editor behavior unverified. Historical vendor probes appear in [Stage 6C.3](../audits/stage06c3-per-track-plugin-ownership.md) |
| VST3/AU discovery, catalogue and native instrument editor | **Implemented and verified** at automated scope | [PluginRegistry](../../src/plugins/PluginRegistry.cpp), [PluginLifecycle](../../src/plugins/PluginLifecycle.cpp), [PluginScannerTests](../../tests/PluginScannerTests.cpp), [PluginLifecycleTests](../../tests/PluginLifecycleTests.cpp). macOS-only path. No fresh installed-library scan or real editor acceptance |
| Catalogue-backed track creation and compatible multibus AU layout | **Implemented and verified** at fixture scope | [Composition](../../src/Composition.cpp#L274), [HostedInstrument](../../src/plugins/HostedInstrument.h), [HostedProjectTests](../../tests/HostedProjectTests.cpp), [ProjectPlaybackTests](../../tests/ProjectPlaybackTests.cpp). Dirty-tree additions. The local audit records a prior manual MT Power Drum Kit AU confirmation. Real bus headroom and AU callback timing remain open |
| Project clip assignment, independent style parts and mix | **Implemented and verified** in fixtures, **blocked** for default hosted Arranger playback | [ArrangerPartEdits](../../src/project/ArrangerPartEdits.h), [StylePartsFile](../../src/StylePartsFile.h), [ArrangerPartRenderer](../../src/engine/ArrangerPartRenderer.cpp), project/playback/hosted suites. The experimental flag enables enhanced hosted rendering. Historical guided assignment and vendor simulation are documented in [Stage 4](../audits/live-arranger-parts-stage4.md). Full desktop/device acceptance is pending |
| Arranger override/add selection, restore and remove | **Implemented and verified** for selection and native model fixtures | [Arrange](../../frontend/src/Arrange.tsx), [selection test](../../frontend/tests/arranger-selection.test.mjs), [ProjectTests](../../tests/ProjectTests.cpp). The local correction has current automated coverage. Manual acceptance of the corrected projection is outstanding |
| Multitrack project Arrangement and mixer | **Partially implemented** | [ProjectTimeline](../../src/editing/ProjectTimeline.cpp), [ProjectPlayback](../../src/ProjectPlayback.cpp), [RenderPlan](../../src/engine/RenderPlan.cpp). Timing, routing, mixer and hosted fixtures run. Arrangement delegate is test-only. Desktop still plays a selected clip |
| Hybrid Session and scene launch | **Partially implemented** | [MusicalClock](../../src/session/MusicalClock.h), [LaunchScheduler](../../src/session/LaunchScheduler.cpp), [SessionHandoff](../../src/engine/SessionHandoff.h), [scheduler tests](../../tests/LaunchSchedulerTests.cpp). Fixed-size launch fixture, persisted scene model and engine handoff tests. No desktop launcher |
| External project MIDI, channel events and project MIDI recording | **Partially implemented** | [AudioEngine](../../src/engine/AudioEngine.h), [TakeCommitter](../../src/project/TakeCommitter.cpp), [MidiRevisionPlayer](../../src/editing/MidiRevisionPlayer.cpp). Headless external note ownership and take commit exist. Project playback emits notes, with channel events retained on disk. Physical output drain and desktop project recording absent |
| Audio assets and effect insert slots | **Placeholder** | [ProjectDocument](../../src/project/ProjectDocument.h), [ProjectFile](../../src/project/ProjectFile.cpp). Durable references/descriptors and opaque bytes exist. Media streaming and hosted insert processing are missing |
| Standalone arranger note/clip editor and persistent cross-section instrument tracks | **Planned** | [Arranger DAW Experience spec](../../specs/001-arranger-daw-experience/spec.md). Working assignment/legacy recording and read-only arranger roll are predecessors |
| Audio I/O production workflow and automation | **Missing** | The desktop initializes zero audio inputs. Existing references, latency/mixer primitives and voice handling do not provide audio clip import, recording files, waveform/streaming or track/parameter automation. [Main](../../src/Main.cpp#L1960), [ProjectDocument](../../src/project/ProjectDocument.h) |
| KeysUI and WebView/JUCE migration | **Opt-in macOS workspace implemented** | [Production Phase 04F](architecture/keysui-phase-04f-implementation.md) uses the selected SDL GPU/Metal path. [JUCE](architecture/viewport-baseline.md) and [AppKit + Metal](architecture/appkit-metal-viewport.md) remain comparison profiles. Existing React and JUCE owners are retained. |
| Windows/Linux support and signed distribution | **Implemented but unverified** for platform-neutral portions. **Blocked** for raw-bundle strict signing verification | CMake has a native build path with hosting off outside Apple. Phase 00 exercised arm64 macOS only. Local ad hoc signing of temporary copies verified. Full support and package distribution remain unqualified. [Testing](06-TESTING-AND-BENCHMARKS.md) |

## Phase 00 acceptance

Repository baseline recorded, prior user work preserved, current source and documentation reconciled, capability and coupling inventory published, decisions recorded, and Phase 01 research prepared. Both macOS Release builds, eight native suites and four frontend tests passed. Repository benchmarks ran and their limits are recorded in [06 Testing](06-TESTING-AND-BENCHMARKS.md).

Application launch, current vendor/plugin interaction and physical-device qualification were outside the executed test evidence. Release bundles require an explicit signing step for strict resource verification. Windows/Linux and release packaging remain unverified. These remain open project qualification items. See [known issues](07-KNOWN-ISSUES.md).

### Track B status

The qualified and owner-accepted Project mixer checkpoint is `checkpoint/keys-05g1` (`06e9eb2`, parent `8221961`). Track A keeps its independent research tree and ADR 0006 gates. The native overlapping diagnostic caption is an open layout defect for 05I. Track B is qualifying 05G.2 live controls in Keys-Core-DAW.
